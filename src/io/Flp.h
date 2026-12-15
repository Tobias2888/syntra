#pragma once
// FL Studio project (.flp) import, best effort (Session A). The format is undocumented; the event layout follows the
// research of the PyFLP project. What is read: tempo, time signature, title, channels (name, sampler sample, mixer
// insert, volume, pan), patterns with notes (velocity, pan, release, fine pitch, slides), the playlist of the first
// arrangement (pattern and audio clips, track names) and mixer insert names, volumes and pans. Plugins, their states,
// effects and automation clips are not carried over; the import log lists what was replaced or skipped.

#include "model/Model.h"

namespace syntra::io
{
struct FlpImportResult
{
    juce::String flVersion;
    int numChannels = 0, numPatterns = 0, numNotes = 0, numClips = 0;
    juce::StringArray log; // replaced or skipped parts, for the user
};

/** A new project from an .flp file; nullptr and `error` on failure. */
std::unique_ptr<Project> importFlp (const juce::File& file, juce::String& error, FlpImportResult* result = nullptr);

/** Same, from the file's bytes. Samples FL cannot point to directly (placeholders, Windows paths) are looked up by
    file name in `searchFolder` and its subfolders (the project's folder when importing a file). */
std::unique_ptr<Project> importFlp (const juce::MemoryBlock& data, const juce::String& name, juce::String& error,
                                    FlpImportResult* result = nullptr, const juce::File& searchFolder = {});
} // namespace syntra::io
