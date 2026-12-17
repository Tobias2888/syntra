#pragma once
// Audio export (Session A): WAV, FLAC, OGG through JUCE; MP3 and M4A (AAC) through an ffmpeg executable.

#include "io/Render.h"

#include <optional>

namespace syntra::io
{
enum class ExportFormat
{
    Wav,
    Flac,
    Ogg,
    Mp3,
    M4a
};

struct ExportOptions
{
    RenderOptions render; // range, mode, tail, sample rate
    ExportFormat format = ExportFormat::Wav;
    int bitsPerSample = 24; // WAV: 16, 24, 32 (float); FLAC: 16, 24
    int bitrateKbps = 0;    // MP3 / M4A; 0 = default (MP3 320, M4A 256)
    int oggQuality = 8;     // 0..10
    bool normalize = false; // scale so the peak hits normalizeDb
    float normalizeDb = -0.3f;
    bool dither = true; // TPDF dither when writing 16-bit
    bool stems = false; // one file per mixer insert that sounds are routed to
    juce::File ffmpeg;  // empty = findFfmpeg()
};

/** Format for a file extension (.wav, .flac, .ogg, .mp3, .m4a/.aac/.mp4); returns false if unknown. */
bool formatFromExtension (const juce::String& extension, ExportFormat& format);
juce::String extensionFor (ExportFormat);

/** The ffmpeg executable: $SYNTRA_FFMPEG, then next to the running program, then the PATH. Invalid if none. */
juce::File findFfmpeg();

struct ExportResult
{
    std::vector<juce::File> files; // the mix, or one file per stem
    AudioStats stats;              // of the mix (or the first stem)
};

struct ExportPart
{
    juce::File file;
    std::optional<int> insert;
};

std::vector<ExportPart> planExport (const Project& project, const ExportOptions& options, const juce::File& target);
std::unique_ptr<Project> createExportProject (const Project& project, const ExportPart& part);
juce::Result finishExport (juce::AudioBuffer<float>& audio, const ExportOptions& options, const ExportPart& part, ExportResult& result);

/** Renders and writes `target`. With stems, `target` names the folder-and-base name: "<target> - <insert>.<ext>". */
juce::Result exportAudio (const Project&, const ExportOptions&, const juce::File& target, ExportResult* result = nullptr);

/** Writes a buffer in the given format (no rendering). */
juce::Result writeAudioFile (const juce::AudioBuffer<float>&, double sampleRate, const ExportOptions&, const juce::File& file);
} // namespace syntra::io
