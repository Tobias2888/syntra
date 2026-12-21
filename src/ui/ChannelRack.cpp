#include "ui/ChannelRack.h"

#include "engine/ProcessorRegistry.h"
#include "io/ProjectFile.h"
#include "ui/AutomationTargets.h"
#include "ui/ChannelActions.h"
#include "ui/DeletionEffect.h"
#include "ui/InstrumentSounds.h"
#include "ui/NameText.h"
#include "ui/NotePitches.h"
#include "ui/ObjectActions.h"
#include "ui/PackAssets.h"
#include "ui/PluginLibrary.h"
#include "ui/SoundReplacement.h"
#include "ui/TimeSignature.h"

namespace syntra
{
namespace
{
    constexpr int kHeaderHeight = 30;
    constexpr int kRulerHeight = 18;
    constexpr int kRowHeight = 26;
    constexpr int kFooterHeight = 30;
    constexpr int kInfoWidth = 218;
    constexpr int kNameX = 104;
    constexpr int kStepsMargin = 6;
    constexpr float kNarrowStepWidth = 4.0f;
    constexpr float kWidestStepWidth = 72.0f;
    constexpr float kGroupGap = 4.0f / 18.0f;
    constexpr float kWheelStretchSpeed = 1.2f;
    constexpr int kHandleWidth = 11;
    constexpr float kHandleSpace = 14.0f;
    constexpr float kPullScrollSpeed = 5.0f;
    constexpr float kPullScrollZone = 40.0f;
    constexpr float kWheelScrollSpeed = 400.0f;
    constexpr int kDragRepeatMs = 30;
    constexpr int kFirstKeyColumn = -5;
    constexpr int kDragScrollSpeed = 8;
    constexpr std::array<juce::uint32, 10> kChannelColours{0xff5fa8d3, 0xffe07a5f, 0xff81b29a, 0xfff2cc8f, 0xffb388eb,
                                                           0xff4ecdc4, 0xffff6b9d, 0xffc7d36f, 0xffff9f43, 0xff8a9ba8};

    float getSidewaysScroll (const juce::ModifierKeys& mods, const juce::MouseWheelDetails& wheel)
    {
        const float sideways = mods.isShiftDown() ? wheel.deltaY : wheel.deltaX;
        const float upright = mods.isShiftDown() ? 0.0f : wheel.deltaY;
        return std::abs (sideways) > std::abs (upright) ? -sideways * kWheelScrollSpeed : 0.0f;
    }

    int getNumSteps (const Pattern& pattern)
    {
        return pattern.isValid() ? juce::jmax (1, static_cast<int> ((pattern.getLengthTicks() + kStepTicks - 1) / kStepTicks)) : 16;
    }

    float getStepX (int step, float stepWidth, int groupSize)
    {
        return (static_cast<float> (step) + static_cast<float> (step / groupSize) * kGroupGap) * stepWidth;
    }

    int findStepAt (float contentX, int numSteps, float stepWidth, int groupSize)
    {
        const float position = juce::jmax (0.0f, contentX);
        const float groupWidth = getStepX (groupSize, stepWidth, groupSize);
        const int group = static_cast<int> (position / groupWidth);
        const int column = static_cast<int> ((position - static_cast<float> (group) * groupWidth) / stepWidth);
        return juce::jlimit (0, numSteps - 1, group * groupSize + juce::jlimit (0, groupSize - 1, column));
    }
} // namespace

class StepStrip final : public juce::Component, private juce::Timer
{
public:
    std::function<void (const juce::MouseEvent&, bool)> onSelect;
    std::function<void()> onDeselect;

    StepStrip (UiContext& c, const juce::String& id) : context (c), channelId (id) { startTimerHz (30); }

    void setSteps (int newNumSteps)
    {
        numSteps = newNumSteps;
        repaint();
    }

    void setView (float newScroll, float newStepWidth)
    {
        scroll = newScroll;
        stepWidth = newStepWidth;
        repaint();
    }

    void setShow (const BeatShow* newShow, int row)
    {
        show = newShow;
        showRow = row;
        repaint();
    }

    std::optional<std::vector<float>> getVelocities() const
    {
        Pattern pattern = context.getSelectedPattern();
        const std::vector<Note> notes = getNotes (pattern);
        return usesSteps (notes) ? std::optional<std::vector<float>> (getVelocities (notes)) : std::nullopt;
    }

    void flashNotes()
    {
        Pattern pattern = context.getSelectedPattern();
        const std::vector<Note> notes = getNotes (pattern);
        if (!usesSteps (notes))
        {
            deletions.add ([this] { return getStepBounds (0).getUnion (getStepBounds (numSteps - 1)); });
            return;
        }

        for (const Note& note : notes)
        {
            flashStep (static_cast<int> (note.getStart() / kStepTicks));
        }
    }

    void paint (juce::Graphics& g) override
    {
        Pattern pattern = context.getSelectedPattern();
        const juce::Colour colour = context.project.findChannel (channelId).getColourValue();
        const std::vector<Note> notes = getNotes (pattern);
        if (!usesSteps (notes))
        {
            paintNotes (g, notes, colour);
            deletions.paint (g);
            return;
        }

        if (show != nullptr)
        {
            paintShow (g, colour);
            return;
        }

        const std::vector<float> velocities = getVelocities (notes);
        for (int i = 0; i < numSteps; ++i)
        {
            paintStep (g, i, velocities[static_cast<size_t> (i)], colour);
        }
        deletions.paint (g);
    }

    void toggleStep (int step)
    {
        Pattern pattern = context.getSelectedPattern();
        if (!pattern.isValid())
            return;
        if (!usesSteps (getNotes (pattern)))
        {
            juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll);
            return;
        }

        context.beginEdit (TRANS ("Edit steps"));
        setStep (step, !findStep (pattern, step).isValid());
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        Pattern pattern = context.getSelectedPattern();
        editable = false;
        selecting = false;
        if (!pattern.isValid() || event.mods.isMiddleButtonDown())
            return;

        selecting = event.mods.isCommandDown() && event.mods.isLeftButtonDown() &&
                    event.position.x + scroll < getStepX (numSteps, stepWidth, getGroupSize());
        if (selecting)
        {
            beginDragAutoRepeat (kDragRepeatMs);
            juce::NullCheckedInvocation::invoke (onSelect, event, true);
            return;
        }

        juce::NullCheckedInvocation::invoke (onDeselect);
        context.selectChannel (channelId);
        if (event.position.x + scroll >= getStepX (numSteps, stepWidth, getGroupSize()))
            return;

        editable = usesSteps (getNotes (pattern));
        if (!editable)
        {
            juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll);
            return;
        }

        const int step = getStepAt (event.position.x);
        painting = !event.mods.isRightButtonDown() && !findStep (pattern, step).isValid();
        context.beginEdit (TRANS ("Edit steps"));
        setStep (step, painting);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (selecting)
        {
            juce::NullCheckedInvocation::invoke (onSelect, event, false);
            return;
        }
        if (editable)
        {
            setStep (getStepAt (event.position.x), painting);
        }
    }

private:
    std::vector<float> getVelocities (const std::vector<Note>& notes) const
    {
        std::vector<float> velocities (static_cast<size_t> (numSteps), 0.0f);
        for (const Note& note : notes)
        {
            const juce::int64 step = note.getStart() / kStepTicks;
            if (step >= 0 && step < numSteps)
            {
                velocities[static_cast<size_t> (step)] = note.getVelocity();
            }
        }

        return velocities;
    }

    void paintShow (juce::Graphics& g, juce::Colour colour) const
    {
        const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        for (int step = 0; step < numSteps; ++step)
        {
            paintStep (g, step, 0.0f, colour);
        }
        for (int step = 0; step < juce::jmin (numSteps, BeatShow::kNumSteps); ++step)
        {
            const juce::Rectangle<float> area = getStepBounds (step);
            for (const BeatShow::Look& look : show->getLooks (showRow, step, now))
            {
                const juce::Rectangle<float> shown =
                    area.translated (0.0f, look.lift * static_cast<float> (getHeight()))
                        .withSizeKeepingCentre (area.getWidth() * look.scale, area.getHeight() * look.scale);
                const juce::Colour lit = colour.withMultipliedBrightness (0.65f + look.velocity * 0.45f)
                                             .interpolatedWith (juce::Colours::white, look.glow * 0.65f)
                                             .withMultipliedAlpha (look.alpha);
                g.setColour (colour.withAlpha (look.alpha * (0.22f + look.glow * 0.4f)));
                g.fillRoundedRectangle (shown.expanded (1.0f + look.glow * 3.0f), 4.0f);
                g.setColour (lit);
                g.fillRoundedRectangle (shown, 2.5f);
                if (step == playingColumn)
                {
                    g.setColour (juce::Colours::white.withAlpha (look.alpha * 0.55f));
                    g.fillRoundedRectangle (shown, 2.5f);
                }
            }
        }
    }

    std::vector<Note> getNotes (Pattern& pattern) const
    {
        const NoteList list = pattern.isValid() ? pattern.getNoteList (channelId, false, nullptr) : NoteList();
        return list.isValid() ? list.getNotes() : std::vector<Note>();
    }

    static bool usesSteps (const std::vector<Note>& notes)
    {
        return std::all_of (notes.begin(), notes.end(),
                            [] (const Note& note)
                            {
                                return !note.isSlide() && note.getKey() == kStepKey && note.getLength() == kStepTicks &&
                                       note.getStart() % kStepTicks == 0;
                            });
    }

    Note findStep (Pattern& pattern, int step) const
    {
        for (const Note& note : getNotes (pattern))
        {
            if (note.getStart() / kStepTicks == step)
                return note;
        }

        return {};
    }

    int getGroupSize() const { return getStepsPerGroup (context.project); }
    int getStepAt (float x) const { return findStepAt (x + scroll, numSteps, stepWidth, getGroupSize()); }

    void setStep (int step, bool on)
    {
        Pattern pattern = context.getSelectedPattern();
        const Note existing = findStep (pattern, step);
        if (existing.isValid() == on || step * kStepTicks >= pattern.getLengthTicks())
            return;

        juce::UndoManager* undo = context.continueEdit();
        NoteList list = pattern.getNoteList (channelId, true, undo);
        if (on)
        {
            list.addNote (step * kStepTicks, kStepTicks, kStepKey, 0.78f, undo);
        }
        else
        {
            flashStep (step);
            list.removeNote (existing, undo);
        }
    }

    void flashStep (int step)
    {
        deletions.add ([this, step] { return getStepBounds (step); });
    }

    juce::Rectangle<float> getStepBounds (int column) const
    {
        return juce::Rectangle<float> (getStepX (column, stepWidth, getGroupSize()) - scroll, 3.0f, stepWidth,
                                       static_cast<float> (getHeight()) - 6.0f)
            .reduced (juce::jmin (1.0f, stepWidth * 0.12f), 0.0f);
    }

    void paintStep (juce::Graphics& g, int column, float velocity, juce::Colour colour) const
    {
        const juce::Rectangle<float> area = getStepBounds (column);
        if (area.getRight() < 0.0f || area.getX() > static_cast<float> (getWidth()))
            return;

        const float corner = juce::jmin (2.5f, area.getWidth() * 0.4f);
        const bool alternate = (column / getGroupSize()) % 2 == 1;
        const juce::Colour off = findColour (themeControl).brighter (alternate ? 0.16f : 0.0f);
        const juce::Colour base = velocity > 0.0f ? colour.withMultipliedBrightness (0.65f + velocity * 0.45f) : off;

        if (velocity > 0.0f)
        {
            g.setColour (colour.withAlpha (0.22f));
            g.fillRoundedRectangle (area.expanded (1.0f), 3.5f);
        }

        g.setGradientFill (juce::ColourGradient::vertical (base.brighter (0.18f), area.getY(), base.darker (0.18f), area.getBottom()));
        g.fillRoundedRectangle (area, corner);
        g.setColour (juce::Colours::white.withAlpha (velocity > 0.0f ? 0.3f : 0.06f));
        g.drawHorizontalLine (juce::roundToInt (area.getY()) + 1, area.getX() + corner, area.getRight() - corner);

        if (column == playingColumn)
        {
            paintPlayingOutline (g, area);
        }
    }

    void paintPlayingOutline (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        g.setColour (findColour (themeText));
        g.drawRoundedRectangle (area.reduced (0.5f), 2.5f, 1.5f);
    }

    void paintNotes (juce::Graphics& g, const std::vector<Note>& notes, juce::Colour colour) const
    {
        const juce::Rectangle<float> area = getStepBounds (0).getUnion (getStepBounds (numSteps - 1));
        g.setColour (findColour (themeCanvas));
        g.fillRoundedRectangle (area, 3.5f);

        const NoteTrace trace = traceNotes (getSpans (notes));
        const juce::Range<float> keys = trace.getKeyRange();
        const float range = juce::jmax (1.0f, keys.getLength());
        const float thickness = juce::jmin (4.0f, (area.getHeight() - 6.0f) / (keys.getLength() + 1.0f));
        const float reach = area.getHeight() - 6.0f - thickness;
        const double pageTicks = static_cast<double> (kStepTicks * numSteps);
        NoteScale scale;
        scale.tickToX = [area, pageTicks] (double tick) { return area.getX() + static_cast<float> (tick / pageTicks) * area.getWidth(); };
        scale.keyToY = [area, keys, range, reach, thickness] (float key)
        { return area.getY() + 3.0f + (keys.getEnd() - key) / range * reach + thickness * 0.5f; };
        scale.thickness = juce::jmax (1.5f, thickness - 0.5f);
        scale.shortest = 2.0f;
        scale.gap = 1.0f;
        paintNoteTrace (g, trace, scale, area.getIntersection (getLocalBounds().toFloat()), colour);
        if (juce::isPositiveAndBelow (playingColumn, numSteps))
        {
            paintPlayingOutline (g, getStepBounds (playingColumn));
        }
    }

    void timerCallback() override
    {
        int column = -1;
        const TransportState transport = context.engine.getTransportState();
        const Pattern pattern = context.getSelectedPattern();
        if (transport.playing && transport.mode == PlayMode::Pattern && pattern.isValid())
        {
            const juce::int64 step = transport.tick % pattern.getLengthTicks() / kStepTicks;
            column = static_cast<int> (step);
        }

        if (column == playingColumn)
            return;

        playingColumn = column;
        repaint();
    }

    UiContext& context;
    juce::String channelId;
    float scroll = 0.0f;
    float stepWidth = ChannelRack::kStepWidth;
    int numSteps = 16;
    int playingColumn = -1;
    const BeatShow* show = nullptr;
    int showRow = 0;
    bool painting = true;
    bool editable = true;
    bool selecting = false;
    DeletionEffect deletions{*this};
};

class ChannelRow final : public juce::Component
{
public:
    ChannelRow (UiContext& c, const juce::String& id)
        : context (c)
        , channelId (id)
        , mute (TRANS ("Channel on or off (Ctrl+click: solo in this pattern)"), themeMeter)
        , pan (c, TRANS ("Channel panning"), {-1.0, 1.0}, 0.0)
        , volume (c, TRANS ("Channel volume"), {0.0, 1.0}, 0.8)
        , insert (c, TRANS ("Mixer insert"), {0.0, 32.0}, 1.0, 0.0, 6.0)
        , steps (c, id)
    {
        mute.onPress = [this] (bool solo)
        {
            if (solo)
            {
                context.toggleChannelSolo (channelId);
                return;
            }

            context.toggleChannel (channelId, context.beginEdit (TRANS ("Mute channel")));
        };
        ToggleSweep::add (
            mute, "mute", [this] { return !context.isChannelHeard (channelId); },
            [this] { context.toggleChannel (channelId, context.continueEdit()); });
        pan.textFromValueFunction = formatPan;
        pan.onEdit = [this] (float value, juce::UndoManager* undo) { getChannel().setPan (value, undo); };
        volume.textFromValueFunction = formatFader;
        volume.onEdit = [this] (float value, juce::UndoManager* undo) { getChannel().setVolume (value, undo); };
        attachTarget (context, pan, [this] { return createChannelTarget (channelId, "pan"); });
        attachTarget (context, volume, [this] { return createChannelTarget (channelId, "volume"); });
        insert.textFromValueFunction = [] (double value)
        { return value < 1.0 ? juce::String ("M") : juce::String (juce::roundToInt (value)); };
        insert.onEdit = [this] (float value, juce::UndoManager* undo) { getChannel().setMixerInsert (juce::roundToInt (value), undo); };

        name.setFont (juce::FontOptions (12.5f));
        name.setMinimumHorizontalScale (0.8f);
        name.setInterceptsMouseClicks (false, true);
        name.onTextChange = [this] { getChannel().setName (name.getText(), context.beginEdit (TRANS ("Rename channel"))); };

        for (juce::Component* child : std::initializer_list<juce::Component*>{&mute, &pan, &volume, &insert, &name, &steps})
        {
            addAndMakeVisible (child);
        }
    }

    std::function<void (float)> onScroll;
    std::function<void()> onDeleted;
    std::function<void (const juce::MouseEvent&, bool)> onReorder;
    std::function<void (const juce::MouseEvent&, bool)>& getSelectCallback() { return steps.onSelect; }
    std::function<void()>& getDeselectCallback() { return steps.onDeselect; }

    const juce::String& getId() const { return channelId; }

    void rename() { name.showEditor(); }

    void askToDelete (bool fromSong = false)
    {
        const juce::Component::SafePointer<ChannelRow> self (this);
        const std::function<void()> flash = [self]
        {
            if (self != nullptr)
            {
                juce::NullCheckedInvocation::invoke (self->onDeleted);
            }
        };
        if (fromSong)
        {
            askToDeleteChannel (context, channelId, flash);
        }
        else
        {
            askToRemoveChannel (context, channelId, flash);
        }
    }

    void toggleStep (int step) { steps.toggleStep (step); }
    void setShow (const BeatShow* show, int row) { steps.setShow (show, row); }
    juce::Rectangle<int> getLightArea() const { return mute.getBounds(); }
    std::optional<std::vector<float>> getVelocities() const { return steps.getVelocities(); }

    void lookAndFeelChanged() override { showNameColour(); }

    KeyTarget getKeyTarget (juce::Component& owner, int column)
    {
        const std::array<ParameterSlider*, 3> sliders{&insert, &volume, &pan};
        const int slider = -2 - column;
        if (juce::isPositiveAndBelow (slider, static_cast<int> (sliders.size())))
            return makeKeyTarget (owner, *sliders[static_cast<size_t> (slider)]);
        if (column == kFirstKeyColumn)
            return makeKeyTarget (owner, mute);

        return {this,
                owner.getLocalArea (this, getNameArea()),
                [this] { juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll); },
                {},
                {}};
    }

    void setView (float scroll, float stepWidth) { steps.setView (scroll, stepWidth); }

    void refreshValues()
    {
        const Channel channel = getChannel();
        showAutomatedValue (context, pan, createChannelTarget (channelId, "pan"), channel.getPan());
        showAutomatedValue (context, volume, createChannelTarget (channelId, "volume"), channel.getVolume());
    }

    void refresh (int numSteps)
    {
        const Channel channel = getChannel();
        selected = context.getSelectedChannel() == channel;
        mute.setToggleState (context.isChannelHeard (channelId), juce::dontSendNotification);
        refreshValues();
        insert.showValue (channel.getMixerInsert());
        if (!name.isBeingEdited())
        {
            name.setText (channel.getName(), juce::dontSendNotification);
        }
        showNameColour();
        steps.setSteps (numSteps);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const juce::Rectangle<float> area = getNameArea().toFloat();
        const juce::Colour colour = getChannel().getColourValue();
        const juce::Colour base = findColour (themeControl);
        g.setGradientFill (juce::ColourGradient::vertical (base.brighter (0.12f), area.getY(), base.darker (0.1f), area.getBottom()));
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (area.withWidth (5.0f), 2.0f);
        if (selected)
        {
            g.setColour (findColour (themeAccent));
            g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.2f);
        }
    }

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds();
        area.removeFromLeft (4);
        mute.setBounds (area.removeFromLeft (18));
        pan.setBounds (area.removeFromLeft (24).withSizeKeepingCentre (23, 23));
        volume.setBounds (area.removeFromLeft (24).withSizeKeepingCentre (23, 23));
        area.removeFromLeft (3);
        insert.setBounds (area.removeFromLeft (26).withSizeKeepingCentre (26, 18));
        name.setBounds (getNameArea().withTrimmedLeft (8));
        steps.setBounds (getLocalBounds().withTrimmedLeft (kInfoWidth).withTrimmedRight (kStepsMargin));
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isMiddleButtonDown() || !getNameArea().contains (event.getPosition()))
            return;

        context.selectChannel (channelId);
        if (event.mods.isPopupMenu())
        {
            showMenu();
            return;
        }

        context.playNote (channelId, kStepKey, 0.8f, true);
        previewing = true;
        beginDragAutoRepeat (kDragRepeatMs);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (!event.mods.isLeftButtonDown() || !event.mouseWasDraggedSinceMouseDown() ||
            !getNameArea().contains (event.getMouseDownPosition()))
            return;

        stopPreview();
        reordering = true;
        juce::NullCheckedInvocation::invoke (onReorder, event, false);
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        stopPreview();
        if (std::exchange (reordering, false))
        {
            juce::NullCheckedInvocation::invoke (onReorder, event, true);
        }
    }

    juce::Rectangle<int> getNameArea() const { return {kNameX, 2, kInfoWidth - kNameX - 8, getHeight() - 4}; }

    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        const float sideways = getSidewaysScroll (event.mods, wheel);
        if (!event.mods.isCommandDown() && !juce::exactlyEqual (sideways, 0.0f))
        {
            juce::NullCheckedInvocation::invoke (onScroll, sideways);
            return;
        }

        Component::mouseWheelMove (event, wheel);
    }

    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        if (getNameArea().contains (event.getPosition()))
        {
            juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll);
        }
    }

private:
    void showNameColour()
    {
        name.setColour (juce::Label::textColourId, findColour (context.isChannelHeard (channelId) ? themeText : themeTextDim));
    }

    Channel getChannel() const { return context.project.findChannel (channelId); }

    void stopPreview()
    {
        if (!previewing)
            return;

        previewing = false;
        context.playNote (channelId, kStepKey, 0.0f, false);
    }

    void addMenuItem (juce::PopupMenu& menu, const juce::String& text, std::function<void (ChannelRow&)> action, bool enabled = true,
                      const juce::String& shortcut = {})
    {
        const juce::Component::SafePointer<ChannelRow> self (this);
        const auto run = [self, action = std::move (action)]
        {
            if (self != nullptr)
            {
                action (*self);
            }
        };
        menu.addItem (createMenuItem (text, shortcut).setEnabled (enabled).setAction (run));
    }

    void editNotes (const juce::String& editName, const std::function<void (const Pattern&, juce::UndoManager*)>& edit)
    {
        edit (context.getSelectedPattern(), context.beginEdit (editName));
    }

    juce::PopupMenu createFillMenu()
    {
        struct Fill
        {
            juce::String name;
            int every;
            int offset;
        };

        const std::array<Fill, 6> fills{{{TRANS ("Every step"), 1, 0},
                                         {TRANS ("Every 2nd step"), 2, 0},
                                         {TRANS ("Every 4th step"), 4, 0},
                                         {TRANS ("Every 8th step"), 8, 0},
                                         {TRANS ("Off-beat (between the beats)"), 4, 2},
                                         {TRANS ("Backbeat (beats 2 and 4)"), 8, 4}}};
        juce::PopupMenu menu;
        for (const Fill& fill : fills)
        {
            addMenuItem (menu, fill.name,
                         [fill] (ChannelRow& row)
                         {
                             row.editNotes (TRANS ("Fill steps"), [&row, &fill] (const Pattern& pattern, juce::UndoManager* undo)
                                            { fillSteps (pattern, row.channelId, fill.every, fill.offset, undo); });
                         });
        }

        return menu;
    }

    void addNoteItems (juce::PopupMenu& menu)
    {
        menu.addSubMenu (TRANS ("Fill"), createFillMenu());
        addMenuItem (menu, TRANS ("Randomise steps"),
                     [] (ChannelRow& row)
                     {
                         row.editNotes (TRANS ("Randomise steps"), [&row] (const Pattern& pattern, juce::UndoManager* undo)
                                        { randomiseSteps (pattern, row.channelId, juce::Random::getSystemRandom(), undo); });
                     });
        for (const int direction : {-1, 1})
        {
            addMenuItem (menu, direction < 0 ? TRANS ("Shift left by one step") : TRANS ("Shift right by one step"),
                         [direction] (ChannelRow& row)
                         {
                             row.editNotes (TRANS ("Shift steps"), [&row, direction] (const Pattern& pattern, juce::UndoManager* undo)
                                            { rotateNotes (pattern, row.channelId, direction * kStepTicks, undo); });
                         });
        }

        menu.addSeparator();
        const bool hasNotes = copyNotes (context.getSelectedPattern(), channelId).getNumChildren() > 0;
        addMenuItem (
            menu, TRANS ("Cut steps and notes"),
            [] (ChannelRow& row)
            {
                row.context.noteClipboard = copyNotes (row.context.getSelectedPattern(), row.channelId);
                row.clearNotes();
            },
            hasNotes);
        addMenuItem (
            menu, TRANS ("Copy steps and notes"),
            [] (ChannelRow& row) { row.context.noteClipboard = copyNotes (row.context.getSelectedPattern(), row.channelId); }, hasNotes);
        addMenuItem (
            menu, TRANS ("Paste steps and notes"),
            [] (ChannelRow& row)
            {
                row.editNotes (TRANS ("Paste steps and notes"), [&row] (const Pattern& pattern, juce::UndoManager* undo)
                               { pasteNotes (pattern, row.channelId, row.context.noteClipboard, undo); });
            },
            context.noteClipboard.isValid());
        addMenuItem (menu, TRANS ("Clear steps and notes"), [] (ChannelRow& row) { row.clearNotes(); }, hasNotes);
    }

    void addRoutingItems (juce::PopupMenu& menu)
    {
        const int selectedInsert = context.getSelectedInsert();
        const int freeInsert = findFreeInsert (context.project);
        addMenuItem (menu, TRANS ("Route to selected mixer insert") + " (" + juce::String (selectedInsert) + ")",
                     [selectedInsert] (ChannelRow& row)
                     { row.getChannel().setMixerInsert (selectedInsert, row.context.beginEdit (TRANS ("Route channel"))); });
        addMenuItem (
            menu, TRANS ("Route to free mixer insert") + (freeInsert > 0 ? " (" + juce::String (freeInsert) + ")" : juce::String()),
            [freeInsert] (ChannelRow& row)
            {
                juce::UndoManager* undo = row.context.beginEdit (TRANS ("Route channel"));
                Channel channel = row.getChannel();
                MixerInsert target = row.context.project.getInsert (freeInsert);
                channel.setMixerInsert (freeInsert, undo);
                target.setName (channel.getName(), undo);
                target.setColour (channel.getColourValue(), undo);
                row.context.selectInsert (freeInsert);
            },
            freeInsert > 0);
        addMenuItem (menu, TRANS ("Solo in this pattern"), [] (ChannelRow& row) { row.context.toggleChannelSolo (row.channelId); });
    }

    void addChannelItems (juce::PopupMenu& menu)
    {
        const std::vector<Channel> channels = getPatternChannels (context.project, context.getSelectedPattern());
        addMenuItem (menu, TRANS ("Clone channel"),
                     [] (ChannelRow& row)
                     {
                         UiContext& target = row.context;
                         juce::UndoManager* undo = target.beginEdit (TRANS ("Clone channel"));
                         io::storeProcessorStates (target.project, target.engine);
                         const Channel clone = cloneChannel (target.project, row.getChannel(), undo);
                         copyToPattern (target.getSelectedPattern(), row.channelId, target.getSelectedPattern(), clone.getId(), undo);
                         target.selectChannel (clone.getId());
                     });
        addMenuItem (menu, TRANS ("Move up"), [] (ChannelRow& row) { row.move (-1); }, channels.front().getId() != channelId);
        addMenuItem (menu, TRANS ("Move down"), [] (ChannelRow& row) { row.move (1); }, channels.back().getId() != channelId);
        if (isInOtherPattern (context.project, context.getSelectedPattern(), channelId))
        {
            addMenuItem (menu, TRANS ("Make unique"), [] (ChannelRow& row) { makeChannelUnique (row.context, row.channelId); });
            addMenuItem (menu, TRANS ("Remove from this pattern"), [] (ChannelRow& row) { row.askToDelete(); }, true, TRANS ("Del"));
            addMenuItem (menu, TRANS ("Delete from all patterns"), [] (ChannelRow& row) { row.askToDelete (true); });
            return;
        }
        addMenuItem (menu, TRANS ("Delete channel"), [] (ChannelRow& row) { row.askToDelete(); }, true, TRANS ("Del"));
    }

    void move (int offset)
    {
        const Pattern pattern = context.getSelectedPattern();
        const std::vector<Channel> channels = getPatternChannels (context.project, pattern);
        const int index = static_cast<int> (std::find (channels.begin(), channels.end(), getChannel()) - channels.begin());
        placeChannel (context.project, pattern, getChannel(), offset > 0 ? index + offset + 1 : index + offset,
                      context.beginEdit (TRANS ("Move channel")));
    }

    void showMenu()
    {
        juce::PopupMenu menu;
        addMenuItem (menu, TRANS ("Open piano roll"),
                     [] (ChannelRow& row) { juce::NullCheckedInvocation::invoke (row.context.showPanel, PanelId::PianoRoll); });
        addMenuItem (menu, TRANS ("Open instrument"),
                     [] (ChannelRow& row)
                     {
                         row.context.selectChannel (row.channelId);
                         juce::NullCheckedInvocation::invoke (row.context.showPanel, PanelId::Instrument);
                     });
        if (hasEditableSound (getChannel()))
        {
            addMenuItem (menu, TRANS ("Edit sound") + "...",
                         [] (ChannelRow& row)
                         {
                             const SoundTarget target{SoundTarget::Kind::Channel, row.channelId};
                             juce::NullCheckedInvocation::invoke (row.context.editSound, target);
                         });
        }
        addMenuItem (menu, TRANS ("Rename"), [] (ChannelRow& row) { row.rename(); });
        const juce::Component::SafePointer<ChannelRow> self (this);
        menu.addSubMenu (TRANS ("Colour"),
                         createColourMenu ({kChannelColours.begin(), kChannelColours.end()},
                                           [self] (juce::Colour colour)
                                           {
                                               if (self != nullptr)
                                               {
                                                   self->getChannel().setColour (colour, self->context.beginEdit (TRANS ("Change colour")));
                                               }
                                           }));
        menu.addSeparator();
        addNoteItems (menu);
        menu.addSeparator();
        addRoutingItems (menu);
        menu.addSeparator();
        addChannelItems (menu);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void clearNotes()
    {
        Pattern pattern = context.getSelectedPattern();
        NoteList list = pattern.isValid() ? pattern.getNoteList (channelId, false, nullptr) : NoteList();
        if (list.isValid())
        {
            steps.flashNotes();
            list.clear (context.beginEdit (TRANS ("Clear steps and notes")));
        }
    }

    UiContext& context;
    juce::String channelId;
    LedButton mute;
    Knob pan;
    Knob volume;
    ValueBox insert;
    juce::Label name;
    StepStrip steps;
    bool selected = false;
    bool previewing = false;
    bool reordering = false;
};

class ChannelRack::LengthHandle final : public juce::Component, public juce::SettableTooltipClient
{
public:
    LengthHandle()
    {
        setTooltip (TRANS ("Pull to change the pattern length (Alt: single steps)"));
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        setRepaintsOnMouseActivity (true);
    }

    std::function<void()> onStart;
    std::function<void (float, bool)> onPull;
    std::function<void()> onEnd;

    void paint (juce::Graphics& g) override
    {
        const bool active = isMouseOverOrDragging();
        const juce::Rectangle<float> line = getLocalBounds()
                                                .toFloat()
                                                .reduced (0.0f, 3.0f)
                                                .withSizeKeepingCentre (active ? 4.0f : 2.5f, static_cast<float> (getHeight()) - 6.0f);
        g.setColour (findColour (themeText).withAlpha (active ? 1.0f : 0.6f));
        g.fillRoundedRectangle (line, line.getWidth() * 0.5f);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        pulling = !event.mods.isMiddleButtonDown();
        if (!pulling)
            return;

        grabOffset = static_cast<float> (getWidth()) * 0.5f - event.position.x;
        onStart();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (!pulling)
            return;

        const float x = event.getEventRelativeTo (getParentComponent()).position.x + grabOffset;
        onPull (x, event.mods.isAltDown());
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (std::exchange (pulling, false))
        {
            onEnd();
        }
    }

private:
    bool pulling = false;
    float grabOffset = 0.0f;
};

ChannelRack::ChannelRack (UiContext& c)
    : ModelView (c)
    , addButton ("+  " + TRANS ("Add channel"))
    , swingKnob (c, TRANS ("Swing"), {0.0, 1.0}, 0.0)
    , stepScrollBar (false)
    , lengthHandle (std::make_unique<LengthHandle>())
    , deletions (std::make_unique<DeletionEffect> (*this))
{
    setOpaque (true);
    addButton.setWantsKeyboardFocus (false);
    addButton.onClick = [this] { showAddMenu(); };
    addChildComponent (patternName);
    swingKnob.textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (value * 100.0)) + "%"; };
    swingKnob.setHint (TRANS ("Plays every second step a little late, so the beat feels looser and starts to bounce. At 0% everything is "
                              "exactly on time. Applies to the whole song."));
    swingKnob.onEdit = [this] (float value, juce::UndoManager* undo) { context.project.setSwing (value, undo); };
    stepScrollBar.setAutoHide (false);
    stepScrollBar.addListener (this);

    lengthHandle->onStart = [this]
    {
        pullStart = static_cast<float> (lengthHandle->getBounds().getCentreX());
        context.beginEdit (TRANS ("Change pattern length"));
    };
    lengthHandle->onPull = [this] (float x, bool free)
    {
        pull = Pull{x, free, pullStart};
        pullLength();
    };
    lengthHandle->onEnd = [this]
    {
        pull.reset();
        setStepScroll (stepScroll);
        repaint();
    };

    viewport.setViewedComponent (&rowContainer, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setWantsKeyboardFocus (false);
    for (juce::Component* child :
         std::initializer_list<juce::Component*>{&viewport, &addButton, &swingKnob, &stepScrollBar, lengthHandle.get()})
    {
        addAndMakeVisible (child);
    }
    addChildComponent (playhead);

    pan = std::make_unique<PanGesture> (*this,
                                        [this] (juce::Point<float> delta)
                                        {
                                            scrollSteps (-delta.x);
                                            viewport.setViewPosition (0, viewport.getViewPositionY() - juce::roundToInt (delta.y));
                                        });
    pan->getArea = [this] { return viewport.getBounds(); };
    modelChanged();
    startTimerHz (60);
}

ChannelRack::~ChannelRack() = default;

void ChannelRack::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    const Pattern pattern = context.getSelectedPattern();
    const juce::Rectangle<int> header = getLocalBounds().removeFromTop (kHeaderHeight).reduced (10, 0);
    g.setColour (pattern.isValid() ? pattern.getColourValue() : findColour (themeOutline));
    g.fillRoundedRectangle (header.withWidth (4).withSizeKeepingCentre (4, 16).toFloat(), 2.0f);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (pattern.getName(), getPatternNameArea(), juce::Justification::centredLeft);

    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (getLengthText(), getLengthArea(), juce::Justification::centredRight);
    g.drawText (TRANS ("Swing"), getSwingLabelArea(), juce::Justification::centredRight);
    grid.drawRuler (g, getRulerArea(), *this);

    if (rows.empty())
    {
        drawEmptyHint (g, viewport.getBounds(), TRANS ("Drag a sound or instrument here from the browser"), findColour (themeTextDim));
    }
}

juce::Rectangle<int> ChannelRack::getPatternNameArea() const { return {22, 0, 150, kHeaderHeight}; }

void ChannelRack::mouseMove (const juce::MouseEvent& event)
{
    if (event.eventComponent == this && loopBar.isOverEdge (event, getRulerArea()))
    {
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        return;
    }

    const bool overName = getPatternNameArea().contains (event.getPosition()) && context.getSelectedPattern().isValid();
    setMouseCursor (overName ? juce::MouseCursor::IBeamCursor : juce::MouseCursor::NormalCursor);
}

void ChannelRack::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (event.eventComponent == this && loopBar.toggleStartPoint (event, getRulerArea()))
    {
        repaint();
        return;
    }

    const Pattern pattern = context.getSelectedPattern();
    if (event.eventComponent != this || !pattern.isValid() || !getPatternNameArea().contains (event.getPosition()))
        return;

    patternName.open (getPatternNameArea().withSizeKeepingCentre (150, 22), pattern.getName(), [this, pattern] (const juce::String& name)
                      { Pattern (pattern).setName (name, context.beginEdit (TRANS ("Rename pattern"))); });
}

void ChannelRack::renameSelectedChannel()
{
    const juce::String id = context.getSelectedChannel().getId();
    for (const std::unique_ptr<ChannelRow>& row : rows)
    {
        if (row->getId() == id)
        {
            scrollIntoView (viewport, row->getBounds());
            row->rename();
            return;
        }
    }
}

bool ChannelRack::arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
{
    if (direction.y != 0 && mods.isAltDown())
    {
        stepChannel (direction.y, true);
        return true;
    }
    if (!mods.isAltDown())
    {
        moveKeyCursor (direction, mods);
        return true;
    }

    const Channel channel = context.getSelectedChannel();
    const Pattern pattern = context.getSelectedPattern();
    if (channel.isValid() && pattern.isValid())
    {
        rotateNotes (pattern, channel.getId(), direction.x * kStepTicks, context.beginEdit (TRANS ("Shift steps")));
    }
    return true;
}

ChannelRow* ChannelRack::getSelectedChannelRow() const
{
    const size_t row = static_cast<size_t> (getSelectedRow());
    return row < rows.size() ? rows[row].get() : nullptr;
}

void ChannelRack::moveKeyCursor (juce::Point<int> direction, const juce::ModifierKeys& mods)
{
    repaint();
    ChannelRow* row = getSelectedChannelRow();
    if (row == nullptr)
    {
        keys.visible = true;
        keys.onAddButton = true;
        return;
    }
    if (keys.adjusting)
    {
        row->getKeyTarget (*this, keys.column).adjust (static_cast<float> (direction.x - direction.y), mods);
        return;
    }

    const int numSteps = getNumSteps (context.getSelectedPattern());
    const bool extends = mods.isShiftDown() && keys.visible && keys.column >= 0 && !keys.onAddButton;
    if (extends && !keys.anchor.has_value())
    {
        keys.anchor = Cell{getSelectedRow(), keys.column};
    }
    if (!extends && std::exchange (keys.anchor, std::nullopt).has_value())
    {
        setSelection ({});
    }

    if (direction.y != 0)
    {
        const bool onLastRow = getSelectedRow() == static_cast<int> (rows.size()) - 1;
        if (std::exchange (keys.onAddButton, false) && direction.y < 0)
            return;
        if (direction.y > 0 && onLastRow && keys.visible && !extends)
        {
            keys.onAddButton = true;
            return;
        }
        stepChannel (direction.y, false);
    }
    else if (!keys.onAddButton)
    {
        const int distance = mods.isCommandDown() && keys.column >= 0 ? getStepsPerGroup (context.project) : 1;
        const int lowest = extends || (distance > 1 && keys.column > 0) ? 0 : kFirstKeyColumn;
        keys.visible = true;
        keys.column = juce::jlimit (lowest, juce::jmax (lowest, numSteps - 1), keys.column + direction.x * distance);
        scrollIntoView (viewport, {0, getSelectedRow() * kRowHeight, 1, kRowHeight});
    }
    if (keys.column < 0)
        return;

    showCells ({getSelectedRow(), keys.column, 1, 1});
    if (extends)
    {
        const int firstRow = juce::jmin (keys.anchor->first, getSelectedRow());
        const int firstStep = juce::jmin (keys.anchor->second, keys.column);
        setSelection (getCellsIn (
            {firstRow, firstStep, std::abs (keys.anchor->first - getSelectedRow()) + 1, std::abs (keys.anchor->second - keys.column) + 1}));
    }
}

bool ChannelRack::enterPressed()
{
    repaint();
    ChannelRow* row = getSelectedChannelRow();
    if (row == nullptr || keys.onAddButton)
    {
        showAddMenu();
        return true;
    }
    if (!keys.visible)
    {
        keys.visible = true;
        keys.column = 0;
        scrollIntoView (viewport, {0, getSelectedRow() * kRowHeight, 1, kRowHeight});
        showCells ({getSelectedRow(), 0, 1, 1});
        return true;
    }
    if (keys.column >= 0)
    {
        row->toggleStep (keys.column);
        return true;
    }

    const KeyTarget target = row->getKeyTarget (*this, keys.column);
    if (target.adjust != nullptr)
    {
        keys.adjusting = !keys.adjusting;
        return true;
    }

    target.press();
    return true;
}

bool ChannelRack::escapePressed()
{
    repaint();
    if (std::exchange (keys.adjusting, false))
        return true;
    if (!selection.empty())
    {
        keys.anchor.reset();
        setSelection ({});
        return true;
    }

    const bool wasVisible = keys.visible;
    hideKeyCursor();
    return wasVisible;
}

void ChannelRack::hideKeyCursor()
{
    if (keys.visible)
    {
        keys = {};
        repaint();
    }
}

void ChannelRack::paintKeys (juce::Graphics& g)
{
    if (!keys.visible)
        return;
    if (keys.onAddButton)
    {
        paintKeyCursor (g, addButton.getBounds().toFloat(), *this);
        return;
    }

    ChannelRow* row = getSelectedChannelRow();
    if (row == nullptr)
        return;

    const KeyTarget target = keys.column < 0 ? row->getKeyTarget (*this, keys.column) : KeyTarget();
    {
        const juce::Graphics::ScopedSaveState savedState (g);
        g.reduceClipRegion (viewport.getBounds().withTrimmedLeft (keys.column < 0 ? 0 : kInfoWidth - 2));
        const juce::Rectangle<float> area =
            keys.column < 0 ? target.area.toFloat() : getCellBounds ({getSelectedRow(), keys.column, 1, 1}).reduced (1.0f, 3.0f);
        paintKeyCursor (g, area, *this, keys.adjusting);
    }
    if (target.text != nullptr)
    {
        paintKeyValue (g, target.area, getLocalBounds(), target.text(), *this);
    }
}

void ChannelRack::paintTimeline (juce::Graphics& g) const
{
    const juce::Rectangle<int> ruler = getRulerArea();
    loopBar.paint (g, ruler, getStepsArea().withWidth (ruler.getWidth()), *this);
    if (timelineDrag != TimelineDrag::None)
    {
        drawCursorTip (g, getLocalBounds(), timelineTipPosition, timelineTip, *this);
    }
}

juce::Rectangle<int> ChannelRack::getRulerArea() const
{
    const float width = juce::jmin (getVisibleStepWidth(), getContentWidth() - stepScroll);
    return {kInfoWidth, kHeaderHeight, juce::jmax (0, juce::roundToInt (width)), kRulerHeight};
}

float ChannelRack::getContentWidth() const
{
    return getStepX (getNumSteps (context.getSelectedPattern()), stepWidth, getStepsPerGroup (context.project));
}

juce::Rectangle<int> ChannelRack::getStepsArea() const
{
    return {kInfoWidth, viewport.getY(), juce::jmax (0, juce::roundToInt (getVisibleStepWidth())),
            juce::jmin (viewport.getHeight(), rowContainer.getHeight())};
}

juce::Rectangle<int> ChannelRack::getControlsArea() const { return getStepsArea().withX (0).withWidth (kInfoWidth); }

juce::Rectangle<int> ChannelRack::getLightArea (int row) const
{
    if (!juce::isPositiveAndBelow (row, static_cast<int> (rows.size())))
        return {};

    const ChannelRow& channel = *rows[static_cast<size_t> (row)];
    return getLocalArea (&channel, channel.getLightArea());
}

std::optional<BeatShow::Beat> ChannelRack::readBeat() const
{
    if (static_cast<int> (rows.size()) < BeatShow::kNumRows)
        return std::nullopt;

    BeatShow::Beat beat{};
    for (size_t row = 0; row < beat.size(); ++row)
    {
        const std::optional<std::vector<float>> velocities = rows[row]->getVelocities();
        if (!velocities.has_value() || static_cast<int> (velocities->size()) != BeatShow::kNumSteps)
            return std::nullopt;

        std::copy (velocities->begin(), velocities->end(), beat[row].begin());
    }

    return beat;
}

void ChannelRack::startBeatShow()
{
    endBeatShow();
    modelChanged();
    const std::optional<BeatShow::Beat> beat = readBeat();
    if (!beat.has_value())
        return;

    Pattern pattern = context.getSelectedPattern();
    for (size_t row = 0; row < beat->size(); ++row)
    {
        const NoteList list = pattern.getNoteList (rows[row]->getId(), false, nullptr);
        if (!list.isValid())
        {
            savedBeat.clear();
            return;
        }
        savedBeat.push_back ({list, list.getNotes()});
    }

    beatShowStart = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    playedSteps = 0.0;
    beatShow = std::make_unique<BeatShow> (*beat);
    showBeats();
}

void ChannelRack::finishBeatShow()
{
    if (beatShow == nullptr || beatShow->isFinishing())
        return;

    beatShow->finish (juce::Time::getMillisecondCounterHiRes() / 1000.0);
    restoreBeat();
}

void ChannelRack::restoreBeat()
{
    for (SavedNotes& saved : std::exchange (savedBeat, {}))
    {
        saved.list.clear (nullptr);
        for (const Note& note : saved.notes)
        {
            saved.list.getTree().appendChild (note.getTree(), nullptr);
        }
    }
}

void ChannelRack::endBeatShow()
{
    restoreBeat();
    for (const std::unique_ptr<ChannelRow>& row : rows)
    {
        row->setShow (nullptr, 0);
    }
    beatShow.reset();
}

double ChannelRack::getPlayedSteps()
{
    const TransportState transport = context.engine.getTransportState();
    const double numSteps = BeatShow::kNumSteps;
    if (!transport.playing || transport.mode != PlayMode::Pattern)
    {
        const double seconds = juce::Time::getMillisecondCounterHiRes() / 1000.0 - beatShowStart;
        return juce::jmax (playedSteps, seconds * transport.bpm / 60.0 * static_cast<double> (kPpq) / static_cast<double> (kStepTicks));
    }

    const double step = std::fmod (static_cast<double> (transport.tick) / static_cast<double> (kStepTicks), numSteps);
    const double bar = std::floor (playedSteps / numSteps);
    const bool hasWrapped = step < playedSteps - bar * numSteps - numSteps * 0.5;
    return juce::jmax (playedSteps, (hasWrapped ? bar + 1.0 : bar) * numSteps + step);
}

void ChannelRack::playBeatChange (const BeatShow::Change& change)
{
    NoteList list = savedBeat[static_cast<size_t> (change.row)].list;
    const juce::int64 start = change.step * kStepTicks;
    for (const Note& note : list.getNotes())
    {
        if (note.getStart() / kStepTicks == change.step)
        {
            list.removeNote (note, nullptr);
        }
    }
    if (change.velocity > 0.0f)
    {
        list.addNote (start, kStepTicks, kStepKey, change.velocity, nullptr);
    }
}

void ChannelRack::showBeats()
{
    for (size_t row = 0; row < static_cast<size_t> (BeatShow::kNumRows); ++row)
    {
        rows[row]->setShow (beatShow.get(), static_cast<int> (row));
    }
}

void ChannelRack::updateBeatShow()
{
    if (beatShow == nullptr)
        return;

    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    if (beatShow->isOver (now))
    {
        endBeatShow();
        return;
    }
    if (!beatShow->isFinishing())
    {
        playedSteps = getPlayedSteps();
        for (const BeatShow::Change& change : beatShow->advance (playedSteps, now))
        {
            playBeatChange (change);
        }
    }
    showBeats();
}

std::optional<float> ChannelRack::getPlayheadPosition() const
{
    const TransportState transport = context.engine.getTransportState();
    const Pattern pattern = context.getSelectedPattern();
    if (transport.mode != PlayMode::Pattern || !pattern.isValid())
        return std::nullopt;

    const juce::Rectangle<float> area = getRulerArea().toFloat();
    const float x = area.getX() + grid.tickToX (transport.tick % pattern.getLengthTicks());
    return x >= area.getX() && x <= area.getRight() ? std::optional<float> (x) : std::nullopt;
}

void ChannelRack::mouseDown (const juce::MouseEvent& event)
{
    if (event.eventComponent != this || event.mods.isMiddleButtonDown() || !getRulerArea().contains (event.getPosition()) ||
        !context.getSelectedPattern().isValid())
        return;

    timelineDrag = loopBar.startDrag (event, getRulerArea()) ? TimelineDrag::Loop : TimelineDrag::Seek;
    mouseDrag (event);
}

void ChannelRack::mouseDrag (const juce::MouseEvent& event)
{
    const Pattern pattern = context.getSelectedPattern();
    if (timelineDrag == TimelineDrag::None || !pattern.isValid())
        return;

    scrollTimelineAtEdge (event);
    timelineTipPosition = event.position;
    if (timelineDrag == TimelineDrag::Loop)
    {
        loopBar.drag (event, getRulerArea());
        timelineTip = loopBar.getText();
        repaint();
        return;
    }

    const float x = juce::jlimit (0.0f, juce::jmax (0.0f, getVisibleStepWidth()), event.position.x - static_cast<float> (kInfoWidth));
    const juce::int64 tick = grid.xToTick (x);
    const juce::int64 target = juce::jmin (pattern.getLengthTicks() - 1, event.mods.isAltDown() ? tick : grid.snapNearest (tick));
    context.setPlayMode (PlayMode::Pattern);
    context.engine.setPositionTicks (target);
    timelineTip = formatExactPosition (target, grid.barTicks, grid.beatTicks);
    repaint();
}

void ChannelRack::mouseUp (const juce::MouseEvent& event)
{
    if (std::exchange (timelineDrag, TimelineDrag::None) == TimelineDrag::Loop)
    {
        loopBar.endDrag (event);
    }
    repaint();
}

void ChannelRack::selectCells (const juce::MouseEvent& event, bool started)
{
    const juce::Point<float> position = event.getEventRelativeTo (&viewport).position;
    const float left = static_cast<float> (kInfoWidth);
    const float visible = getVisibleStepWidth();
    if (!started)
    {
        const float direction = position.x > left + visible ? 1.0f : (position.x < left && stepScroll > 0.0f ? -1.0f : 0.0f);
        setStepScroll (stepScroll + direction * kPullScrollSpeed);
        viewport.autoScroll (viewport.getWidth() / 2, juce::roundToInt (position.y), 4, kDragScrollSpeed);
    }

    const float x = juce::jlimit (0.0f, juce::jmax (0.0f, visible), position.x - left) + stepScroll;
    const int y = juce::roundToInt (position.y) + viewport.getViewPositionY();
    const juce::Point<int> cell (findStepAt (x, getNumSteps (context.getSelectedPattern()), stepWidth, getStepsPerGroup (context.project)),
                                 juce::jlimit (0, static_cast<int> (rows.size()) - 1, y / kRowHeight));
    if (started)
    {
        selectionAnchor = cell;
        selectionBeforeDrag = selection;
    }

    const int row = juce::jmin (cell.y, selectionAnchor.y);
    const int step = juce::jmin (cell.x, selectionAnchor.x);
    std::set<Cell> cells = selectionBeforeDrag;
    if (cell == selectionAnchor && cells.erase ({cell.y, cell.x}) > 0)
    {
        setSelection (std::move (cells));
        return;
    }

    cells.merge (getCellsIn ({row, step, std::abs (cell.y - selectionAnchor.y) + 1, std::abs (cell.x - selectionAnchor.x) + 1}));
    setSelection (std::move (cells));
}

void ChannelRack::setSelection (std::set<Cell> cells)
{
    selection = std::move (cells);
    repaint();
}

std::set<ChannelRack::Cell> ChannelRack::getCellsIn (const Cells& area)
{
    std::set<Cell> cells;
    for (int row = area.row; row < area.row + area.numRows; ++row)
    {
        for (int step = area.step; step < area.step + area.numSteps; ++step)
        {
            cells.insert ({row, step});
        }
    }

    return cells;
}

ChannelRack::Cells ChannelRack::getSelectedArea() const
{
    if (selection.empty())
        return {0, 0, 0, 0};

    int firstStep = selection.begin()->second;
    int lastStep = firstStep;
    for (const Cell& cell : selection)
    {
        firstStep = juce::jmin (firstStep, cell.second);
        lastStep = juce::jmax (lastStep, cell.second);
    }

    const int firstRow = selection.begin()->first;
    return {firstRow, firstStep, selection.rbegin()->first - firstRow + 1, lastStep - firstStep + 1};
}

bool ChannelRack::isSparse() const
{
    const Cells area = getSelectedArea();
    return static_cast<int> (selection.size()) != area.numRows * area.numSteps;
}

int ChannelRack::getRepeatSteps (const Cells& area) const
{
    const int stepsPerBeat = juce::jmax (1, static_cast<int> (context.getBeatTicks() / kStepTicks));
    return isSparse() ? (area.numSteps + stepsPerBeat - 1) / stepsPerBeat * stepsPerBeat : area.numSteps;
}

void ChannelRack::paintSelection (juce::Graphics& g) const
{
    if (selection.empty())
        return;

    const juce::Colour accent = findColour (themeAccent);
    g.reduceClipRegion (viewport.getBounds().withTrimmedLeft (kInfoWidth - 2));
    if (!isSparse())
    {
        const juce::Rectangle<float> area = getCellBounds (getSelectedArea()).expanded (1.0f, -1.0f);
        g.setColour (accent.withAlpha (0.06f));
        g.fillRoundedRectangle (area, 3.0f);
        g.setColour (accent);
        g.drawRoundedRectangle (area, 3.0f, 1.5f);
        return;
    }

    for (const Cell& cell : selection)
    {
        const bool joinsRight = selection.count ({cell.first, cell.second + 1}) > 0;
        const bool joinsBelow = selection.count ({cell.first + 1, cell.second}) > 0;
        juce::Rectangle<float> area = getCellBounds ({cell.first, cell.second, 1, 1}).expanded (1.0f, 0.0f);
        if (joinsRight)
        {
            area.setRight (getCellBounds ({cell.first, cell.second + 1, 1, 1}).getX() - 1.0f);
        }
        g.setColour (accent.withAlpha (0.06f));
        g.fillRect (area);
        g.setColour (accent);
        if (selection.count ({cell.first - 1, cell.second}) == 0)
        {
            g.fillRect (area.withHeight (1.5f));
        }
        if (!joinsBelow)
        {
            g.fillRect (area.withTop (area.getBottom() - 1.5f));
        }
        if (selection.count ({cell.first, cell.second - 1}) == 0)
        {
            g.fillRect (area.withWidth (1.5f));
        }
        if (!joinsRight)
        {
            g.fillRect (area.withLeft (area.getRight() - 1.5f));
        }
    }
}

void ChannelRack::showCells (const Cells& cells)
{
    const float start = getStepX (cells.step, stepWidth, getStepsPerGroup (context.project));
    const float end = getStepX (cells.step + cells.numSteps, stepWidth, getStepsPerGroup (context.project)) + kHandleSpace;
    followPause.begin();
    setStepScroll (juce::jmin (start, juce::jmax (stepScroll, end - getVisibleStepWidth())));
}

juce::StringArray ChannelRack::getChannelIds (int firstRow, int numRows) const
{
    juce::StringArray ids;
    for (int row = firstRow; row < juce::jmin (firstRow + numRows, static_cast<int> (rows.size())); ++row)
    {
        ids.add (rows[static_cast<size_t> (row)]->getId());
    }

    return ids;
}

juce::Rectangle<float> ChannelRack::getCellBounds (const Cells& cells) const
{
    const float x = static_cast<float> (kInfoWidth) + getStepX (cells.step, stepWidth, getStepsPerGroup (context.project)) - stepScroll;
    const float right = static_cast<float> (kInfoWidth) +
                        getStepX (cells.step + cells.numSteps - 1, stepWidth, getStepsPerGroup (context.project)) + stepWidth - stepScroll;
    const int y = viewport.getY() - viewport.getViewPositionY() + cells.row * kRowHeight;
    return {x, static_cast<float> (y), right - x, static_cast<float> (cells.numRows * kRowHeight)};
}

juce::ValueTree ChannelRack::copyCells (const Cells& area, const std::set<Cell>& cells) const
{
    const int numSteps = getRepeatSteps (area);
    juce::ValueTree block =
        copyBlock (context.getSelectedPattern(), getChannelIds (area.row, area.numRows), area.step * kStepTicks, numSteps * kStepTicks);
    if (cells.empty() || !isSparse())
        return block;

    for (int row = 0; row < block.getNumChildren(); ++row)
    {
        std::vector<int> steps;
        for (const Cell& cell : cells)
        {
            if (cell.first == area.row + row)
            {
                steps.push_back (cell.second - area.step);
            }
        }
        limitToSteps (block.getChild (row), steps);
    }

    return block;
}

void ChannelRack::clearSelection (const juce::String& editName)
{
    juce::UndoManager* undo = context.beginEdit (editName);
    if (!isSparse())
    {
        const juce::Rectangle<float> bounds = getCellBounds (getSelectedArea());
        deletions->add ([bounds] { return bounds; });
    }
    for (const Cell& cell : selection)
    {
        if (isSparse())
        {
            const juce::Rectangle<float> bounds = getCellBounds ({cell.first, cell.second, 1, 1});
            deletions->add ([bounds] { return bounds; });
        }
        clearBlock (context.getSelectedPattern(), getChannelIds (cell.first, 1), cell.second * kStepTicks, kStepTicks, undo);
    }
}

void ChannelRack::pasteAt (int row, int step, const juce::ValueTree& block, const juce::String& editName)
{
    Pattern pattern = context.getSelectedPattern();
    const juce::int64 start = step * kStepTicks;
    const juce::int64 end = start + getBlockLength (block);
    const juce::int64 bar = context.getBarTicks();
    const juce::StringArray ids = getChannelIds (row, block.getNumChildren());
    juce::UndoManager* undo = context.beginEdit (editName);
    if (end > pattern.getLengthTicks())
    {
        pattern.setLengthTicks (pattern.getLengthTicks() % bar == 0 ? (end + bar - 1) / bar * bar : end, undo);
    }
    pasteBlock (pattern, ids, start, block, undo);

    lastBlock = Cells{row, step, ids.size(), static_cast<int> (getBlockLength (block) / kStepTicks)};
    std::set<Cell> pasted;
    for (int i = 0; i < ids.size(); ++i)
    {
        const std::optional<std::vector<int>> steps = getStepLimit (block.getChild (i));
        if (!steps.has_value())
        {
            pasted.merge (getCellsIn ({row + i, step, 1, lastBlock->numSteps}));
            continue;
        }
        for (const int offset : *steps)
        {
            pasted.insert ({row + i, step + offset});
        }
    }
    lastSelection = pasted;
    setSelection (std::move (pasted));
    showCells (*lastBlock);
}

bool ChannelRack::runCommand (EditCommand command)
{
    if (!context.getSelectedPattern().isValid() || rows.empty())
        return false;

    const Cells everything{0, 0, static_cast<int> (rows.size()), getNumSteps (context.getSelectedPattern())};
    const Cells source = selection.empty() ? everything : getSelectedArea();
    switch (command)
    {
    case EditCommand::SelectAll:
        setSelection (getCellsIn (everything));
        return true;
    case EditCommand::DeselectAll:
        keys.anchor.reset();
        setSelection ({});
        return true;
    case EditCommand::Delete:
    case EditCommand::Cut:
        if (selection.empty() && keys.visible && keys.column >= 0 && command == EditCommand::Delete)
        {
            selection = {{getSelectedRow(), keys.column}};
            clearSelection (TRANS ("Delete"));
            setSelection ({});
            return true;
        }
        if (selection.empty() && command == EditCommand::Delete && !keys.onAddButton && getSelectedChannelRow() != nullptr &&
            getSelectedChannelRow()->getId() == context.getSelectedChannel().getId())
        {
            getSelectedChannelRow()->askToDelete();
            return true;
        }
        if (selection.empty())
            return false;
        if (command == EditCommand::Cut)
        {
            context.stepBlock = copyCells (source, selection);
            lastBlock.reset();
        }
        clearSelection (command == EditCommand::Cut ? TRANS ("Cut") : TRANS ("Delete"));
        return true;
    case EditCommand::Copy:
        context.stepBlock = copyCells (source, selection);
        lastBlock = source;
        lastBlock->numSteps = getRepeatSteps (source);
        lastSelection = selection;
        return true;
    case EditCommand::Duplicate:
        pasteAt (source.row, source.step + getRepeatSteps (source), copyCells (source, selection), TRANS ("Duplicate"));
        return true;
    case EditCommand::Paste:
        break;
    }
    if (!context.stepBlock.isValid())
        return false;

    const bool chosen = !selection.empty() && (!lastBlock.has_value() || selection != lastSelection);
    if (!chosen && lastBlock.has_value())
    {
        pasteAt (lastBlock->row, lastBlock->step + lastBlock->numSteps, context.stepBlock, TRANS ("Paste"));
        return true;
    }

    const int lastRow = static_cast<int> (rows.size()) - context.stepBlock.getNumChildren();
    const int row = chosen ? source.row : juce::jlimit (0, juce::jmax (0, lastRow), getSelectedRow());
    pasteAt (row, chosen ? source.step : 0, context.stepBlock, TRANS ("Paste"));
    return true;
}

int ChannelRack::getSelectedRow() const
{
    const juce::String id = context.getSelectedChannel().getId();
    return juce::jmax (0, getChannelIds (0, static_cast<int> (rows.size())).indexOf (id));
}

void ChannelRack::stepChannel (int offset, bool move)
{
    const Pattern pattern = context.getSelectedPattern();
    const std::vector<Channel> channels = getPatternChannels (context.project, pattern);
    const Channel selected = context.getSelectedChannel();
    for (int i = 0; i < static_cast<int> (channels.size()); ++i)
    {
        const int target = i + offset;
        if (channels[static_cast<size_t> (i)] != selected || !juce::isPositiveAndBelow (target, static_cast<int> (channels.size())))
            continue;
        if (move)
        {
            context.selectChannel (selected.getId());
            placeChannel (context.project, pattern, selected, offset > 0 ? target + 1 : target, context.beginEdit (TRANS ("Move channel")));
        }
        else
        {
            context.selectChannel (channels[static_cast<size_t> (target)].getId());
        }
        scrollIntoView (viewport, {0, target * kRowHeight, 1, kRowHeight});
        return;
    }
}

void ChannelRack::paintOverChildren (juce::Graphics& g)
{
    {
        const juce::Graphics::ScopedSaveState savedState (g);
        g.reduceClipRegion (viewport.getBounds());
        deletions->paint (g);
        paintSelection (g);
    }
    paintTimeline (g);
    paintKeys (g);
    if (pull.has_value())
    {
        const juce::Point<float> position (juce::jmax (static_cast<float> (kInfoWidth), pull->x),
                                           static_cast<float> (lengthHandle->getY()));
        drawCursorTip (g, getLocalBounds(), position, getLengthText(), *this);
    }
    if (reorder.has_value())
    {
        g.setOpacity (0.8f);
        g.drawImageAt (reorder->image, kNameX, reorder->y);
    }
    if (!drop.has_value())
        return;

    const int rowY = viewport.getY() - viewport.getViewPositionY() + drop->index * kRowHeight;
    const juce::Colour accent = findColour (themeAccent);
    if (drop->replace)
    {
        const juce::Rectangle<float> area = juce::Rectangle<int> (0, rowY, viewport.getWidth(), kRowHeight).toFloat().reduced (2.0f, 1.0f);
        g.setColour (accent.withAlpha (0.2f));
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (accent);
        g.drawRoundedRectangle (area, 4.0f, 1.5f);
        return;
    }

    const float y = static_cast<float> (juce::jlimit (viewport.getY() + 2, viewport.getBottom() - 2, rowY));
    const float right = static_cast<float> (viewport.getMaximumVisibleWidth()) - 4.0f;
    drawInsertionLine (g, {4.0f, y - 1.0f, right - 4.0f, 2.0f}, accent);
}

bool ChannelRack::isInterestedInDragSource (const SourceDetails& details)
{
    const std::optional<Asset> asset = Asset::fromDescription (details.description);
    return asset.has_value() && asset->fitsPattern();
}

void ChannelRack::itemDragMove (const SourceDetails& details)
{
    drop = findDrop (details);
    const juce::Point<int> position = viewport.getLocalPoint (this, details.localPosition);
    viewport.autoScroll (position.x, position.y, kRowHeight, 8);
    repaint();
}

void ChannelRack::itemDragExit (const SourceDetails&)
{
    drop.reset();
    repaint();
}

void ChannelRack::itemDropped (const SourceDetails& details)
{
    const Drop target = findDrop (details);
    std::optional<Asset> asset = Asset::fromDescription (details.description);
    itemDragExit (details);
    if (!asset.has_value())
        return;

    asset->sharesChannel = juce::ModifierKeys::currentModifiers.isShiftDown();

    dropAsset (*asset, target, context.beginEdit (target.replace ? TRANS ("Replace instrument") : TRANS ("Add channel")));
}

void ChannelRack::dropAsset (const Asset& asset, Drop target, juce::UndoManager* undo)
{
    if (target.replace && asset.isPlayable())
    {
        const juce::String id = rows[static_cast<size_t> (target.index)]->getId();
        replaceChannelAsset (context, context.project.findChannel (id), asset, undo);
        return;
    }

    const Pattern pattern = context.getSelectedPattern();
    const std::vector<Channel> before = getPatternChannels (context.project, pattern);
    const bool atEnd = target.index >= static_cast<int> (before.size());
    const Channel next = atEnd ? Channel() : before[static_cast<size_t> (target.index)];
    const Channel channel = addAssetChannel (context, asset, undo);
    const std::vector<Channel> after = getPatternChannels (context.project, pattern);
    const std::vector<Channel>::const_iterator position = atEnd ? after.end() : std::find (after.begin(), after.end(), next);
    placeChannel (context.project, pattern, channel, static_cast<int> (position - after.begin()), undo);
}

bool ChannelRack::isInterestedInFileDrag (const juce::StringArray& files) { return !findSoundFiles (files).empty(); }

void ChannelRack::fileDragMove (const juce::StringArray&, int x, int y) { itemDragMove ({juce::var(), this, {x, y}}); }

void ChannelRack::fileDragExit (const juce::StringArray&)
{
    drop.reset();
    repaint();
}

void ChannelRack::filesDropped (const juce::StringArray& files, int x, int y)
{
    Drop target = findDrop ({juce::var(), this, {x, y}});
    fileDragExit (files);
    juce::UndoManager* undo = context.beginEdit (target.replace ? TRANS ("Replace instrument") : TRANS ("Add channel"));
    for (const Asset& sound : findSoundFiles (files))
    {
        dropAsset (sound, target, undo);
        target.index += 1;
        if (std::exchange (target.replace, false))
            return;
    }
}

void ChannelRack::reorderChannel (ChannelRow& row, const juce::MouseEvent& event, bool finished)
{
    if (std::exchange (carrying, carrying && !finished))
        return;
    if (!finished && !getLocalBounds().contains (event.getEventRelativeTo (this).getPosition()) && carryChannel (row, event))
        return;

    if (!reorder.has_value())
    {
        reorder = Reorder{row.createComponentSnapshot (row.getNameArea()), 0};
    }

    const int mouseY = event.getEventRelativeTo (&viewport).y;
    const int scroll = mouseY < 0 ? -kDragScrollSpeed : (mouseY > viewport.getHeight() ? kDragScrollSpeed : 0);
    viewport.setViewPosition (0, viewport.getViewPositionY() + scroll);
    const int y = juce::jlimit (0, viewport.getHeight(), mouseY);
    reorder->y = viewport.getY() + y - kRowHeight / 2;
    drop = Drop{getInsertionIndex (y + viewport.getViewPositionY()), false};
    repaint();
    if (!finished)
        return;

    const int target = drop->index;
    reorder.reset();
    drop.reset();
    placeChannel (context.project, context.getSelectedPattern(), context.project.findChannel (row.getId()), target,
                  context.beginEdit (TRANS ("Move channel")));
}

bool ChannelRack::carryChannel (ChannelRow& row, const juce::MouseEvent& event)
{
    juce::DragAndDropContainer* container = juce::DragAndDropContainer::findParentDragContainerFor (this);
    if (container == nullptr || container->isDragAndDropActive())
        return false;

    const Channel channel = context.project.findChannel (row.getId());
    const juce::Image image = row.createComponentSnapshot (row.getNameArea()).convertedToFormat (juce::Image::ARGB);
    const juce::Point<int> offset = row.getNameArea().getPosition() - event.getMouseDownPosition();
    carrying = true;
    reorder.reset();
    drop.reset();
    repaint();
    container->startDragging (Asset{Asset::Kind::Channel, channel.getId(), channel.getName()}.toDescription(), &row,
                              juce::ScaledImage (image), true, &offset, &event.source);
    return true;
}

int ChannelRack::getInsertionIndex (int y) const
{
    const int index = juce::roundToInt (static_cast<float> (y) / static_cast<float> (kRowHeight));
    return juce::jlimit (0, static_cast<int> (rows.size()), index);
}

ChannelRack::Drop ChannelRack::findDrop (const SourceDetails& details) const
{
    const int numRows = static_cast<int> (rows.size());
    const int y = rowContainer.getLocalPoint (this, details.localPosition).y;
    const int row = y / kRowHeight;
    if (juce::ModifierKeys::getCurrentModifiersRealtime().isCommandDown() && y >= 0 && row < numRows)
        return {row, true};

    return {getInsertionIndex (y), false};
}

void ChannelRack::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> header = area.removeFromTop (kHeaderHeight);
    area.removeFromTop (kRulerHeight);
    header.removeFromRight (88);
    swingKnob.setBounds (header.removeFromRight (28).withSizeKeepingCentre (28, 28));

    juce::Rectangle<int> footer = area.removeFromBottom (kFooterHeight);
    addButton.setBounds (footer.removeFromLeft (kInfoWidth).reduced (8, 4));
    viewport.setBounds (area);
    const int width = viewport.getMaximumVisibleWidth();
    rowContainer.setSize (width, static_cast<int> (rows.size()) * kRowHeight);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i]->setBounds (0, static_cast<int> (i) * kRowHeight, width, kRowHeight);
    }
    stepScrollBar.setBounds (footer.withWidth (juce::jmax (0, juce::roundToInt (getVisibleStepWidth())))
                                 .withSizeKeepingCentre (juce::jmax (0, juce::roundToInt (getVisibleStepWidth())), 10));
    setStepScroll (stepScroll);
}

bool ChannelRack::showsValue (const juce::ValueTree& tree, const juce::Identifier& property) const
{
    return property == ids::swing || (tree.hasType (ids::CHANNEL) && (property == ids::volume || property == ids::pan));
}

void ChannelRack::automationMoved() { valuesChanged(); }

void ChannelRack::valuesChanged()
{
    swingKnob.showValue (context.project.getSwing());
    for (const std::unique_ptr<ChannelRow>& row : rows)
    {
        row->refreshValues();
    }
}

void ChannelRack::modelChanged()
{
    const std::vector<Channel> channels = getPatternChannels (context.project, context.getSelectedPattern());
    const bool unchanged =
        std::equal (rows.begin(), rows.end(), channels.begin(), channels.end(),
                    [] (const std::unique_ptr<ChannelRow>& row, const Channel& channel) { return row->getId() == channel.getId(); });
    if (!unchanged)
    {
        endBeatShow();
        const bool hasNewChannel = !rows.empty() && channels.size() > rows.size();
        selection.clear();
        lastBlock.reset();
        rebuildRows (channels);
        if (hasNewChannel)
        {
            scrollIntoView (viewport, {0, getSelectedRow() * kRowHeight, 1, kRowHeight});
        }
    }

    swingKnob.showValue (context.project.getSwing());
    const juce::String patternId = context.getSelectedPattern().getId();
    if (std::exchange (shownPattern, patternId) != patternId)
    {
        stepScroll = 0.0f;
        selection.clear();
        lastBlock.reset();
    }

    const int numSteps = getNumSteps (context.getSelectedPattern());
    const Cells selected = getSelectedArea();
    if (selected.step + selected.numSteps > numSteps)
    {
        selection.clear();
        lastBlock.reset();
    }
    for (const std::unique_ptr<ChannelRow>& row : rows)
    {
        row->refresh (numSteps);
    }

    if (beatShow != nullptr && readBeat() != beatShow->getBeat())
    {
        endBeatShow();
    }

    setStepScroll (stepScroll);
    repaint();
}

void ChannelRack::rebuildRows (const std::vector<Channel>& channels)
{
    rows.clear();
    for (const Channel& channel : channels)
    {
        rows.push_back (std::make_unique<ChannelRow> (context, channel.getId()));
        ChannelRow& row = *rows.back();
        row.onScroll = [this] (float pixels) { scrollSteps (pixels); };
        row.onDeleted = [this, &row]
        {
            const juce::Rectangle<float> bounds = getLocalArea (&row, row.getLocalBounds()).toFloat();
            deletions->add ([bounds] { return bounds; });
        };
        row.getSelectCallback() = [this] (const juce::MouseEvent& event, bool started) { selectCells (event, started); };
        row.getDeselectCallback() = [this] { setSelection ({}); };
        row.onReorder = [this, &row] (const juce::MouseEvent& event, bool finished) { reorderChannel (row, event, finished); };
        rowContainer.addAndMakeVisible (row);
    }
    resized();
}

float ChannelRack::getVisibleStepWidth() const
{
    return static_cast<float> (viewport.getMaximumVisibleWidth() - kInfoWidth - kStepsMargin);
}

void ChannelRack::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCommandDown())
    {
        stretchSteps (std::exp (wheel.deltaY * kWheelStretchSpeed), event.position.x - static_cast<float> (kInfoWidth));
        return;
    }

    const float sideways = getSidewaysScroll (event.mods, wheel);
    if (juce::exactlyEqual (sideways, 0.0f))
    {
        Component::mouseWheelMove (event, wheel);
        return;
    }

    scrollSteps (sideways);
}

void ChannelRack::stretchSteps (float factor, float anchorX)
{
    const float visible = getVisibleStepWidth();
    const float widthOfAll = getStepX (getNumSteps (context.getSelectedPattern()), 1.0f, getStepsPerGroup (context.project));
    const float fitting = juce::jmax (0.1f, (visible - kHandleSpace) / widthOfAll);
    const float anchor = juce::jlimit (0.0f, juce::jmax (0.0f, visible), anchorX);
    const float steps = (stepScroll + anchor) / stepWidth;
    stepWidth = juce::jlimit (juce::jmin (kNarrowStepWidth, fitting), kWidestStepWidth, stepWidth * factor);
    followPause.begin();
    setStepScroll (steps * stepWidth - anchor);
    repaint();
}

void ChannelRack::scrollSteps (float pixels)
{
    followPause.begin();
    scrollRemainder += pixels;
    const float whole = std::trunc (scrollRemainder);
    scrollRemainder -= whole;
    setStepScroll (stepScroll + whole);
}

void ChannelRack::setStepScroll (float newScroll)
{
    const float content = getContentWidth();
    const float visible = getVisibleStepWidth();
    const float maximum = juce::jmax (0.0f, content + kHandleSpace - visible);
    grid.beatTicks = context.getBeatTicks();
    grid.barTicks = context.getBarTicks();
    grid.snapTicks = grid.beatTicks;
    grid.pixelsPerTick =
        static_cast<double> (getStepX (getStepsPerGroup (context.project), stepWidth, getStepsPerGroup (context.project))) /
        static_cast<double> (getStepsPerGroup (context.project) * kStepTicks);
    stepScroll = std::round (juce::jmax (0.0f, pull.has_value() ? newScroll : juce::jmin (maximum, newScroll)));
    for (const std::unique_ptr<ChannelRow>& row : rows)
    {
        row->setView (stepScroll, stepWidth);
    }
    grid.scrollTick = static_cast<double> (stepScroll) / grid.pixelsPerTick;

    stepScrollBar.setRangeLimits (0.0, juce::jmax (content + kHandleSpace, stepScroll + visible), juce::dontSendNotification);
    stepScrollBar.setCurrentRange (stepScroll, juce::jmax (1.0f, visible), juce::dontSendNotification);
    stepScrollBar.setVisible (maximum > 0.0f);

    const float exactHandleX = content - stepScroll + 2.0f;
    const float handleX = pull.has_value() ? juce::jmax (0.0f, exactHandleX) : exactHandleX;
    const int height = juce::jmin (viewport.getHeight(), rowContainer.getHeight());
    lengthHandle->setBounds (kInfoWidth + juce::roundToInt (handleX) - kHandleWidth / 2, viewport.getY(), kHandleWidth, height);
    playhead.setBounds (playhead.getX(), viewport.getY() - Playhead::kHeadHeight, Playhead::kWidth, Playhead::kHeadHeight + 2);
    repaint (getStepsArea().withY (kHeaderHeight).withHeight (kRulerHeight));
    lengthHandle->setVisible (pull.has_value() || (!rows.empty() && handleX >= 0.0f && handleX <= visible + kStepsMargin));
}

void ChannelRack::scrollWhilePulling()
{
    if (!pull.has_value())
        return;

    const float visible = getVisibleStepWidth();
    const float x = pull->x - static_cast<float> (kInfoWidth);
    const bool isAtEnd = x > visible - kHandleSpace && pull->x > pull->startX;
    const bool isAtStart = x < juce::jmin (kPullScrollZone, visible * 0.25f) && stepScroll > 0.0f;
    if (!isAtEnd && !isAtStart)
        return;

    setStepScroll (stepScroll + (isAtEnd ? kPullScrollSpeed : -kPullScrollSpeed));
    pullLength();
}

void ChannelRack::scrollTimelineAtEdge (const juce::MouseEvent& event)
{
    float step = 0.0f;
    if (event.mouseWasDraggedSinceMouseDown())
    {
        const juce::Rectangle<float> area (static_cast<float> (kInfoWidth), static_cast<float> (kHeaderHeight), getVisibleStepWidth(),
                                           static_cast<float> (kRulerHeight));
        step = timelineScroller.getStep (area, event.mouseDownPosition, event.position).x;
    }

    const bool scrolls = !juce::approximatelyEqual (step, 0.0f);
    beginDragAutoRepeat (scrolls ? EdgeScroller::kRepeatMs : 0);
    if (scrolls)
    {
        setStepScroll (stepScroll + step);
    }
}

void ChannelRack::pullLength()
{
    Pattern pattern = context.getSelectedPattern();
    if (!pattern.isValid())
        return;

    const float position = juce::jmax (0.0f, pull->x - static_cast<float> (kInfoWidth)) + stepScroll;
    const float steps = position / getStepX (getStepsPerGroup (context.project), stepWidth, getStepsPerGroup (context.project)) *
                        static_cast<float> (getStepsPerGroup (context.project));
    const juce::int64 snap = pull->free ? kStepTicks : context.getBeatTicks();
    const juce::int64 units = juce::roundToInt (steps * static_cast<float> (kStepTicks) / static_cast<float> (snap));
    const juce::int64 length = juce::jmax (static_cast<juce::int64> (1), units) * snap;
    if (length != pattern.getLengthTicks())
    {
        pattern.setLengthTicks (length, context.continueEdit());
    }
    repaint();
}

juce::Rectangle<int> ChannelRack::getLengthArea() const
{
    return {swingKnob.getRight() + 8, 0, getWidth() - swingKnob.getRight() - 18, kHeaderHeight};
}

juce::Rectangle<int> ChannelRack::getSwingLabelArea() const { return {swingKnob.getX() - 60, 0, 54, kHeaderHeight}; }

juce::String ChannelRack::getTooltip()
{
    const juce::Point<int> position = getMouseXYRelative();
    if (getRulerArea().contains (position))
        return LoopBar::getHint();
    if (getSwingLabelArea().contains (position))
        return swingKnob.getTooltip();
    if (!getLengthArea().contains (position))
        return {};

    return TRANS ("Length of this pattern before it repeats. %1 steps are 1 beat, %2 steps are 1 bar. Pull the white line after the "
                  "last step to change it.")
        .replace ("%1", juce::String (context.getBeatTicks() / kStepTicks))
        .replace ("%2", juce::String (context.getBarTicks() / kStepTicks));
}

juce::String ChannelRack::getLengthText() const
{
    const int steps = getNumSteps (context.getSelectedPattern());
    const int stepsPerBar = juce::jmax (1, static_cast<int> (context.getBarTicks() / kStepTicks));
    if (steps % stepsPerBar != 0)
        return juce::String (steps) + " " + TRANS ("steps");

    const int bars = steps / stepsPerBar;
    return juce::String (bars) + " " + (bars == 1 ? TRANS ("bar") : TRANS ("bars"));
}

void ChannelRack::scrollBarMoved (juce::ScrollBar*, double start)
{
    followPause.begin();
    setStepScroll (static_cast<float> (start));
}

void ChannelRack::timerCallback()
{
    updateBeatShow();
    const float visible = getVisibleStepWidth();
    if (pull.has_value())
    {
        scrollWhilePulling();
        return;
    }

    const TransportState transport = context.engine.getTransportState();
    const Pattern pattern = context.getSelectedPattern();
    if (!transport.playing || transport.mode != PlayMode::Pattern || !pattern.isValid() || isMouseButtonDown (true))
        return;
    if (followPause.isActive())
        return;

    const auto toX = [this] (juce::int64 tick) { return static_cast<double> (tick) * grid.pixelsPerTick; };
    const juce::Range<juce::int64> loop = context.getPlayingRange (PlayMode::Pattern);
    const double x = toX (transport.tick % pattern.getLengthTicks());
    TimeGrid pixels;
    pixels.pixelsPerTick = 1.0;
    pixels.scrollTick = static_cast<double> (stepScroll);
    if (pixels.follow (context.followMode, x, visible,
                       static_cast<double> (getStepX (getNumSteps (pattern), stepWidth, getStepsPerGroup (context.project)) + kHandleSpace),
                       {toX (loop.getStart()), toX (loop.getEnd())}))
    {
        setStepScroll (static_cast<float> (pixels.scrollTick));
    }
}

void ChannelRack::addSongChannels (juce::PopupMenu& menu, const std::function<void (const Asset&)>& choose) const
{
    const Pattern pattern = context.getSelectedPattern();
    juce::PopupMenu others;
    for (const Channel& channel : context.project.getChannels())
    {
        if (!isInPattern (pattern, channel.getId()))
        {
            others.addItem (channel.getName(),
                            [choose, asset = Asset{Asset::Kind::Channel, channel.getId(), channel.getName()}] { choose (asset); });
        }
    }
    if (others.getNumItems() == 0)
        return;

    menu.addSubMenu (TRANS ("Already in this song"), others);
    menu.addSeparator();
}

void ChannelRack::showAddMenu()
{
    const juce::Component::SafePointer<ChannelRack> self (this);
    juce::PopupMenu menu;
    const std::function<void (const Asset&)> choose = [self] (const Asset& asset)
    {
        if (self != nullptr)
        {
            addAssetChannel (self->context, asset, self->context.beginEdit (TRANS ("Add channel")));
        }
    };
    addSongChannels (menu, choose);
    addInstrumentMenus (menu, choose);
    for (const BuiltinInfo& info : getBuiltins())
    {
        if (info.kind != ProcessorKind::Instrument || isHiddenInstrument (info))
            continue;

        menu.addItem (info.displayName, [choose, asset = Asset{Asset::Kind::Instrument, makeBuiltinProcessorType (info.typeId),
                                                               info.displayName}] { choose (asset); });
    }

    addPackMenu (menu, choose);
    addPluginMenu (menu, Asset::Kind::Instrument, choose);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton));
}
} // namespace syntra
