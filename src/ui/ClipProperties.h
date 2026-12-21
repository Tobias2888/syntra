#pragma once

#include "ui/ClipActions.h"
#include "ui/Controls.h"
#include "ui/PatternProperties.h"

namespace syntra
{
class ClipProperties final : public ModelView
{
public:
    ClipProperties (UiContext& context, const Clip& clip);
    ~ClipProperties() override;

    std::function<void()> onClose;

    ParameterSlider& getPitch() { return *pitch; }
    ParameterSlider& getLength() { return *length; }
    ParameterSlider& getVolume() { return *volume; }
    juce::ComboBox& getModes() { return modeBox; }
    juce::ComboBox& getMixerTracks() { return insertBox; }
    PatternHeader& getHeader() { return header; }
    juce::TextButton& getUniqueButton() { return uniqueButton; }

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    void showTimeMenu();
    juce::int64 getSoundTicks() const;
    juce::String getTitle() const;
    std::array<ParameterSlider*, 4> getKnobs() const;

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
    PatternHeader header;
    juce::TextButton uniqueButton;
    juce::TextButton editButton;
    juce::String description;
};
} // namespace syntra
