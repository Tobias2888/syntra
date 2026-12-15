#pragma once

#include "ui/Controls.h"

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

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;

    juce::Viewport viewport;
    juce::Component stripContainer;
    std::unique_ptr<MixerStrip> master;
    std::vector<std::unique_ptr<MixerStrip>> strips;
    std::unique_ptr<SlotRack> slots;
};
} // namespace syntra
