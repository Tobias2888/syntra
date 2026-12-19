#pragma once

#include "ui/PopupBox.h"
#include "ui/ThemeCard.h"
#include "ui/ThemeLibrary.h"

#include <functional>
#include <memory>
#include <vector>

namespace syntra
{
class ThemeSettings final : public juce::Component, private juce::ChangeListener
{
public:
    ThemeSettings (const juce::String& themeId, ThemeLibrary library);
    ~ThemeSettings() override;

    std::function<void (const juce::String&)> onChanged;
    std::function<void()> onHeightChanged;

    const juce::String& getThemeId() const { return themeId; }
    const ThemeLibrary& getLibrary() const { return library; }
    void choose (const juce::String& id);
    void createTheme();
    void renameTheme (const juce::String& name);
    void deleteTheme();
    void changeColour (ThemeColour id, juce::Colour colour);

    int getNeededHeight() const;
    void paint (juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

private:
    class ColourButton;

    static constexpr int kSaveDelayMs = 400;

    const ThemeLibrary::Entry& getEntry() const { return library.find (themeId); }
    void rebuildCards();
    void refresh();
    void edited (const Theme& theme);
    void saveEdits();
    void openPicker (ColourButton& button);
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    int getCardsHeight() const;

    ThemeLibrary library;
    juce::String themeId;
    std::vector<std::unique_ptr<ThemeCard>> cards;
    juce::TextButton newButton;
    juce::TextButton deleteButton;
    juce::TextEditor nameEditor;
    std::vector<std::unique_ptr<ColourButton>> colourButtons;
    ThemeColour pickedColour = themeBackground;
    bool hasUnsavedEdits = false;
    PopupBox picker;
    juce::TimedCallback saveTimer{[this] { saveEdits(); }};
};
} // namespace syntra
