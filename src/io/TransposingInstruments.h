#pragma once
// Transposing instruments (Session A): which General MIDI instruments are written at another pitch than they sound.

#include "model/Model.h"

namespace syntra::io
{
/** How the written note relates to the sounding note: sounding = written + chromatic semitones. `diatonic` counts the
    same interval in note names (a major second down is chromatic -2, diatonic -1), so written notes are spelled right.
    Both include whole octaves. Instruments that are written as they sound have chromatic == 0. */
struct InstrumentTransposition
{
    int chromatic = 0;
    int diatonic = 0;
    juce::String key; // the instrument's key for its name ("B\xe2\x99\xad" for a trumpet in B flat), empty if none

    bool isTransposing() const { return chromatic != 0; }
    /** Octaves in the interval, rounded towards zero (MusicXML octave-change). */
    int getOctaves() const { return chromatic / 12; }
    /** Change of the key signature in fifths when going from sounding to written notes. */
    int getWrittenFifthsShift() const { return 12 * diatonic - 7 * chromatic; }
    int toWritten (int soundingKey) const { return soundingKey - chromatic; }
    int toSounding (int writtenKey) const { return writtenKey + chromatic; }
};

/** The transposition of a General MIDI program (0..127). Drum kits and unknown programs are not transposed. */
InstrumentTransposition findTransposition (int gmProgram);

/** General MIDI program (0..127) of a channel playing one of the built-in General MIDI sounds, 128 + program for a drum
    kit, -1 if the channel plays something else. */
int findGmProgram (const Channel& channel);

/** findTransposition (findGmProgram (channel)). */
InstrumentTransposition findTransposition (const Channel& channel);

/** The keys a pack instrument can be in, the first one is not transposing. */
const std::vector<InstrumentTransposition>& getInstrumentKeys();

/** The entry of getInstrumentKeys() with `chromatic` semitones, not transposing if there is none. */
InstrumentTransposition findInstrumentKey (int chromatic);

/** `fifths` moved by `shift` fifths, kept between -7 and 7 (G sharp major becomes A flat major). */
int shiftKeySignature (int fifths, int shift);
} // namespace syntra::io
