#include "ui/EffectEditor.h"

#include "fx/Effects.h"
#include "ui/EffectSpecs.h"
#include "ui/PluginLibrary.h"
#include "ui/ProcessorEdit.h"

namespace syntra
{
namespace
{
    constexpr int kHeaderHeight = 40;
    constexpr int kSidechainHeight = 34;
    constexpr int kMargin = 8;
    constexpr int kWidth = 560;
    constexpr int kEqWidth = 760;
    constexpr int kRefreshRate = 24;
    const juce::String kSidechain ("sidechain");
} // namespace

EffectEditor::EffectEditor (UiContext& c, int insert, int slot)
    : ProcessorView (c, {{}, insert, slot})
    , insertIndex (insert)
    , slotIndex (slot)
    , power (TRANS ("Effect on or off"), themeMeter)
    , previousPreset (Icon::Previous, TRANS ("Previous preset"))
    , nextPreset (Icon::Next, TRANS ("Next preset"))
    , ownPresets (c, *this,
                  {[this] { return findSlot().getProcessorType(); }, [this] { return getProcessorName (findSlot().getProcessorType()); },
                   [this] { return captureProcessor (context, place); },
                   [this] (const juce::XmlElement& preset)
                   {
                       applyProcessor (context, place, preset);
                       refresh();
                   },
                   [this] { return juce::Rectangle<int> (kMargin + 32, 6, 257, kHeaderHeight - 12); }, true})
    , mix (c, TRANS ("Effect mix"), {0.0, 1.0}, 1.0)
    , controls (c, *this)
{
    power.onPress = [this] (bool)
    {
        Slot target = findSlot();
        if (target.isValid())
        {
            target.setBypassed (!target.isBypassed(), context.beginEdit (TRANS ("Bypass effect")));
        }
    };
    presetBox.setWantsKeyboardFocus (false);
    presetBox.setTooltip (TRANS ("Ready-made settings. Pick one and change it to your taste"));
    presetBox.setTextWhenNothingSelected (TRANS ("Own settings"));
    presetBox.onChange = [this] { loadPreset (presetBox.getSelectedItemIndex()); };
    previousPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
    mix.textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (value * 100.0)) + "%"; };
    mix.onEdit = [this] (float value, juce::UndoManager* undo)
    {
        Slot target = findSlot();
        if (target.isValid())
        {
            target.setMix (value, undo);
        }
    };
    mixLabel.setText (TRANS ("Mix"), juce::dontSendNotification);
    mixLabel.setJustificationType (juce::Justification::centredRight);
    sidechainLabel.setText (TRANS ("Reacts to"), juce::dontSendNotification);
    sidechainBox.setWantsKeyboardFocus (false);
    sidechainBox.setTooltip (
        TRANS ("Choose another mixer track to turn this one down whenever the other one plays, for example the bass on every kick"));
    sidechainBox.onChange = [this]
    {
        const int index = sidechainBox.getSelectedItemIndex();
        if (juce::isPositiveAndBelow (index, static_cast<int> (sidechainSources.size())))
        {
            setSidechainSource (sidechainSources[static_cast<size_t> (index)]);
        }
    };
    for (juce::Label* label : {&mixLabel, &sidechainLabel})
    {
        label->setFont (juce::FontOptions (12.0f));
    }

    for (juce::Component* child : std::initializer_list<juce::Component*>{&power, &presetBox, &previousPreset, &nextPreset, &controls})
    {
        addAndMakeVisible (child);
    }
    for (juce::Component* child : std::initializer_list<juce::Component*>{&mix, &mixLabel, &sidechainLabel, &sidechainBox})
    {
        addChildComponent (child);
    }

    modelChanged();
    startTimerHz (kRefreshRate);
}

EffectEditor::~EffectEditor() { stopTimer(); }

Slot EffectEditor::findSlot() const
{
    const MixerInsert insert = context.project.getInsert (insertIndex);
    return insert.isValid() ? insert.getSlot (slotIndex) : Slot();
}

juce::String EffectEditor::getTitle() const
{
    const BuiltinInfo* info = findBuiltin (typeId);
    const MixerInsert insert = context.project.getInsert (insertIndex);
    return (info != nullptr ? info->displayName : TRANS ("Effect")) + (insert.isValid() ? " - " + insert.getName() : juce::String());
}

BuiltinProcessor* EffectEditor::getProcessor() const
{
    BuiltinProcessor* processor = dynamic_cast<BuiltinProcessor*> (context.engine.getSlotProcessor (insertIndex, slotIndex));
    return processor != nullptr && processor->getTypeId() == typeId ? processor : nullptr;
}

void EffectEditor::beginChange (const juce::String& editName, bool continuesEdit)
{
    BuiltinProcessor* processor = getProcessor();
    stateBefore = processor != nullptr ? encodeProcessorState (*processor) : juce::String();
    if (!continuesEdit)
    {
        context.beginEdit (editName);
    }
}

void EffectEditor::commitChange()
{
    BuiltinProcessor* processor = getProcessor();
    const juce::String before = std::exchange (stateBefore, {});
    if (processor != nullptr && before.isNotEmpty())
    {
        changeProcessorState (context, ProcessorPlace{{}, insertIndex, slotIndex}, before, encodeProcessorState (*processor),
                              context.continueEdit());
    }
}

void EffectEditor::modelChanged()
{
    const Slot slot = findSlot();
    if (!slot.isValid() || !shows (slot.getProcessorType()))
    {
        juce::NullCheckedInvocation::invoke (onRemoved);
        return;
    }

    const juce::String newType = builtinTypeIdFrom (slot.getProcessorType());
    if (newType != typeId)
    {
        typeId = newType;
        rebuild();
    }
    if (std::exchange (shownTitle, getTitle()) != getTitle())
    {
        juce::NullCheckedInvocation::invoke (onTitleChanged);
    }
    power.setToggleState (!slot.isBypassed(), juce::dontSendNotification);
    mix.showValue (slot.getMix());
    showSidechainSources();
    repaint();
}

void EffectEditor::rebuild()
{
    cursor.hide();
    eqBand = 0;
    controls.clear();
    display = createEffectDisplay (typeId, context, *this);
    if (display != nullptr)
    {
        display->onHandleSelected = [this] (int index)
        {
            if (typeId == fx::ParametricEq::kTypeId)
            {
                eqBand = index;
                buildControls();
                resized();
            }
        };
        addAndMakeVisible (*display);
    }

    presetBox.clear (juce::dontSendNotification);
    int id = 1;
    for (const EffectPreset& preset : getEffectPresets (typeId))
    {
        presetBox.addItem (juce::translate (preset.name), id++);
    }
    for (juce::Component* child : std::initializer_list<juce::Component*>{&presetBox, &previousPreset, &nextPreset})
    {
        child->setVisible (id > 1);
    }

    buildControls();
    refresh();
    resized();
    juce::NullCheckedInvocation::invoke (onSizeNeeded);
}

void EffectEditor::buildControls()
{
    BuiltinProcessor* processor = getProcessor();
    built = processor != nullptr;
    if (processor == nullptr)
        return;

    const std::vector<SectionSpec> specs = getEffectSections (typeId, eqBand);
    controls.build (*processor, specs.empty() ? createGenericSections (*processor) : specs);
    const juce::AudioProcessorValueTreeState& parameters = processor->getParameterState();
    const bool hasOwnMix = parameters.getParameter ("mix") != nullptr || parameters.getParameter ("wet") != nullptr;
    mix.setVisible (!hasOwnMix);
    mixLabel.setVisible (!hasOwnMix);
    sidechainBox.setVisible (usesSidechain());
    sidechainLabel.setVisible (usesSidechain());
}

void EffectEditor::timerCallback()
{
    if (!isShowing())
        return;
    if (!built && getProcessor() != nullptr)
    {
        rebuild();
        showSidechainSources();
    }

    refresh();
}

void EffectEditor::refresh()
{
    BuiltinProcessor* processor = getProcessor();
    if (processor == nullptr)
        return;

    controls.refresh();
    if (display != nullptr)
    {
        display->refresh();
    }
    if (presetBox.isVisible() && !presetBox.isPopupActive())
    {
        presetBox.setSelectedItemIndex (findMatchingPreset (*processor, getEffectPresets (typeId)), juce::dontSendNotification);
    }
}

void EffectEditor::loadPreset (int index)
{
    BuiltinProcessor* processor = getProcessor();
    const std::vector<EffectPreset>& presets = getEffectPresets (typeId);
    if (processor == nullptr || !juce::isPositiveAndBelow (index, static_cast<int> (presets.size())))
        return;

    beginChange (TRANS ("Load preset"), false);
    applyEffectPreset (*processor, presets[static_cast<size_t> (index)]);
    commitChange();
    refresh();
}

void EffectEditor::stepPreset (int offset)
{
    const int count = presetBox.getNumItems();
    const int current = presetBox.getSelectedItemIndex();
    loadPreset (current < 0 ? 0 : (current + offset + count) % count);
}

bool EffectEditor::usesSidechain() const
{
    BuiltinProcessor* processor = getProcessor();
    return processor != nullptr && processor->getParameterState().getParameter (kSidechain) != nullptr;
}

int EffectEditor::getSidechainSource() const
{
    BuiltinProcessor* processor = getProcessor();
    if (processor == nullptr || getPlainValue (*processor, kSidechain) < 0.5f)
        return -1;

    for (const MixerInsert& insert : context.project.getInserts())
    {
        for (const Route& route : insert.getRoutes())
        {
            if (route.isSidechain() && route.getTargetInsert() == insertIndex)
                return insert.getIndex();
        }
    }

    return -1;
}

bool EffectEditor::isSidechainUsedElsewhere() const
{
    for (int i = 0; i < MixerInsert::kNumSlots; ++i)
    {
        BuiltinProcessor* other = i != slotIndex && context.project.getInsert (insertIndex).getSlot (i).isValid()
                                      ? dynamic_cast<BuiltinProcessor*> (context.engine.getSlotProcessor (insertIndex, i))
                                      : nullptr;
        if (other != nullptr && getPlainValue (*other, kSidechain) > 0.5f)
            return true;
    }

    return false;
}

void EffectEditor::setSidechainSource (int sourceInsert)
{
    BuiltinProcessor* processor = getProcessor();
    if (processor == nullptr || sourceInsert == getSidechainSource())
        return;

    beginChange (TRANS ("Change sidechain"), false);
    if (sourceInsert >= 0 || !isSidechainUsedElsewhere())
    {
        for (MixerInsert& insert : context.project.getInserts())
        {
            for (const Route& route : insert.getRoutes())
            {
                if (route.isSidechain() && route.getTargetInsert() == insertIndex)
                {
                    insert.removeRoute (route, context.continueEdit());
                }
            }
        }
    }
    if (sourceInsert >= 0)
    {
        context.project.getInsert (sourceInsert).addRoute (insertIndex, 0.8f, true, context.continueEdit());
    }
    setPlainValue (*processor, kSidechain, sourceInsert >= 0 ? 1.0f : 0.0f);
    commitChange();
}

bool EffectEditor::isInUse (const MixerInsert& insert) const
{
    for (const Channel& channel : context.project.getChannels())
    {
        if (channel.getMixerInsert() == insert.getIndex())
            return true;
    }
    for (int i = 0; i < MixerInsert::kNumSlots; ++i)
    {
        if (insert.getSlot (i).isValid())
            return true;
    }

    return false;
}

void EffectEditor::showSidechainSources()
{
    if (!usesSidechain())
        return;

    const int source = getSidechainSource();
    sidechainSources.assign (1, -1);
    juce::StringArray names{TRANS ("This track itself")};
    for (const MixerInsert& insert : context.project.getInserts())
    {
        const bool selectable = insert.getIndex() > 0 && insert.getIndex() != insertIndex;
        if (selectable && (isInUse (insert) || insert.getIndex() == source))
        {
            sidechainSources.push_back (insert.getIndex());
            names.add (insert.getName());
        }
    }

    const std::vector<int>::const_iterator found = std::find (sidechainSources.begin(), sidechainSources.end(), source);
    sidechainBox.clear (juce::dontSendNotification);
    sidechainBox.addItemList (names, 1);
    sidechainBox.setSelectedItemIndex (static_cast<int> (found - sidechainSources.begin()), juce::dontSendNotification);
}

std::vector<KeyTarget> EffectEditor::getKeyTargets()
{
    std::vector<KeyTarget> targets;
    targets.push_back (makeKeyTarget (*this, power));
    if (presetBox.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, previousPreset));
        targets.push_back (makeKeyTarget (*this, presetBox));
        targets.push_back (makeKeyTarget (*this, nextPreset));
    }
    targets.push_back (makeKeyTarget (*this, ownPresets.getButton()));
    if (mix.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, mix));
    }
    if (display != nullptr)
    {
        display->addKeyTargets (*this, targets);
    }
    controls.addKeyTargets (*this, targets);
    if (sidechainBox.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, sidechainBox));
    }

    return targets;
}

juce::Rectangle<int> EffectEditor::getPreferredSize()
{
    const int width = typeId == fx::ParametricEq::kTypeId ? kEqWidth : kWidth;
    const int displayHeight = display != nullptr ? display->getPreferredHeight() + kMargin : 0;
    const int sidechainHeight = sidechainBox.isVisible() ? kSidechainHeight : 0;
    return {width, kHeaderHeight + displayHeight + controls.arrange (width - kMargin * 2) + sidechainHeight + kMargin};
}

juce::Rectangle<int> EffectEditor::getSmallestSize()
{
    const juce::Rectangle<int> size = getPreferredSize();
    return {size.getWidth() * 2 / 3, size.getHeight() * 2 / 3};
}

void EffectEditor::paint (juce::Graphics& g) { g.fillAll (findColour (themePanel)); }

void EffectEditor::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin, 0).withTrimmedBottom (kMargin);
    juce::Rectangle<int> header = area.removeFromTop (kHeaderHeight);
    power.setBounds (header.removeFromLeft (24).withSizeKeepingCentre (20, 20));
    header.removeFromLeft (8);
    previousPreset.setBounds (header.removeFromLeft (24).withSizeKeepingCentre (24, 26));
    header.removeFromLeft (3);
    presetBox.setBounds (header.removeFromLeft (200).withSizeKeepingCentre (200, 26));
    header.removeFromLeft (3);
    nextPreset.setBounds (header.removeFromLeft (24).withSizeKeepingCentre (24, 26));
    header.removeFromLeft (6);
    ownPresets.getButton().setBounds (header.removeFromLeft (24).withSizeKeepingCentre (24, 26));
    mix.setBounds (header.removeFromRight (34).withSizeKeepingCentre (34, 34));
    mixLabel.setBounds (header.removeFromRight (60));

    if (sidechainBox.isVisible())
    {
        juce::Rectangle<int> row = area.removeFromBottom (kSidechainHeight).withTrimmedTop (6);
        sidechainLabel.setBounds (row.removeFromLeft (90));
        sidechainBox.setBounds (row.removeFromLeft (220));
    }

    const int controlHeight = controls.arrange (area.getWidth());
    controls.setTopLeftPosition (area.getX(), area.getBottom() - controlHeight);
    if (display != nullptr)
    {
        display->setBounds (area.withTrimmedBottom (controlHeight + kMargin));
    }
}
} // namespace syntra
