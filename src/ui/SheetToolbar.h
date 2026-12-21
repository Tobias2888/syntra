#pragma once

#include "ui/Icons.h"
#include "ui/SheetCanvas.h"

namespace syntra
{
class SheetToolbar final : public juce::Component
{
public:
    explicit SheetToolbar (SheetCanvas& canvas);
    ~SheetToolbar() override;

    int getIdealHeight (int width) const;
    void refresh();

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    class SymbolButton;

    SymbolButton& addButton (juce::Path symbol, const juce::String& tooltip, std::function<void()> action);
    void addValueButtons();
    void addMarkButtons();
    void addGap();
    bool isWide (int width) const;

    SheetCanvas& canvas;
    IconButton writeButton;
    std::vector<std::unique_ptr<SymbolButton>> buttons;
    std::vector<int> gapsBefore;
    std::vector<std::pair<juce::int64, SymbolButton*>> valueButtons;
    std::vector<std::pair<int, SymbolButton*>> accidentalButtons;
    std::vector<SymbolButton*> voiceButtons;
    SymbolButton* dotButton = nullptr;
    SymbolButton* tripletButton = nullptr;
    SymbolButton* tieButton = nullptr;
    juce::ComboBox clefBox;
    juce::ComboBox keyBox;
    IconButton addBarButton;
    juce::TextButton smallerButton{"-"};
    juce::TextButton largerButton{"+"};
    IconButton fitButton;
};
} // namespace syntra
