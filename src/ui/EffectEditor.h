#pragma once

#include "ui/AutomationTargets.h"
#include "ui/EffectDisplays.h"
#include "ui/Icons.h"
#include "ui/ProcessorView.h"
#include "ui/UserPresets.h"

namespace syntra
{
class EffectEditor final : public ProcessorView, private ParameterHost, private juce::Timer
{
public:
    EffectEditor (UiContext& context, int insert, int slot);
    ~EffectEditor() override;

    juce::String getTitle() const override;
    juce::Rectangle<int> getPreferredSize() override;
    juce::Rectangle<int> getSmallestSize() override;
    bool shows (const juce::String& processorType) const override { return builtinTypeIdFrom (processorType).isNotEmpty(); }

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override { return cursor.move (direction, mods); }
    bool enterPressed() override { return cursor.press(); }
    bool escapePressed() override { return cursor.goBack(); }
    void hideKeyCursor() override { cursor.hide(); }
    void stepKeyCursor (int offset) override { cursor.step (offset); }
    bool hasKeyCursor() const { return cursor.isActive(); }

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override { cursor.paint (g); }
    void resized() override;

    void refresh();
    void loadPreset (int index);
    int getShownPreset() const { return presetBox.getSelectedItemIndex(); }
    PresetMenu& getOwnPresets() { return ownPresets; }
    EffectDisplay* getDisplay() const { return display.get(); }
    juce::Component* findControl (const juce::String& parameterId) const { return controls.findControl (parameterId); }
    void setSidechainSource (int sourceInsert);
    int getSidechainSource() const;

private:
    BuiltinProcessor* getProcessor() const override;
    void beginChange (const juce::String& editName, bool continuesEdit) override;
    void commitChange() override;
    juce::String getTargetOwner() const override { return createSlotTarget (insertIndex, slotIndex); }
    void modelChanged() override;
    void timerCallback() override;

    Slot findSlot() const;
    void rebuild();
    void buildControls();
    void showSidechainSources();
    bool usesSidechain() const;
    bool isInUse (const MixerInsert& insert) const;
    bool isSidechainUsedElsewhere() const;
    void stepPreset (int offset);
    std::vector<KeyTarget> getKeyTargets();

    int insertIndex;
    int slotIndex;
    int eqBand = 0;
    bool built = false;
    juce::String typeId;
    juce::String stateBefore;
    juce::String shownTitle;
    LedButton power;
    juce::ComboBox presetBox;
    IconButton previousPreset;
    IconButton nextPreset;
    PresetMenu ownPresets;
    Knob mix;
    juce::Label mixLabel;
    std::unique_ptr<EffectDisplay> display;
    ParameterSections controls;
    juce::Label sidechainLabel;
    juce::ComboBox sidechainBox;
    std::vector<int> sidechainSources;
    KeyboardCursor cursor{*this, [this] { return getKeyTargets(); }};
};
} // namespace syntra
