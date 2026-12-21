// syntra-cli: headless tools for SYNTRA (Session A).

#include "cli/CommandLine.h"
#include "engine/EngineFacade.h"
#include "engine/ProcessorRegistry.h"
#include "hosting/PluginManager.h"
#include "instruments/Instruments.h"
#include "io/AppSettings.h"
#include "io/Export.h"
#include "io/Flp.h"
#include "io/Json.h"
#include "io/MidiFile.h"
#include "io/MusicXml.h"
#include "io/ProjectFile.h"
#include "io/Render.h"
#include "mcp/McpServer.h"

#include <juce_events/juce_events.h>

#include <csignal>
#include <iostream>

namespace
{
void printHelp()
{
    std::cout << "SYNTRA command line tool " << SYNTRA_VERSION << "\n\n"
              << "Usage:\n"
              << "  syntra-cli render <project.snt> <out.wav|flac|ogg|mp3|m4a> [options]   Render a project to an audio file\n"
              << "      --pattern [name|id]   Render a pattern instead of the song (default: current pattern)\n"
              << "      --loops <n>           Pattern repetitions (default 1)\n"
              << "      --from <beat>         Start of the part to render (song only, default 0 = the beginning)\n"
              << "      --to <beat>           End of the part to render (song only, default: the end of the song)\n"
              << "      --tail <seconds>      Extra time after the end (default 2)\n"
              << "      --rate <hz>           Sample rate (default 48000)\n"
              << "      --bits <16|24|32>     Bit depth (WAV/FLAC, default 24; 32 = float WAV; 16 is dithered)\n"
              << "      --bitrate <kbps>      MP3/M4A bit rate (default 320 / 256; needs ffmpeg)\n"
              << "      --quality <0-10>      OGG quality (default 8)\n"
              << "      --normalize [dB]      Scale so the peak is at dB (default -0.3)\n"
              << "      --no-dither           No dither for 16-bit files\n"
              << "      --stems               One file per mixer insert: <out> - <insert>.<ext>\n"
              << "      --json                Print statistics as JSON\n"
              << "  syntra-cli export-midi <project.snt> <out.mid> [--pattern [name|id]]   Export song or pattern as MIDI\n"
              << "  syntra-cli import-midi <in.mid> <out.snt> [--processor <type>]        New project from a MIDI file\n"
              << "  syntra-cli export-musicxml <project.snt> <out.musicxml> [--pattern [name|id]]   Export as sheet music\n"
              << "  syntra-cli import-musicxml <in.musicxml|mxl> <out.snt> [--processor <type>]   New project from MusicXML\n"
              << "  syntra-cli collect <in.snt> <out.snt>   Copy all samples into the project file (collect & save)\n"
              << "  syntra-cli import-flp <in.flp> <out.snt>   New project from an FL Studio project (best effort)\n"
              << "  syntra-cli export-flp <project.snt> <out.flp>   EXPERIMENTAL: notes, patterns and playlist as an FL project\n"
              << "  syntra-cli serve-mcp [options]    Run the MCP server without a window (for AI clients and tests)\n"
              << "      --port <n>            Port (default: from settings, 47800)\n"
              << "      --token <t>           Bearer token (default: from settings)\n"
              << "      --settings <file>     Use this settings file instead of the user's\n"
              << "      --project <file.snt>  Open this project (default: a new one)\n"
              << "      --export-dir <dir>    Folder for rendered files\n"
              << "      --allow <dir>         Extra folder the AI may open/save in (repeatable)\n"
              << "      --audio               Open the default audio device (otherwise silent)\n"
              << "  syntra-cli --version\n"
              << "  syntra-cli --help\n";
}

juce::String optionValue (const juce::StringArray& args, const juce::String& name, const juce::String& fallback = {})
{
    const int i = args.indexOf (name);
    if (i >= 0 && i + 1 < args.size() && !args[i + 1].startsWith ("--"))
        return args[i + 1];
    return fallback;
}

// ---- serve-mcp ---------------------------------------------------------------------------------
std::atomic<bool> stopRequested{false};

class HeadlessHost final : public syntra::mcp::Host
{
public:
    HeadlessHost (bool withAudio, juce::File exports, juce::Array<juce::File> allowedFolders)
        : audio (withAudio), exportFolder (std::move (exports)), allowed (std::move (allowedFolders))
    {
    }

    ~HeadlessHost() override
    {
        engine = nullptr;
        project = nullptr;
    }

    syntra::Project& getProject() override { return *project; }
    syntra::EngineFacade& getEngine() override { return *engine; }
    juce::File getProjectFile() const override { return projectFile; }
    void setProjectFile (const juce::File& f) override { projectFile = f; }
    juce::File getExportFolder() const override { return exportFolder; }
    juce::Array<juce::File> getAllowedFolders() const override { return allowed; }

    juce::String replaceProject (std::unique_ptr<syntra::Project> p, const juce::File& file) override
    {
        engine = nullptr;
        project = std::move (p);
        projectFile = file;
        syntra::EngineOptions options;
        options.openAudioDevice = audio;
        engine = syntra::createEngine (project->getState(), project->getUndoManager(), options);
        return {};
    }

private:
    bool audio;
    juce::File exportFolder;
    juce::Array<juce::File> allowed;
    std::unique_ptr<syntra::Project> project;
    std::unique_ptr<syntra::EngineFacade> engine;
    juce::File projectFile;
};

class StopPoller final : public juce::Timer
{
public:
    StopPoller() { startTimer (100); }
    void timerCallback() override
    {
        if (stopRequested.load())
            juce::MessageManager::getInstance()->stopDispatchLoop();
    }
};

int serveMcp (const juce::StringArray& args)
{
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto settingsPath = optionValue (args, "--settings");
    auto settings = settingsPath.isNotEmpty() ? std::make_unique<syntra::AppSettings> (cwd.getChildFile (settingsPath))
                                              : std::make_unique<syntra::AppSettings>();

    const int port = optionValue (args, "--port").isNotEmpty() ? optionValue (args, "--port").getIntValue() : settings->getMcpPort();
    const auto token = optionValue (args, "--token").isNotEmpty() ? optionValue (args, "--token") : settings->getMcpToken();
    settings->save();

    const auto documents = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SYNTRA");
    const auto exportDir = optionValue (args, "--export-dir").isNotEmpty() ? cwd.getChildFile (optionValue (args, "--export-dir"))
                                                                           : documents.getChildFile ("Exports");
    juce::Array<juce::File> allowed{documents, juce::File::getSpecialLocation (juce::File::userMusicDirectory)};
    for (int i = 0; i < args.size() - 1; ++i)
        if (args[i] == "--allow")
            allowed.add (cwd.getChildFile (args[i + 1]));

    HeadlessHost host (args.contains ("--audio"), exportDir, allowed);
    const auto projectPath = optionValue (args, "--project");
    if (projectPath.isNotEmpty())
    {
        juce::String error;
        auto project = syntra::io::loadProject (cwd.getChildFile (projectPath), error);
        if (project == nullptr)
        {
            std::cerr << "Could not open " << projectPath << ": " << error << "\n";
            return 2;
        }
        host.replaceProject (std::move (project), cwd.getChildFile (projectPath));
    }
    else
    {
        host.replaceProject (syntra::Project::createDefault(), {});
    }

    syntra::mcp::setHost (&host);
    syntra::PluginManager::getInstance().loadFrom (*settings);
    syntra::mcp::registerCoreTools();

    syntra::mcp::Server server;
    const auto error = server.start (port, token);
    if (error.isNotEmpty())
    {
        std::cerr << error << "\n";
        syntra::mcp::setHost (nullptr);
        return 4;
    }

    std::cout << "SYNTRA MCP server listening on http://127.0.0.1:" << port << "/mcp" << std::endl;
    std::signal (SIGINT, [] (int) { stopRequested = true; });
    std::signal (SIGTERM, [] (int) { stopRequested = true; });

    StopPoller poller;
    juce::MessageManager::getInstance()->runDispatchLoop();

    server.stop();
    syntra::PluginManager::getInstance().saveTo (*settings);
    settings->save();
    syntra::mcp::setHost (nullptr);
    std::cout << "Stopped" << std::endl;
    return 0;
}

int midiCommand (const juce::StringArray& args)
{
    if (args.size() < 3)
    {
        std::cerr << args[0] << " needs an input and an output file\n";
        return 1;
    }
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto input = cwd.getChildFile (args[1]), output = cwd.getChildFile (args[2]);
    juce::String error;

    const bool musicXml = args[0].endsWith ("musicxml");
    if (args[0].startsWith ("export"))
    {
        auto project = syntra::io::loadProject (input, error);
        if (project == nullptr)
        {
            std::cerr << "Could not open " << input.getFullPathName() << ": " << error << "\n";
            return 2;
        }
        syntra::io::MidiExportOptions options;
        if (args.contains ("--pattern"))
        {
            options.song = false;
            const auto which = optionValue (args, "--pattern");
            for (auto& p : project->getPatterns())
                if (which.isNotEmpty() && (p.getId() == which || p.getName() == which))
                    options.patternId = p.getId();
        }
        syntra::io::MusicXmlExportOptions xmlOptions;
        xmlOptions.song = options.song;
        xmlOptions.patternId = options.patternId;
        const auto result =
            musicXml ? syntra::io::exportMusicXml (*project, xmlOptions, output) : syntra::io::exportMidiFile (*project, options, output);
        if (result.failed())
        {
            std::cerr << result.getErrorMessage() << "\n";
            return 3;
        }
        std::cout << "Wrote " << output.getFullPathName() << "\n";
        return 0;
    }

    auto project = syntra::Project::createDefault();
    syntra::io::MidiImportOptions options;
    options.processorType = optionValue (args, "--processor");
    syntra::io::MidiImportResult r;
    juce::String title = input.getFileNameWithoutExtension();
    juce::Result result = juce::Result::ok();
    if (musicXml)
    {
        syntra::io::MusicXmlImportOptions xmlOptions;
        xmlOptions.processorType = options.processorType;
        syntra::io::MusicXmlImportResult xr;
        result = syntra::io::importMusicXml (*project, input, xmlOptions, nullptr, &xr);
        r.numNotes = xr.numNotes;
        r.channelIds = xr.channelIds;
        if (xr.title.isNotEmpty())
            title = xr.title;
        for (auto& w : xr.warnings)
            std::cerr << "Note: " << w << "\n";
    }
    else
        result = syntra::io::importMidiFile (*project, input, options, nullptr, &r);
    if (result.wasOk())
    {
        project->setName (title, nullptr);
        result = syntra::io::saveProject (*project, output);
    }
    if (result.failed())
    {
        std::cerr << result.getErrorMessage() << "\n";
        return 3;
    }
    std::cout << "Imported " << r.numNotes << " notes on " << r.channelIds.size() << " channels into " << output.getFullPathName() << "\n";
    return 0;
}

int importFlpCommand (const juce::StringArray& args)
{
    if (args.size() < 3)
    {
        std::cerr << "import-flp needs <in.flp> and <out.snt>\n";
        return 1;
    }
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto input = cwd.getChildFile (args[1]), output = cwd.getChildFile (args[2]);
    juce::String error;
    syntra::io::FlpImportResult r;
    auto project = syntra::io::importFlp (input, error, &r);
    auto result = project != nullptr ? syntra::io::saveProject (*project, output) : juce::Result::fail (error);
    if (result.failed())
    {
        std::cerr << result.getErrorMessage() << "\n";
        return 3;
    }
    std::cout << "FL Studio " << r.flVersion << ": " << r.numChannels << " channels, " << r.numPatterns << " patterns, " << r.numNotes
              << " notes, " << r.numClips << " playlist clips -> " << output.getFullPathName() << "\n";
    for (auto& line : r.log)
        std::cout << "  " << line << "\n";
    return 0;
}

int render (const juce::StringArray& args)
{
    if (args.size() < 3)
    {
        std::cerr << "render needs <project.snt> and an output file (.wav, .flac, .ogg, .mp3, .m4a)\n";
        return 1;
    }

    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto projectFile = cwd.getChildFile (args[1]);
    const auto outFile = cwd.getChildFile (args[2]);

    juce::String error;
    auto project = syntra::io::loadProject (projectFile, error);
    if (project == nullptr)
    {
        std::cerr << "Could not open " << projectFile.getFullPathName() << ": " << error << "\n";
        return 2;
    }

    syntra::io::RenderOptions options;
    if (args.contains ("--pattern"))
    {
        options.mode = syntra::PlayMode::Pattern;
        const auto which = optionValue (args, "--pattern");
        if (which.isNotEmpty())
        {
            for (auto& p : project->getPatterns())
                if (p.getId() == which || p.getName() == which)
                    options.patternId = p.getId();
            if (options.patternId.isEmpty())
            {
                std::cerr << "No pattern named or with id '" << which << "'\n";
                return 1;
            }
        }
    }
    if (args.contains ("--from") || args.contains ("--to"))
    {
        const auto from = args.contains ("--from") ? optionValue (args, "--from") : juce::String ("0"), to = optionValue (args, "--to");
        const auto isBeat = [] (const juce::String& s)
        { return s.containsAnyOf ("0123456789") && s.containsOnly ("0123456789.") && s.indexOfChar ('.') == s.lastIndexOfChar ('.'); };
        if (options.mode == syntra::PlayMode::Pattern || !isBeat (from) || (args.contains ("--to") && !isBeat (to)))
        {
            std::cerr << "--from and --to need a position in beats and only work for the song, not with --pattern\n";
            return 1;
        }
        options.startTick = (juce::int64) std::llround (from.getDoubleValue() * syntra::kPpq);
        if (to.isNotEmpty())
            options.endTick = (juce::int64) std::llround (to.getDoubleValue() * syntra::kPpq);
        if (syntra::io::renderLengthTicks (*project, options) <= 0)
        {
            std::cerr << "Nothing to render between these beats\n";
            return 1;
        }
    }
    options.patternLoops = optionValue (args, "--loops", "1").getIntValue();
    options.tailSeconds = optionValue (args, "--tail", "2").getDoubleValue();
    options.sampleRate = optionValue (args, "--rate", "48000").getDoubleValue();
    options.bitsPerSample = optionValue (args, "--bits", "24").getIntValue();
    if (options.sampleRate < 8000.0 || options.sampleRate > 384000.0)
    {
        std::cerr << "Unsupported sample rate\n";
        return 1;
    }

    syntra::io::ExportOptions exportOptions;
    exportOptions.render = options;
    if (!syntra::io::formatFromExtension (outFile.getFileExtension(), exportOptions.format))
    {
        std::cerr << "Unknown file type " << outFile.getFileExtension() << " (use .wav, .flac, .ogg, .mp3 or .m4a)\n";
        return 1;
    }
    exportOptions.bitsPerSample = options.bitsPerSample;
    exportOptions.bitrateKbps = optionValue (args, "--bitrate", "0").getIntValue();
    exportOptions.oggQuality = optionValue (args, "--quality", "8").getIntValue();
    exportOptions.normalize = args.contains ("--normalize");
    exportOptions.normalizeDb = (float) optionValue (args, "--normalize", "-0.3").getDoubleValue();
    exportOptions.dither = !args.contains ("--no-dither");
    exportOptions.stems = args.contains ("--stems");

    syntra::io::ExportResult exported;
    const auto result = syntra::io::exportAudio (*project, exportOptions, outFile, &exported);
    if (result.failed())
    {
        std::cerr << "Render failed: " << result.getErrorMessage() << "\n";
        return 3;
    }
    const auto& stats = exported.stats;

    if (args.contains ("--json"))
    {
        auto v = stats.toVar();
        v.getDynamicObject()->setProperty ("file", exported.files.front().getFullPathName());
        juce::Array<juce::var> files;
        for (auto& f : exported.files)
            files.add (f.getFullPathName());
        v.getDynamicObject()->setProperty ("files", files);
        std::cout << syntra::toJson (v).replace ("\r\n", "\n") << "\n"; // the stream adds its own line ends
    }
    else
    {
        for (auto& f : exported.files)
            std::cout << "Wrote " << f.getFullPathName() << "\n";
        std::cout << "  duration " << juce::String (stats.durationSeconds, 2) << " s, peak " << juce::String (stats.peakDb(), 1)
                  << " dBFS, RMS " << juce::String (stats.rmsDb(), 1) << " dBFS, loudness " << juce::String (stats.lufs, 1) << " LUFS"
                  << (stats.clippedSamples > 0 ? ", CLIPPING (" + juce::String (stats.clippedSamples) + " samples)" : juce::String())
                  << (stats.silent ? ", SILENT" : "") << "\n";
    }
    return 0;
}
} // namespace

int main (int argc, char* argv[])
{
    const auto args = syntra::getCommandLineArguments (argc, argv);

    if (args.contains ("--version") || args.contains ("-v"))
    {
        std::cout << "syntra-cli " << SYNTRA_VERSION << "\n";
        return 0;
    }

    if (args.isEmpty() || args.contains ("--help") || args.contains ("-h"))
    {
        printHelp();
        return 0;
    }

    juce::ScopedJuceInitialiser_GUI juceInit;
    syntra::registerCoreBuiltins();
    syntra::registerInstrumentBuiltins();

    if (args[0] == "render")
        return render (args);
    if (args[0] == "import-flp")
        return importFlpCommand (args);
    if (args[0] == "collect")
    {
        if (args.size() < 3)
        {
            std::cerr << "collect needs <in.snt> and <out.snt>\n";
            return 1;
        }
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        juce::String error;
        auto project = syntra::io::loadProject (cwd.getChildFile (args[1]), error);
        if (project == nullptr)
        {
            std::cerr << error << "\n";
            return 2;
        }
        syntra::io::SaveOptions options;
        options.collectSamples = true;
        syntra::io::SaveReport report;
        const auto out = cwd.getChildFile (args[2]);
        if (const auto result = syntra::io::saveProject (*project, out, nullptr, options, &report); result.failed())
        {
            std::cerr << result.getErrorMessage() << "\n";
            return 3;
        }
        std::cout << "Wrote " << out.getFullPathName() << " with " << report.collected.size() << " samples\n";
        for (auto& m : report.missing)
            std::cout << "  missing: " << m << "\n";
        return report.missing.isEmpty() ? 0 : 4;
    }
    if (args[0] == "export-flp")
    {
        if (args.size() < 3)
        {
            std::cerr << "export-flp needs <project.snt> and <out.flp>\n";
            return 1;
        }
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        juce::String error;
        auto project = syntra::io::loadProject (cwd.getChildFile (args[1]), error);
        if (project == nullptr)
        {
            std::cerr << error << "\n";
            return 2;
        }
        syntra::io::FlpExportResult r;
        const auto result = syntra::io::exportFlp (*project, cwd.getChildFile (args[2]), &r);
        if (result.failed())
        {
            std::cerr << result.getErrorMessage() << "\n";
            return 3;
        }
        std::cout << "Wrote " << cwd.getChildFile (args[2]).getFullPathName() << " (experimental)\n";
        for (auto& line : r.log)
            std::cout << "  " << line << "\n";
        return 0;
    }
    if (args[0] == "serve-mcp")
        return serveMcp (args);
    if (args[0] == "export-midi" || args[0] == "import-midi" || args[0] == "export-musicxml" || args[0] == "import-musicxml")
        return midiCommand (args);

    std::cerr << "Unknown command: " << args[0] << "\n\n";
    printHelp();
    return 1;
}
