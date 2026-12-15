#pragma once

#include "ui/Controls.h"

namespace syntra
{
class PatternPicker;
class PlaylistCanvas;

class PlaylistView final : public ModelView
{
public:
    explicit PlaylistView (UiContext& context);
    ~PlaylistView() override;

    void renameSelectedPattern();

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;

    juce::Viewport pickerViewport;
    std::unique_ptr<PatternPicker> picker;
    juce::TextButton addPatternButton;
    juce::ComboBox snapBox;
    std::unique_ptr<PlaylistCanvas> canvas;
};
} // namespace syntra
