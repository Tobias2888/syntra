#pragma once

#include "mcp/ToolRegistry.h"
#include "ui/BrowserPanel.h"
#include "ui/EffectWindows.h"
#include "ui/ExportView.h"
#include "ui/PackMaker.h"
#include "ui/Preferences.h"
#include "ui/SettingsView.h"
#include "ui/SongImport.h"
#include "ui/SongTabs.h"
#include "ui/Toolbar.h"
#include "ui/Workspace.h"

#include <map>

namespace syntra
{
class MainComponent final : public juce::Component, public mcp::UiBridge, private juce::MenuBarModel
{
public:
    static constexpr int kMenuHeight = 36;

    MainComponent (Project& project, EngineFacade& engine);
    ~MainComponent() override;

    struct FileActions
    {
        std::function<void()> newProject;
        std::function<void()> open;
        std::function<juce::StringArray()> getRecentSongs;
        std::function<void (const juce::File&)> openRecent;
        std::function<void()> save;
        std::function<void()> saveAs;
        std::function<void()> import;
        std::function<juce::String()> getSongName;
        std::function<void()> openDemo;
        std::function<void()> chooseCover;
        std::function<void()> closeSong;
        std::function<McpAccess()> findMcpAccess;
        std::function<void()> nextSong;
        std::function<void()> showAbout;
        std::function<void()> startGuide;
        std::function<void()> showLogs;
        std::function<void (const juce::MessageBoxOptions&, std::function<void (int)>)> showMessage;
    };

    FileActions fileActions;

    std::function<void (const Preferences&)> onPreferencesChanged;
    void setPreferences (const Preferences& newPreferences);
    void showSettings (SettingsView::Page page = SettingsView::Page::General);
    void showExport();
    PackMaker* showPackMaker (const juce::String& packId);
    void editSound (const SoundTarget& target);
    void importFile (const juce::File& file);
    void showImportResult (const ImportResult& result);

    std::function<void()> onActivated;
    void setSongTabs (SongTabs& tabs);
    void setFloatingHidden (bool shouldHide)
    {
        workspace.setFloatingHidden (shouldHide);
        effectWindows.setHidden (shouldHide);
    }
    struct Clipboard
    {
        juce::ValueTree channelNotes;
        juce::ValueTree notes;
        juce::ValueTree steps;
    };

    Clipboard getClipboard() const { return {context.noteClipboard, context.noteBlock, context.stepBlock}; }
    void setClipboard (const Clipboard& clipboard);
    void resume();
    void suspend();

    UiContext& getContext() { return context; }
    Toolbar& getToolbar() { return toolbar; }
    Workspace& getWorkspace() { return workspace; }
    const Preferences& getPreferences() const { return preferences; }
    juce::MenuBarComponent& getMenuBar() { return menuBar; }

    void setDialogOpen (bool isOpen)
    {
        workspace.setDialogOpen (isOpen);
        effectWindows.setDialogOpen (isOpen);
    }

    juce::Image screenshot (const juce::String& panel) override;
    void showPanel (const juce::String& panel) override;
    void selectPattern (const juce::String& patternId) override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    bool keyStateChanged (bool isKeyDown) override;
    bool restartPlayback (const juce::KeyPress& key);

private:
    std::unique_ptr<juce::Component> createNotesPanel();
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int itemId, int menuIndex) override;

    bool runCommand (EditCommand command);
    ModelView* getActiveView() const;
    bool handleNavigation (const juce::KeyPress& key);
    bool handleArrow (const juce::KeyPress& key);
    bool handleShortcut (const juce::KeyPress& key);
    void updatePanelButtons();
    void importSound (const juce::File& file);
    void undo (bool redo);
    void renameSelection();

    UiContext context;
    juce::MenuBarComponent menuBar;
    Toolbar toolbar;
    Workspace workspace;
    EffectWindows effectWindows;
    juce::Component::SafePointer<SongTabs> songTabs;
    juce::TooltipWindow tooltips;
    std::map<int, juce::String> heldKeys;
    bool restartHeld = false;
    Preferences preferences;
    ExportChoices exportChoices;
    juce::Component::SafePointer<juce::DialogWindow> settingsWindow;
    juce::Component::SafePointer<juce::DialogWindow> exportWindow;
    juce::Component::SafePointer<juce::DialogWindow> packWindow;
    juce::Component::SafePointer<juce::DialogWindow> soundWindow;
};
} // namespace syntra
