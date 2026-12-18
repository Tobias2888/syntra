#pragma once
// MusicXML import/export (Session A). Partwise MusicXML 4.0; import also reads compressed .mxl files.

#include "io/MidiFile.h"
#include "model/Model.h"

namespace syntra::io
{
struct MusicXmlExportOptions
{
    bool song = false;           // true: the playlist; false: one pattern
    juce::String patternId;      // pattern mode: which pattern (empty = current)
    juce::int64 grid = kPpq / 8; // notes are quantized to this (default 1/32 note)
};

/** One part per channel that has notes. Overlapping notes become chords, notes that cross a barline or a change of
    the sounding chord are split and tied. Key signature and clef come from the channel's NOTELIST (sheet mode),
    tempo and time signature from the project. Tuplets are not written (quantized to the grid).
    Transposing instruments (trumpet in B flat, guitar an octave lower ..., see TransposingInstruments.h) are written as
    their players read them: written pitches and key, with a <transpose> element. Channels playing a General MIDI sound
    get a <midi-instrument> with its program.
    A file ending in .mxl is written compressed. */
juce::Result exportMusicXml (const Project&, const MusicXmlExportOptions&, const juce::File& file);
juce::Result writeScore (const juce::XmlElement& score, const juce::File& file);

struct MusicXmlImportOptions
{
    juce::String processorType; // instrument for the new channels (empty = first built-in instrument)
    bool applyTempo = true;     // take tempo and time signature from the score
};

struct MusicXmlImportResult
{
    juce::String patternId;
    juce::StringArray channelIds;
    std::vector<int> instruments;
    int numNotes = 0;
    juce::StringArray warnings; // things that were skipped (grace notes, timewise scores ...)
    juce::String title;         // work-title (or movement-title) of the score, empty if it has none
};

/** Adds one channel per part and a new pattern with all notes (ties joined, chords, backup/forward, voices).
    Parts with a <transpose> element (transposing instruments) are read at sounding pitch and key.
    All changes use `um`. */
juce::Result importMusicXml (Project&, const juce::File& file, const MusicXmlImportOptions&, juce::UndoManager* um,
                             MusicXmlImportResult* result = nullptr);
} // namespace syntra::io
