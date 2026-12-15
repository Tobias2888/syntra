#pragma once

#include "ui/Controls.h"
#include "ui/Icons.h"
#include "ui/PopupBox.h"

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
    void toggleStretch();
    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool runCommand (EditCommand command) override;
    bool enterPressed() override;
    bool escapePressed() override;
    void hideKeyCursor() override;

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    void valuesChanged() override;
    bool showsValue (const juce::ValueTree& tree, const juce::Identifier& property) const override;
    bool stepPattern (int offset, bool move);

    juce::Viewport pickerViewport;
    std::unique_ptr<PatternPicker> picker;
    juce::TextButton addPatternButton;
    juce::ComboBox snapBox;
    juce::TextButton stretchButton;
    IconButton stretchArrow;
    PopupBox stretchBox;
    std::unique_ptr<PlaylistCanvas> canvas;
    bool pickerKeys = false;
    bool pickerActive = true;
};
} // namespace syntra
