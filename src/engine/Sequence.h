#pragma once
// Internal to Session A. Turns patterns and the playlist into flat, sorted event lists that the
// audio thread can play without touching the model. Built on the message thread.

#include "engine/NoteStretch.h"
#include "model/Model.h"

#include <map>
#include <vector>

namespace syntra
{
/** Pitch bend range used by the sequencer on every MIDI channel (MPE default for member channels).
    Built-in instruments must interpret pitch bend with this range. See BuiltinProcessor.h. */
inline constexpr double kPitchBendRangeSemitones = 48.0;

/** One MIDI event of a compiled sequence. */
struct SeqEvent
{
    juce::int64 tick = 0;
    int channel = 0;            // index into RenderSnapshot::channels (not the MIDI channel)
    juce::uint8 status = 0x90;  // full MIDI status byte incl. MIDI channel: note on/off, CC (0xB0), pitch bend (0xE0)
    juce::uint8 key = 60;       // data byte 1 (key, controller number, pitch bend LSB)
    juce::uint8 velocity = 100; // data byte 2 (velocity, release velocity, controller value, pitch bend MSB)
    juce::int64 length = 0;     // note-ons only: ticks until the matching note-off (identifies the note across edits)
    NoteStretch stretch;

    bool isNoteOn() const noexcept { return (status & 0xf0) == 0x90; }
    bool isNoteOff() const noexcept { return (status & 0xf0) == 0x80; }
    int midiChannel() const noexcept { return (status & 0x0f) + 1; }
};

/** A looping event list. Events are sorted by tick; at the same tick: note-offs, then controllers/pitch bend, then note-ons.
    Note-offs may sit exactly at `length` (they are sent when the loop wraps). */
struct CompiledSequence
{
    juce::int64 length = 0;
    std::vector<SeqEvent> events;

    /** First event with tick >= t. */
    size_t lowerBound (juce::int64 t) const noexcept;
};

/** Maps channel ids to snapshot channel indices; channels without an entry are skipped. */
using ChannelIndexMap = std::map<juce::String, int>;

struct ChannelPlayInfo
{
    int index = -1;
    int transpose = 0; // semitones (channel pitch)
    bool playsRecordings = false;
    bool followsSolo = false;
    bool isMuted = false;

    bool plays (const Pattern& pattern, const NoteList& list) const { return !followsSolo || pattern.isHeard (list, isMuted); }
};
using ChannelPlayMap = std::map<juce::String, ChannelPlayInfo>;

/** Swing: every second 16th note is delayed by swing * kMaxSwingTicks. */
inline constexpr juce::int64 kMaxSwingTicks = kPpq / 8;

/** Compiles one pattern (pattern mode). Notes are cut at the pattern end. */
CompiledSequence compilePattern (const Pattern&, const ChannelPlayMap&, float swing);

/** Compiles the playlist (song mode): pattern clips on unmuted tracks, cut at clip boundaries; a clip longer
    than its pattern repeats the pattern.
    The length is the end of the last clip rounded up to a whole bar (at least one bar). */
CompiledSequence compileSong (const Project&, const ChannelPlayMap&, float swing);

/** For playback only: overlapping notes on the same key and MIDI channel all end with the last of them. A note-off names
    only the key, so the end of a short note would otherwise cut the longer one it lies on. Exports keep the written lengths. */
void holdOverlappingNotes (CompiledSequence&);

inline constexpr double kAutomationMinBpm = 20.0, kAutomationMaxBpm = 300.0;

inline double automationToBpm (float value) noexcept
{
    return kAutomationMinBpm + (double) value * (kAutomationMaxBpm - kAutomationMinBpm);
}

/** One piece of an automation curve on the song timeline. */
struct AutomationSegment
{
    juce::int64 start = 0, end = 0; // [start, end): where this segment is active
    float from = 0.0f, to = 0.0f;   // normalized values at curveStart and curveEnd
    float tension = 0.0f;           // -1..1, bends the curve
    int shape = 0;                  // 0 linear, 1 hold (stay at `from`), 2 smooth (S-curve)
    // The whole curve between two automation points. A clip edge can cut it: then [start, end) is only part of
    // [curveStart, curveEnd), and the bend is still computed over the whole curve. curveEnd <= curveStart = same as start/end.
    juce::int64 curveStart = 0, curveEnd = 0;

    /** Value of the curve at `tick` (clamped to the curve's span). */
    float valueAt (double tick) const noexcept;
};

/** A compiled automation clip set for one target. Values are normalized 0..1. */
struct AutomationLane
{
    std::vector<AutomationSegment> segments; // sorted, non-overlapping

    /** Value at `tick`; false if the tick is before the first segment (automation not active yet).
        After a segment ends the value holds until the next one starts. */
    bool valueAt (double tick, float& value) const noexcept;
};

/** Builds a lane from an automation's points and the playlist clips that use it (kind "automation"). */
AutomationLane compileAutomation (const Automation&, const std::vector<Clip>& clips);

struct ClipLevel
{
    juce::int64 start = 0;
    juce::int64 end = 0;
    juce::int64 fadeIn = 0;
    juce::int64 fadeOut = 0;
    float gain = 1.0f;

    bool isActive (double tick) const noexcept { return tick >= (double) start && tick < (double) end; }
    float levelAt (double tick) const noexcept;
};

std::map<int, std::vector<ClipLevel>> compileClipLevels (const Project& project, const ChannelPlayMap& channels);

/** Applies swing to a tick position. */
juce::int64 applySwing (juce::int64 tick, float swing) noexcept;
} // namespace syntra
