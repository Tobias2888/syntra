#include "content/InstrumentDownload.h"
#include "content/PackLibrary.h"
#include "content/StarterKit.h"
#include "engine/AudioDevices.h"
#include "engine/Engine.h"
#include "engine/ProcessorRegistry.h"
#include "hosting/PluginManager.h"
#include "instruments/Instruments.h"
#include "instruments/MovedSounds.h"
#include "io/AppLog.h"
#include "io/AppSettings.h"
#include "io/CrashCapture.h"
#include "io/CrashReports.h"
#include "io/ProjectFile.h"
#include "io/Sessions.h"
#include "mcp/McpServer.h"
#include "model/Model.h"
#include "notation/SheetConversion.h"
#include "ui/AboutView.h"
#include "ui/Assets.h"
#include "ui/ChangeTracker.h"
#include "ui/ChannelActions.h"
#include "ui/ClickAway.h"
#include "ui/CoverImage.h"
#include "ui/CrashQuestion.h"
#include "ui/DemoProject.h"
#include "ui/FolderMerge.h"
#include "ui/HorizontalScroll.h"
#include "ui/Localisation.h"
#include "ui/MainComponent.h"
#include "ui/PluginLibrary.h"
#include "ui/ProjectLibrary.h"
#include "ui/QuickGuide.h"
#include "ui/SongImport.h"
#include "ui/SongOpener.h"
#include "ui/StartPage.h"
#include "ui/SyntraLookAndFeel.h"
#include "ui/ThemeLibrary.h"
#include "ui/WelcomeView.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdlib>
#include <iostream>

namespace syntra
{
class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow (const juce::String& name)
        : DocumentWindow (name, juce::LookAndFeel::getDefaultLookAndFeel().findColour (themeBackground), DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, true);
        setResizeLimits (kMinimumWindowWidth, kMinimumWindowHeight, 10000, 10000);
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    void activeWindowStatusChanged() override
    {
        DocumentWindow::activeWindowStatusChanged();
        if (isActiveWindow())
        {
            focusContent();
        }
    }

    void bringToFront()
    {
        if (isMinimised())
        {
            setMinimised (false);
        }
        toFront (true);
    }

    void maximise()
    {
#if JUCE_MAC
        const juce::Displays::Display* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        if (display != nullptr)
        {
            const juce::ComponentPeer::OptionalBorderSize frame = getPeer()->getFrameSizeIfPresent();
            const juce::Rectangle<int> area = display->userBounds.toNearestInt();
            setBounds (frame ? frame->subtractedFrom (area) : area);
        }
#elif JUCE_LINUX
        maximiseWhenPlaced (kPlacementChecks);
#else
        setFullScreen (true);
#endif
    }

    void setFocusTarget (juce::Component* target) { focusTarget = target; }

    void focusContent()
    {
        const juce::Component::SafePointer<MainWindow> self (this);
        juce::MessageManager::callAsync (
            [self]
            {
                juce::Component* content = self != nullptr ? self->focusTarget.getComponent() : nullptr;
                if (content != nullptr && content->isShowing() && !content->isCurrentlyBlockedByAnotherModalComponent() &&
                    !content->hasKeyboardFocus (true))
                {
                    content->grabKeyboardFocus();
                }
            });
    }

private:
    void maximiseWhenPlaced (int checksLeft)
    {
        const juce::Component::SafePointer<MainWindow> self (this);
        juce::Timer::callAfterDelay (kPlacementCheckMs,
                                     [self, checksLeft]
                                     {
                                         if (self == nullptr || self->getPeer() == nullptr)
                                             return;

                                         if (checksLeft > 0 && !self->getPeer()->getFrameSizeIfPresent())
                                         {
                                             self->maximiseWhenPlaced (checksLeft - 1);
                                             return;
                                         }

                                         self->setFullScreen (true);
                                     });
    }

    static constexpr int kPlacementCheckMs = 100;
    static constexpr int kPlacementChecks = 20;

    juce::Component::SafePointer<juce::Component> focusTarget;
};

class SongShell final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    std::function<void (const juce::StringArray&)> onProjectsDropped;

    bool isInterestedInFileDrag (const juce::StringArray& files) override { return !findProjects (files).isEmpty(); }
    void fileDragEnter (const juce::StringArray&, int, int) override { setDropping (true); }
    void fileDragExit (const juce::StringArray&) override { setDropping (false); }

    void filesDropped (const juce::StringArray& files, int, int) override
    {
        setDropping (false);
        juce::NullCheckedInvocation::invoke (onProjectsDropped, findProjects (files));
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (!dropping)
            return;

        g.setColour (findColour (themeAccent).withAlpha (0.12f));
        g.fillAll();
        g.setColour (findColour (themeAccent));
        g.drawRect (getLocalBounds(), 3);
    }

    static juce::StringArray findProjects (const juce::StringArray& files)
    {
        juce::StringArray projects;
        for (const juce::String& path : files)
        {
            if (path.endsWithIgnoreCase (io::kProjectExtension) || path.endsWithIgnoreCase (kPackExtension) ||
                isImportedSong (juce::File (path)))
            {
                projects.add (path);
            }
        }
        return projects;
    }

    void setDropping (bool isDropping)
    {
        dropping = isDropping;
        repaint();
    }

    bool dropping = false;
    ClickAway clickAway;

    explicit SongShell (juce::PropertiesFile& settings) : startPage (settings)
    {
        addChildComponent (startPage);
        setSize (kWidth, kHeight);
    }

    void resized() override
    {
        for (juce::Component* child : getChildren())
        {
            child->setBounds (getLocalBounds());
        }
    }

    void showOverlay (std::unique_ptr<juce::Component> newOverlay)
    {
        overlay = std::move (newOverlay);
        if (overlay != nullptr)
        {
            addAndMakeVisible (*overlay);
            overlay->setBounds (getLocalBounds());
        }
    }

    juce::Component* getOverlay() const { return overlay.get(); }

    SongTabs tabs;
    StartPage startPage;

private:
    static constexpr int kWidth = 1600;
    static constexpr int kHeight = 920;

    std::unique_ptr<juce::Component> overlay;
};

struct Song
{
    int id = 0;
    juce::File file;
    juce::Image cover;
    bool untouched = false;
    bool running = false;
    std::unique_ptr<Project> project;
    std::unique_ptr<EngineFacade> engine;
    std::unique_ptr<ChangeTracker> changes;
    std::unique_ptr<io::Autosaver> autosaver;
    std::unique_ptr<MainComponent> content;

    juce::String getName() const
    {
        if (file != juce::File())
            return file.getFileNameWithoutExtension();

        return project->getName().isNotEmpty() ? project->getName() : TRANS ("Untitled");
    }
};

class SyntraApplication final : public juce::JUCEApplication, public mcp::Host
{
public:
    const juce::String getApplicationName() override { return "SYNTRA"; }
    const juce::String getApplicationVersion() override { return SYNTRA_VERSION; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
#if JUCE_LINUX
        setenv ("GTK_USE_PORTAL", "1", 0);
#endif
        setLanguage (getSystemLanguage());
        lookAndFeel = std::make_unique<SyntraLookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel (lookAndFeel.get());
        registerCoreBuiltins();
        registerInstrumentBuiltins();

        starterKit = getSoundsFolder().getChildFile ("Starter kit");
        createStarterKit (starterKit);

        const juce::StringArray arguments = getCommandLineParameterArray();
        if (arguments[0] == "--screenshot")
        {
            startScreenshot (arguments[1], arguments[2]);
            return;
        }

        startSession();
        settings = std::make_unique<AppSettings>();
        preferences = Preferences::load (settings->getProperties());
        if (!doesScaleFitScreen (preferences.scalePercent))
        {
            preferences.scalePercent = 100;
        }
        setLanguage (preferences.getLanguage());
        setKeymap (preferences.keymap);
        lookAndFeel->applyTheme (ThemeLibrary().find (preferences.theme).theme);
        juce::Desktop::getInstance().setGlobalScaleFactor (static_cast<float> (preferences.scalePercent) / 100.0f);
        PluginManager::getInstance().loadFrom (*settings); // known plugins (scan results)
        horizontalScroll = std::make_unique<HorizontalScroll>();
        crashReports = std::make_unique<io::CrashReports>();
        collectCrashReports();
        setProjectFolders (preferences.getProjectFolders());

        const juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile (commandLine.unquoted().trim());
        std::vector<FileMove> moves;
        if (preferences.mergesFolders && sessions->isOnlyInstance())
        {
            moves = planFolderMerge (preferences.projectFolder, preferences.alternativeFolders);
        }
        if (moves.empty())
        {
            showMainWindow (file);
            return;
        }

        merger = std::make_unique<FolderMerger> (std::move (moves));
        merger->onFinished = [this, file] (const std::vector<FileMove>& moved, int numFailed)
        { later ([this, file, moved, numFailed] { finishMerge (file, moved, numFailed); }); };
        merger->launchThread();
    }

    void startSession()
    {
        sessions = std::make_unique<io::Sessions>();
        log = std::make_unique<io::AppLog>();
        juce::Logger::setCurrentLogger (log.get());
        if (!io::startCrashCapture (sessions->getFolder().getChildFile (io::kCrashFile)))
        {
            juce::Logger::writeToLog ("Crashes of this session cannot be recorded");
        }
    }

    void collectCrashReports()
    {
        const bool asks = preferences.asksAfterCrash && crashReports->hasAddress();
        const io::CrashHandling handling = preferences.canSendCrashReports() ? io::CrashHandling::Send
                                           : asks                            ? io::CrashHandling::WaitForAnswer
                                                                             : io::CrashHandling::OnlyLog;
        const int numCrashes = crashReports->collect (sessions->findLeftFolders(), io::AppLog::getDefaultFolder(), handling);
        if (numCrashes > 0)
        {
            juce::Logger::writeToLog ("SYNTRA crashed before this start: " + juce::String (numCrashes));
        }
        if (preferences.canSendCrashReports())
        {
            crashReports->approve();
        }
        crashReports->send();
    }

    void finishMerge (juce::File file, const std::vector<FileMove>& moved, int numFailed)
    {
        merger = nullptr;
        ProjectLibrary library (settings->getProperties());
        for (const FileMove& move : moved)
        {
            library.rename (move.source.getFullPathName(), move.target.getFullPathName());
            file = file == move.source ? move.target : file;
        }

        showMainWindow (file);
        if (numFailed > 0)
        {
            showError (TRANS ("Some files could not be moved"),
                       TRANS ("They are still in the alternative folders. SYNTRA tries again the next time it starts."));
        }
    }

    void showMainWindow (const juce::File& file)
    {
        ProjectLibrary (settings->getProperties()).addSongsFrom (preferences.getProjectFolders());
        mainWindow = std::make_unique<MainWindow> ("SYNTRA");
        createShell();
        updateView();
        mainWindow->centreWithSize (mainWindow->getWidth(), mainWindow->getHeight());
        mainWindow->setVisible (true);
        mainWindow->maximise();
        mainWindow->focusContent();
        findPlugins();

        if (file.hasFileExtension (io::kProjectExtension) || file.hasFileExtension (kPackExtension) || isImportedSong (file))
        {
            openProject (file);
        }
        if (!preferences.isSetUp || !preferences.knowsCrashReports)
        {
            showWelcome();
        }
        else
        {
            later ([this] { offerUnsavedSongs(); });
        }

        startMcpServer();
        settings->save();
    }

    void shutdown() override
    {
        merger = nullptr;
        songOpener.stop();
        for (const std::unique_ptr<Song>& song : songs)
        {
            song->autosaver->discard();
        }
        if (settings != nullptr)
        {
            PluginLibrary::getInstance().shutDown();
            InstrumentDownload::getInstance().stop();
            PluginManager::getInstance().saveTo (*settings);
        }
        mcpServer.stop();
        mcp::setHost (nullptr);
        saveDeviceState();
        messageBox = {};
        aboutWindow.deleteAndZero();
        crashWindow.deleteAndZero();
        chooser = nullptr;
        activeId.reset();
        songs.clear();
        screenshotSong = nullptr;
        horizontalScroll = nullptr;
        mainWindow = nullptr;
        if (settings != nullptr)
        {
            settings->save();
        }
        settings = nullptr;
        crashReports = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        lookAndFeel = nullptr;
        io::stopCrashCapture();
        juce::Logger::setCurrentLogger (nullptr);
        log = nullptr;
        sessions = nullptr;
    }

    void systemRequestedQuit() override { quitFrom (0); }

    Project& getProject() override { return *getServedSong().project; }

    Project* findOpenProject() override
    {
        const Song* song = findServedSong();
        return song != nullptr ? song->project.get() : nullptr;
    }

    EngineFacade& getEngine() override { return *getServedSong().engine; }

    juce::File getProjectFile() const override
    {
        const Song* song = findServedSong();
        return song != nullptr ? song->file : juce::File();
    }

    void setProjectFile (const juce::File& file) override { markSaved (getServedSong(), file); }

    juce::File getExportFolder() const override { return preferences.getActiveProjectFolder().getChildFile (kExportsFolder); }

    juce::Array<juce::File> getAllowedFolders() const override
    {
        juce::Array<juce::File> folders{preferences.projectFolder, juce::File::getSpecialLocation (juce::File::userMusicDirectory)};
        for (const juce::String& folder : preferences.alternativeFolders)
        {
            folders.add (juce::File (folder));
        }

        return folders;
    }

    juce::String replaceProject (std::unique_ptr<Project> newProject, const juce::File& file) override
    {
        addSong (std::move (newProject), file);
        return {};
    }

private:
    static constexpr const char* kReleasesPage = "https://github.com/Tobias2888/syntra/releases";
    static constexpr int kGuideVolume = -12;
    static constexpr const char* kNotesPanelName = "piano_roll";
    static constexpr const char* kSheetPanelName = "sheet_music";
    static constexpr int kScreenshotDelayMs = 400;
    static constexpr juce::uint32 kStopTimeoutMs = 150;
    static constexpr int kCancel = 0;
    static constexpr int kSaveChanges = 1;
    static constexpr int kDiscardChanges = 2;

    Song* findSong (std::optional<int> id) const
    {
        for (const std::unique_ptr<Song>& song : songs)
        {
            if (song->id == id)
                return song.get();
        }

        return nullptr;
    }

    Song* findServedSong() const
    {
        for (const std::optional<int>& id : {activeId, lastActiveId})
        {
            Song* song = findSong (id);
            if (song != nullptr)
                return song;
        }

        return songs.empty() ? nullptr : songs.front().get();
    }

    Song& getServedSong()
    {
        Song* song = findServedSong();
        return song != nullptr ? *song : addSong (withVolume (createEmptyProject(), preferences.defaultVolume), {}, true);
    }

    int getActiveIndex() const
    {
        for (size_t i = 0; i < songs.size(); ++i)
        {
            if (songs[i]->id == activeId)
                return static_cast<int> (i);
        }

        return -1;
    }

    Song& addSong (std::unique_ptr<Project> project, const juce::File& file, bool isEmpty = false)
    {
        const Song* active = findSong (activeId);
        const std::optional<int> replacedId =
            active != nullptr && active->untouched && !active->changes->hasChanges() && !isEmpty ? activeId : std::nullopt;
        activateSong (std::nullopt, false);
        relinkMovedSounds (*project);

        std::unique_ptr<Song> song = std::make_unique<Song>();
        song->id = nextSongId++;
        song->file = file;
        song->untouched = isEmpty;
        song->project = std::move (project);
        song->cover = loadCover (*song->project);
        song->engine = createEngine (song->project->getState(), song->project->getUndoManager());
        createContent (*song);

        song->autosaver = std::make_unique<io::Autosaver> (*song->project, song->engine.get(), sessions->getSongFolder (song->id),
                                                           preferences.autosaveMinutes * 60);
        song->autosaver->isNeeded = [added = song.get()] { return added->changes->hasChanges(); };
        song->autosaver->onSaved = [added = song.get()] (const juce::File& copy)
        { io::Sessions::storeSongInfo (copy, added->file, added->getName()); };
        song->changes = std::make_unique<ChangeTracker> (*song->project);
        song->changes->onChange = [this, added = song.get()]
        {
            added->cover = loadCover (*added->project);
            updateTabs();
        };
        if (file != juce::File())
        {
            settings->addRecentProject (file);
        }

        Song& result = *song;
        const std::vector<std::unique_ptr<Song>>::iterator replaced = std::find_if (
            songs.begin(), songs.end(), [replacedId] (const std::unique_ptr<Song>& other) { return other->id == replacedId; });
        if (replaced != songs.end())
        {
            *replaced = std::move (song);
        }
        else
        {
            songs.push_back (std::move (song));
        }
        activateSong (result.id);
        return result;
    }

    void createContent (Song& song)
    {
        song.content = std::make_unique<MainComponent> (*song.project, *song.engine);
        song.content->fileActions = createFileActions (song.id);
        song.content->setPreferences (preferences);
        updateRecordingFolder (song);
        song.content->onPreferencesChanged = [this] (const Preferences& changed) { changePreferences (changed); };
        song.content->onActivated = [this, id = song.id]
        {
            if (activeId != id)
            {
                later ([this, id] { activateSong (id); });
            }
        };
        shell->addChildComponent (*song.content);
        song.content->setBounds (shell->getLocalBounds());
    }

    void createShell()
    {
        std::unique_ptr<SongShell> created = std::make_unique<SongShell> (settings->getProperties());
        shell = created.get();
        songOpener.load = [this] (const juce::File& file) { return loadSong (file); };
        songOpener.finish = [this] (std::unique_ptr<Project> project, const juce::File& file) { addSong (std::move (project), file); };
        songOpener.showLoading = [this] (const juce::File& file, const juce::String& text) { showLoading (file, text); };
        shell->startPage.onNew = [this] { later ([this] { newSong(); }); };
        shell->startPage.onOpen = [this] { later ([this] { chooseProject(); }); };
        shell->startPage.onDemo = [this] { later ([this] { openDemo(); }); };
        shell->startPage.onNextTab = [this] { later ([this] { activateNextSong(); }); };
        shell->onProjectsDropped = [this] (const juce::StringArray& paths)
        {
            for (const juce::String& path : paths)
            {
                later ([this, path] { openDroppedFile (juce::File (path)); });
            }
        };
        shell->startPage.onOpenProject = [this] (const juce::File& file) { later ([this, file] { openProject (file); }); };
        shell->startPage.onChooseCover = [this] (const juce::File& file) { chooseCoverOf (file); };
        shell->startPage.onRemoveCover = [this] (const juce::File& file) { changeCoverOf (file, {}); };
        shell->startPage.onAbout = [this] { showAbout(); };
        shell->startPage.onLogs = [] { showLogs(); };
        shell->startPage.onGuide = [this] { later ([this] { startGuide(); }); };
        shell->tabs.onMove = [this] (int from, int to) { moveSong (from, to); };
        shell->tabs.onHome = [this] { later ([this] { activateSong (std::nullopt); }); };
        shell->tabs.onNew = [this] { later ([this] { newSong(); }); };
        shell->tabs.onSelect = [this] (int index) { later ([this, id = songs[static_cast<size_t> (index)]->id] { activateSong (id); }); };
        shell->tabs.onClose = [this] (int index) { later ([this, id = songs[static_cast<size_t> (index)]->id] { closeSong (id); }); };
        const bool keepSize = mainWindow->isVisible();
        const juce::Rectangle<int> bounds = mainWindow->getBounds();
        mainWindow->setContentOwned (created.release(), !keepSize);
        if (keepSize)
        {
            mainWindow->setBounds (bounds);
        }
    }

    static void showLogs() { io::AppLog::getDefaultFolder().revealToUser(); }

    void offerUnsavedSongs()
    {
        const std::vector<io::UnsavedSong> unsaved = sessions != nullptr ? sessions->findUnsavedSongs() : std::vector<io::UnsavedSong>();
        if (mainWindow == nullptr)
            return;
        if (unsaved.empty())
        {
            offerCrashReport();
            return;
        }

        juce::StringArray names;
        for (const io::UnsavedSong& song : unsaved)
        {
            names.add (song.name + " (" + song.copy.getLastModificationTime().formatted ("%d.%m.%Y %H:%M") + ")");
        }
        const juce::MessageBoxOptions options =
            juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::QuestionIcon)
                .withTitle (TRANS ("Bring back unsaved songs?"))
                .withMessage (TRANS ("SYNTRA was not closed properly. These songs have changes that were not saved:") + "\n\n" +
                              names.joinIntoString ("\n"))
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Bring back"), kSaveChanges).withPreferredAction())
                .withButton (TRANS ("Delete"), kDiscardChanges)
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Later"), kCancel).withRole (juce::MessageBoxButtonRole::cancel));
        showMessage (options,
                     [this, unsaved] (int result)
                     {
                         if (result == kSaveChanges)
                         {
                             restoreSongs (unsaved);
                         }
                         if (result == kDiscardChanges)
                         {
                             sessions->removeUnsavedSongs();
                         }
                         offerCrashReport();
                     });
    }

    void offerCrashReport()
    {
        if (preferences.sendsCrashReports || !preferences.asksAfterCrash || !crashReports->hasAddress() ||
            crashReports->countUnanswered() == 0)
            return;

        crashWindow = CrashQuestion::launch (*shell, [this] (const CrashQuestion::Answer& answer)
                                             { later ([this, answer] { answerCrashQuestion (answer); }); });
    }

    void answerCrashQuestion (const CrashQuestion::Answer& answer)
    {
        if (mainWindow == nullptr)
            return;

        if (answer.sends)
        {
            crashReports->approve();
            crashReports->send();
        }
        else
        {
            crashReports->clear();
        }

        Preferences changed = preferences;
        changed.sendsCrashReports = answer.alwaysSends;
        changed.knowsCrashReports = true;
        changed.asksAfterCrash = answer.asksAgain;
        changeAllPreferences (changed);
    }

    void changeAllPreferences (const Preferences& changed)
    {
        changePreferences (changed);
        for (const std::unique_ptr<Song>& song : songs)
        {
            song->content->setPreferences (preferences);
        }
    }

    void restoreSongs (const std::vector<io::UnsavedSong>& unsaved)
    {
        juce::StringArray failed;
        for (const io::UnsavedSong& song : unsaved)
        {
            juce::String error;
            std::unique_ptr<Project> project = io::loadProject (song.copy, error, findMovedSound);
            if (project == nullptr)
            {
                failed.add (song.name + ": " + error);
                continue;
            }

            const bool hasFile = song.original.existsAsFile() && findSongWithFile (song.original) == nullptr;
            Song& added = addSong (std::move (project), hasFile ? song.original : juce::File());
            added.changes->markUnsaved();
            added.autosaver->markDirty();
            if (added.autosaver->saveIfNeeded() == juce::File())
            {
                failed.add (song.name);
            }
        }
        if (failed.isEmpty())
        {
            sessions->removeUnsavedSongs();
            return;
        }

        showError (TRANS ("Some songs could not be brought back"), failed.joinIntoString ("\n"));
    }

    static void later (std::function<void()> action) { juce::MessageManager::callAsync (std::move (action)); }

    void activateSong (std::optional<int> id, bool updatesView = true)
    {
        if (id.has_value() && findSong (id) == nullptr)
            return;

        Song* previous = findSong (activeId);
        if (previous != nullptr && activeId != id)
        {
            suspend (*previous);
        }

        activeId = id;
        Song* song = findSong (id);
        if (song != nullptr)
        {
            lastActiveId = id;
            resume (*song);
        }
        if (updatesView)
        {
            updateView();
        }
    }

    void suspend (Song& song)
    {
        saveDeviceState();
        song.content->suspend();
        clipboard = song.content->getClipboard();
        const juce::uint32 start = juce::Time::getMillisecondCounter();
        while (song.engine->getTransportState().playing && juce::Time::getMillisecondCounter() - start < kStopTimeoutMs)
        {
            juce::Thread::sleep (2);
        }

        juce::AudioDeviceManager& devices = song.engine->getDeviceManager();
        for (const juce::MidiDeviceInfo& input : juce::MidiInput::getAvailableDevices())
        {
            devices.setMidiInputDeviceEnabled (input.identifier, false);
        }
        devices.closeAudioDevice();
        song.running = false;
    }

    void resume (Song& song)
    {
        song.content->resume();
        if (std::exchange (song.running, true))
            return;

        song.content->setClipboard (clipboard);
        juce::AudioDeviceManager& devices = song.engine->getDeviceManager();
        const std::unique_ptr<juce::XmlElement> saved = settings->getAudioDeviceState();
        if (saved != nullptr || devices.getCurrentAudioDevice() == nullptr)
        {
            restoreAudio (devices, saved.get());
        }
    }

    void updateView()
    {
        const bool hasOverlay = shell->getOverlay() != nullptr;
        juce::Component* front = &shell->startPage;
        Song* active = findSong (activeId);
        if (active != nullptr)
        {
            front = active->content.get();
            active->content->setSongTabs (shell->tabs);
        }
        else
        {
            shell->startPage.setSongTabs (shell->tabs);
        }

        front->setVisible (true);
        shell->startPage.setVisible (active == nullptr);
        for (const std::unique_ptr<Song>& song : songs)
        {
            song->content->setFloatingHidden ((preferences.hidesInactiveWindows || hasOverlay) && song.get() != active);
            song->content->setVisible (song.get() == active);
        }

        updateTabs();
        if (hasOverlay)
        {
            shell->getOverlay()->toFront (false);
        }
        mainWindow->setFocusTarget (hasOverlay ? shell->getOverlay() : front);
        if (mainWindow->isVisible())
        {
            mainWindow->focusContent();
        }
    }

    void updateTabs()
    {
        std::vector<SongTabs::Item> items;
        for (const std::unique_ptr<Song>& song : songs)
        {
            items.push_back ({song->getName(), song->changes->hasChanges(), song->cover});
        }

        const int index = getActiveIndex();
        shell->tabs.setItems (std::move (items), index >= 0 ? std::optional<int> (index) : std::nullopt);
        const Song* active = findSong (activeId);
        mainWindow->setName (active == nullptr ? juce::String ("SYNTRA")
                                               : "SYNTRA - " + active->getName() + (active->changes->hasChanges() ? " *" : ""));
    }

    void moveSong (int from, int to)
    {
        const int count = static_cast<int> (songs.size());
        if (!juce::isPositiveAndBelow (from, count) || !juce::isPositiveAndBelow (to, count))
            return;

        const std::vector<std::unique_ptr<Song>>::iterator first = songs.begin();
        if (from < to)
        {
            std::rotate (first + from, first + from + 1, first + to + 1);
        }
        else
        {
            std::rotate (first + to, first + from, first + from + 1);
        }
        updateTabs();
    }

    void showAbout()
    {
        if (aboutWindow != nullptr)
        {
            aboutWindow->toFront (true);
            return;
        }

        aboutWindow = AboutView::launch (*shell);
    }

    void activateNextSong()
    {
        if (!songs.empty())
        {
            activateSong (songs[static_cast<size_t> (getActiveIndex() + 1) % songs.size()]->id);
        }
    }

    void newSong() { addSong (withVolume (createEmptyProject(), preferences.defaultVolume), {}, true); }

    static std::unique_ptr<Project> withVolume (std::unique_ptr<Project> project, int decibels)
    {
        project->setMasterVolume (gainToFader (juce::Decibels::decibelsToGain (static_cast<float> (decibels))), nullptr);
        return project;
    }

    void openDemo()
    {
        const bool isGuided = shell->getOverlay() != nullptr;
        const int volume = isGuided ? juce::jmin (kGuideVolume, preferences.defaultVolume) : preferences.defaultVolume;
        guideSongId = addSong (withVolume (createDemoProject (starterKit), volume), {}).id;
    }

    void showWelcome()
    {
        std::unique_ptr<WelcomeView> welcome = std::make_unique<WelcomeView> (preferences, preferences.isSetUp);
        welcome->onFinished = [this] (const Preferences& chosen, bool startsGuide)
        { later ([this, chosen, startsGuide] { finishWelcome (chosen, startsGuide); }); };
        shell->showOverlay (std::move (welcome));
        updateView();
    }

    void finishWelcome (const Preferences& chosen, bool startsGuide)
    {
        if (mainWindow == nullptr)
            return;

        Preferences changed = preferences;
        changed.theme = chosen.theme;
        changed.keymap = chosen.keymap;
        changed.spacePauses = chosen.spacePauses;
        changed.isSetUp = true;
        changed.sendsCrashReports = chosen.sendsCrashReports;
        changed.knowsCrashReports = true;
        changeAllPreferences (changed);
        if (!preferences.sendsCrashReports)
        {
            crashReports->clear();
        }
        closeOverlay();
        if (startsGuide)
        {
            startGuide();
        }
        else
        {
            offerUnsavedSongs();
        }
    }

    void startGuide()
    {
        if (mainWindow == nullptr || shell->getOverlay() != nullptr)
            return;

        guideSongId.reset();
        GuideActions actions;
        actions.spacePauses = preferences.spacePauses;
        actions.showStart = [this] { activateSong (std::nullopt); };
        actions.showSong = [this]
        {
            if (findSong (guideSongId) == nullptr)
            {
                openDemo();
                return;
            }

            activateSong (guideSongId);
        };
        actions.findSong = [this]() -> MainComponent*
        {
            Song* song = guideSongId == activeId ? findSong (guideSongId) : nullptr;
            return song != nullptr ? song->content.get() : nullptr;
        };
        std::unique_ptr<GuideOverlay> guide = createQuickGuide (*shell, shell->startPage, std::move (actions));
        guide->onFinished = [this] { later ([this] { finishGuide(); }); };
        GuideOverlay& started = *guide;
        shell->showOverlay (std::move (guide));
        updateView();
        started.start();
    }

    void finishGuide()
    {
        if (mainWindow == nullptr)
            return;

        const Song* song = findSong (guideSongId);
        if (song != nullptr && song->file == juce::File())
        {
            song->project->getUndoManager().clearUndoHistory();
            song->changes->markSaved();
            song->autosaver->discard();
            updateTabs();
        }
        closeOverlay();
    }

    void closeOverlay()
    {
        shell->showOverlay (nullptr);
        updateView();
    }

    void closeSong (int id)
    {
        whenChangesAreHandled (id, [this, id] { removeSong (id); });
    }

    void removeSong (int id)
    {
        const std::vector<std::unique_ptr<Song>>::iterator closed =
            std::find_if (songs.begin(), songs.end(), [id] (const std::unique_ptr<Song>& song) { return song->id == id; });
        if (closed == songs.end())
            return;

        const size_t index = static_cast<size_t> (closed - songs.begin());
        const bool wasActive = activeId == id;
        if (wasActive)
        {
            activateSong (std::nullopt, false);
        }
        (*closed)->autosaver->discard();
        songs.erase (closed);
        if (wasActive && !songs.empty())
        {
            activateSong (songs[juce::jmin (index, songs.size() - 1)]->id);
            return;
        }

        updateView();
    }

    void quitFrom (size_t index)
    {
        if (index >= songs.size())
        {
            quit();
            return;
        }

        whenChangesAreHandled (songs[index]->id, [this, index] { quitFrom (index + 1); });
    }

    void findPlugins()
    {
        PluginLibrary& library = PluginLibrary::getInstance();
        library.findPluginFolder = [this] { return preferences.getPluginFolder(); };
        library.getPluginFolder();
        library.onFinished = [this]
        {
            PluginManager::getInstance().saveTo (*settings);
            settings->save();
        };
        if (preferences.findsPlugins)
        {
            library.scan (preferences.pluginFolders);
        }
    }

    void updateRecordingFolder (Song& song)
    {
        Engine* engine = dynamic_cast<Engine*> (song.engine.get());
        if (engine != nullptr)
        {
            engine->setRecordingFolder ([this] { return preferences.getActiveProjectFolder().getChildFile (kRecordingsFolder); });
        }
    }

    void changePreferences (const Preferences& changed)
    {
        const Preferences previous = std::exchange (preferences, changed);
        setKeymap (preferences.keymap);
        preferences.store (settings->getProperties());
        settings->save();
        setProjectFolders (preferences.getProjectFolders());
        PluginLibrary::getInstance().getPluginFolder();
        for (const std::unique_ptr<Song>& song : songs)
        {
            updateRecordingFolder (*song);
            if (song->id != activeId)
            {
                song->content->setPreferences (preferences);
            }
        }
        if (previous.autosaveMinutes != preferences.autosaveMinutes)
        {
            for (const std::unique_ptr<Song>& song : songs)
            {
                song->autosaver->setInterval (preferences.autosaveMinutes * 60);
            }
        }
        if (previous.sendsCrashReports && !preferences.sendsCrashReports)
        {
            crashReports->clear();
        }
        if (!previous.sendsCrashReports && preferences.sendsCrashReports)
        {
            crashReports->approve();
            crashReports->send();
        }
        if (previous.runsMcp != preferences.runsMcp)
        {
            updateMcpServer();
        }
        if (previous.hidesInactiveWindows != preferences.hidesInactiveWindows)
        {
            for (const std::unique_ptr<Song>& song : songs)
            {
                song->content->setFloatingHidden (preferences.hidesInactiveWindows && song->id != activeId);
            }
        }
        if (previous.scalePercent != preferences.scalePercent)
        {
            juce::MessageManager::callAsync ([this] { applyScale(); });
        }
        if (previous.getLanguage() != preferences.getLanguage())
        {
            juce::MessageManager::callAsync ([this] { applyLanguage(); });
        }
    }

    void applyScale()
    {
        if (mainWindow == nullptr)
            return;

        juce::Desktop& desktop = juce::Desktop::getInstance();
        const double previous = static_cast<double> (desktop.getGlobalScaleFactor());
        const double scale = preferences.scalePercent / 100.0;
        const juce::Rectangle<double> bounds = mainWindow->getBounds().toDouble() * (previous / scale);
        desktop.setGlobalScaleFactor (static_cast<float> (scale));
        mainWindow->setBounds (bounds.toNearestInt());
    }

    void applyLanguage()
    {
        if (mainWindow == nullptr)
            return;

        setLanguage (preferences.getLanguage());
        for (const std::unique_ptr<Song>& song : songs)
        {
            song->content = nullptr;
        }
        mainWindow->clearContentComponent();
        shell = nullptr;
        createShell();
        for (const std::unique_ptr<Song>& song : songs)
        {
            createContent (*song);
        }
        updateView();

        Song* active = findSong (activeId);
        if (active != nullptr)
        {
            active->content->resume();
            active->content->showSettings();
        }
    }

    MainComponent::FileActions createFileActions (int id)
    {
        MainComponent::FileActions actions;
        actions.newProject = [this] { later ([this] { newSong(); }); };
        actions.open = [this] { later ([this] { chooseProject(); }); };
        actions.getRecentSongs = [this] { return ProjectLibrary (settings->getProperties()).getRecents(); };
        actions.openRecent = [this] (const juce::File& file) { later ([this, file] { openProject (file); }); };
        actions.save = [this, id] { save (id, {}); };
        actions.saveAs = [this, id] { saveAs (id, {}); };
        actions.import = [this, id] { chooseImport (id); };
        actions.getSongName = [this, id]
        {
            const Song* song = findSong (id);
            return song != nullptr ? song->getName() : juce::String();
        };
        actions.openDemo = [this] { later ([this] { openDemo(); }); };
        actions.chooseCover = [this, id] { chooseCover (id); };
        actions.closeSong = [this, id] { later ([this, id] { closeSong (id); }); };
        actions.findMcpAccess = [this] { return findMcpAccess(); };
        actions.nextSong = [this] { later ([this] { activateNextSong(); }); };
        actions.showAbout = [this] { showAbout(); };
        actions.showLogs = [] { showLogs(); };
        actions.startGuide = [this] { later ([this] { startGuide(); }); };
        actions.showMessage = [this] (const juce::MessageBoxOptions& options, std::function<void (int)> onResult)
        { showMessage (options, std::move (onResult)); };
        return actions;
    }

    void whenChangesAreHandled (int id, std::function<void()> action)
    {
        const Song* song = findSong (id);
        if (song == nullptr || !song->changes->hasChanges())
        {
            action();
            return;
        }

        activateSong (id);
        const juce::MessageBoxOptions options =
            juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::QuestionIcon)
                .withTitle (TRANS ("Save changes?"))
                .withMessage (TRANS ("This song has changes that are not saved yet:") + "\n" + song->getName())
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Save"), kSaveChanges).withPreferredAction())
                .withButton (TRANS ("Don't save"), kDiscardChanges)
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), kCancel).withRole (juce::MessageBoxButtonRole::cancel));
        showMessage (options,
                     [this, id, action] (int result)
                     {
                         if (result == kSaveChanges)
                         {
                             save (id, action);
                         }
                         if (result == kDiscardChanges)
                         {
                             action();
                         }
                     });
    }

    void chooseCover (int id)
    {
        chooser = std::make_unique<juce::FileChooser> (
            TRANS ("Choose cover image"), juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, id] (const juce::FileChooser& result)
                              {
                                  const juce::File image = result.getResult();
                                  Song* song = findSong (id);
                                  if (song == nullptr || image == juce::File())
                                      return;

                                  juce::UndoManager& undo = song->project->getUndoManager();
                                  undo.beginNewTransaction (TRANS ("Choose cover image"));
                                  if (!setCover (*song->project, image, &undo))
                                  {
                                      showError (TRANS ("Could not open the image"), image.getFullPathName());
                                  }
                              });
    }

    void chooseCoverOf (const juce::File& file)
    {
        chooser = std::make_unique<juce::FileChooser> (
            TRANS ("Choose cover image"), juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, file] (const juce::FileChooser& result)
                              {
                                  if (result.getResult() != juce::File())
                                  {
                                      changeCoverOf (file, result.getResult());
                                  }
                              });
    }

    bool applyCover (Project& project, const juce::File& image, juce::UndoManager* undo)
    {
        if (image == juce::File())
        {
            removeCover (project, undo);
            return true;
        }
        if (setCover (project, image, undo))
            return true;

        showError (TRANS ("Could not open the image"), image.getFullPathName());
        return false;
    }

    void changeCoverOf (const juce::File& file, const juce::File& image)
    {
        const Song* open = findSongWithFile (file);
        if (open != nullptr)
        {
            const bool hadChanges = open->changes->hasChanges();
            juce::UndoManager& undo = open->project->getUndoManager();
            undo.beginNewTransaction (image == juce::File() ? TRANS ("Remove cover image") : TRANS ("Choose cover image"));
            if (!applyCover (*open->project, image, &undo))
                return;
            if (!hadChanges)
            {
                saveTo (open->id, file, {});
                shell->startPage.refresh();
                return;
            }
        }

        juce::String error;
        const std::unique_ptr<Project> stored = io::loadProject (file, error, findMovedSound);
        if (stored == nullptr)
        {
            showError (TRANS ("Could not open the project"), error);
            return;
        }
        if (!applyCover (*stored, image, nullptr))
            return;

        const juce::Result result = io::saveProject (*stored, file, nullptr, getSoundStorage());
        if (result.failed())
        {
            showError (TRANS ("Could not save the project"), result.getErrorMessage());
        }
        shell->startPage.refresh();
    }

    void showMessage (const juce::MessageBoxOptions& options, std::function<void (int)> onResult)
    {
        setDialogOpen (true);
        mainWindow->bringToFront();
        messageBox = juce::AlertWindow::showScopedAsync (options.withParentComponent (shell),
                                                         [this, onResult = std::move (onResult)] (int result)
                                                         {
                                                             juce::MessageManager::callAsync (
                                                                 [this, onResult, result]
                                                                 {
                                                                     if (mainWindow == nullptr)
                                                                         return;

                                                                     setDialogOpen (false);
                                                                     mainWindow->focusContent();
                                                                     juce::NullCheckedInvocation::invoke (onResult, result);
                                                                 });
                                                         });
    }

    void setDialogOpen (bool isOpen)
    {
        for (const std::unique_ptr<Song>& song : songs)
        {
            song->content->setDialogOpen (isOpen);
        }
    }

    void chooseProject()
    {
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Open project"), getStartFolder(),
                                                       getProjectWildcard() + ";" + getSongWildcard() + ";*" + kPackExtension);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& result)
                              {
                                  if (result.getResult().existsAsFile())
                                  {
                                      openProject (result.getResult());
                                  }
                              });
    }

    void chooseImport (int id)
    {
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Import"), getStartFolder(), getImportWildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, id] (const juce::FileChooser& result)
                              {
                                  if (result.getResult().existsAsFile())
                                  {
                                      importInto (id, result.getResult());
                                  }
                              });
    }

    void openDroppedFile (const juce::File& file)
    {
        if (isImportedSong (file) && activeId.has_value())
        {
            importInto (*activeId, file);
            return;
        }

        openProject (file);
    }

    void importInto (int id, const juce::File& file)
    {
        Song* song = findSong (id);
        if (song == nullptr)
            return;
        if (findImportKind (file) == ImportKind::FlStudio)
        {
            openImported (file);
            return;
        }

        song->untouched = false;
        song->content->importFile (file);
    }

    void openImported (const juce::File& file)
    {
        ImportResult result;
        std::unique_ptr<Project> imported = importSong (file, result);
        if (imported == nullptr)
        {
            showError (TRANS ("Could not import the file"), result.result.getErrorMessage());
            return;
        }

        addSong (std::move (imported), {}).content->showImportResult (result);
    }

    void openPack (const juce::File& file)
    {
        juce::String error;
        const std::optional<SoundPack> pack = PackLibrary::readPack (file, error);
        if (!pack.has_value())
        {
            showError (TRANS ("Could not import the pack"), error);
            return;
        }
        if (PackLibrary::getInstance().find (pack->id) == nullptr)
        {
            importPack (pack->name, file);
            return;
        }

        showMessage (
            juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::QuestionIcon)
                .withTitle (TRANS ("Replace the pack?"))
                .withMessage (TRANS ("You already have this pack. Importing replaces your version:") + "\n" + pack->name)
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Replace"), kSaveChanges))
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), kCancel).withRole (juce::MessageBoxButtonRole::cancel)),
            [this, name = pack->name, file] (int result)
            {
                if (result == kSaveChanges)
                {
                    importPack (name, file);
                }
            });
    }

    void importPack (const juce::String& name, const juce::File& file)
    {
        const juce::Result result = PackLibrary::getInstance().importPack (file);
        if (result.failed())
        {
            showError (TRANS ("Could not import the pack"), result.getErrorMessage());
            return;
        }

        showMessage (
            juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::InfoIcon)
                .withTitle (name)
                .withMessage (TRANS ("The pack is ready. You find it in the browser, under \"Packs\" in the instruments and sounds."))
                .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), kCancel).withRole (juce::MessageBoxButtonRole::cancel)),
            nullptr);
    }

    void openProject (const juce::File& file)
    {
        if (file.hasFileExtension (kPackExtension))
        {
            openPack (file);
            return;
        }
        if (isImportedSong (file))
        {
            openImported (file);
            return;
        }

        const Song* open = findSongWithFile (file);
        if (open != nullptr)
        {
            activateSong (open->id);
            return;
        }

        songOpener.open (file);
    }

    std::unique_ptr<Project> loadSong (const juce::File& file)
    {
        juce::String error;
        std::unique_ptr<Project> loaded = io::loadProject (file, error, findMovedSound);
        if (loaded == nullptr)
        {
            showOpenError (error, io::isNewerProject (file));
            return nullptr;
        }

        juce::Logger::writeToLog ("Opened a song with " + juce::String (loaded->getChannels().size()) + " channels");

        removeUnusedPatterns (*loaded);
        return loaded;
    }

    void showOpenError (const juce::String& error, bool needsUpdate)
    {
        if (!needsUpdate)
        {
            showError (TRANS ("Could not open the project"), error);
            return;
        }

        juce::Logger::writeToLog (error);
        showMessage (
            juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::InfoIcon)
                .withTitle (TRANS ("This song needs a newer SYNTRA"))
                .withMessage (error)
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Get the update"), kSaveChanges).withPreferredAction())
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), kCancel).withRole (juce::MessageBoxButtonRole::cancel)),
            [] (int result)
            {
                if (result == kSaveChanges)
                {
                    juce::URL (kReleasesPage).launchInDefaultBrowser();
                }
            });
    }

    void showLoading (const juce::File& file, const juce::String& text)
    {
        shell->startPage.showLoading (file.getFullPathName(), text);
        if (file == juce::File())
        {
            juce::MouseCursor::hideWaitCursor();
        }
        else if (activeId.has_value())
        {
            juce::MouseCursor::showWaitCursor();
        }
    }

    const Song* findSongWithFile (const juce::File& file) const
    {
        for (const std::unique_ptr<Song>& song : songs)
        {
            if (song->file != juce::File() && song->file == file)
                return song.get();
        }

        return nullptr;
    }

    void markSaved (Song& song, const juce::File& file)
    {
        song.file = file;
        song.changes->markSaved();
        song.autosaver->discard();
        settings->addRecentProject (file);
        updateTabs();
    }

    void save (int id, const std::function<void()>& onSaved)
    {
        const Song* song = findSong (id);
        if (song == nullptr)
            return;
        if (song->file == juce::File())
        {
            saveAs (id, onSaved);
            return;
        }

        saveTo (id, song->file, onSaved);
    }

    void saveAs (int id, const std::function<void()>& onSaved)
    {
        const Song* song = findSong (id);
        if (song == nullptr)
            return;

        const juce::File suggestion =
            song->file != juce::File() ? song->file : getStartFolder().getChildFile (juce::File::createLegalFileName (song->getName()));
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Save project"), suggestion.withFileExtension (io::kProjectExtension),
                                                       getProjectWildcard());
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                  juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, id, onSaved] (const juce::FileChooser& result)
                              {
                                  if (result.getResult() != juce::File())
                                  {
                                      saveTo (id, result.getResult().withFileExtension (io::kProjectExtension), onSaved);
                                  }
                              });
    }

    io::SoundStorage getSoundStorage() const { return preferences.savesSounds ? io::SoundStorage::InSong : io::SoundStorage::LinksOnly; }

    void saveTo (int id, const juce::File& file, const std::function<void()>& onSaved)
    {
        Song* song = findSong (id);
        if (song == nullptr)
            return;

        const Song* other = findSongWithFile (file);
        if (other != nullptr && other != song)
        {
            showError (TRANS ("Could not save the project"), TRANS ("This file is open in another tab:") + "\n" + file.getFullPathName());
            return;
        }

        const juce::Result result = io::saveProject (*song->project, file, song->engine.get(), getSoundStorage());
        if (result.failed())
        {
            showError (TRANS ("Could not save the project"), result.getErrorMessage());
            return;
        }

        markSaved (*song, file);
        juce::NullCheckedInvocation::invoke (onSaved);
    }

    juce::File getStartFolder() const
    {
        const Song* active = findSong (activeId);
        if (active != nullptr && active->file.getParentDirectory().isDirectory() && active->file != juce::File())
            return active->file.getParentDirectory();

        const juce::File folder = preferences.getActiveProjectFolder();
        return folder.createDirectory().wasOk() ? folder : folder.getParentDirectory();
    }

    static juce::String getProjectWildcard() { return "*" + io::kProjectExtension; }

    void showError (const juce::String& title, const juce::String& message)
    {
        juce::Logger::writeToLog (title + ": " + message);
        showMessage (juce::MessageBoxOptions()
                         .withIconType (juce::MessageBoxIconType::WarningIcon)
                         .withTitle (title)
                         .withMessage (message)
                         .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), kCancel).withRole (juce::MessageBoxButtonRole::cancel)),
                     nullptr);
    }

    void startMcpServer()
    {
        mcp::setHost (this);
        mcp::registerCoreTools();
        updateMcpServer();
    }

    void updateMcpServer()
    {
        mcpServer.stop();
        mcpError = {};
        if (!preferences.runsMcp)
            return;

        const juce::String error = mcpServer.start (settings->getMcpPort(), settings->getMcpToken());
        if (error.isNotEmpty())
        {
            std::cerr << "MCP server: " << error << std::endl;
            mcpError =
                TRANS ("Port %1 is already in use, maybe by another SYNTRA window.").replace ("%1", juce::String (settings->getMcpPort()));
        }
    }

    McpAccess findMcpAccess() const
    {
        if (mcpError.isNotEmpty())
            return {{}, {}, mcpError};

        return {"http://127.0.0.1:" + juce::String (settings->getMcpPort()) + "/mcp", settings->getMcpToken(), {}};
    }

    void saveDeviceState()
    {
        const Song* active = findSong (activeId);
        if (active == nullptr || settings == nullptr)
            return;

        const std::unique_ptr<juce::XmlElement> state = active->engine->getDeviceManager().createStateXml();
        settings->setAudioDeviceState (state.get());
    }

    void startScreenshot (const juce::String& panel, const juce::String& path)
    {
        screenshotSong = std::make_unique<Song>();
        screenshotSong->project = createDemoProject (starterKit);
        const bool isSheet = panel == kSheetPanelName;
        if (isSheet)
        {
            convertToSheet (*screenshotSong->project, screenshotSong->project->getCurrentPattern(), nullptr);
        }
        screenshotSong->engine = createFakeEngine (screenshotSong->project->getState());
        screenshotSong->content = std::make_unique<MainComponent> (*screenshotSong->project, *screenshotSong->engine);
        juce::Timer::callAfterDelay (kScreenshotDelayMs,
                                     [this, panel = isSheet ? juce::String (kNotesPanelName) : panel, path]
                                     {
                                         setApplicationReturnValue (writeScreenshot (*screenshotSong->content, panel, path) ? 0 : 1);
                                         quit();
                                     });
    }

    static bool writeScreenshot (MainComponent& content, const juce::String& panel, const juce::String& path)
    {
        const juce::Image image = content.screenshot (panel);
        if (image.isNull() || path.isEmpty())
        {
            std::cerr << "Usage: SYNTRA --screenshot <main|browser|channel_rack|piano_roll|sheet_music|playlist|mixer> <out.png>"
                      << std::endl;
            return false;
        }

        const juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile (path);
        juce::MemoryOutputStream png;
        if (juce::PNGImageFormat().writeImageToStream (image, png) && file.replaceWithData (png.getData(), png.getDataSize()))
            return true;

        std::cerr << "Cannot write " << file.getFullPathName() << std::endl;
        return false;
    }

    std::unique_ptr<AppSettings> settings;
    Preferences preferences;
    std::unique_ptr<io::Sessions> sessions;
    std::unique_ptr<io::AppLog> log;
    std::unique_ptr<io::CrashReports> crashReports;
    std::unique_ptr<FolderMerger> merger;
    std::unique_ptr<SyntraLookAndFeel> lookAndFeel;
    std::unique_ptr<Song> screenshotSong;
    std::unique_ptr<MainWindow> mainWindow;
    SongShell* shell = nullptr;
    std::vector<std::unique_ptr<Song>> songs;
    std::optional<int> activeId;
    std::optional<int> lastActiveId;
    std::optional<int> guideSongId;
    int nextSongId = 1;
    SongOpener songOpener;
    juce::Component::SafePointer<juce::DialogWindow> aboutWindow;
    juce::Component::SafePointer<juce::DialogWindow> crashWindow;
    MainComponent::Clipboard clipboard;
    juce::File starterKit;
    std::unique_ptr<HorizontalScroll> horizontalScroll;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ScopedMessageBox messageBox;
    mcp::Server mcpServer;
    juce::String mcpError;
};
} // namespace syntra

START_JUCE_APPLICATION (syntra::SyntraApplication)
