#pragma once
// CONTRACT FILE: identifiers of the SYNTRA project model (docs/PLAN.md §5.1).
// Change only through a PR labelled `contract`. Never rename an existing identifier:
// saved .snt files refer to these strings. Add new ones and bump kSchemaVersion (Migrations.h).

#include <juce_data_structures/juce_data_structures.h>

namespace syntra::ids
{
#define SYNTRA_ID(name) inline const juce::Identifier name{#name};

// ---- Node types -------------------------------------------------------------
SYNTRA_ID (PROJECT)
SYNTRA_ID (CHANNELS)
SYNTRA_ID (CHANNEL)
SYNTRA_ID (MIDI_FX)
SYNTRA_ID (PATTERNS)
SYNTRA_ID (PATTERN)
SYNTRA_ID (NOTELIST)
SYNTRA_ID (NOTE)
SYNTRA_ID (PLAYLIST)
SYNTRA_ID (TRACK)
SYNTRA_ID (CLIP)
SYNTRA_ID (AUDIO_FILES)
SYNTRA_ID (AUDIO_FILE)
SYNTRA_ID (AUTOMATIONS)
SYNTRA_ID (AUTOMATION)
SYNTRA_ID (POINT)
SYNTRA_ID (TEMPO_MAP)
SYNTRA_ID (TEMPO_EVENT)
SYNTRA_ID (TIME_SIGS)
SYNTRA_ID (TIME_SIG)
SYNTRA_ID (MIXER)
SYNTRA_ID (INSERT)
SYNTRA_ID (SLOT)
SYNTRA_ID (ROUTE)
SYNTRA_ID (CONTROLLER_MAPPINGS)
SYNTRA_ID (MAPPING)
SYNTRA_ID (UI_STATE) // owned by Session B, free schema

// ---- Properties ---------------------------------------------------------------
// PROJECT
SYNTRA_ID (schemaVersion)
SYNTRA_ID (savedWith) // version of SYNTRA that wrote the file (see FileFormat)
SYNTRA_ID (name)
SYNTRA_ID (bpm)
SYNTRA_ID (timeSigNum)
SYNTRA_ID (timeSigDen)
SYNTRA_ID (ppq)
SYNTRA_ID (swing)           // 0..1
SYNTRA_ID (masterVolume)    // fader value 0..1, see faderToGain()
SYNTRA_ID (currentPattern)  // id of the pattern played in pattern mode (set without undo)
SYNTRA_ID (selectedChannel) // id of the channel that MIDI keyboards play and record into (set without undo)
SYNTRA_ID (recordQuantize)  // ticks; recorded note starts snap to this grid (0 = off)
SYNTRA_ID (recordMode)      // "overdub" (keep existing notes) | "replace" (clear the channel's notes when a take starts)

// shared
SYNTRA_ID (id)     // uuid string
SYNTRA_ID (colour) // ARGB hex string, e.g. "ff5fa8d3"
SYNTRA_ID (index)

// CHANNEL
SYNTRA_ID (processorType)  // "builtin:<typeId>" | "plugin:<format>:<fileOrIdentifier>:<uid>"
SYNTRA_ID (processorState) // base64 of AudioProcessor::getStateInformation
SYNTRA_ID (mixerInsert)    // int, 0 = master
SYNTRA_ID (volume)         // fader value 0..1
SYNTRA_ID (pan)            // -1..1
SYNTRA_ID (pitch)          // semitones, -48..48
SYNTRA_ID (mute)
SYNTRA_ID (solo)
SYNTRA_ID (type)  // MIDI_FX
SYNTRA_ID (state) // MIDI_FX (base64)

// PATTERN / NOTELIST / NOTE
SYNTRA_ID (lengthTicks)
SYNTRA_ID (editor) // "piano_roll" (default) | "sheet": how the notes of a pattern are written
SYNTRA_ID (channelId)
SYNTRA_ID (keySig) // -7..7 (number of flats < 0 / sharps > 0)
SYNTRA_ID (clef)   // "treble" | "bass" | "alto" | "tenor" | "percussion" | "grand" (treble and bass staff, sheet songs)
SYNTRA_ID (start)
SYNTRA_ID (length)
SYNTRA_ID (key)       // MIDI note 0..127
SYNTRA_ID (velocity)  // 0..1
SYNTRA_ID (finePitch) // cents -100..100
SYNTRA_ID (release)   // release velocity 0..1
SYNTRA_ID (slide)
SYNTRA_ID (voice)      // sheet songs: 0 = first voice, 1 = second voice
SYNTRA_ID (staff)      // sheet songs, "grand" clef: 0 = upper staff, 1 = lower staff
SYNTRA_ID (accidental) // sheet songs: chosen spelling, -2..2 semitones from the natural note (missing = automatic)
// NOTE also uses `muted` (declared with the clip ids): a muted note stays in the pattern but is not played

// PLAYLIST / TRACK / CLIP
SYNTRA_ID (numTracks)
SYNTRA_ID (height)
SYNTRA_ID (kind) // "pattern" | "audio" | "automation"
SYNTRA_ID (track)
SYNTRA_ID (offset)
SYNTRA_ID (refId)
SYNTRA_ID (muted)
SYNTRA_ID (gainDb)
SYNTRA_ID (pitchSemis)
SYNTRA_ID (speed)
SYNTRA_ID (fadeIn)
SYNTRA_ID (fadeOut)
SYNTRA_ID (stretchMode) // "none" | "resample" | "stretch" | "transient" | "speech" | "notes" (pattern clips)

// AUDIO_FILE
SYNTRA_ID (path)
SYNTRA_ID (originalBpm)

// AUTOMATION / POINT
SYNTRA_ID (target) // see docs/PLAN.md §5.1 target grammar
SYNTRA_ID (tick)
SYNTRA_ID (value)   // 0..1
SYNTRA_ID (tension) // -1..1
SYNTRA_ID (shape)   // "linear" | "hold" | "smooth"

// TIME_SIG
SYNTRA_ID (bar)
SYNTRA_ID (num)
SYNTRA_ID (den)

// INSERT / SLOT / ROUTE
SYNTRA_ID (stereoSep) // -1..1
SYNTRA_ID (armed)
SYNTRA_ID (inputDevice)
SYNTRA_ID (monitorInput) // armed insert plays its input (default true)
SYNTRA_ID (bypass)
SYNTRA_ID (mix) // 0..1
SYNTRA_ID (targetInsert)
SYNTRA_ID (level) // fader value 0..1
SYNTRA_ID (isSidechain)

// MAPPING
SYNTRA_ID (deviceName)
SYNTRA_ID (midiChannel)
SYNTRA_ID (cc)
SYNTRA_ID (min)
SYNTRA_ID (max)

#undef SYNTRA_ID
} // namespace syntra::ids
