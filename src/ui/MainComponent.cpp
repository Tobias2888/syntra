#include "ui/MainComponent.h"

#include "ui/ChannelRack.h"
#include "ui/MixerView.h"
#include "ui/PianoRoll.h"
#include "ui/PlaylistView.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace syntra
{
namespace
{
    constexpr int kMenuHeight = 26;
    constexpr int kToolbarHeight = 52;
    const juce::String kPianoKeys = "awsedftgzhujk";

    enum MenuItem
    {
        menuNew = 1,
        menuOpen,
        menuSave,
        menuSaveAs,
        menuQuit,
        menuUndo,
        menuRedo,
        menuRename,
        menuBrowser,
        menuPlaylist,
        menuChannelRack,
        menuPianoRoll,
        menuMixer,
        menuResetLayout,
        menuAudioSettings,
        menuFollowFirst
    };

    constexpr std::array<std::pair<const char*, FollowMode>, 4> kFollowModes{{{"Keep the playhead centred", FollowMode::Centre},
                                                                              {"Scroll when it gets near the edge", FollowMode::Edge},
                                                                              {"Turn the page at the edge", FollowMode::Page},
                                                                              {"Do not follow", FollowMode::Off}}};

    constexpr std::array<std::pair<const char*, PanelId>, 5> kPanelNames{{{"browser", PanelId::Browser},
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
    : context (project, engine), menuBar (this), toolbar (context), workspace (context), tooltips (this, 600)
{
    workspace.addPanel (PanelId::Browser, TRANS ("Browser"), Icon::Browser, std::make_unique<BrowserPanel> (context));
    workspace.addPanel (PanelId::ChannelRack, TRANS ("Channel rack"), Icon::ChannelRack, std::make_unique<ChannelRack> (context));
    workspace.addPanel (PanelId::PianoRoll, TRANS ("Piano roll"), Icon::PianoRoll, std::make_unique<PianoRoll> (context));
    workspace.addPanel (PanelId::Mixer, TRANS ("Mixer"), Icon::Mixer, std::make_unique<MixerView> (context));
    workspace.addPanel (PanelId::Playlist, TRANS ("Playlist"), Icon::Playlist, std::make_unique<PlaylistView> (context));
    workspace.restoreLayout();
    workspace.onLayoutChanged = [this] { updatePanelButtons(); };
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
    mcp::setUiBridge (nullptr);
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
    toolbar.setBounds (area.removeFromTop (kToolbarHeight));
    workspace.setBounds (area);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (handleShortcut (key))
        return true;

    const int note = getNoteForKey (key.getKeyCode());
    const Channel channel = context.getSelectedChannel();
    if (note < 0 || key.getModifiers().isAnyModifierKeyDown() || !channel.isValid())
        return false;

    if (heldKeys.emplace (key.getKeyCode(), channel.getId()).second)
    {
        context.engine.previewNote (channel.getId(), note, 0.8f, true);
    }

    return true;
}

bool MainComponent::keyStateChanged (bool)
{
    for (auto held = heldKeys.begin(); held != heldKeys.end();)
    {
        if (juce::KeyPress::isKeyCurrentlyDown (held->first))
        {
            ++held;
            continue;
        }

        context.engine.previewNote (held->second, getNoteForKey (held->first), 0.0f, false);
        held = heldKeys.erase (held);
    }

    return false;
}

bool MainComponent::handleShortcut (const juce::KeyPress& key)
{
    const juce::ModifierKeys mods = key.getModifiers();
    if (key == juce::KeyPress::spaceKey)
    {
        context.engine.togglePlay();
        return true;
    }
    if (key == juce::KeyPress::escapeKey && workspace.exitFullscreen())
        return true;
    if (key == juce::KeyPress::F2Key)
    {
        renameSelection();
        return true;
    }
    const std::array<std::pair<int, const std::function<void()>*>, 3> fileKeys{
        {{'N', &fileActions.newProject}, {'O', &fileActions.open}, {'S', mods.isShiftDown() ? &fileActions.saveAs : &fileActions.save}}};
    for (const std::pair<int, const std::function<void()>*>& entry : fileKeys)
    {
        if (mods.isCommandDown() && isLetter (key, entry.first))
        {
            juce::NullCheckedInvocation::invoke (*entry.second);
            return true;
        }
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
    if (mods.isAltDown() && key.isKeyCode (juce::KeyPress::F8Key))
    {
        workspace.togglePanel (PanelId::Browser);
        return true;
    }

    const std::array<std::pair<int, PanelId>, 4> panelKeys{{{juce::KeyPress::F5Key, PanelId::Playlist},
                                                            {juce::KeyPress::F6Key, PanelId::ChannelRack},
                                                            {juce::KeyPress::F7Key, PanelId::PianoRoll},
                                                            {juce::KeyPress::F9Key, PanelId::Mixer}}};
    for (const std::pair<int, PanelId>& entry : panelKeys)
    {
        if (key.isKeyCode (entry.first))
        {
            workspace.togglePanel (entry.second);
            return true;
        }
    }

    return false;
}

juce::StringArray MainComponent::getMenuBarNames() { return {TRANS ("File"), TRANS ("Edit"), TRANS ("View"), TRANS ("Options")}; }

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu menu;
    if (index == 0)
    {
        menu.addItem (menuNew, TRANS ("New") + " (Ctrl+N)", fileActions.newProject != nullptr);
        menu.addItem (menuOpen, TRANS ("Open...") + " (Ctrl+O)", fileActions.open != nullptr);
        menu.addItem (menuSave, TRANS ("Save") + " (Ctrl+S)", fileActions.save != nullptr);
        menu.addItem (menuSaveAs, TRANS ("Save as..."), fileActions.saveAs != nullptr);
        menu.addSeparator();
        menu.addItem (menuQuit, TRANS ("Quit"));
    }
    if (index == 1)
    {
        juce::UndoManager& undoManager = context.project.getUndoManager();
        menu.addItem (menuUndo, (TRANS ("Undo") + " " + undoManager.getUndoDescription()).trim(), undoManager.canUndo());
        menu.addItem (menuRedo, (TRANS ("Redo") + " " + undoManager.getRedoDescription()).trim(), undoManager.canRedo());
        menu.addSeparator();
        menu.addItem (menuRename, TRANS ("Rename") + " (F2)");
    }
    if (index == 2)
    {
        menu.addItem (menuBrowser, TRANS ("Browser"), true, workspace.isPanelOpen (PanelId::Browser));
        menu.addItem (menuPlaylist, TRANS ("Playlist"), true, workspace.isPanelOpen (PanelId::Playlist));
        menu.addItem (menuChannelRack, TRANS ("Channel rack"), true, workspace.isPanelOpen (PanelId::ChannelRack));
        menu.addItem (menuPianoRoll, TRANS ("Piano roll"), true, workspace.isPanelOpen (PanelId::PianoRoll));
        menu.addItem (menuMixer, TRANS ("Mixer"), true, workspace.isPanelOpen (PanelId::Mixer));
        menu.addSeparator();
        menu.addItem (menuResetLayout, TRANS ("Reset layout"));
    }
    if (index == 3)
    {
        juce::PopupMenu followMenu;
        int itemId = menuFollowFirst;
        for (const std::pair<const char*, FollowMode>& entry : kFollowModes)
        {
            followMenu.addItem (itemId++, juce::translate (entry.first), true, context.followMode == entry.second);
        }
        menu.addSubMenu (TRANS ("Follow playhead"), followMenu);
        menu.addSeparator();
        menu.addItem (menuAudioSettings, TRANS ("Audio settings..."));
    }

    return menu;
}

void MainComponent::menuItemSelected (int itemId, int)
{
    const int followIndex = itemId - menuFollowFirst;
    if (juce::isPositiveAndBelow (followIndex, static_cast<int> (kFollowModes.size())))
    {
        context.followMode = kFollowModes[static_cast<size_t> (followIndex)].second;
        juce::NullCheckedInvocation::invoke (onFollowModeChanged, context.followMode);
        return;
    }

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
    case menuPianoRoll:
        workspace.togglePanel (PanelId::PianoRoll);
        return;
    case menuMixer:
        workspace.togglePanel (PanelId::Mixer);
        return;
    case menuResetLayout:
        workspace.resetLayout();
        return;
    case menuAudioSettings:
        showAudioSettings();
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

void MainComponent::showAudioSettings()
{
    std::unique_ptr<juce::AudioDeviceSelectorComponent> selector =
        std::make_unique<juce::AudioDeviceSelectorComponent> (context.engine.getDeviceManager(), 0, 2, 0, 2, true, false, true, false);
    selector->setSize (520, 480);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector.release());
    options.dialogTitle = TRANS ("Audio settings");
    options.dialogBackgroundColour = findColour (themePanel);
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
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
