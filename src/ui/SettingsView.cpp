#include "ui/SettingsView.h"

#include "engine/AudioDevices.h"
#include "ui/FolderList.h"
#include "ui/OptionsPage.h"
#include "ui/PluginSettings.h"
#include "ui/Theme.h"
#include "ui/ThemeSettings.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace syntra
{
namespace
{
    constexpr int kLowestVolumeChoice = -24;
    constexpr int kVolumeChoiceStep = 2;
    constexpr int kSameAsFollowId = 100;

    void addFollowItems (juce::ComboBox& box)
    {
        box.addItem (TRANS ("Keep the playhead centred"), static_cast<int> (FollowMode::Centre) + 1);
        box.addItem (TRANS ("Keep the playhead near the beginning"), static_cast<int> (FollowMode::Start) + 1);
        box.addItem (TRANS ("Scroll when it gets near the edge"), static_cast<int> (FollowMode::Edge) + 1);
        box.addItem (TRANS ("Turn the page at the edge"), static_cast<int> (FollowMode::Page) + 1);
        box.addItem (TRANS ("Do not follow"), static_cast<int> (FollowMode::Off) + 1);
    }

    constexpr int kNavigationWidth = 160;
    constexpr int kNavigationRowHeight = 34;
    constexpr int kHeaderHeight = 52;
    constexpr int kMargin = 20;
    constexpr int kResetWidth = 170;
    constexpr int kChooseWidth = 100;
    constexpr int kMaxInputs = 64;
    constexpr std::array<int, 4> kQuantizeTicks{0, kPpq, kPpq / 2, kPpq / 4};
    constexpr std::array<int, 7> kAutosaveMinutes{0, 1, 2, 5, 10, 15, 30};
    constexpr std::array<int, 8> kScales{80, 90, 100, 110, 125, 150, 175, 200};

    juce::String getMinutesText (int minutes)
    {
        if (minutes == 0)
            return TRANS ("Off");

        return minutes == 1 ? TRANS ("Every minute") : TRANS ("Every %1 minutes").replace ("%1", juce::String (minutes));
    }
} // namespace

class SettingsView::NavigationButton final : public juce::Button
{
public:
    explicit NavigationButton (const juce::String& title) : Button (title)
    {
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const bool active = getToggleState();
        if (active || highlighted)
        {
            g.setColour (findColour (themeControl).withAlpha (active ? 1.0f : 0.5f));
            g.fillRect (getLocalBounds());
        }
        if (active)
        {
            g.setColour (findColour (themeAccent));
            g.fillRect (getLocalBounds().withWidth (3));
        }

        g.setColour (findColour (active ? themeText : themeTextDim));
        g.setFont (juce::FontOptions (14.0f, active ? juce::Font::bold : juce::Font::plain));
        g.drawText (getName(), getLocalBounds().withTrimmedLeft (18), juce::Justification::centredLeft);
    }
};

class SettingsView::ScrollPage final : public juce::Viewport
{
public:
    explicit ScrollPage (std::unique_ptr<OptionsPage> page) : options (*page)
    {
        setViewedComponent (page.release(), true);
        setScrollBarsShown (true, false);
        options.onHeightChanged = [this] { resized(); };
    }

    void resized() override
    {
        const juce::Point<int> position = getViewPosition();
        Viewport::resized();
        options.setSize (getWidth(), getHeight());
        if (options.getNeededHeight() > getHeight())
        {
            options.setSize (getWidth() - getScrollBarThickness() - OptionsPage::kRowGap, getHeight());
            options.setSize (options.getWidth(), options.getNeededHeight());
        }
        setViewPosition (position);
    }

private:
    OptionsPage& options;
};

class SettingsView::FolderField final : public juce::Component
{
public:
    explicit FolderField (const juce::File& initial) : folder (initial), button (TRANS ("Choose..."))
    {
        button.setWantsKeyboardFocus (false);
        button.onClick = [this] { choose(); };
        showFolder();
        path.setMinimumHorizontalScale (0.8f);
        addAndMakeVisible (path);
        addAndMakeVisible (button);
    }

    std::function<void (const juce::File&)> onChanged;

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds();
        button.setBounds (area.removeFromRight (kChooseWidth));
        path.setBounds (area.withTrimmedRight (8));
    }

private:
    void showFolder()
    {
        const juce::String name = folder.getFullPathName();
        const bool found = Preferences::isFolderAvailable (folder);
        path.setText (found ? name : TRANS ("Not available") + ": " + name, juce::dontSendNotification);
        path.setColour (juce::Label::textColourId, findColour (found ? themeText : themeWarning));
        path.setTooltip (name);
    }

    void lookAndFeelChanged() override { showFolder(); }

    void choose()
    {
        const juce::File start = folder.isDirectory() ? folder : folder.getParentDirectory();
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose the project folder"), start);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& result)
                              {
                                  const juce::File selected = result.getResult();
                                  if (selected == juce::File())
                                      return;

                                  folder = selected;
                                  showFolder();
                                  juce::NullCheckedInvocation::invoke (onChanged, folder);
                              });
    }

    juce::File folder;
    juce::Label path;
    juce::TextButton button;
    std::unique_ptr<juce::FileChooser> chooser;
};

class SettingsView::CopyField final : public juce::Component
{
public:
    CopyField() : button (TRANS ("Copy"))
    {
        button.setWantsKeyboardFocus (false);
        button.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (text.getText()); };
        text.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (text);
        addAndMakeVisible (button);
    }

    void setText (const juce::String& newText) { text.setText (newText, juce::dontSendNotification); }

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds();
        button.setBounds (area.removeFromRight (kChooseWidth));
        text.setBounds (area.withTrimmedRight (8));
    }

private:
    juce::Label text;
    juce::TextButton button;
};

SettingsView::SettingsView (juce::AudioDeviceManager& manager, const Preferences& initial, std::function<McpAccess()> findAccess)
    : deviceManager (manager), preferences (initial), findMcpAccess (std::move (findAccess)), resetButton (TRANS ("Reset to default"))
{
    resetButton.setWantsKeyboardFocus (false);
    resetButton.onClick = [this] { resetPage (currentPage); };
    addAndMakeVisible (resetButton);
    addPage (TRANS ("General"), createGeneralPage());
    addPage (TRANS ("Recording"), createRecordingPage());
    addPage (TRANS ("Audio"),
             std::make_unique<juce::AudioDeviceSelectorComponent> (deviceManager, 0, kMaxInputs, 0, 2, true, false, true, false));
    addPage (TRANS ("Plugins"), createPluginPage());
    addPage (TRANS ("Graphics"), createGraphicsPage());
    setSize (kNavigationWidth + 560, 730);
    showPage (Page::General);
}

SettingsView::~SettingsView() = default;

void SettingsView::addPage (const juce::String& title, std::unique_ptr<juce::Component> page)
{
    const Page id = static_cast<Page> (entries.size());
    std::unique_ptr<NavigationButton> button = std::make_unique<NavigationButton> (title);
    button->onClick = [this, id] { showPage (id); };
    addAndMakeVisible (*button);
    addChildComponent (*page);
    entries.push_back ({std::move (button), std::move (page)});
}

std::unique_ptr<juce::Component> SettingsView::createGeneralPage()
{
    std::unique_ptr<OptionsPage> page = std::make_unique<OptionsPage>();
    juce::ComboBox& language = page->addChoice (TRANS ("Language"), {});
    language.addItemList ({TRANS ("Same as the system"), "English", "Deutsch"}, 1);
    language.setSelectedItemIndex (static_cast<int> (preferences.language), juce::dontSendNotification);
    language.onChange = [this, &language]
    {
        preferences.language = static_cast<LanguageChoice> (language.getSelectedItemIndex());
        changed();
    };

    juce::ComboBox& volume =
        page->addChoice (TRANS ("Default volume"),
                         TRANS ("New songs start with this volume. Double-click the volume knob at the top right to return to it."));
    for (int decibels = 0; decibels >= kLowestVolumeChoice; decibels -= kVolumeChoiceStep)
    {
        volume.addItem (juce::String (decibels) + " dB", 1 - decibels);
    }
    volume.setSelectedId (1 - preferences.defaultVolume, juce::dontSendNotification);
    volume.onChange = [this, &volume]
    {
        preferences.defaultVolume = 1 - volume.getSelectedId();
        changed();
    };

    juce::ComboBox& follow = page->addChoice (TRANS ("Follow playhead"), TRANS ("How the view moves along while something is playing."));
    addFollowItems (follow);
    follow.setSelectedId (static_cast<int> (preferences.followMode) + 1, juce::dontSendNotification);
    follow.onChange = [this, &follow]
    {
        preferences.followMode = static_cast<FollowMode> (follow.getSelectedId() - 1);
        changed();
    };

    juce::ComboBox& notesFollow = page->addChoice (TRANS ("Playhead in the notes view"),
                                                   TRANS ("How the notes view of the playlist moves along while the song is playing."));
    notesFollow.addItem (TRANS ("Same as \"Follow playhead\""), kSameAsFollowId);
    addFollowItems (notesFollow);
    const std::optional<FollowMode> notesMode = preferences.notesFollowMode;
    notesFollow.setSelectedId (notesMode.has_value() ? static_cast<int> (*notesMode) + 1 : kSameAsFollowId, juce::dontSendNotification);
    notesFollow.onChange = [this, &notesFollow]
    {
        const int id = notesFollow.getSelectedId();
        preferences.notesFollowMode = id == kSameAsFollowId ? std::nullopt : std::optional<FollowMode> (static_cast<FollowMode> (id - 1));
        changed();
    };

    juce::ToggleButton& mode =
        page->addSwitch (TRANS ("Play mode follows the selected panel"),
                         TRANS ("Play starts the song if you last clicked the playlist, and the pattern if it was the channel rack or the "
                                "piano roll."));
    mode.setToggleState (preferences.playsSelectedPanel, juce::dontSendNotification);
    mode.onClick = [this, &mode]
    {
        preferences.playsSelectedPanel = mode.getToggleState();
        changed();
    };

    bindSwitch (page->addSwitch (TRANS ("Repeat from the start point"),
                                 TRANS ("When playback reaches the end, it continues at the start point you placed on the timeline.")),
                preferences.loopsFromStartPoint);
    bindSwitch (page->addSwitch (TRANS ("Leave the slice tool after a cut"),
                                 TRANS ("Switches back to the tool you used before. Turn it off to make many cuts in a row.")),
                preferences.slicesOnce);
    bindSwitch (page->addSwitch (TRANS ("Stretch selected notes together"),
                                 TRANS ("Pulling the edge of a note squeezes or stretches the whole selection. Turn it off to change the "
                                        "length of each note on its own. Hold Shift for the other way.")),
                preferences.stretchesTogether);
    bindSwitch (page->addSwitch (TRANS ("Hide the windows of other songs"),
                                 TRANS ("Undocked windows only show up while the tab of their song is selected.")),
                preferences.hidesInactiveWindows);
    bindSwitch (page->addSwitch (TRANS ("Ask before deleting channels and patterns"), TRANS ("Ctrl+Z brings them back either way.")),
                preferences.asksBeforeDeleting);
    bindSwitch (page->addSwitch (TRANS ("Save sounds inside the song"),
                                 TRANS ("The song also works on other computers, but the file gets bigger.")),
                preferences.savesSounds);
    addAutosaveChoice (*page);
    bindSwitch (
        page->addSwitch (TRANS ("Send crash reports"),
                         TRANS ("If SYNTRA crashes, it sends a short technical report at the next start. It never contains your songs "
                                "or sounds.")),
        preferences.sendsCrashReports);
    bindSwitch (page->addSwitch (TRANS ("Ask after a crash"),
                                 TRANS ("If crash reports are not sent automatically, SYNTRA asks at the next start whether to send one.")),
                preferences.asksAfterCrash);

    juce::ComboBox& keymap = page->addChoice (
        TRANS ("Keyboard shortcuts"), TRANS ("Modern works like most other programs. FL Studio keeps the keys you may know from there."));
    keymap.addItemList ({TRANS ("Modern"), "FL Studio"}, 1);
    keymap.setSelectedItemIndex (static_cast<int> (preferences.keymap), juce::dontSendNotification);

    juce::ComboBox& space = page->addChoice (TRANS ("Space bar"), TRANS ("Stop jumps back to the start, pause stays where it is."));
    const auto showSpace = [this, &space] { space.setSelectedId (preferences.spacePauses ? 2 : 1, juce::dontSendNotification); };
    space.addItem (TRANS ("Space stops, Ctrl+Space pauses"), 1);
    space.addItem (TRANS ("Space pauses, Ctrl+Space stops"), 2);
    showSpace();
    space.onChange = [this, &space]
    {
        preferences.spacePauses = space.getSelectedId() == 2;
        changed();
    };
    keymap.onChange = [this, &keymap, showSpace]
    {
        preferences.keymap = static_cast<Keymap> (keymap.getSelectedItemIndex());
        preferences.spacePauses = doesSpacePause (preferences.keymap);
        showSpace();
        changed();
    };

    std::unique_ptr<FolderField> folder = std::make_unique<FolderField> (preferences.projectFolder);
    std::unique_ptr<FolderList> alternatives = std::make_unique<FolderList> (preferences.alternativeFolders);
    FolderList& list = *alternatives;
    list.showStatus (preferences.getActiveProjectFolder());
    folder->onChanged = [this, &list] (const juce::File& selected)
    {
        preferences.projectFolder = selected;
        list.showStatus (preferences.getActiveProjectFolder());
        changed();
    };
    list.onChanged = [this, &list, &options = *page] (const juce::StringArray& folders)
    {
        preferences.alternativeFolders = folders;
        list.showStatus (preferences.getActiveProjectFolder());
        options.setHeight (list, list.getNeededHeight());
        changed();
    };
    page->addHeading (TRANS ("Project folders"));
    page->addField (TRANS ("Project folder"), TRANS ("New projects and exports are saved here. Existing files are not moved."),
                    std::move (folder));
    page->addField (
        TRANS ("Alternative folders"),
        TRANS ("If the project folder is missing, for example on an unplugged drive, the first available folder is used. Drag to reorder."),
        std::move (alternatives));
    page->setHeight (list, list.getNeededHeight());
    bindSwitch (page->addSwitch (TRANS ("Merge to main folder once available"),
                                 TRANS ("When SYNTRA starts, songs, recordings and exports from the alternative folders are moved to the "
                                        "project folder. Files that already exist there are skipped.")),
                preferences.mergesFolders);

    page->addHeading (TRANS ("Scrolling"));
    juce::ToggleButton& scrolls =
        page->addMainSwitch (TRANS ("Scroll to increase / decrease values"), TRANS ("Hold Shift for small steps or Ctrl to snap."));
    const std::array<juce::ToggleButton*, 3> kinds{&page->addSubSwitch (TRANS ("BPM and other numbers")),
                                                   &page->addSubSwitch (TRANS ("Knobs")), &page->addSubSwitch (TRANS ("Sliders"))};
    bindSwitch (*kinds[0], preferences.scrolling.numbers);
    bindSwitch (*kinds[1], preferences.scrolling.knobs);
    bindSwitch (*kinds[2], preferences.scrolling.sliders);

    const auto enableKinds = [this, kinds]
    {
        for (juce::ToggleButton* kind : kinds)
        {
            kind->setEnabled (preferences.scrolling.enabled);
            kind->setAlpha (preferences.scrolling.enabled ? 1.0f : 0.5f);
        }
    };
    scrolls.setToggleState (preferences.scrolling.enabled, juce::dontSendNotification);
    scrolls.onClick = [this, &scrolls, enableKinds]
    {
        preferences.scrolling.enabled = scrolls.getToggleState();
        enableKinds();
        changed();
    };
    enableKinds();

    addMcpSection (*page);
    return std::make_unique<ScrollPage> (std::move (page));
}

void SettingsView::addAutosaveChoice (OptionsPage& page)
{
    juce::ComboBox& autosave = page.addChoice (
        TRANS ("Autosave"),
        TRANS ("Keeps a copy of unsaved changes, so you can bring them back after a crash. You can also type a number of minutes."));
    for (const int minutes : kAutosaveMinutes)
    {
        autosave.addItem (getMinutesText (minutes), minutes + 1);
    }
    autosave.setEditableText (true);
    autosave.setText (getMinutesText (preferences.autosaveMinutes), juce::dontSendNotification);
    autosave.onChange = [this, &autosave]
    {
        const int selected = autosave.getSelectedId();
        const juce::String digits = autosave.getText().retainCharacters ("0123456789").substring (0, 4);
        const int typed = digits.isNotEmpty() ? digits.getIntValue() : preferences.autosaveMinutes;
        preferences.autosaveMinutes = juce::jlimit (0, kLongestAutosaveMinutes, selected > 0 ? selected - 1 : typed);
        autosave.setText (getMinutesText (preferences.autosaveMinutes), juce::dontSendNotification);
        changed();
    };
}

void SettingsView::bindSwitch (juce::ToggleButton& button, bool& value)
{
    button.setToggleState (value, juce::dontSendNotification);
    button.onClick = [this, &button, &value]
    {
        value = button.getToggleState();
        changed();
    };
}

std::unique_ptr<juce::Component> SettingsView::createRecordingPage()
{
    std::unique_ptr<OptionsPage> page = std::make_unique<OptionsPage>();
    RecordingOptions& recording = preferences.recording;
    juce::ComboBox& countIn =
        page->addChoice (TRANS ("Count-in"), TRANS ("The metronome counts before recording starts, so you can get ready."));
    countIn.addItemList ({TRANS ("None"), TRANS ("1 bar"), TRANS ("2 bars")}, 1);
    countIn.setSelectedItemIndex (recording.countInBars, juce::dontSendNotification);
    countIn.onChange = [this, &countIn]
    {
        preferences.recording.countInBars = countIn.getSelectedItemIndex();
        changed();
    };

    juce::ComboBox& quantize =
        page->addChoice (TRANS ("Correct the timing"), TRANS ("Moves the start of every recorded note to the nearest grid line."));
    quantize.addItemList ({TRANS ("Off"), TRANS ("Beat"), "1/8", "1/16"}, 1);
    const std::array<int, 4>::const_iterator current = std::find (kQuantizeTicks.begin(), kQuantizeTicks.end(), recording.quantizeTicks);
    quantize.setSelectedItemIndex (current == kQuantizeTicks.end() ? 0 : static_cast<int> (current - kQuantizeTicks.begin()),
                                   juce::dontSendNotification);
    quantize.onChange = [this, &quantize]
    {
        preferences.recording.quantizeTicks = kQuantizeTicks[static_cast<size_t> (quantize.getSelectedItemIndex())];
        changed();
    };

    bindSwitch (page->addSwitch (TRANS ("Metronome while recording"), {}), recording.metronome);
    bindSwitch (page->addSwitch (TRANS ("Play the other channels while recording"),
                                 TRANS ("Turn this off to hear only the channel you are recording.")),
                recording.playsOtherChannels);
    bindSwitch (page->addSwitch (TRANS ("The record button starts right away"), TRANS ("Otherwise recording begins when you press play.")),
                recording.startsPlaying);
    bindSwitch (page->addSwitch (
                    TRANS ("Replace existing notes"),
                    TRANS ("The playhead removes old notes as it passes them. Otherwise new notes are added to the ones already there.")),
                recording.replacesNotes);
    return page;
}

std::unique_ptr<juce::Component> SettingsView::createPluginPage()
{
    std::unique_ptr<PluginSettings> page = std::make_unique<PluginSettings> (preferences.findsPlugins, preferences.pluginFolders);
    page->onChanged = [this] (bool searchesAtStart, const juce::StringArray& folders)
    {
        preferences.findsPlugins = searchesAtStart;
        preferences.pluginFolders = folders;
        changed();
    };
    return page;
}

std::unique_ptr<juce::Component> SettingsView::createGraphicsPage()
{
    std::unique_ptr<OptionsPage> page = std::make_unique<OptionsPage>();
    juce::ComboBox& scale = page->addChoice (
        TRANS ("Interface size"), TRANS ("Makes everything bigger or smaller. Sizes that do not fit your screen are greyed out."));
    for (const int percent : kScales)
    {
        scale.addItem (juce::String (percent) + "%", percent);
        scale.setItemEnabled (percent, doesScaleFitScreen (percent));
    }
    scale.setSelectedId (preferences.scalePercent, juce::dontSendNotification);
    scale.onChange = [this, &scale]
    {
        preferences.scalePercent = scale.getSelectedId();
        changed();
    };

    std::unique_ptr<ThemeSettings> themes = std::make_unique<ThemeSettings> (preferences.theme, ThemeLibrary());
    ThemeSettings& themePicker = *themes;
    themePicker.onChanged = [this] (const juce::String& id)
    {
        preferences.theme = id;
        changed();
    };
    themePicker.onHeightChanged = [&themePicker, &options = *page] { options.setHeight (themePicker, themePicker.getNeededHeight()); };
    page->addHeading (TRANS ("Themes"));
    page->addField ({}, {}, std::move (themes));
    page->setHeight (themePicker, themePicker.getNeededHeight());
    return std::make_unique<ScrollPage> (std::move (page));
}

void SettingsView::addMcpSection (OptionsPage& page)
{
    page.addHeading ("MCP");
    juce::ToggleButton& enabled = page.addMainSwitch (TRANS ("Enable MCP"), {});
    std::unique_ptr<CopyField> addressField = std::make_unique<CopyField>();
    std::unique_ptr<CopyField> tokenField = std::make_unique<CopyField>();
    CopyField& address = *addressField;
    CopyField& token = *tokenField;
    page.addField (TRANS ("Address"), {}, std::move (addressField));
    page.addField (TRANS ("Token"), {}, std::move (tokenField));

    const auto showAccess = [this, &page, &enabled, &address, &token]
    {
        const McpAccess access = preferences.runsMcp && findMcpAccess != nullptr ? findMcpAccess() : McpAccess();
        address.setText (access.address);
        token.setText (access.token);
        page.setHint (enabled, access.error);
        page.setShown (address, access.address.isNotEmpty());
        page.setShown (token, access.token.isNotEmpty());
    };
    enabled.setToggleState (preferences.runsMcp, juce::dontSendNotification);
    enabled.onClick = [this, &enabled, showAccess]
    {
        preferences.runsMcp = enabled.getToggleState();
        changed();
        showAccess();

        juce::Viewport* scroller = enabled.findParentComponentOfClass<juce::Viewport>();
        if (preferences.runsMcp && scroller != nullptr)
        {
            scroller->setViewPositionProportionately (0.0, 1.0);
        }
    };
    showAccess();
}

void SettingsView::resetPage (Page page)
{
    const Preferences defaults;
    switch (page)
    {
    case Page::General:
        preferences.language = defaults.language;
        preferences.followMode = defaults.followMode;
        preferences.notesFollowMode = defaults.notesFollowMode;
        preferences.playsSelectedPanel = defaults.playsSelectedPanel;
        preferences.hidesInactiveWindows = defaults.hidesInactiveWindows;
        preferences.asksBeforeDeleting = defaults.asksBeforeDeleting;
        preferences.savesSounds = defaults.savesSounds;
        preferences.loopsFromStartPoint = defaults.loopsFromStartPoint;
        preferences.slicesOnce = defaults.slicesOnce;
        preferences.stretchesTogether = defaults.stretchesTogether;
        preferences.scrolling = defaults.scrolling;
        preferences.keymap = defaults.keymap;
        preferences.defaultVolume = defaults.defaultVolume;
        preferences.spacePauses = defaults.spacePauses;
        preferences.projectFolder = defaults.projectFolder;
        preferences.alternativeFolders = defaults.alternativeFolders;
        preferences.mergesFolders = defaults.mergesFolders;
        preferences.runsMcp = defaults.runsMcp;
        preferences.autosaveMinutes = defaults.autosaveMinutes;
        preferences.sendsCrashReports = defaults.sendsCrashReports;
        preferences.asksAfterCrash = defaults.asksAfterCrash;
        replacePage (page, createGeneralPage());
        break;
    case Page::Recording:
        preferences.recording = defaults.recording;
        replacePage (page, createRecordingPage());
        break;
    case Page::Audio:
        resetAudio();
        return;
    case Page::Plugins:
        preferences.findsPlugins = defaults.findsPlugins;
        preferences.pluginFolders = defaults.pluginFolders;
        replacePage (page, createPluginPage());
        break;
    case Page::Graphics:
        preferences.scalePercent = defaults.scalePercent;
        preferences.theme = defaults.theme;
        showTheme (ThemeLibrary().find (preferences.theme).theme);
        replacePage (page, createGraphicsPage());
        break;
    }
    changed();
}

void SettingsView::replacePage (Page page, std::unique_ptr<juce::Component> content)
{
    std::unique_ptr<juce::Component>& current = entries[static_cast<size_t> (page)].page;
    addChildComponent (*content);
    content->setBounds (current->getBounds());
    content->setVisible (current->isVisible());
    current = std::move (content);
}

void SettingsView::resetAudio()
{
    for (const juce::MidiDeviceInfo& device : juce::MidiInput::getAvailableDevices())
    {
        deviceManager.setMidiInputDeviceEnabled (device.identifier, true);
    }

    for (juce::AudioIODeviceType* type : deviceManager.getAvailableDeviceTypes())
    {
        if (!type->getDeviceNames (false).isEmpty())
        {
            deviceManager.setCurrentAudioDeviceType (type->getTypeName(), false);
            break;
        }
    }

    juce::String error = openDefaultAudio (deviceManager);
    if (deviceManager.getCurrentAudioDevice() != nullptr)
    {
        const juce::AudioDeviceManager::AudioDeviceSetup setup = deviceManager.getAudioDeviceSetup();
        deviceManager.closeAudioDevice();
        error = deviceManager.setAudioDeviceSetup (setup, true);
    }
    if (error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TRANS ("Audio"), error, {}, this);
    }
}

void SettingsView::changed() { juce::NullCheckedInvocation::invoke (onChanged, preferences); }

void SettingsView::showPage (Page page)
{
    currentPage = page;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const bool active = static_cast<Page> (i) == page;
        entries[i].button->setToggleState (active, juce::dontSendNotification);
        entries[i].page->setVisible (active);
    }
    repaint();
}

juce::Component* SettingsView::getPage (Page page) const { return entries[static_cast<size_t> (page)].page.get(); }

void SettingsView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    g.setColour (findColour (themeBackground));
    g.fillRect (getLocalBounds().withWidth (kNavigationWidth));
    g.setColour (findColour (themeOutline));
    g.fillRect (kNavigationWidth, 0, 1, getHeight());
    for (const Entry& entry : entries)
    {
        if (entry.page->isVisible())
        {
            g.setColour (findColour (themeText));
            g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
            g.drawText (entry.button->getName(), getLocalBounds().withTrimmedLeft (kNavigationWidth + kMargin).withHeight (kHeaderHeight),
                        juce::Justification::centredLeft);
        }
    }
}

void SettingsView::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> navigation = area.removeFromLeft (kNavigationWidth).withTrimmedTop (10);
    resetButton.setBounds (area.withHeight (kHeaderHeight).reduced (kMargin, 12).removeFromRight (kResetWidth));
    area = area.withTrimmedTop (kHeaderHeight).reduced (kMargin, 0).withTrimmedBottom (kMargin);
    for (const Entry& entry : entries)
    {
        entry.button->setBounds (navigation.removeFromTop (kNavigationRowHeight));
        entry.page->setBounds (area);
    }
}
} // namespace syntra
