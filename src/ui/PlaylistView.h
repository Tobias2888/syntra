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
    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool runCommand (EditCommand command) override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    bool stepPattern (int offset, bool move);

    juce::Viewport pickerViewport;
    std::unique_ptr<PatternPicker> picker;
    juce::TextButton addPatternButton;
    juce::ComboBox snapBox;
    std::unique_ptr<PlaylistCanvas> canvas;
    bool pickerActive = true;
};
} // namespace syntra
