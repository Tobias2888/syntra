#pragma once

#include "ui/KeyboardCursor.h"
#include "ui/PanGesture.h"

#include "ui/ToggleSweep.h"

namespace syntra
{
class MixerStrip;
class SlotRack;

class MixerView final : public ModelView
{
public:
    explicit MixerView (UiContext& context);
    ~MixerView() override;

    void renameSelectedInsert();
    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool enterPressed() override;
    bool runCommand (EditCommand command) override { return command == EditCommand::Delete && controls.removeItem(); }
    bool escapePressed() override { return controls.goBack(); }
    void hideKeyCursor() override { controls.hide(); }

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override { controls.paint (g); }
    void resized() override;

private:
    void modelChanged() override;
    bool showsNotes() const override { return false; }
    void valuesChanged() override;
    void automationMoved() override;
    bool showsValue (const juce::ValueTree& tree, const juce::Identifier& property) const override;
    void showInsert (int index);
    MixerStrip* findStrip (int index) const;
    std::vector<KeyTarget> getKeyTargets();

    juce::Viewport viewport;
    juce::Component stripContainer;
    std::unique_ptr<MixerStrip> master;
    std::vector<std::unique_ptr<MixerStrip>> strips;
    std::unique_ptr<SlotRack> slots;
    std::unique_ptr<PanGesture> pan;
    ToggleSweep sweep{*this, ToggleSweep::Direction::Horizontal};
    KeyboardCursor controls{*this, [this] { return getKeyTargets(); }};
};
} // namespace syntra
