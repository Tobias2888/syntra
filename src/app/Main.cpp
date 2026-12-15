#include "content/StarterKit.h"
#include "engine/EngineFacade.h"
#include "engine/ProcessorRegistry.h"
#include "hosting/PluginManager.h"
#include "instruments/Instruments.h"
#include "io/AppSettings.h"
#include "io/ProjectFile.h"
#include "mcp/McpServer.h"
#include "model/Model.h"
#include "ui/Assets.h"
#include "ui/DemoProject.h"
#include "ui/HorizontalScroll.h"
#include "ui/Localisation.h"
#include "ui/MainComponent.h"
#include "ui/SyntraLookAndFeel.h"

#include <juce_gui_basics/juce_gui_basics.h>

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

    void focusContent()
    {
        const juce::Component::SafePointer<MainWindow> self (this);
        juce::MessageManager::callAsync (
            [self]
            {
                juce::Component* content = self != nullptr ? self->getContentComponent() : nullptr;
                if (content != nullptr && content->isShowing() && !content->isCurrentlyBlockedByAnotherModalComponent() &&
                    !content->hasKeyboardFocus (true))
                {
                    content->grabKeyboardFocus();
                }
            });
    }
};

class ChangeTracker final : private juce::ValueTree::Listener
{
public:
    explicit ChangeTracker (Project& project) : state (project.getState())
    {
        for (const Channel& channel : project.getChannels())
        {
            processorStates[channel.getId()] = channel.getProcessorState();
        }
        state.addListener (this);
    }
    ~ChangeTracker() override { state.removeListener (this); }

    bool hasChanges() const { return changed; }
    void markSaved() { changed = false; }

private:
    void note (const juce::ValueTree& tree)
    {
        for (juce::ValueTree node = tree; node.isValid(); node = node.getParent())
        {
            if (node.hasType (ids::UI_STATE))
                return;
        }

        changed = true;
    }

    void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property) override
    {
        if (property == ids::currentPattern || property == ids::selectedChannel)
            return;

        if (property == ids::processorState)
        {
            const juce::String current = tree[property].toString();
            const juce::String previous = std::exchange (processorStates[tree[ids::id].toString()], current);
            if (previous.isEmpty() || previous == current)
                return;
        }
        note (tree);
    }

    void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree&) override { note (parent); }
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree&, int) override { note (parent); }
    void valueTreeChildOrderChanged (juce::ValueTree& parent, int, int) override { note (parent); }

    juce::ValueTree state;
    std::map<juce::String, juce::String> processorStates;
    bool changed = false;
};

class SyntraApplication final : public juce::JUCEApplication, public mcp::Host
{
public:
    const juce::String getApplicationName() override { return "SYNTRA"; }
    const juce::String getApplicationVersion() override { return SYNTRA_VERSION; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
        setLanguage (getSystemLanguage());
        lookAndFeel = std::make_unique<SyntraLookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel (lookAndFeel.get());
        registerCoreBuiltins();
        registerInstrumentBuiltins();

        const juce::File starterKit = getSoundsFolder().getChildFile ("Starter kit");
        createStarterKit (starterKit);

        const juce::StringArray arguments = getCommandLineParameterArray();
        if (arguments[0] == "--screenshot")
        {
            project = createDemoProject (starterKit);
            startScreenshot (arguments[1], arguments[2]);
            return;
        }

        settings = std::make_unique<AppSettings>();
        preferences = Preferences::load (settings->getProperties());
        if (!doesScaleFitScreen (preferences.scalePercent))
        {
            preferences.scalePercent = 100;
        }
        setLanguage (preferences.getLanguage());
        juce::Desktop::getInstance().setGlobalScaleFactor (static_cast<float> (preferences.scalePercent) / 100.0f);
        PluginManager::getInstance().loadFrom (*settings); // known plugins (scan results)
        horizontalScroll = std::make_unique<HorizontalScroll>();
        mainWindow = std::make_unique<MainWindow> ("SYNTRA");
        replaceProject (createDemoProject (starterKit), {});
        mainWindow->centreWithSize (mainWindow->getWidth(), mainWindow->getHeight());
        mainWindow->setVisible (true);
        mainWindow->focusContent();

        const juce::String path = commandLine.unquoted().trim();
        if (path.endsWithIgnoreCase (io::kProjectExtension))
        {
            openProject (juce::File::getCurrentWorkingDirectory().getChildFile (path));
        }

        startMcpServer();
        settings->save();
    }

    void shutdown() override
    {
        if (settings != nullptr)
            PluginManager::getInstance().saveTo (*settings);
        mcpServer.stop();
        mcp::setHost (nullptr);
        saveDeviceState();
        messageBox = {};
        chooser = nullptr;
        autosaver = nullptr;
        changes = nullptr;
        horizontalScroll = nullptr;
        mainWindow = nullptr;
        screenshotContent = nullptr;
        engine = nullptr;
        project = nullptr;
        if (settings != nullptr)
        {
            settings->save();
        }
        settings = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        lookAndFeel = nullptr;
    }

    void systemRequestedQuit() override
    {
        whenChangesAreHandled ([] { quit(); });
    }

    Project& getProject() override { return *project; }
    EngineFacade& getEngine() override { return *engine; }
    juce::File getProjectFile() const override { return projectFile; }

    void setProjectFile (const juce::File& file) override
    {
        projectFile = file;
        settings->addRecentProject (file);
        changes->markSaved();
        updateTitle();
    }

    juce::File getExportFolder() const override { return getDocumentsFolder().getChildFile ("Exports"); }

    juce::Array<juce::File> getAllowedFolders() const override
    {
        return {getDocumentsFolder(), juce::File::getSpecialLocation (juce::File::userMusicDirectory)};
    }

    juce::String replaceProject (std::unique_ptr<Project> newProject, const juce::File& file) override
    {
        saveDeviceState();
        autosaver = nullptr;
        changes = nullptr;
        mainWindow->clearContentComponent();
        engine = nullptr;

        project = std::move (newProject);
        projectFile = file;
        if (file != juce::File())
        {
            settings->addRecentProject (file);
        }

        engine = createEngine (project->getState(), project->getUndoManager());
        const std::unique_ptr<juce::XmlElement> savedDevice = settings->getAudioDeviceState();
        if (savedDevice != nullptr)
        {
            engine->getDeviceManager().initialise (0, 2, savedDevice.get(), true);
        }

        createContent();
        autosaver = std::make_unique<io::Autosaver> (*project, engine.get(), io::Autosaver::getDefaultDirectory());
        changes = std::make_unique<ChangeTracker> (*project);
        updateTitle();
        return {};
    }

private:
    static constexpr int kScreenshotDelayMs = 400;
    static constexpr int kCancel = 0;
    static constexpr int kSaveChanges = 1;
    static constexpr int kDiscardChanges = 2;

    void createContent()
    {
        std::unique_ptr<MainComponent> content = std::make_unique<MainComponent> (*project, *engine);
        content->fileActions = createFileActions();
        content->setPreferences (preferences);
        content->onPreferencesChanged = [this] (const Preferences& changed) { changePreferences (changed); };
        const juce::Rectangle<int> bounds = mainWindow->getBounds();
        const bool keepSize = mainWindow->isVisible();
        mainWindow->setContentOwned (content.release(), !keepSize);
        if (keepSize)
        {
            mainWindow->setBounds (bounds);
            mainWindow->focusContent();
        }
    }

    void changePreferences (const Preferences& changed)
    {
        const Preferences previous = std::exchange (preferences, changed);
        preferences.store (settings->getProperties());
        settings->save();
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
        mainWindow->clearContentComponent();
        createContent();
        static_cast<MainComponent*> (mainWindow->getContentComponent())->showSettings();
    }

    static juce::File getDocumentsFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SYNTRA");
    }

    MainComponent::FileActions createFileActions()
    {
        const auto later = [this] (std::function<void()> action)
        { return [this, action] { juce::MessageManager::callAsync ([this, action] { whenChangesAreHandled (action); }); }; };
        return {later ([this] { replaceProject (createEmptyProject(), {}); }), later ([this] { chooseProject(); }), [this] { save ({}); },
                [this] { saveAs ({}); }};
    }

    void whenChangesAreHandled (std::function<void()> action)
    {
        if (changes == nullptr || !changes->hasChanges())
        {
            action();
            return;
        }

        const juce::MessageBoxOptions options =
            juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::QuestionIcon)
                .withTitle (TRANS ("Save changes?"))
                .withMessage (TRANS ("Your project has changes that are not saved yet."))
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Save"), kSaveChanges).withPreferredAction())
                .withButton (TRANS ("Don't save"), kDiscardChanges)
                .withButton (juce::MessageBoxButtonOptions (TRANS ("Cancel"), kCancel).withRole (juce::MessageBoxButtonRole::cancel));
        showMessage (options,
                     [this, action] (int result)
                     {
                         if (result == kSaveChanges)
                         {
                             save (action);
                         }
                         if (result == kDiscardChanges)
                         {
                             action();
                         }
                     });
    }

    void showMessage (const juce::MessageBoxOptions& options, std::function<void (int)> onResult)
    {
        setDialogOpen (true);
        messageBox = juce::AlertWindow::showScopedAsync (options.withParentComponent (mainWindow->getContentComponent()),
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
        MainComponent* content = dynamic_cast<MainComponent*> (mainWindow->getContentComponent());
        if (content != nullptr)
        {
            content->setDialogOpen (isOpen);
        }
    }

    void chooseProject()
    {
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Open project"), getStartFolder(), getProjectWildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& result)
                              {
                                  if (result.getResult().existsAsFile())
                                  {
                                      openProject (result.getResult());
                                  }
                              });
    }

    void openProject (const juce::File& file)
    {
        juce::String error;
        std::unique_ptr<Project> loaded = io::loadProject (file, error);
        if (loaded == nullptr)
        {
            showError (TRANS ("Could not open the project"), error);
            return;
        }

        replaceProject (std::move (loaded), file);
    }

    void save (const std::function<void()>& onSaved)
    {
        if (projectFile == juce::File())
        {
            saveAs (onSaved);
            return;
        }

        saveTo (projectFile, onSaved);
    }

    void saveAs (const std::function<void()>& onSaved)
    {
        const juce::String name = project->getName().isNotEmpty() ? project->getName() : TRANS ("Untitled");
        const juce::File suggestion =
            projectFile != juce::File() ? projectFile : getStartFolder().getChildFile (juce::File::createLegalFileName (name));
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Save project"), suggestion.withFileExtension (io::kProjectExtension),
                                                       getProjectWildcard());
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                  juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, onSaved] (const juce::FileChooser& result)
                              {
                                  if (result.getResult() != juce::File())
                                  {
                                      saveTo (result.getResult().withFileExtension (io::kProjectExtension), onSaved);
                                  }
                              });
    }

    void saveTo (const juce::File& file, const std::function<void()>& onSaved)
    {
        const juce::Result result = io::saveProject (*project, file, engine.get());
        if (result.failed())
        {
            showError (TRANS ("Could not save the project"), result.getErrorMessage());
            return;
        }

        setProjectFile (file);
        juce::NullCheckedInvocation::invoke (onSaved);
    }

    juce::File getStartFolder() const
    {
        if (projectFile != juce::File())
            return projectFile.getParentDirectory();

        const juce::File folder = getDocumentsFolder();
        return folder.createDirectory().wasOk() ? folder : folder.getParentDirectory();
    }

    static juce::String getProjectWildcard() { return "*" + io::kProjectExtension; }

    void showError (const juce::String& title, const juce::String& message)
    {
        showMessage (juce::MessageBoxOptions()
                         .withIconType (juce::MessageBoxIconType::WarningIcon)
                         .withTitle (title)
                         .withMessage (message)
                         .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), kCancel).withRole (juce::MessageBoxButtonRole::cancel)),
                     nullptr);
    }

    void updateTitle()
    {
        const juce::String projectName = project->getName().isNotEmpty() ? project->getName() : TRANS ("Untitled");
        mainWindow->setName ("SYNTRA - " + (projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : projectName));
    }

    void startMcpServer()
    {
        mcp::setHost (this);
        mcp::registerCoreTools();
        if (!settings->isMcpEnabled())
            return;

        const juce::String error = mcpServer.start (settings->getMcpPort(), settings->getMcpToken());
        if (error.isNotEmpty())
        {
            std::cerr << "MCP server: " << error << std::endl;
        }
    }

    void saveDeviceState()
    {
        if (engine == nullptr || settings == nullptr)
            return;

        const std::unique_ptr<juce::XmlElement> state = engine->getDeviceManager().createStateXml();
        settings->setAudioDeviceState (state.get());
    }

    void startScreenshot (const juce::String& panel, const juce::String& path)
    {
        engine = createFakeEngine (project->getState());
        screenshotContent = std::make_unique<MainComponent> (*project, *engine);
        juce::Timer::callAfterDelay (kScreenshotDelayMs,
                                     [this, panel, path]
                                     {
                                         setApplicationReturnValue (writeScreenshot (*screenshotContent, panel, path) ? 0 : 1);
                                         quit();
                                     });
    }

    static bool writeScreenshot (MainComponent& content, const juce::String& panel, const juce::String& path)
    {
        const juce::Image image = content.screenshot (panel);
        if (image.isNull() || path.isEmpty())
        {
            std::cerr << "Usage: SYNTRA --screenshot <main|browser|channel_rack|piano_roll|playlist|mixer> <out.png>" << std::endl;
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
    std::unique_ptr<SyntraLookAndFeel> lookAndFeel;
    std::unique_ptr<Project> project;
    std::unique_ptr<EngineFacade> engine;
    std::unique_ptr<io::Autosaver> autosaver;
    std::unique_ptr<ChangeTracker> changes;
    std::unique_ptr<MainComponent> screenshotContent;
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<HorizontalScroll> horizontalScroll;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ScopedMessageBox messageBox;
    juce::File projectFile;
    mcp::Server mcpServer;
};
} // namespace syntra

START_JUCE_APPLICATION (syntra::SyntraApplication)
