#include "engine/ProcessorRegistry.h"
#include "io/Export.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace syntra;

namespace
{
std::unique_ptr<Project> twoChannelProject()
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (1920, nullptr); // 1 s
    auto a = project->addChannel ("Low", "builtin:testtone", nullptr);
    auto b = project->addChannel ("High", "builtin:testtone", nullptr);
    a.setMixerInsert (1, nullptr);
    b.setMixerInsert (2, nullptr);
    project->getInsert (2).setName ("Lead", nullptr);
    pattern.getNoteList (a.getId(), true, nullptr).addNote (0, 960, 57, 0.8f, nullptr);
    pattern.getNoteList (b.getId(), true, nullptr).addNote (0, 960, 81, 0.8f, nullptr);
    return project;
}

io::ExportOptions patternOptions (io::ExportFormat format)
{
    io::ExportOptions o;
    o.format = format;
    o.render.mode = PlayMode::Pattern;
    o.render.tailSeconds = 0.5;
    return o;
}
} // namespace

TEST_CASE ("File extensions map to export formats", "[io][export]")
{
    io::ExportFormat f;
    CHECK ((io::formatFromExtension (".FLAC", f) && f == io::ExportFormat::Flac));
    CHECK ((io::formatFromExtension ("aac", f) && f == io::ExportFormat::M4a));
    CHECK_FALSE (io::formatFromExtension (".xyz", f));
    CHECK (io::extensionFor (io::ExportFormat::Ogg) == ".ogg");
}

TEST_CASE ("Export writes WAV, FLAC and OGG that read back like the render", "[io][export]")
{
    auto project = twoChannelProject();
    juce::TemporaryFile folder;
    const auto [format, bits, tolerance] =
        GENERATE (std::make_tuple (io::ExportFormat::Wav, 16, 1.0e-3f), std::make_tuple (io::ExportFormat::Wav, 32, 1.0e-6f),
                  std::make_tuple (io::ExportFormat::Flac, 24, 1.0e-5f), std::make_tuple (io::ExportFormat::Ogg, 0, 0.05f));
    auto options = patternOptions (format);
    options.bitsPerSample = bits;
    io::ExportResult result;
    REQUIRE (io::exportAudio (*project, options, folder.getFile().getChildFile ("mix"), &result).wasOk());
    REQUIRE (result.files.size() == 1);
    CHECK (result.files[0].getFileExtension() == io::extensionFor (format));

    juce::AudioBuffer<float> direct, read;
    REQUIRE (io::renderToBuffer (*project, options.render, direct).wasOk());
    double rate = 0.0;
    REQUIRE (io::readAudioFile (result.files[0], read, rate).wasOk());
    CHECK (rate == 48000.0);
    CHECK (std::abs (read.getNumSamples() - direct.getNumSamples()) < 2048); // OGG may pad
    CHECK (std::abs (result.stats.peak - read.getMagnitude (0, read.getNumSamples())) < tolerance * 4 + 1.0e-3f);
    if (format != io::ExportFormat::Ogg)
        CHECK (std::abs (read.getSample (0, 1000) - direct.getSample (0, 1000)) < tolerance);
}

TEST_CASE ("Export can normalize and split into stems", "[io][export]")
{
    auto project = twoChannelProject();
    juce::TemporaryFile folder;

    auto options = patternOptions (io::ExportFormat::Wav);
    options.normalize = true;
    options.normalizeDb = -1.0f;
    io::ExportResult mix;
    REQUIRE (io::exportAudio (*project, options, folder.getFile().getChildFile ("song.wav"), &mix).wasOk());
    CHECK (std::abs (mix.stats.peakDb() + 1.0f) < 0.01f);

    options.normalize = false;
    options.stems = true;
    io::ExportResult stems;
    REQUIRE (io::exportAudio (*project, options, folder.getFile().getChildFile ("song.wav"), &stems).wasOk());
    REQUIRE (stems.files.size() == 2);
    CHECK (stems.files[0].getFileName() == "song - Insert 1.wav");
    CHECK (stems.files[1].getFileName() == "song - Lead.wav");

    // the stems add up to the mix
    juce::AudioBuffer<float> full, a, b;
    double rate;
    REQUIRE (io::renderToBuffer (*project, options.render, full).wasOk());
    REQUIRE (io::readAudioFile (stems.files[0], a, rate).wasOk());
    REQUIRE (io::readAudioFile (stems.files[1], b, rate).wasOk());
    CHECK (a.getMagnitude (0, a.getNumSamples()) > 0.05f);
    CHECK (b.getMagnitude (0, b.getNumSamples()) > 0.05f);
    float maxError = 0.0f;
    for (int i = 0; i < juce::jmin (full.getNumSamples(), a.getNumSamples(), b.getNumSamples()); ++i)
        maxError = std::max (maxError, std::abs (full.getSample (0, i) - a.getSample (0, i) - b.getSample (0, i)));
    CHECK (maxError < 1.0e-4f); // 24-bit files
}

TEST_CASE ("A solo in a pattern is heard in the export and its stems", "[io][export][solo]")
{
    const std::unique_ptr<Project> project = twoChannelProject();
    const std::vector<Channel> channels = project->getChannels();
    Channel lead = channels.back();
    Pattern pattern = project->getCurrentPattern();
    io::ExportOptions options = patternOptions (io::ExportFormat::Wav);
    const auto render = [&] (const Project& source)
    {
        juce::AudioBuffer<float> audio;
        REQUIRE (io::renderToBuffer (source, options.render, audio).wasOk());
        return audio;
    };
    const auto isSame = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float difference = 0.0f;
        for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
        {
            difference = juce::jmax (difference, std::abs (a.getSample (0, i) - b.getSample (0, i)));
        }
        return difference < 1.0e-5f;
    };

    const juce::AudioBuffer<float> both = render (*project);
    Project onlyLead (project->getStateCopy());
    onlyLead.getChannels().front().setMuted (true, nullptr);
    const juce::AudioBuffer<float> expected = render (onlyLead);
    CHECK_FALSE (isSame (both, expected));

    lead.setMuted (GENERATE (false, true), nullptr);
    pattern.getNoteList (lead.getId(), false, nullptr).setSolo (true, nullptr);
    CHECK (isSame (render (*project), expected));

    options.stems = true;
    const juce::File target = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("solo.wav");
    for (const io::ExportPart& part : io::planExport (*project, options, target))
    {
        const juce::AudioBuffer<float> stem = render (*io::createExportProject (*project, part));
        const bool isLead = part.insert == lead.getMixerInsert();
        CHECK ((isLead ? isSame (stem, expected) : stem.getMagnitude (0, stem.getNumSamples()) < 1.0e-5f));
    }
}

TEST_CASE ("MP3 and M4A export through ffmpeg", "[io][export][ffmpeg]")
{
    if (!io::findFfmpeg().existsAsFile())
        SKIP ("ffmpeg not installed");
    auto project = twoChannelProject();
    juce::TemporaryFile folder;
    for (auto format : {io::ExportFormat::Mp3, io::ExportFormat::M4a})
    {
        io::ExportResult result;
        auto options = patternOptions (format);
        options.bitrateKbps = 192;
        const auto r = io::exportAudio (*project, options, folder.getFile().getChildFile ("song"), &result);
        INFO (r.getErrorMessage());
        REQUIRE (r.wasOk());
        REQUIRE (result.files[0].existsAsFile());
        CHECK (result.files[0].getSize() > 5000);
        if (format == io::ExportFormat::Mp3) // JUCE reads MP3; M4A only through the OS (not on Linux)
        {
            juce::AudioBuffer<float> read;
            double rate;
            REQUIRE (io::readAudioFile (result.files[0], read, rate).wasOk());
            CHECK (read.getMagnitude (0, read.getNumSamples()) > 0.1f);
        }
    }
}
