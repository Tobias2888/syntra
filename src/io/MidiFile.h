#pragma once
// Standard MIDI file import/export (Session A).

#include "model/Model.h"

namespace syntra::io
{
struct MidiExportOptions
{
    bool song = true;       // true: the playlist (song mode); false: one pattern
    juce::String patternId; // pattern mode: which pattern (empty = current)
};

/** Writes a type-1 MIDI file (960 PPQ): a tempo/time-signature track plus one track per channel that has notes.
    Per-note expression (pan, fine pitch, slides) is not exported; velocities and release velocities are. */
juce::Result exportMidiFile (const Project&, const MidiExportOptions&, const juce::File& file);

struct MidiImportOptions
{
    juce::String processorType; // instrument for the new channels (empty = first built-in instrument)
    bool applyTempo = true;     // take tempo and time signature from the file
};

inline constexpr int kUnknownInstrument = -1;
inline constexpr int kFirstDrumKit = 128;

struct MidiImportResult
{
    juce::String patternId;
    juce::StringArray channelIds;
    std::vector<int> instruments;
    int numNotes = 0;
    double bpm = 0.0;
};

/** Adds one channel per MIDI track (type 0 files: per MIDI channel) and a new pattern with all notes.
    All changes use `um`, so the import is one undo step if the caller opened a transaction. */
juce::Result importMidiFile (Project&, const juce::File& file, const MidiImportOptions&, juce::UndoManager* um,
                             MidiImportResult* result = nullptr);
} // namespace syntra::io
