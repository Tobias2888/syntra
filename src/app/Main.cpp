// SYNTRA application entry point. Session B owns src/app; this is Session A's M0/M1 version
// (temporary window, audio device persistence, MCP server). Session B: restructure freely, but keep
// the mcp::Host implementation, AppSettings handling and the MCP server start/stop.

#include "engine/EngineFacade.h"
#include "engine/ProcessorRegistry.h"
#include "engine/TestToneInstrument.h"
#include "instruments/Instruments.h"
#include "io/AppSettings.h"
#include "io/ProjectFile.h"
#include "mcp/McpServer.h"
#include "model/Model.h"
#include "ui/MainComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow (juce::String name) : DocumentWindow (std::move (name), juce::Colour (0xff2b3035), DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, true);
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class SyntraApplication final : public juce::JUCEApplication, public mcp::Host
{
public:
    const juce::String getApplicationName() override { return "SYNTRA"; }
    const juce::String getApplicationVersion() override { return SYNTRA_VERSION; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
        registerCoreBuiltins();
        registerInstrumentBuiltins();

        mainWindow = std::make_unique<MainWindow> ("SYNTRA");

        std::unique_ptr<Project> initial;
        juce::File initialFile;
        const auto arg = commandLine.unquoted().trim();
        if (arg.endsWithIgnoreCase (io::kProjectExtension))
        {
            juce::String error;
            initialFile = juce::File::getCurrentWorkingDirectory().getChildFile (arg);
            initial = io::loadProject (initialFile, error);
            if (initial == nullptr)
            {
                DBG ("Could not open " << arg << ": " << error);
                initialFile = juce::File();
            }
        }
        if (initial == nullptr)
        {
            initial = Project::createDefault();
            initial->addChannel ("Test Tone", makeBuiltinProcessorType (TestToneInstrument::kTypeId), nullptr);
            initial->getUndoManager().clearUndoHistory();
        }
        replaceProject (std::move (initial), initialFile);
        mainWindow->centreWithSize (mainWindow->getWidth(), mainWindow->getHeight());
        mainWindow->setVisible (true);

        mcp::setHost (this);
        mcp::registerCoreTools();
        if (settings.isMcpEnabled())
        {
            const auto error = mcpServer.start (settings.getMcpPort(), settings.getMcpToken());
            if (error.isNotEmpty())
                DBG ("MCP server: " << error);
        }
        settings.save();
    }

    void shutdown() override
    {
        mcpServer.stop();
        mcp::setHost (nullptr);
        saveDeviceState();
        autosaver = nullptr;
        mainWindow = nullptr;
        engine = nullptr;
        project = nullptr;
        settings.save();
    }

    void systemRequestedQuit() override { quit(); }

    // ---- mcp::Host ---------------------------------------------------------------------------
    Project& getProject() override { return *project; }
    EngineFacade& getEngine() override { return *engine; }
    juce::File getProjectFile() const override { return projectFile; }
    void setProjectFile (const juce::File& f) override
    {
        projectFile = f;
        settings.addRecentProject (f);
    }

    juce::File getExportFolder() const override { return documentsFolder().getChildFile ("Exports"); }

    juce::Array<juce::File> getAllowedFolders() const override
    {
        return {documentsFolder(), juce::File::getSpecialLocation (juce::File::userMusicDirectory)};
    }

    juce::String replaceProject (std::unique_ptr<Project> newProject, const juce::File& file) override
    {
        saveDeviceState();
        autosaver = nullptr;
        if (mainWindow != nullptr)
            mainWindow->clearContentComponent();
        engine = nullptr;

        project = std::move (newProject);
        projectFile = file;
        if (file != juce::File())
            settings.addRecentProject (file);

        engine = createEngine (project->getState(), project->getUndoManager());
        if (auto saved = settings.getAudioDeviceState())
            engine->getDeviceManager().initialise (0, 2, saved.get(), true);

        autosaver = std::make_unique<io::Autosaver> (*project, engine.get(), io::Autosaver::getDefaultDirectory());

        const auto channels = project->getChannels();
        const auto previewChannel = channels.empty() ? juce::String() : channels.front().getId();
        mainWindow->setContentOwned (new MainComponent (*engine, *project, previewChannel), true);
        mainWindow->setName ("SYNTRA - " + (project->getName().isNotEmpty() ? project->getName() : juce::String ("Untitled")));
        return {};
    }

private:
    static juce::File documentsFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SYNTRA");
    }

    void saveDeviceState()
    {
        if (engine != nullptr)
            if (auto xml = engine->getDeviceManager().createStateXml())
                settings.setAudioDeviceState (xml.get());
    }

    AppSettings settings;
    std::unique_ptr<Project> project;
    std::unique_ptr<EngineFacade> engine;
    std::unique_ptr<io::Autosaver> autosaver;
    std::unique_ptr<MainWindow> mainWindow;
    juce::File projectFile;
    mcp::Server mcpServer;
};
} // namespace syntra

START_JUCE_APPLICATION (syntra::SyntraApplication)
