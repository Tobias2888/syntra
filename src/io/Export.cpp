#include "io/Export.h"

#include "io/ProgramFolder.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <random>
#include <set>

namespace syntra::io
{
bool formatFromExtension (const juce::String& extension, ExportFormat& format)
{
    const auto e = extension.trimCharactersAtStart (".").toLowerCase();
    if (e == "wav" || e == "wave")
        format = ExportFormat::Wav;
    else if (e == "flac")
        format = ExportFormat::Flac;
    else if (e == "ogg")
        format = ExportFormat::Ogg;
    else if (e == "mp3")
        format = ExportFormat::Mp3;
    else if (e == "m4a" || e == "aac" || e == "mp4")
        format = ExportFormat::M4a;
    else
        return false;
    return true;
}

juce::String extensionFor (ExportFormat f)
{
    switch (f)
    {
    case ExportFormat::Wav:
        return ".wav";
    case ExportFormat::Flac:
        return ".flac";
    case ExportFormat::Ogg:
        return ".ogg";
    case ExportFormat::Mp3:
        return ".mp3";
    case ExportFormat::M4a:
        return ".m4a";
    }
    return ".wav";
}

juce::File findFfmpeg()
{
#if JUCE_WINDOWS
    const juce::String name = "ffmpeg.exe";
#else
    const juce::String name = "ffmpeg";
#endif
    if (auto env = juce::SystemStats::getEnvironmentVariable ("SYNTRA_FFMPEG", {}); env.isNotEmpty())
        if (juce::File f (env); f.existsAsFile())
            return f;

    const auto exeDir = getProgramFolder();
    for (auto dir : {exeDir, exeDir.getChildFile ("ffmpeg"), exeDir.getParentDirectory().getChildFile ("Resources")})
        if (auto f = dir.getChildFile (name); f.existsAsFile())
            return f;

    auto path = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}),
#if JUCE_WINDOWS
                                               ";",
#else
                                               ":",
#endif
                                               "\"");
#if JUCE_MAC
    path.addArray ({"/opt/homebrew/bin", "/usr/local/bin"}); // apps started from the Finder get a short PATH
#endif
    for (auto& dir : path)
        if (dir.isNotEmpty())
            if (auto f = juce::File (dir).getChildFile (name); f.existsAsFile())
                return f;
    return {};
}

namespace
{
    void applyDither16 (juce::AudioBuffer<float>& buffer)
    {
        // TPDF dither of +-1 LSB at 16 bit; fixed seed so exports are reproducible
        std::mt19937 rng (12345u);
        std::uniform_real_distribution<float> dist (-0.5f, 0.5f);
        constexpr float lsb = 1.0f / 32768.0f;
        for (int c = 0; c < buffer.getNumChannels(); ++c)
        {
            auto* d = buffer.getWritePointer (c);
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                d[i] += (dist (rng) + dist (rng)) * lsb;
        }
    }

    juce::Result writeWithJuce (const juce::AudioBuffer<float>& buffer, double sampleRate, const ExportOptions& options,
                                const juce::File& file)
    {
        std::unique_ptr<juce::AudioFormat> format;
        auto writerOptions = juce::AudioFormatWriterOptions{}.withSampleRate (sampleRate).withNumChannels (buffer.getNumChannels());
        int bits = options.bitsPerSample;
        switch (options.format)
        {
        case ExportFormat::Wav:
            format = std::make_unique<juce::WavAudioFormat>();
            bits = bits == 16 || bits == 32 ? bits : 24;
            writerOptions = writerOptions.withBitsPerSample (bits).withSampleFormat (
                bits == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                           : juce::AudioFormatWriterOptions::SampleFormat::integral);
            break;
        case ExportFormat::Flac:
            format = std::make_unique<juce::FlacAudioFormat>();
            bits = bits == 16 ? 16 : 24;
            writerOptions = writerOptions.withBitsPerSample (bits);
            break;
        case ExportFormat::Ogg:
        {
            format = std::make_unique<juce::OggVorbisAudioFormat>();
            bits = 32;
            writerOptions =
                writerOptions.withQualityOptionIndex (juce::jlimit (0, format->getQualityOptions().size() - 1, options.oggQuality));
            break;
        }
        default:
            return juce::Result::fail ("not a JUCE format");
        }

        juce::AudioBuffer<float> data (buffer);
        if (bits == 16 && options.dither)
            applyDither16 (data);

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        if (!static_cast<juce::FileOutputStream&> (*stream).openedOk())
            return juce::Result::fail ("Could not write " + file.getFullPathName());
        auto writer = format->createWriterFor (stream, writerOptions);
        if (writer == nullptr)
            return juce::Result::fail ("Could not create a " + format->getFormatName() + " writer");
        if (!writer->writeFromAudioSampleBuffer (data, 0, data.getNumSamples()))
            return juce::Result::fail ("Writing " + file.getFullPathName() + " failed");
        return juce::Result::ok();
    }

    juce::Result writeWithFfmpeg (const juce::AudioBuffer<float>& buffer, double sampleRate, const ExportOptions& options,
                                  const juce::File& file)
    {
        const auto ffmpeg = options.ffmpeg.existsAsFile() ? options.ffmpeg : findFfmpeg();
        if (!ffmpeg.existsAsFile())
            return juce::Result::fail ("MP3 and M4A export need ffmpeg. Install it (Linux: your package manager, "
                                       "macOS: brew install ffmpeg) or set SYNTRA_FFMPEG to the ffmpeg program.");

        // float WAV in between: no quality loss before the encoder
        juce::TemporaryFile temp (".wav");
        ExportOptions wav = options;
        wav.format = ExportFormat::Wav;
        wav.bitsPerSample = 32;
        if (auto r = writeWithJuce (buffer, sampleRate, wav, temp.getFile()); r.failed())
            return r;

        const bool mp3 = options.format == ExportFormat::Mp3;
        const int kbps = options.bitrateKbps > 0 ? juce::jlimit (32, 320, options.bitrateKbps) : (mp3 ? 320 : 256);
        juce::StringArray args{ffmpeg.getFullPathName(),        "-hide_banner", "-loglevel", "error", "-y", "-i",
                               temp.getFile().getFullPathName()};
        args.addArray (mp3 ? juce::StringArray{"-c:a", "libmp3lame"} : juce::StringArray{"-c:a", "aac", "-movflags", "+faststart"});
        args.addArray ({"-b:a", juce::String (kbps) + "k", file.getFullPathName()});

        file.deleteFile();
        juce::ChildProcess process;
        if (!process.start (args, juce::ChildProcess::wantStdErr | juce::ChildProcess::wantStdOut))
            return juce::Result::fail ("Could not start " + ffmpeg.getFullPathName());
        const auto output = process.readAllProcessOutput(); // waits until it exits
        if (process.getExitCode() != 0 || !file.existsAsFile())
            return juce::Result::fail ("ffmpeg failed: " + output.trim().substring (0, 500));
        return juce::Result::ok();
    }

    void normalize (juce::AudioBuffer<float>& buffer, float targetDb)
    {
        const float peak = buffer.getMagnitude (0, buffer.getNumSamples());
        if (peak > 1.0e-6f)
            buffer.applyGain (juce::Decibels::decibelsToGain (juce::jmin (0.0f, targetDb)) / peak);
    }
} // namespace

juce::Result writeAudioFile (const juce::AudioBuffer<float>& buffer, double sampleRate, const ExportOptions& options,
                             const juce::File& file)
{
    if (!file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create " + file.getParentDirectory().getFullPathName());
    if (options.format == ExportFormat::Mp3 || options.format == ExportFormat::M4a)
        return writeWithFfmpeg (buffer, sampleRate, options, file);
    return writeWithJuce (buffer, sampleRate, options, file);
}

static void applyPatternSolos (Project& project)
{
    const juce::StringArray soloed = project.getSoloedChannelIds();
    for (Pattern& pattern : project.getPatterns())
    {
        const bool hasSolo = pattern.hasSolo();
        for (NoteList& list : pattern.getNoteLists())
        {
            const bool isReplaced = hasSolo || soloed.contains (list.getChannelId());
            if (isReplaced && !pattern.isHeard (list, project.findChannel (list.getChannelId()).isMuted()))
            {
                list.clear (nullptr);
            }
        }
    }
    for (Pattern& pattern : project.getPatterns())
    {
        for (NoteList& list : pattern.getNoteLists())
        {
            list.setSolo (false, nullptr);
        }
    }
    for (const juce::String& id : soloed)
    {
        project.findChannel (id).setMuted (false, nullptr);
    }
}

std::vector<ExportPart> planExport (const Project& project, const ExportOptions& options, const juce::File& target)
{
    const juce::String extension = extensionFor (options.format);
    if (!options.stems)
        return {{target.hasFileExtension (extension.substring (1)) ? target : target.withFileExtension (extension), std::nullopt}};

    std::set<int> inserts;
    const juce::StringArray soloed = project.getSoloedChannelIds();
    for (const Channel& channel : project.getChannels())
    {
        if (!channel.isMuted() || soloed.contains (channel.getId()))
        {
            inserts.insert (channel.getMixerInsert());
        }
    }
    for (const Clip& clip : project.getClips())
    {
        if (clip.getKind() == "audio" && !clip.isMuted())
        {
            inserts.insert (clip.getMixerInsert());
        }
    }

    const juce::String base = target.getParentDirectory().getChildFile (target.getFileNameWithoutExtension()).getFullPathName();
    std::vector<ExportPart> parts;
    std::set<juce::String> usedNames;
    for (const int index : inserts)
    {
        juce::String name = index == 0 ? juce::String ("Master") : project.getInsert (index).getName();
        if (name.isEmpty())
        {
            name = "Insert " + juce::String (index);
        }
        name = juce::File::createLegalFileName (name);
        if (!usedNames.insert (name.toLowerCase()).second)
        {
            name << " (" << index << ")";
            usedNames.insert (name.toLowerCase());
        }
        parts.push_back ({juce::File (base + " - " + name + extension), index});
    }
    return parts;
}

std::unique_ptr<Project> createExportProject (const Project& project, const ExportPart& part)
{
    std::unique_ptr<Project> copy = std::make_unique<Project> (project.getStateCopy());
    if (!part.insert.has_value())
        return copy;

    applyPatternSolos (*copy);
    for (Channel& channel : copy->getChannels())
    {
        if (channel.getMixerInsert() != *part.insert)
        {
            channel.setMuted (true, nullptr);
        }
    }
    for (Clip& clip : copy->getClips())
    {
        if (clip.getKind() == "audio" && clip.getMixerInsert() != *part.insert)
        {
            clip.setMuted (true, nullptr);
        }
    }
    return copy;
}

juce::Result finishExport (juce::AudioBuffer<float>& audio, const ExportOptions& options, const ExportPart& part, ExportResult& result)
{
    if (options.normalize)
    {
        normalize (audio, options.normalizeDb);
    }

    const juce::Result written = writeAudioFile (audio, options.render.sampleRate, options, part.file);
    if (written.failed())
        return written;

    if (result.files.empty())
    {
        result.stats = analyse (audio, options.render.sampleRate);
    }
    result.files.push_back (part.file);
    return juce::Result::ok();
}

juce::Result exportAudio (const Project& project, const ExportOptions& options, const juce::File& target, ExportResult* result)
{
    ExportResult local;
    ExportResult& written = result != nullptr ? *result : local;
    written = {};
    for (const ExportPart& part : planExport (project, options, target))
    {
        juce::AudioBuffer<float> audio;
        const juce::Result rendered = renderToBuffer (*createExportProject (project, part), options.render, audio);
        if (rendered.failed())
            return rendered;

        const juce::Result finished = finishExport (audio, options, part, written);
        if (finished.failed())
            return finished;
    }

    if (written.files.empty())
        return juce::Result::fail ("Nothing to export: no unmuted channels or audio clips");

    return juce::Result::ok();
}
} // namespace syntra::io
