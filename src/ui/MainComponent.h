#pragma once

#include "mcp/ToolRegistry.h"
#include "ui/BrowserPanel.h"
#include "ui/Preferences.h"
#include "ui/Toolbar.h"
#include "ui/Workspace.h"

#include <map>

namespace syntra
{
class MainComponent final : public juce::Component, public mcp::UiBridge, private juce::MenuBarModel
{
public:
    MainComponent (Project& project, EngineFacade& engine);
    ~MainComponent() override;

    struct FileActions
    {
        std::function<void()> newProject;
        std::function<void()> open;
        std::function<void()> save;
        std::function<void()> saveAs;
    };

    FileActions fileActions;

    std::function<void (const Preferences&)> onPreferencesChanged;
    void setPreferences (const Preferences& newPreferences);
    void showSettings();

    void setDialogOpen (bool isOpen) { workspace.setDialogOpen (isOpen); }

    juce::Image screenshot (const juce::String& panel) override;
    void showPanel (const juce::String& panel) override;
    void selectPattern (const juce::String& patternId) override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    bool keyStateChanged (bool isKeyDown) override;

private:
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int itemId, int menuIndex) override;

    bool runCommand (EditCommand command);
    bool handleArrow (const juce::KeyPress& key);
    bool handleShortcut (const juce::KeyPress& key);
    void updatePanelButtons();
    void undo (bool redo);
    void renameSelection();

    UiContext context;
    juce::MenuBarComponent menuBar;
    Toolbar toolbar;
    Workspace workspace;
    juce::TooltipWindow tooltips;
    std::map<int, juce::String> heldKeys;
    Preferences preferences;
    juce::Component::SafePointer<juce::DialogWindow> settingsWindow;
};
} // namespace syntra
