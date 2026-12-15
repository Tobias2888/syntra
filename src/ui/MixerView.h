#pragma once

#include "ui/Controls.h"
#include "ui/PanGesture.h"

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

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    void showInsert (int index);

    juce::Viewport viewport;
    juce::Component stripContainer;
    std::unique_ptr<MixerStrip> master;
    std::vector<std::unique_ptr<MixerStrip>> strips;
    std::unique_ptr<SlotRack> slots;
    std::unique_ptr<PanGesture> pan;
};
} // namespace syntra
