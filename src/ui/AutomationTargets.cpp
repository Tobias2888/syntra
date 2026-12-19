#include "ui/AutomationTargets.h"

#include "engine/BuiltinProcessor.h"
#include "ui/NameText.h"
#include "ui/PluginLibrary.h"
#include "ui/ProcessorEdit.h"

#include <cmath>
#include <set>

namespace syntra
{
namespace
{
    constexpr int kMinimumBars = 4;
    constexpr juce::int64 kMostCycles = 256;
    constexpr juce::int64 kEaseOutBars = 2;
    constexpr double kSlowTempo = 0.5;
    constexpr float kEaseBend = 0.5f;
    constexpr float kTempoHeadroom = 1.25f;
    constexpr float kLowestTempoView = 0.1f;
    const juce::String kTempo ("tempo");
    const juce::String kMaster ("master/volume");

    struct ParsedTarget
    {
        juce::String channelId;
        int insert = -1;
        int slot = -1;
        juce::String value;
        juce::String parameter;
    };

    ParsedTarget parse (const juce::String& target)
    {
        ParsedTarget parsed;
        const juce::String owner = target.upToFirstOccurrenceOf ("/", false, false);
        juce::String rest = target.fromFirstOccurrenceOf ("/", false, false);
        if (owner.startsWith ("channel:"))
        {
            parsed.channelId = owner.fromFirstOccurrenceOf (":", false, false);
        }
        if (owner.startsWith ("insert:"))
        {
            parsed.insert = owner.fromFirstOccurrenceOf (":", false, false).getIntValue();
        }
        if (rest.startsWith ("slot:"))
        {
            parsed.slot = rest.fromFirstOccurrenceOf (":", false, false).getIntValue();
            rest = rest.fromFirstOccurrenceOf ("/", false, false);
        }
        if (rest.startsWith ("param:"))
        {
            parsed.parameter = rest.fromFirstOccurrenceOf (":", false, false);
        }
        else
        {
            parsed.value = rest;
        }

        return parsed;
    }

    const juce::RangedAudioParameter* findParameter (UiContext& context, const ParsedTarget& target)
    {
        if (target.parameter.isEmpty())
            return nullptr;

        juce::AudioProcessor* processor = target.insert >= 0 ? context.engine.getSlotProcessor (target.insert, target.slot)
                                                             : context.engine.getChannelProcessor (target.channelId);
        if (processor == nullptr)
            return nullptr;

        for (juce::AudioProcessorParameter* parameter : processor->getParameters())
        {
            const juce::RangedAudioParameter* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
            if (ranged != nullptr && ranged->getParameterID() == target.parameter)
                return ranged;
        }

        return nullptr;
    }

    juce::String describeValue (const juce::String& value) { return value == "pan" ? TRANS ("Panning") : TRANS ("Volume"); }

    bool isTrackFree (const std::vector<Clip>& clips, int track, juce::Range<juce::int64> range)
    {
        return std::none_of (clips.begin(), clips.end(),
                             [track, range] (const Clip& clip)
                             {
                                 const juce::Range<juce::int64> used (clip.getStart(), clip.getStart() + clip.getLength());
                                 return clip.getTrack() == track && used.intersects (range);
                             });
    }

    juce::Range<juce::int64> getNewClipRange (UiContext& context)
    {
        const juce::Range<juce::int64> loop = context.getLoop (PlayMode::Song);
        if (!loop.isEmpty())
            return loop;

        const juce::int64 bar = context.getBarTicks();
        juce::int64 end = bar * kMinimumBars;
        for (const Clip& clip : context.project.getClips())
        {
            end = juce::jmax (end, clip.getStart() + clip.getLength());
        }

        return {0, (end + bar - 1) / bar * bar};
    }

    float getSlowTempoValue (UiContext& context)
    {
        const double slow = context.project.getBpm() * kSlowTempo;
        return juce::jlimit (0.0f, 1.0f, static_cast<float> ((slow - kAutomationMinBpm) / (kAutomationMaxBpm - kAutomationMinBpm)));
    }

    AutomationPoint addShapedPoint (Automation& automation, juce::int64 tick, float value, const juce::String& shape, float tension,
                                    juce::UndoManager* undo)
    {
        AutomationPoint point = automation.addPoint (tick, value, undo);
        point.setShape (shape, undo);
        point.setTension (tension, undo);
        return point;
    }

    class LearnBox final : public juce::Component, private juce::Timer
    {
    public:
        LearnBox (UiContext& c, const juce::String& t, const juce::String& name) : context (c), target (t), text (name)
        {
            mappings = countMappings();
            context.engine.startMidiLearn (target);
            setSize (300, 92);
            startTimerHz (10);
        }

        ~LearnBox() override
        {
            stopTimer();
            context.engine.startMidiLearn ({});
        }

        void paint (juce::Graphics& g) override
        {
            juce::Rectangle<int> area = getLocalBounds().reduced (14, 10);
            g.setColour (findColour (themeText));
            g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
            g.drawFittedText (text, area.removeFromTop (22), juce::Justification::centredLeft, 1);
            g.setColour (findColour (themeTextDim));
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText (TRANS ("Now move a knob or fader on your MIDI keyboard. Click anywhere to cancel."), area,
                              juce::Justification::topLeft, 3);
        }

    private:
        size_t countMappings() const
        {
            const std::vector<ControllerMapping> all = context.project.getControllerMappings();
            return static_cast<size_t> (std::count_if (all.begin(), all.end(), [this] (const ControllerMapping& mapping)
                                                       { return mapping.getTarget() == target; }));
        }

        void timerCallback() override
        {
            juce::CallOutBox* box = findParentComponentOfClass<juce::CallOutBox>();
            if (countMappings() > mappings && box != nullptr)
            {
                stopTimer();
                box->dismiss();
            }
        }

        UiContext& context;
        juce::String target;
        juce::String text;
        size_t mappings = 0;
    };

    void removeMappings (UiContext& context, const juce::String& target)
    {
        juce::UndoManager* undo = context.beginEdit (TRANS ("Disconnect MIDI knob"));
        for (const ControllerMapping& mapping : context.project.getControllerMappings())
        {
            if (mapping.getTarget() == target)
            {
                context.project.removeControllerMapping (mapping.getId(), undo);
            }
        }
    }

    bool hasMapping (const Project& project, const juce::String& target)
    {
        const std::vector<ControllerMapping> all = project.getControllerMappings();
        return std::any_of (all.begin(), all.end(), [&target] (const ControllerMapping& mapping) { return mapping.getTarget() == target; });
    }
} // namespace

int findFreeTrack (const Project& project, juce::Range<juce::int64> range)
{
    const std::vector<Clip> clips = project.getClips();
    int firstFree = -1;
    int lastUsed = -1;
    for (const Clip& clip : clips)
    {
        lastUsed = juce::jmax (lastUsed, clip.getTrack());
    }

    int last = 0;
    for (const Track& track : project.getTracks())
    {
        last = track.getIndex();
        if (last > lastUsed)
            return last;
        if (firstFree < 0 && isTrackFree (clips, last, range))
        {
            firstFree = last;
        }
    }

    return firstFree >= 0 ? firstFree : last;
}

juce::String createChannelTarget (const juce::String& channelId, const juce::String& what) { return "channel:" + channelId + "/" + what; }

juce::String createInsertTarget (int insert, const juce::String& what) { return "insert:" + juce::String (insert) + "/" + what; }

juce::String createSlotTarget (int insert, int slot) { return createInsertTarget (insert, "slot:" + juce::String (slot)); }

juce::String describeTarget (UiContext& context, const juce::String& target)
{
    if (target == kTempo)
        return TRANS ("Tempo");
    if (target == kMaster)
        return TRANS ("Master volume");

    const ParsedTarget parsed = parse (target);
    const juce::RangedAudioParameter* parameter = findParameter (context, parsed);
    juce::String what = parsed.parameter.isEmpty() ? describeValue (parsed.value) : parsed.parameter;
    if (parameter != nullptr)
    {
        what = juce::translate (parameter->getName (64));
    }
    if (parsed.insert >= 0)
    {
        const MixerInsert insert = context.project.getInsert (parsed.insert);
        if (parsed.slot >= 0 && insert.isValid() && insert.getSlot (parsed.slot).isValid())
        {
            what = getProcessorName (insert.getSlot (parsed.slot).getProcessorType()) + " " + what;
        }
        return (insert.isValid() ? insert.getName() : TRANS ("Mixer")) + ": " + what;
    }

    const Channel channel = context.project.findChannel (parsed.channelId);
    return (channel.isValid() ? channel.getName() + ": " : juce::String()) + what;
}

juce::String formatTargetValue (UiContext& context, const juce::String& target, float value)
{
    if (target == kTempo)
        return juce::String (automationToBpm (value), 1) + " BPM";

    const ParsedTarget parsed = parse (target);
    const juce::RangedAudioParameter* parameter = findParameter (context, parsed);
    if (parameter != nullptr)
        return formatParameter (*parameter, value);
    if (parsed.parameter.isNotEmpty())
        return juce::String (juce::roundToInt (value * 100.0f)) + "%";

    return parsed.value == "pan" ? formatPan (static_cast<double> (value) * 2.0 - 1.0) : formatFader (static_cast<double> (value));
}

float getTargetValue (UiContext& context, const juce::String& target)
{
    if (target == kTempo)
        return juce::jlimit (0.0f, 1.0f,
                             static_cast<float> ((context.project.getBpm() - kAutomationMinBpm) / (kAutomationMaxBpm - kAutomationMinBpm)));
    if (target == kMaster)
        return context.project.getMasterVolume();

    const ParsedTarget parsed = parse (target);
    const juce::RangedAudioParameter* parameter = findParameter (context, parsed);
    if (parameter != nullptr)
        return parameter->getValue();

    const Channel channel = context.project.findChannel (parsed.channelId);
    const MixerInsert insert = parsed.insert >= 0 ? context.project.getInsert (parsed.insert) : MixerInsert();
    if (parsed.value == "pan")
    {
        const float pan = insert.isValid() ? insert.getPan() : (channel.isValid() ? channel.getPan() : 0.0f);
        return (pan + 1.0f) * 0.5f;
    }

    return insert.isValid() ? insert.getVolume() : (channel.isValid() ? channel.getVolume() : 0.5f);
}

bool isLoudnessTarget (const juce::String& target) { return target.endsWith ("/volume"); }

bool isTempoTarget (const juce::String& target) { return target == kTempo; }

float getHighestShownValue (UiContext& context, const Automation& automation)
{
    if (!automation.isValid() || !isTempoTarget (automation.getTarget()))
        return 1.0f;

    float highest = getTargetValue (context, kTempo);
    for (const AutomationPoint& point : automation.getPoints())
    {
        highest = juce::jmax (highest, point.getValue());
    }

    return juce::jlimit (kLowestTempoView, 1.0f, highest * kTempoHeadroom);
}

Automation findPlacedAutomation (const Project& project, const juce::String& target)
{
    const std::vector<Clip> clips = project.getClips();
    for (const Automation& automation : project.getAutomations())
    {
        const bool placed = std::any_of (clips.begin(), clips.end(), [&automation] (const Clip& clip)
                                         { return clip.getKind() == "automation" && clip.getRefId() == automation.getId(); });
        if (placed && automation.getTarget() == target)
            return automation;
    }

    return {};
}

Clip createAutomationClip (UiContext& context, const juce::String& target)
{
    const juce::Range<juce::int64> range = getNewClipRange (context);
    const float value = getTargetValue (context, target);
    juce::UndoManager* undo = context.beginEdit (TRANS ("Automate"));
    Automation automation = context.project.addAutomation (target, describeTarget (context, target), undo);
    automation.addPoint (0, value, undo);
    automation.addPoint (range.getLength(), value, undo);
    return context.project.addClip ("automation", automation.getId(), findFreeTrack (context.project, range), range.getStart(),
                                    range.getLength(), undo);
}

void openAutomation (UiContext& context, const juce::String& target)
{
    const Automation existing = findPlacedAutomation (context.project, target);
    const juce::String id = existing.isValid() ? existing.getId() : createAutomationClip (context, target).getRefId();
    juce::NullCheckedInvocation::invoke (context.showAutomation, id);
}

AutomationShapeCurve::AutomationShapeCurve (const Automation& automation)
{
    const std::vector<AutomationPoint> points = automation.getPoints();
    empty = points.empty();
    if (empty)
        return;

    firstTick = static_cast<double> (points.front().getTick());
    lastTick = static_cast<double> (points.back().getTick());
    firstValue = points.front().getValue();
    lastValue = points.back().getValue();
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        const juce::String shape = points[i].getShape();
        lane.segments.push_back ({points[i].getTick(), points[i + 1].getTick(), points[i].getValue(), points[i + 1].getValue(),
                                  points[i].getTension(), shape == "hold" ? 1 : (shape == "smooth" ? 2 : 0)});
    }
}

float AutomationShapeCurve::getValue (double tick) const
{
    if (tick < firstTick)
        return firstValue;
    if (tick >= lastTick)
        return lastValue;

    float value = firstValue;
    lane.valueAt (tick, value);
    return value;
}

const std::vector<AutomationShapeInfo>& getAutomationShapes()
{
    static const std::vector<AutomationShapeInfo> shapes{{AutomationShape::Rise, NEEDS_TRANS ("Slowly up")},
                                                         {AutomationShape::Fall, NEEDS_TRANS ("Slowly down")},
                                                         {AutomationShape::RiseAndFall, NEEDS_TRANS ("Up and down")},
                                                         {AutomationShape::WavePerBeat, NEEDS_TRANS ("Wave on every beat")},
                                                         {AutomationShape::WavePerBar, NEEDS_TRANS ("Wave on every bar")},
                                                         {AutomationShape::Pump, NEEDS_TRANS ("Pumping on every beat")},
                                                         {AutomationShape::Flat, NEEDS_TRANS ("Straight line")}};
    return shapes;
}

std::vector<AutomationShapeInfo> getAutomationShapes (const juce::String& target)
{
    static const std::vector<AutomationShapeInfo> tempoShapes{
        {AutomationShape::EaseIntoBars, NEEDS_TRANS ("Slow down into every bar")},
        {AutomationShape::EaseIntoSecondBars, NEEDS_TRANS ("Slow down into every second bar")},
        {AutomationShape::EaseOut, NEEDS_TRANS ("Slow down at the end")},
        {AutomationShape::Rise, NEEDS_TRANS ("Slowly faster")},
        {AutomationShape::Fall, NEEDS_TRANS ("Slowly slower")},
        {AutomationShape::Flat, NEEDS_TRANS ("Straight line")}};
    return isTempoTarget (target) ? tempoShapes : getAutomationShapes();
}

void applyAutomationShape (UiContext& context, Automation automation, juce::Range<juce::int64> range, AutomationShape shape,
                           juce::UndoManager* undo)
{
    const float current = getTargetValue (context, automation.getTarget());
    const bool isTempo = isTempoTarget (automation.getTarget());
    const bool staysBelowCurrent = isTempo || (isLoudnessTarget (automation.getTarget()) && current > 0.05f);
    const float top = staysBelowCurrent ? current : 1.0f;
    const float bottom = isTempo ? getSlowTempoValue (context) : 0.0f;
    for (const AutomationPoint& point : automation.getPoints())
    {
        automation.removePoint (point, undo);
    }

    const juce::int64 start = range.getStart();
    const juce::int64 end = range.getEnd();
    const juce::String line ("linear");
    const juce::String smooth ("smooth");
    if (shape == AutomationShape::Flat)
    {
        addShapedPoint (automation, start, current, line, 0.0f, undo);
        addShapedPoint (automation, end, current, line, 0.0f, undo);
        return;
    }
    if (shape == AutomationShape::Rise || shape == AutomationShape::Fall)
    {
        const bool rises = shape == AutomationShape::Rise;
        addShapedPoint (automation, start, rises ? bottom : top, line, 0.0f, undo);
        addShapedPoint (automation, end, rises ? top : bottom, line, 0.0f, undo);
        return;
    }
    if (shape == AutomationShape::RiseAndFall)
    {
        addShapedPoint (automation, start, bottom, smooth, 0.0f, undo);
        addShapedPoint (automation, start + range.getLength() / 2, top, smooth, 0.0f, undo);
        addShapedPoint (automation, end, bottom, line, 0.0f, undo);
        return;
    }
    if (shape == AutomationShape::EaseOut)
    {
        const juce::int64 slowing = juce::jmin (context.getBarTicks() * kEaseOutBars, range.getLength() / 2);
        addShapedPoint (automation, start, top, line, 0.0f, undo);
        addShapedPoint (automation, end - slowing, top, line, kEaseBend, undo);
        addShapedPoint (automation, end, bottom, line, 0.0f, undo);
        return;
    }
    if (shape == AutomationShape::EaseIntoBars || shape == AutomationShape::EaseIntoSecondBars)
    {
        const juce::int64 bars = context.getBarTicks() * (shape == AutomationShape::EaseIntoSecondBars ? 2 : 1);
        const juce::int64 distance = bars * (range.getLength() / (bars * kMostCycles) + 1);
        addShapedPoint (automation, start, top, line, kEaseBend, undo);
        for (juce::int64 tick = start + distance; tick < end; tick += distance)
        {
            addShapedPoint (automation, tick, bottom, line, -kEaseBend, undo);
            addShapedPoint (automation, juce::jmin (end, tick + distance / 2), top, line, kEaseBend, undo);
        }
        if (automation.getPoints().back().getTick() < end)
        {
            addShapedPoint (automation, end, top, line, 0.0f, undo);
        }
        return;
    }

    const juce::int64 cycle = shape == AutomationShape::WavePerBar ? context.getBarTicks() : context.getBeatTicks();
    const juce::int64 shortest = juce::jmax (cycle, range.getLength() / kMostCycles);
    const juce::int64 length = (shortest + cycle - 1) / cycle * cycle;
    const bool pumps = shape == AutomationShape::Pump;
    for (juce::int64 tick = start; tick < end; tick += length)
    {
        const juce::int64 middle = tick + (pumps ? length * 3 / 4 : length / 2);
        addShapedPoint (automation, tick, pumps ? top * 0.15f : top, pumps ? line : smooth, pumps ? -0.2f : 0.0f, undo);
        if (middle < end)
        {
            addShapedPoint (automation, middle, pumps ? top : top * 0.25f, pumps ? juce::String ("hold") : smooth, 0.0f, undo);
        }
    }
    addShapedPoint (automation, end, top, line, 0.0f, undo);
}

void attachTarget (UiContext& context, ParameterSlider& slider, std::function<juce::String()> getTarget)
{
    slider.onMenu = [&context, &slider, getTarget = std::move (getTarget)] { showTargetMenu (context, getTarget(), slider); };
}

void showAutomatedValue (UiContext& context, ParameterSlider& slider, const juce::String& target, float modelValue)
{
    const std::optional<float> automated = context.automation.getValue (target);
    const double proportion = static_cast<double> (automated.value_or (0.0f));
    slider.showValue (automated.has_value() ? slider.proportionOfLengthToValue (proportion) : static_cast<double> (modelValue));
}

void showTargetMenu (UiContext& context, const juce::String& target, ParameterSlider& slider)
{
    const juce::Component::SafePointer<ParameterSlider> safe (&slider);
    const std::function<std::function<void()> (std::function<void()>)> guard = [safe] (std::function<void()> action)
    {
        return [safe, action]
        {
            if (safe != nullptr)
            {
                action();
            }
        };
    };

    juce::PopupMenu menu;
    menu.addItem (createMenuItem (TRANS ("Reset"), TRANS ("Right click")).setAction (guard ([safe] { safe->reset(); })));
    if (target.isEmpty())
    {
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        return;
    }

    menu.addSeparator();
    const Automation existing = findPlacedAutomation (context.project, target);
    if (existing.isValid())
    {
        menu.addItem (TRANS ("Show automation in the playlist"),
                      guard ([&context, existing] { juce::NullCheckedInvocation::invoke (context.showAutomation, existing.getId()); }));
    }
    else
    {
        const std::function<void()> automate = [&context, target] { openAutomation (context, target); };
        menu.addItem (createMenuItem (TRANS ("Automate"), {}, TRANS ("Draws a curve in the playlist that changes this over time"))
                          .setAction (guard (automate)));
    }

    menu.addSeparator();
    menu.addItem (TRANS ("Connect to a MIDI knob") + "...",
                  guard (
                      [&context, target, safe]
                      {
                          juce::Component* parent = safe.getComponent();
                          while (parent->getParentComponent() != nullptr &&
                                 dynamic_cast<juce::TopLevelWindow*> (parent->getParentComponent()) == nullptr)
                          {
                              parent = parent->getParentComponent();
                          }
                          juce::CallOutBox& box = juce::CallOutBox::launchAsynchronously (
                              std::make_unique<LearnBox> (context, target, describeTarget (context, target)),
                              parent->getLocalArea (safe, safe->getLocalBounds()), parent);
                          box.setDismissalMouseClicksAreAlwaysConsumed (true);
                      }));
    if (hasMapping (context.project, target))
    {
        menu.addItem (TRANS ("Disconnect MIDI knob"), guard ([&context, target] { removeMappings (context, target); }));
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}
} // namespace syntra
