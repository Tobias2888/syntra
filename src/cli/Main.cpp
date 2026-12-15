// syntra-cli: headless tools for SYNTRA (Session A).

#include "engine/ProcessorRegistry.h"
#include "instruments/Instruments.h"
#include "io/Json.h"
#include "io/ProjectFile.h"
#include "io/Render.h"

#include <juce_events/juce_events.h>

#include <iostream>

namespace
{
void printHelp()
{
    std::cout << "SYNTRA command line tool " << SYNTRA_VERSION << "\n\n"
              << "Usage:\n"
              << "  syntra-cli render <project.snt> <out.wav> [options]   Render a project to a WAV file\n"
              << "      --pattern [name|id]   Render a pattern instead of the song (default: current pattern)\n"
              << "      --loops <n>           Pattern repetitions (default 1)\n"
              << "      --tail <seconds>      Extra time after the end (default 2)\n"
              << "      --rate <hz>           Sample rate (default 48000)\n"
              << "      --bits <16|24|32>     Bit depth (default 24; 32 = float)\n"
              << "      --json                Print statistics as JSON\n"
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

int render (const juce::StringArray& args)
{
    if (args.size() < 3)
    {
        std::cerr << "render needs <project.snt> and <out.wav>\n";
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
    options.patternLoops = optionValue (args, "--loops", "1").getIntValue();
    options.tailSeconds = optionValue (args, "--tail", "2").getDoubleValue();
    options.sampleRate = optionValue (args, "--rate", "48000").getDoubleValue();
    options.bitsPerSample = optionValue (args, "--bits", "24").getIntValue();
    if (options.sampleRate < 8000.0 || options.sampleRate > 384000.0)
    {
        std::cerr << "Unsupported sample rate\n";
        return 1;
    }

    syntra::io::AudioStats stats;
    const auto result = syntra::io::renderToWavFile (*project, options, outFile, &stats);
    if (result.failed())
    {
        std::cerr << "Render failed: " << result.getErrorMessage() << "\n";
        return 3;
    }

    if (args.contains ("--json"))
    {
        auto v = stats.toVar();
        v.getDynamicObject()->setProperty ("file", outFile.getFullPathName());
        std::cout << syntra::toJson (v) << "\n";
    }
    else
    {
        std::cout << "Wrote " << outFile.getFullPathName() << "\n"
                  << "  duration " << juce::String (stats.durationSeconds, 2) << " s, peak " << juce::String (stats.peakDb(), 1)
                  << " dBFS, RMS " << juce::String (stats.rmsDb(), 1) << " dBFS, loudness " << juce::String (stats.lufs, 1) << " LUFS"
                  << (stats.clippedSamples > 0 ? ", CLIPPING (" + juce::String (stats.clippedSamples) + " samples)" : juce::String())
                  << (stats.silent ? ", SILENT" : "") << "\n";
    }
    return 0;
}
} // namespace

int main (int argc, char* argv[])
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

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

    std::cerr << "Unknown command: " << args[0] << "\n\n";
    printHelp();
    return 1;
}
