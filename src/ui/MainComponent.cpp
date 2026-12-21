#include "ui/MainComponent.h"

#include "instruments/MovedSounds.h"
#include "ui/Assets.h"
#include "ui/AutomationTargets.h"
#include "ui/ChannelRack.h"
#include "ui/CoverImage.h"
#include "ui/InstrumentPanel.h"
#include "ui/InstrumentSounds.h"
#include "ui/MixerView.h"
#include "ui/NameText.h"
#include "ui/NotesPanel.h"
#include "ui/ObjectActions.h"
#include "ui/PianoRoll.h"
#include "ui/PlaylistView.h"
#include "ui/ProjectLibrary.h"
#include "ui/SettingsView.h"
#include "ui/Shortcuts.h"
#include "ui/SoundEditor.h"

namespace syntra
{
namespace
{
    constexpr int kToolbarHeight = 52;
    const juce::String kPianoKeys = "awsedftgzhujk";

    enum MenuItem
    {
        menuNew = 1,
        menuOpen,
        menuSave,
        menuSaveAs,
        menuImport,
        menuExport,
        menuPacks,
        menuDemo,
        menuChooseCover,
        menuRemoveCover,
        menuCloseSong,
        menuQuit,
        menuUndo,
        menuRedo,
        menuRename,
        menuCut,
        menuCopy,
        menuPaste,
        menuDuplicate,
        menuSelectAll,
        menuDeselectAll,
        menuDelete,
        menuBrowser,
        menuPlaylist,
        menuChannelRack,
        menuPianoRoll,
        menuConvert,
        menuMixer,
        menuInstrument,
        menuResetLayout,
        menuSettings,
        menuGuide,
        menuLogs,
        menuAbout
    };

    constexpr std::array<std::pair<const char*, PanelId>, 6> kPanelNames{{{"browser", PanelId::Browser},
                                                                          {"instrument", PanelId::Instrument},
                                                                          {"channel_rack", PanelId::ChannelRack},
                                                                          {"piano_roll", PanelId::PianoRoll},
                                                                          {"playlist", PanelId::Playlist},
                                                                          {"mixer", PanelId::Mixer}}};

    std::optional<PanelId> findPanelId (const juce::String& name)
    {
        for (const std::pair<const char*, PanelId>& entry : kPanelNames)
        {
            if (name == entry.first)
                return entry.second;
        }

        return std::nullopt;
    }

    bool isLetter (const juce::KeyPress& key, int letter)
    {
        return juce::CharacterFunctions::toUpperCase (static_cast<juce::juce_wchar> (key.getKeyCode())) ==
               static_cast<juce::juce_wchar> (letter);
    }

    int getNoteForKey (int keyCode)
    {
        const juce::juce_wchar character = juce::CharacterFunctions::toLowerCase (static_cast<juce::juce_wchar> (keyCode));
        const int index = kPianoKeys.indexOfChar (character == 'y' ? 'z' : character);
        return index < 0 ? -1 : 60 + index;
    }
} // namespace

MainComponent::MainComponent (Project& project, EngineFacade& engine)
    : context (project, engine)
    , menuBar (this)
    , toolbar (context)
    , workspace (context)
    , effectWindows (context, *this)
    , tooltips (this, 600)
{
    setOpaque (true);
    workspace.addPanel (PanelId::Browser, TRANS ("Browser"), Icon::Browser, std::make_unique<BrowserPanel> (context));
    workspace.addPanel (PanelId::ChannelRack, TRANS ("Channel rack"), Icon::ChannelRack, std::make_unique<ChannelRack> (context));
    workspace.addPanel (PanelId::PianoRoll, NotesPanel::getTitle (context.getSelectedPattern()), Icon::PianoRoll, createNotesPanel());
    workspace.addPanel (PanelId::Mixer, TRANS ("Mixer"), Icon::Mixer, std::make_unique<MixerView> (context));
    workspace.addPanel (PanelId::Instrument, TRANS ("Instrument"), Icon::Instrument, std::make_unique<InstrumentPanel> (context));
    workspace.addPanel (PanelId::Playlist, TRANS ("Playlist"), Icon::Playlist, std::make_unique<PlaylistView> (context));
    workspace.onAddMenuItems = [this] (PanelId id, juce::PopupMenu& menu)
    {
        const Pattern pattern = context.getSelectedPattern();
        if (id == PanelId::PianoRoll && pattern.isValid())
        {
            menu.addItem (getConversionName (pattern), [this, patternId = pattern.getId()] { askToConvertPattern (context, patternId); });
            menu.addSeparator();
        }
    };
    workspace.restoreLayout();
    workspace.onKeyPressed = [this] (const juce::KeyPress& key) { return keyPressed (key); };
    workspace.onKeyStateChanged = [this] (bool isKeyDown) { return keyStateChanged (isKeyDown); };
    context.showMessage = [this] (const juce::MessageBoxOptions& options, std::function<void (int)> onResult)
    { juce::NullCheckedInvocation::invoke (fileActions.showMessage, options, std::move (onResult)); };
    workspace.onPanelPressed = [this] { juce::NullCheckedInvocation::invoke (onActivated); };
    workspace.onLayoutChanged = [this] { updatePanelButtons(); };
    effectWindows.onKeyPressed = [this] (const juce::KeyPress& key) { return keyPressed (key); };
    effectWindows.onKeyStateChanged = [this] (bool isKeyDown) { return keyStateChanged (isKeyDown); };
    context.openEffect = [this] (int insert, int slot) { effectWindows.open ({{}, insert, slot}); };
    context.openInstrument = [this] (const juce::String& channelId) { effectWindows.open ({channelId}); };
    context.showPackMaker = [this] (const juce::String& packId) { showPackMaker (packId); };
    context.editSound = [this] (const SoundTarget& target) { editSound (target); };
    context.showPluginSettings = [this] { showSettings (SettingsView::Page::Plugins); };
    context.findRecordingFolder = [this] { return preferences.getActiveProjectFolder().getChildFile (kRecordingsFolder); };
    context.showAudioSettings = [this] { showSettings (SettingsView::Page::Audio); };
    context.showAutomation = [this] (const juce::String& automationId)
    {
        workspace.showPanel (PanelId::Playlist);
        PlaylistView* playlist = dynamic_cast<PlaylistView*> (workspace.getContent (PanelId::Playlist));
        if (playlist != nullptr)
        {
            playlist->showAutomation (automationId);
        }
    };
    context.showPanel = [this] (PanelId id) { workspace.showPanel (id); };
    toolbar.onTogglePanel = [this] (PanelId id) { workspace.togglePanel (id); };

    for (juce::Component* child : std::initializer_list<juce::Component*>{&menuBar, &toolbar, &workspace})
    {
        addAndMakeVisible (child);
    }

    updatePanelButtons();
    setWantsKeyboardFocus (true);
    setSize (1600, 920);
    mcp::setUiBridge (this);
}

MainComponent::~MainComponent()
{
    packWindow.deleteAndZero();
    soundWindow.deleteAndZero();
    exportWindow.deleteAndZero();
    settingsWindow.deleteAndZero();
    if (mcp::getUiBridge() == this)
    {
        mcp::setUiBridge (nullptr);
    }
    menuBar.setModel (nullptr);
}

juce::Image MainComponent::screenshot (const juce::String& panel)
{
    juce::Component* target = panel == "main" ? this : nullptr;
    const std::optional<PanelId> id = findPanelId (panel);
    if (id.has_value())
    {
        target = workspace.getContent (*id);
    }
    if (target == nullptr || target->getLocalBounds().isEmpty())
        return {};

    return target->createComponentSnapshot (target->getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
}

void MainComponent::showPanel (const juce::String& panel)
{
    const std::optional<PanelId> id = findPanelId (panel);
    if (id.has_value())
    {
        workspace.showPanel (*id);
    }
}

void MainComponent::selectPattern (const juce::String& patternId) { context.selectPattern (patternId); }

void MainComponent::paint (juce::Graphics& g) { g.fillAll (findColour (themeBackground)); }

void MainComponent::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    menuBar.setBounds (area.removeFromTop (kMenuHeight));
    if (songTabs != nullptr && songTabs->getParentComponent() == this)
    {
        songTabs->setBounds (area.removeFromTop (SongTabs::kHeight));
    }
    toolbar.setBounds (area.removeFromTop (kToolbarHeight));
    workspace.setBounds (area);
}

void MainComponent::setSongTabs (SongTabs& tabs)
{
    songTabs = &tabs;
    addAndMakeVisible (tabs);
    resized();
}

void MainComponent::setClipboard (const Clipboard& clipboard)
{
    context.noteClipboard = clipboard.channelNotes;
    context.noteBlock = clipboard.notes;
    context.stepBlock = clipboard.steps;
}

void MainComponent::resume() { mcp::setUiBridge (this); }

void MainComponent::suspend()
{
    packWindow.deleteAndZero();
    soundWindow.deleteAndZero();
    settingsWindow.deleteAndZero();
    for (const std::pair<const int, juce::String>& held : heldKeys)
    {
        context.performNote (held.second, getNoteForKey (held.first), 0.0f, false);
    }
    heldKeys.clear();
    context.stopSound();
    if (context.recording.isArmed())
    {
        context.toggleRecording();
    }
    context.stop();
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    juce::NullCheckedInvocation::invoke (onActivated);
    if (handleNavigation (key))
        return true;

    ModelView* view = getActiveView();
    if ((view != nullptr && view->shortcutPressed (key)) || handleShortcut (key))
        return true;

    if (handleArrow (key))
        return true;

    const int note = getNoteForKey (key.getKeyCode());
    const Channel channel = context.getSelectedChannel();
    if (note < 0 || key.getModifiers().isAnyModifierKeyDown() || !channel.isValid())
        return false;

    if (heldKeys.emplace (key.getKeyCode(), channel.getId()).second)
    {
        context.performNote (channel.getId(), note, 0.8f, true);
    }

    return true;
}

bool MainComponent::keyStateChanged (bool)
{
    restartHeld = restartHeld && (juce::KeyPress::isKeyCurrentlyDown ('r') || juce::KeyPress::isKeyCurrentlyDown ('R'));
    for (auto held = heldKeys.begin(); held != heldKeys.end();)
    {
        if (juce::KeyPress::isKeyCurrentlyDown (held->first))
        {
            ++held;
            continue;
        }

        context.performNote (held->second, getNoteForKey (held->first), 0.0f, false);
        held = heldKeys.erase (held);
    }

    return false;
}

ModelView* MainComponent::getActiveView() const
{
    const PanelId active = workspace.getActivePanel();
    return workspace.isPanelOpen (active) ? dynamic_cast<ModelView*> (workspace.getContent (active)) : nullptr;
}

bool MainComponent::handleNavigation (const juce::KeyPress& key)
{
    const juce::ModifierKeys mods = key.getModifiers();
    if (key.isKeyCode (juce::KeyPress::tabKey) && !mods.isCommandDown() && !mods.isAltDown())
    {
        workspace.stepChoice (mods.isShiftDown() ? -1 : 1);
        return true;
    }

    const bool enter = key == juce::KeyPress::returnKey;
    const bool escape = key == juce::KeyPress::escapeKey;
    if (!enter && !escape)
        return false;
    if (workspace.isChoosing())
    {
        workspace.finishChoosing (enter);
        return true;
    }

    if (escape && context.isSoundStarted())
    {
        context.stopSound();
        return true;
    }

    ModelView* view = getActiveView();
    return view != nullptr && (enter ? view->enterPressed() : view->escapePressed());
}

bool MainComponent::runCommand (EditCommand command)
{
    ModelView* view = getActiveView();
    return view != nullptr && view->runCommand (command);
}

bool MainComponent::handleArrow (const juce::KeyPress& key)
{
    const std::array<std::pair<int, juce::Point<int>>, 4> arrows{{{juce::KeyPress::leftKey, {-1, 0}},
                                                                  {juce::KeyPress::rightKey, {1, 0}},
                                                                  {juce::KeyPress::upKey, {0, -1}},
                                                                  {juce::KeyPress::downKey, {0, 1}}}};
    ModelView* view = getActiveView();
    for (const std::pair<int, juce::Point<int>>& arrow : arrows)
    {
        if (workspace.isChoosing() && key.isKeyCode (arrow.first))
        {
            workspace.moveChoice (arrow.second);
            return true;
        }
        if (view != nullptr && key.isKeyCode (arrow.first))
            return view->arrowPressed (arrow.second, key.getModifiers());
    }

    return false;
}

bool MainComponent::restartPlayback (const juce::KeyPress& key)
{
    const bool repeats = std::exchange (restartHeld, true) && juce::KeyPress::isKeyCurrentlyDown (key.getKeyCode());
    return repeats || context.restart();
}

bool MainComponent::handleShortcut (const juce::KeyPress& key)
{
    const juce::ModifierKeys mods = key.getModifiers();
    if (key.isKeyCode (juce::KeyPress::spaceKey) && !mods.isShiftDown() && !mods.isAltDown())
    {
        if (preferences.spacePauses != mods.isCommandDown())
        {
            context.togglePause();
        }
        else
        {
            context.togglePlay();
        }
        return true;
    }
    if (mods.isShiftDown() && !mods.isCommandDown() && !mods.isAltDown() && isLetter (key, 'R'))
        return restartPlayback (key);
    if (isShortcut (key, Shortcut::Record))
    {
        context.toggleRecording();
        return true;
    }
    if (isShortcut (key, Shortcut::Metronome))
    {
        context.recording.toggleMetronome();
        return true;
    }
    if (mods.isCommandDown() && isLetter (key, 'L'))
    {
        toolbar.togglePlayMode();
        return true;
    }
    ModelView* activeView = getActiveView();
    if (activeView != nullptr && activeView->handleToolKey (key))
        return true;
    if (mods.isAltDown() && isLetter (key, 'S'))
    {
        PianoRoll* pianoRoll = static_cast<NotesPanel*> (workspace.getContent (PanelId::PianoRoll))->getPianoRoll();
        if (pianoRoll != nullptr)
        {
            pianoRoll->toggleSlideMode();
        }
        return true;
    }
    if (mods.isShiftDown() && !mods.isCommandDown() && !mods.isAltDown() && isLetter (key, 'M'))
    {
        static_cast<PlaylistView*> (workspace.getContent (PanelId::Playlist))->toggleStretch();
        return true;
    }
    const bool isPlus = key.isKeyCode (juce::KeyPress::numberPadAdd) || key.getTextCharacter() == '+';
    const bool isMinus = key.isKeyCode (juce::KeyPress::numberPadSubtract) || key.getTextCharacter() == '-';
    if ((isPlus || isMinus) && !mods.isCommandDown() && !mods.isAltDown())
    {
        toolbar.stepPattern (isPlus ? 1 : -1);
        return true;
    }
    if (key == juce::KeyPress::escapeKey && workspace.exitFullscreen())
        return true;
    if (key == juce::KeyPress::F2Key)
    {
        renameSelection();
        return true;
    }
    const std::array<std::pair<int, const std::function<void()>*>, 4> fileKeys{
        {{'N', &fileActions.newProject},
         {'O', &fileActions.open},
         {'I', &fileActions.import},
         {'S', mods.isShiftDown() ? &fileActions.saveAs : &fileActions.save}}};
    for (const std::pair<int, const std::function<void()>*>& entry : fileKeys)
    {
        if (mods.isCommandDown() && isLetter (key, entry.first))
        {
            juce::NullCheckedInvocation::invoke (*entry.second);
            return true;
        }
    }
    if (mods.isCommandDown() && isLetter (key, 'E'))
    {
        showExport();
        return true;
    }
    if (mods.isCommandDown() && isLetter (key, 'W'))
    {
        juce::NullCheckedInvocation::invoke (fileActions.closeSong);
        return true;
    }
    if (mods.isCommandDown() && key.isKeyCode (juce::KeyPress::tabKey))
    {
        juce::NullCheckedInvocation::invoke (fileActions.nextSong);
        return true;
    }
    if (mods.isCommandDown() && isLetter (key, ','))
    {
        showSettings();
        return true;
    }
    if (mods.isCommandDown() && isLetter (key, 'Z'))
    {
        undo (mods.isShiftDown());
        return true;
    }
    if (mods.isCommandDown() && isLetter (key, 'Y'))
    {
        undo (true);
        return true;
    }
    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && runCommand (EditCommand::Delete))
        return true;
    if (isShortcut (key, Shortcut::Duplicate))
        return runCommand (EditCommand::Duplicate);
    if (mods.isCommandDown() && mods.isShiftDown() && !mods.isAltDown() && isLetter (key, 'A'))
        return runCommand (EditCommand::DeselectAll);
    const std::array<std::pair<int, EditCommand>, 4> editKeys{
        {{'X', EditCommand::Cut}, {'C', EditCommand::Copy}, {'V', EditCommand::Paste}, {'A', EditCommand::SelectAll}}};
    for (const std::pair<int, EditCommand>& entry : editKeys)
    {
        if (mods.isCommandDown() && !mods.isShiftDown() && !mods.isAltDown() && isLetter (key, entry.first))
            return runCommand (entry.second);
    }

    const std::array<std::pair<Shortcut, PanelId>, 6> panelKeys{{{Shortcut::ShowBrowser, PanelId::Browser},
                                                                 {Shortcut::ShowInstrument, PanelId::Instrument},
                                                                 {Shortcut::ShowPlaylist, PanelId::Playlist},
                                                                 {Shortcut::ShowChannelRack, PanelId::ChannelRack},
                                                                 {Shortcut::ShowPianoRoll, PanelId::PianoRoll},
                                                                 {Shortcut::ShowMixer, PanelId::Mixer}}};
    for (const std::pair<Shortcut, PanelId>& entry : panelKeys)
    {
        if (isShortcut (key, entry.first))
        {
            workspace.togglePanel (entry.second);
            return true;
        }
    }

    return false;
}

juce::StringArray MainComponent::getMenuBarNames() { return {TRANS ("File"), TRANS ("Edit"), TRANS ("View"), TRANS ("Help")}; }

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu menu;
    if (index == 0)
    {
        menu.addItem (createMenuItem (TRANS ("New"), "Ctrl+N").setID (menuNew).setEnabled (fileActions.newProject != nullptr));
        menu.addItem (createMenuItem (TRANS ("Open..."), "Ctrl+O").setID (menuOpen).setEnabled (fileActions.open != nullptr));
        const juce::StringArray recents = fileActions.getRecentSongs != nullptr ? fileActions.getRecentSongs() : juce::StringArray();
        menu.addSubMenu (TRANS ("Open recent"), createRecentMenu (recents, fileActions.openRecent), !recents.isEmpty());
        menu.addItem (menuDemo, TRANS ("Open demo project"), fileActions.openDemo != nullptr);
        menu.addSeparator();
        menu.addItem (createMenuItem (TRANS ("Save"), "Ctrl+S").setID (menuSave).setEnabled (fileActions.save != nullptr));
        menu.addItem (menuSaveAs, TRANS ("Save as..."), fileActions.saveAs != nullptr);
        menu.addSeparator();
        menu.addItem (createMenuItem (TRANS ("Import..."), "Ctrl+I").setID (menuImport).setEnabled (fileActions.import != nullptr));
        menu.addItem (createMenuItem (TRANS ("Export..."), "Ctrl+E").setID (menuExport));
        menu.addItem (menuPacks, TRANS ("Pack maker..."));
        menu.addSeparator();
        menu.addItem (menuChooseCover, TRANS ("Choose cover image..."), fileActions.chooseCover != nullptr);
        menu.addItem (menuRemoveCover, TRANS ("Remove cover image"), hasCover (context.project));
        menu.addSeparator();
        menu.addItem (createMenuItem (TRANS ("Close song"), "Ctrl+W").setID (menuCloseSong).setEnabled (fileActions.closeSong != nullptr));
        menu.addItem (menuQuit, TRANS ("Quit"));
    }
    if (index == 1)
    {
        juce::UndoManager& undoManager = context.project.getUndoManager();
        menu.addItem (menuUndo, (TRANS ("Undo") + " " + undoManager.getUndoDescription()).trim(), undoManager.canUndo());
        menu.addItem (menuRedo, (TRANS ("Redo") + " " + undoManager.getRedoDescription()).trim(), undoManager.canRedo());
        menu.addSeparator();
        menu.addItem (createMenuItem (TRANS ("Cut"), "Ctrl+X").setID (menuCut));
        menu.addItem (createMenuItem (TRANS ("Copy"), "Ctrl+C").setID (menuCopy));
        menu.addItem (createMenuItem (TRANS ("Paste"), "Ctrl+V").setID (menuPaste));
        menu.addItem (createMenuItem (TRANS ("Duplicate"), getShortcutText (Shortcut::Duplicate)).setID (menuDuplicate));
        menu.addItem (createMenuItem (TRANS ("Delete"), TRANS ("Del")).setID (menuDelete));
        menu.addItem (createMenuItem (TRANS ("Select all"), "Ctrl+A").setID (menuSelectAll));
        menu.addItem (createMenuItem (TRANS ("Deselect all"), "Ctrl+Shift+A").setID (menuDeselectAll));
        menu.addSeparator();
        menu.addItem (createMenuItem (TRANS ("Rename"), "F2").setID (menuRename));
        menu.addItem (menuConvert, getConversionName (context.getSelectedPattern()), context.getSelectedPattern().isValid());
        menu.addSeparator();
        menu.addItem (createMenuItem (TRANS ("Settings..."), "Ctrl+,").setID (menuSettings));
    }
    if (index == 2)
    {
        const auto addPanelItem = [this, &menu] (int id, const juce::String& title, Shortcut shortcut, PanelId panel)
        { menu.addItem (createMenuItem (title, getShortcutText (shortcut)).setID (id).setTicked (workspace.isPanelOpen (panel))); };
        addPanelItem (menuBrowser, TRANS ("Browser"), Shortcut::ShowBrowser, PanelId::Browser);
        addPanelItem (menuPlaylist, TRANS ("Playlist"), Shortcut::ShowPlaylist, PanelId::Playlist);
        addPanelItem (menuChannelRack, TRANS ("Channel rack"), Shortcut::ShowChannelRack, PanelId::ChannelRack);
        addPanelItem (menuPianoRoll, NotesPanel::getTitle (context.getSelectedPattern()), Shortcut::ShowPianoRoll, PanelId::PianoRoll);
        addPanelItem (menuMixer, TRANS ("Mixer"), Shortcut::ShowMixer, PanelId::Mixer);
        addPanelItem (menuInstrument, TRANS ("Instrument"), Shortcut::ShowInstrument, PanelId::Instrument);
        menu.addSeparator();
        menu.addItem (menuResetLayout, TRANS ("Reset layout"));
    }
    if (index == 3)
    {
        menu.addItem (menuGuide, TRANS ("Quick guide"), fileActions.startGuide != nullptr);
        menu.addItem (menuLogs, TRANS ("Show log files"), fileActions.showLogs != nullptr);
        menu.addSeparator();
        menu.addItem (menuAbout, TRANS ("About SYNTRA"), fileActions.showAbout != nullptr);
    }

    return menu;
}

void MainComponent::menuItemSelected (int itemId, int)
{
    switch (itemId)
    {
    case menuQuit:
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
        return;
    case menuUndo:
        undo (false);
        return;
    case menuRedo:
        undo (true);
        return;
    case menuNew:
        juce::NullCheckedInvocation::invoke (fileActions.newProject);
        return;
    case menuOpen:
        juce::NullCheckedInvocation::invoke (fileActions.open);
        return;
    case menuSave:
        juce::NullCheckedInvocation::invoke (fileActions.save);
        return;
    case menuSaveAs:
        juce::NullCheckedInvocation::invoke (fileActions.saveAs);
        return;
    case menuImport:
        juce::NullCheckedInvocation::invoke (fileActions.import);
        return;
    case menuExport:
        showExport();
        return;
    case menuPacks:
        showPackMaker ({});
        return;
    case menuDemo:
        juce::NullCheckedInvocation::invoke (fileActions.openDemo);
        return;
    case menuChooseCover:
        juce::NullCheckedInvocation::invoke (fileActions.chooseCover);
        return;
    case menuRemoveCover:
        removeCover (context.project, context.beginEdit (TRANS ("Remove cover image")));
        return;
    case menuCloseSong:
        juce::NullCheckedInvocation::invoke (fileActions.closeSong);
        return;
    case menuCut:
        runCommand (EditCommand::Cut);
        return;
    case menuCopy:
        runCommand (EditCommand::Copy);
        return;
    case menuPaste:
        runCommand (EditCommand::Paste);
        return;
    case menuDuplicate:
        runCommand (EditCommand::Duplicate);
        return;
    case menuSelectAll:
        runCommand (EditCommand::SelectAll);
        return;
    case menuDeselectAll:
        runCommand (EditCommand::DeselectAll);
        return;
    case menuDelete:
        runCommand (EditCommand::Delete);
        return;
    case menuRename:
        renameSelection();
        return;
    case menuBrowser:
        workspace.togglePanel (PanelId::Browser);
        return;
    case menuPlaylist:
        workspace.togglePanel (PanelId::Playlist);
        return;
    case menuChannelRack:
        workspace.togglePanel (PanelId::ChannelRack);
        return;
    case menuConvert:
        askToConvertPattern (context, context.getSelectedPattern().getId());
        return;
    case menuPianoRoll:
        workspace.togglePanel (PanelId::PianoRoll);
        return;
    case menuMixer:
        workspace.togglePanel (PanelId::Mixer);
        return;
    case menuInstrument:
        workspace.togglePanel (PanelId::Instrument);
        return;
    case menuResetLayout:
        workspace.resetLayout();
        return;
    case menuGuide:
        juce::NullCheckedInvocation::invoke (fileActions.startGuide);
        return;
    case menuLogs:
        juce::NullCheckedInvocation::invoke (fileActions.showLogs);
        return;
    case menuAbout:
        juce::NullCheckedInvocation::invoke (fileActions.showAbout);
        return;
    case menuSettings:
        showSettings();
        return;
    default:
        return;
    }
}

void MainComponent::updatePanelButtons()
{
    for (const std::pair<const char*, PanelId>& entry : kPanelNames)
    {
        toolbar.setPanelState (entry.second, workspace.isPanelOpen (entry.second));
    }
}

void MainComponent::setPreferences (const Preferences& newPreferences)
{
    preferences = newPreferences;
    setKeymap (preferences.keymap);
    context.followMode = preferences.followMode;
    context.notesFollowMode = preferences.notesFollowMode;
    context.scrolling = preferences.scrolling;
    context.matchesTempo = preferences.matchesTempo;
    context.stretching = preferences.stretching;
    context.velocityHeight = preferences.velocityHeight;
    context.knowsMonitoring = preferences.knowsMonitoring;
    context.asksBeforeDeleting = preferences.asksBeforeDeleting;
    context.loopsFromStartPoint = preferences.loopsFromStartPoint;
    context.slicesOnce = preferences.slicesOnce;
    context.stretchesTogether = preferences.stretchesTogether;
    context.optionsChanged = [this]
    {
        Preferences changed = preferences;
        changed.matchesTempo = context.matchesTempo;
        changed.stretching = context.stretching;
        changed.velocityHeight = context.velocityHeight;
        changed.knowsMonitoring = context.knowsMonitoring;
        setPreferences (changed);
        juce::NullCheckedInvocation::invoke (onPreferencesChanged, changed);
    };
    static_cast<BrowserPanel*> (workspace.getContent (PanelId::Browser))->showTempoMatching();
    context.recording.setOptions (preferences.recording);
    toolbar.showShortcuts (preferences.spacePauses);
    toolbar.setDefaultVolume (preferences.defaultVolume);
    if (std::exchange (context.playsSelectedPanel, preferences.playsSelectedPanel) != preferences.playsSelectedPanel)
    {
        context.panelSelected (workspace.getActivePanel());
    }
}

void MainComponent::showSettings (SettingsView::Page page)
{
    if (settingsWindow != nullptr)
    {
        static_cast<SettingsView*> (settingsWindow->getContentComponent())->showPage (page);
        settingsWindow->toFront (true);
        return;
    }

    std::unique_ptr<SettingsView> view =
        std::make_unique<SettingsView> (context.engine.getDeviceManager(), preferences, fileActions.findMcpAccess);
    view->showPage (page);
    view->onChanged = [this] (Preferences changed)
    {
        changed.matchesTempo = preferences.matchesTempo;
        changed.stretching = preferences.stretching;
        changed.velocityHeight = preferences.velocityHeight;
        changed.knowsMonitoring = preferences.knowsMonitoring;
        setPreferences (changed);
        juce::NullCheckedInvocation::invoke (onPreferencesChanged, changed);
    };

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (view.release());
    options.dialogTitle = TRANS ("Settings");
    options.dialogBackgroundColour = findColour (themePanel);
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    settingsWindow = options.launchAsync();
}

PackMaker* MainComponent::showPackMaker (const juce::String& packId)
{
    if (packWindow == nullptr)
    {
        packWindow = PackMaker::launch (context, *this, packId);
    }
    else if (packId.isNotEmpty())
    {
        static_cast<PackMaker*> (packWindow->getContentComponent())->showPack (packId);
    }
    packWindow->toFront (true);
    return static_cast<PackMaker*> (packWindow->getContentComponent());
}

void MainComponent::editSound (const SoundTarget& target)
{
    if (soundWindow != nullptr)
    {
        soundWindow->toFront (true);
        return;
    }

    context.stopSound();
    juce::String error;
    soundWindow = SoundEditor::launch (context, *this, target, error);
    if (soundWindow != nullptr || context.showMessage == nullptr)
        return;

    context.showMessage (juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::WarningIcon)
                             .withTitle (TRANS ("Edit sound"))
                             .withMessage (error)
                             .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), 0).withRole (juce::MessageBoxButtonRole::cancel)),
                         [] (int) {});
}

void MainComponent::showExport()
{
    if (exportWindow != nullptr)
    {
        exportWindow->toFront (true);
        return;
    }

    const juce::String name = fileActions.getSongName != nullptr ? fileActions.getSongName() : context.project.getName();
    std::unique_ptr<ExportView> view =
        std::make_unique<ExportView> (context, exportChoices, name, preferences.getActiveProjectFolder().getChildFile ("Exports"));
    view->onChanged = [this] (const ExportChoices& changed) { exportChoices = changed; };

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (view.release());
    options.dialogTitle = TRANS ("Export") + " - " + name;
    options.dialogBackgroundColour = findColour (themePanel);
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    exportWindow = options.launchAsync();
}

std::unique_ptr<juce::Component> MainComponent::createNotesPanel()
{
    std::unique_ptr<NotesPanel> panel = std::make_unique<NotesPanel> (context);
    panel->onEditorChanged = [this]
    {
        workspace.setPanelTitle (PanelId::PianoRoll, NotesPanel::getTitle (context.getSelectedPattern()));
        toolbar.showShortcuts (preferences.spacePauses);
    };
    return panel;
}

void MainComponent::importFile (const juce::File& file)
{
    if (findImportKind (file) == ImportKind::Sound)
    {
        importSound (file);
        return;
    }

    const ImportResult imported = importNotes (context.project, file, context.beginEdit (TRANS ("Import")));
    if (imported.result.wasOk())
    {
        context.selectPattern (imported.patternId);
        workspace.showPanel (PanelId::ChannelRack);
    }
    showImportResult (imported);
}

void MainComponent::importSound (const juce::File& file)
{
    const Asset asset{Asset::Kind::Sound, file.getFullPathName(), file.getFileNameWithoutExtension()};
    const juce::Range<juce::int64> range (0, getSoundLength (context, file));
    addAssetClip (context, asset, findFreeTrack (context.project, range), range.getStart(), context.beginEdit (TRANS ("Import")));
    workspace.showPanel (PanelId::Playlist);
}

void MainComponent::showImportResult (const ImportResult& imported)
{
    const bool failed = imported.result.failed();
    if (!failed && imported.notices.isEmpty())
    {
        if (imported.usesInstruments)
        {
            askToDownloadSounds (context);
        }
        return;
    }

    const juce::MessageBoxOptions options =
        juce::MessageBoxOptions()
            .withIconType (failed ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::InfoIcon)
            .withTitle (failed ? TRANS ("Could not import the file") : TRANS ("The file was imported"))
            .withMessage (failed ? imported.result.getErrorMessage() : imported.notices.joinIntoString ("\n\n"))
            .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), 0).withRole (juce::MessageBoxButtonRole::cancel));
    const juce::Component::SafePointer<MainComponent> self (this);
    context.showMessage (options,
                         [self, asks = !failed && imported.usesInstruments] (int)
                         {
                             if (self != nullptr && asks)
                             {
                                 askToDownloadSounds (self->context);
                             }
                         });
}

void MainComponent::renameSelection()
{
    const PanelId active = workspace.getActivePanel();
    if (active == PanelId::Mixer)
    {
        static_cast<MixerView*> (workspace.getContent (PanelId::Mixer))->renameSelectedInsert();
        return;
    }
    if (active == PanelId::Playlist)
    {
        static_cast<PlaylistView*> (workspace.getContent (PanelId::Playlist))->renameSelectedPattern();
        return;
    }

    workspace.showPanel (PanelId::ChannelRack);
    static_cast<ChannelRack*> (workspace.getContent (PanelId::ChannelRack))->renameSelectedChannel();
}

void MainComponent::undo (bool redo)
{
    juce::UndoManager& undoManager = context.project.getUndoManager();
    const bool done = redo ? undoManager.redo() : undoManager.undo();
    juce::ignoreUnused (done);
}
} // namespace syntra
