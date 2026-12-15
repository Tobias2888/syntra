#pragma once
// Internal to Session A. Turns patterns and the playlist into flat, sorted event lists that the
// audio thread can play without touching the model. Built on the message thread.

#include "model/Model.h"

#include <map>
#include <vector>

namespace syntra
{
struct SeqEvent
{
    juce::int64 tick = 0;
    int channel = 0;           // index into RenderSnapshot::channels
    juce::uint8 status = 0x90; // 0x90 note on, 0x80 note off
    juce::uint8 key = 60;
    juce::uint8 velocity = 100;

    bool isNoteOn() const noexcept { return (status & 0xf0) == 0x90; }
};

/** A looping event list. Events are sorted by tick, note-offs before note-ons at the same tick.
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
};
using ChannelPlayMap = std::map<juce::String, ChannelPlayInfo>;

/** Swing: every second 16th note is delayed by swing * kMaxSwingTicks. */
inline constexpr juce::int64 kMaxSwingTicks = kPpq / 8;

/** Compiles one pattern (pattern mode). Notes are cut at the pattern end. */
CompiledSequence compilePattern (const Pattern&, const ChannelPlayMap&, float swing);

/** Compiles the playlist (song mode): pattern clips on unmuted tracks, cut at clip boundaries.
    The length is the end of the last clip rounded up to a whole bar (at least one bar). */
CompiledSequence compileSong (const Project&, const ChannelPlayMap&, float swing);

/** Applies swing to a tick position. */
juce::int64 applySwing (juce::int64 tick, float swing) noexcept;
} // namespace syntra
