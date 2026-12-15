#pragma once

#include "ui/ClipActions.h"
#include "ui/Controls.h"

namespace syntra
{
class ClipProperties final : public ModelView
{
public:
    ClipProperties (UiContext& context, const Clip& clip);
    ~ClipProperties() override;

    std::function<void()> onClipRemoved;

    ParameterSlider& getPitch() { return *pitch; }
    ParameterSlider& getLength() { return *length; }
    ParameterSlider& getVolume() { return *volume; }
    juce::ComboBox& getModes() { return modeBox; }
    juce::ComboBox& getMixerTracks() { return insertBox; }

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    void showTimeMenu();
    juce::int64 getSoundTicks() const;
    juce::String getTitle() const;
    std::vector<ParameterSlider*> getKnobs() const;

    Clip clip;
    bool isPattern;
    double seconds;
    ClipSpeed speed;
    std::unique_ptr<ParameterSlider> pitch;
    std::unique_ptr<ParameterSlider> length;
    std::unique_ptr<ParameterSlider> time;
    std::unique_ptr<ParameterSlider> volume;
    juce::ComboBox modeBox;
    juce::ComboBox insertBox;
    juce::String description;
};
} // namespace syntra
