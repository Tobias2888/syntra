#include "engine/Sequence.h"

#include <algorithm>

namespace syntra
{
size_t CompiledSequence::lowerBound (juce::int64 t) const noexcept
{
    auto it = std::lower_bound (events.begin(), events.end(), t, [] (const SeqEvent& e, juce::int64 v) { return e.tick < v; });
    return (size_t) std::distance (events.begin(), it);
}

juce::int64 applySwing (juce::int64 tick, float swing) noexcept
{
    if (swing <= 0.0f)
        return tick;
    constexpr juce::int64 sixteenth = kPpq / 4;
    const auto posInPair = tick % (2 * sixteenth);
    if (posInPair < sixteenth)
        return tick; // first 16th of each pair is never moved
    // Second 16th: shift by up to kMaxSwingTicks, scaled down linearly towards the end of the 16th
    const auto intoStep = posInPair - sixteenth;
    const double factor = 1.0 - (double) intoStep / (double) sixteenth;
    return tick + (juce::int64) std::llround (swing * (float) kMaxSwingTicks * factor);
}

namespace
{
    void addNote (std::vector<SeqEvent>& out, juce::int64 start, juce::int64 end, int channel, int key, float velocity)
    {
        if (end <= start)
            return;
        const auto k = (juce::uint8) juce::jlimit (0, 127, key);
        const auto v = (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f));
        out.push_back ({start, channel, 0x90, k, v});
        out.push_back ({end, channel, 0x80, k, 0});
    }

    void sortEvents (std::vector<SeqEvent>& events)
    {
        std::stable_sort (events.begin(), events.end(),
                          [] (const SeqEvent& a, const SeqEvent& b)
                          {
                              if (a.tick != b.tick)
                                  return a.tick < b.tick;
                              return !a.isNoteOn() && b.isNoteOn(); // offs first
                          });
    }

    /** Adds the notes of `pattern` that fall in [from, to) of the pattern timeline, shifted by `shift`. */
    void addPatternNotes (std::vector<SeqEvent>& out, const Pattern& pattern, const ChannelPlayMap& channels, float swing, juce::int64 from,
                          juce::int64 to, juce::int64 shift)
    {
        for (auto& list : pattern.getNoteLists())
        {
            auto it = channels.find (list.getChannelId());
            if (it == channels.end() || it->second.index < 0)
                continue;
            const auto& info = it->second;

            for (auto& note : list.getNotes())
            {
                const auto start = applySwing (note.getStart(), swing);
                if (start < from || start >= to)
                    continue;
                const auto end = juce::jmin (start + note.getLength(), to);
                addNote (out, start + shift, end + shift, info.index, note.getKey() + info.transpose, note.getVelocity());
            }
        }
    }
} // namespace

CompiledSequence compilePattern (const Pattern& pattern, const ChannelPlayMap& channels, float swing)
{
    CompiledSequence seq;
    if (!pattern.isValid())
        return seq;
    seq.length = pattern.getLengthTicks();
    addPatternNotes (seq.events, pattern, channels, swing, 0, seq.length, 0);
    sortEvents (seq.events);
    return seq;
}

CompiledSequence compileSong (const Project& project, const ChannelPlayMap& channels, float swing)
{
    CompiledSequence seq;

    std::map<int, bool> mutedTracks;
    for (auto& t : project.getTracks())
        mutedTracks[t.getIndex()] = t.isMuted();

    std::map<juce::String, Pattern> patterns;
    for (auto& p : project.getPatterns())
        patterns[p.getId()] = p;

    juce::int64 songEnd = 0;
    for (auto& clip : project.getClips())
    {
        songEnd = juce::jmax (songEnd, clip.getStart() + clip.getLength());
        if (clip.getKind() != "pattern" || clip.isMuted() || mutedTracks[clip.getTrack()])
            continue;

        auto it = patterns.find (clip.getRefId());
        if (it == patterns.end())
            continue;

        // The clip shows the pattern timeline from `offset` for `length` ticks (no looping inside a clip).
        const auto from = clip.getOffset();
        const auto to = juce::jmin (from + clip.getLength(), it->second.getLengthTicks());
        addPatternNotes (seq.events, it->second, channels, swing, from, to, clip.getStart() - from);
    }

    const juce::int64 bar = (juce::int64) kPpq * project.getTimeSigNumerator() * 4 / juce::jmax (1, project.getTimeSigDenominator());
    seq.length = juce::jmax (bar, ((songEnd + bar - 1) / bar) * bar);
    sortEvents (seq.events);
    return seq;
}
} // namespace syntra
