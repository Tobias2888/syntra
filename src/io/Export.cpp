#include "io/Export.h"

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

    const auto exeDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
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

juce::Result exportAudio (const Project& project, const ExportOptions& options, const juce::File& target, ExportResult* result)
{
    ExportResult local;
    auto& out = result != nullptr ? *result : local;
    out = {};

    auto exportOne = [&] (const Project& source, const juce::File& file) -> juce::Result
    {
        juce::AudioBuffer<float> buffer;
        if (auto r = renderToBuffer (source, options.render, buffer); r.failed())
            return r;
        if (options.normalize)
            normalize (buffer, options.normalizeDb);
        if (auto r = writeAudioFile (buffer, options.render.sampleRate, options, file); r.failed())
            return r;
        if (out.files.empty())
            out.stats = analyse (buffer, options.render.sampleRate);
        out.files.push_back (file);
        return juce::Result::ok();
    };

    const auto ext = extensionFor (options.format);
    if (!options.stems)
        return exportOne (project, target.hasFileExtension (ext.substring (1)) ? target : target.withFileExtension (ext));

    // Stems: one render per insert that channels or audio clips feed, with everything else muted. Each stem goes
    // through its whole mixer path, master effects included, so the stems add up to the mix (apart from effects
    // that react to the level, like compressors).
    std::set<int> inserts;
    for (auto& ch : project.getChannels())
        if (!ch.isMuted())
            inserts.insert (ch.getMixerInsert());
    for (auto& clip : project.getClips())
        if (clip.getKind() == "audio" && !clip.isMuted())
            inserts.insert (clip.getMixerInsert());

    const auto base = target.getParentDirectory().getChildFile (target.getFileNameWithoutExtension());
    for (int index : inserts)
    {
        juce::String error;
        auto copy = Project::fromXmlString (project.toXmlString(), error);
        if (copy == nullptr)
            return juce::Result::fail (error);
        for (auto& ch : copy->getChannels())
            if (ch.getMixerInsert() != index)
                ch.setMuted (true, nullptr);
        for (auto& clip : copy->getClips())
            if (clip.getKind() == "audio" && clip.getMixerInsert() != index)
                clip.setMuted (true, nullptr);

        auto name = index == 0 ? juce::String ("Master") : project.getInsert (index).getName();
        if (name.isEmpty())
            name = "Insert " + juce::String (index);
        name = juce::File::createLegalFileName (name);
        if (auto r = exportOne (*copy, juce::File (base.getFullPathName() + " - " + name + ext)); r.failed())
            return r;
    }
    if (out.files.empty())
        return juce::Result::fail ("Nothing to export: no unmuted channels or audio clips");
    return juce::Result::ok();
}
} // namespace syntra::io
