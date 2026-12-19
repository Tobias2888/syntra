#include "ui/SongNotes.h"

#include "engine/Sequence.h"
#include "ui/ChannelActions.h"

#include <algorithm>
#include <map>
#include <set>

namespace syntra
{
namespace
{
    constexpr double kSmoothing = 0.12;
    constexpr double kLargestDrift = static_cast<double> (kPpq) * 0.2;

    struct ClipPart
    {
        juce::Range<juce::int64> pattern;
        juce::int64 played = 0;
    };

    std::vector<ClipPart> getClipParts (const Clip& clip, const Pattern& pattern)
    {
        const double speed = clip.getSpeed();
        const juce::int64 patternLength = juce::jmax (static_cast<juce::int64> (1), pattern.getLengthTicks());
        const juce::int64 length = std::llround (static_cast<double> (clip.getLength()) * speed);
        juce::int64 position = std::llround (static_cast<double> (clip.getOffset()) * speed) % patternLength;
        std::vector<ClipPart> parts;
        for (juce::int64 played = 0; played < length;)
        {
            const juce::int64 part = juce::jmin (patternLength - position, length - played);
            parts.push_back ({juce::Range<juce::int64>::withStartAndLength (position, part), played});
            played += part;
            position = 0;
        }

        return parts;
    }

    int getClipPitch (const Clip& clip)
    {
        const juce::String mode = clip.getStretchMode();
        return mode == "none" || mode == "resample" ? 0 : juce::roundToInt (clip.getPitchSemis());
    }

    std::vector<NoteSpan> cutSpans (std::vector<NoteSpan> spans, juce::Range<juce::int64> range, float swing)
    {
        std::vector<NoteSpan> result;
        for (NoteSpan span : spans)
        {
            const juce::int64 length = span.end - span.start;
            span.start = applySwing (span.start, swing);
            span.end = juce::jmin (span.start + length, range.getEnd());
            if (range.contains (span.start) && span.end > span.start)
            {
                result.push_back (span);
            }
        }

        return result;
    }

    std::set<juce::String> findMelodicChannels (const Project& project)
    {
        std::set<juce::String> melodic;
        for (const Pattern& pattern : project.getPatterns())
        {
            for (const NoteList& list : pattern.getNoteLists())
            {
                const std::vector<Note> notes = list.getNotes();
                if (std::any_of (notes.begin(), notes.end(), [] (const Note& note) { return note.getKey() != kStepKey || note.isSlide(); }))
                {
                    melodic.insert (list.getChannelId());
                }
            }
        }

        return melodic;
    }
} // namespace

std::vector<SongNote> collectSongNotes (const Project& project)
{
    std::map<int, bool> mutedTracks;
    for (const Track& track : project.getTracks())
    {
        mutedTracks[track.getIndex()] = track.isMuted();
    }
    std::map<juce::String, Channel> channels;
    for (const Channel& channel : project.getChannels())
    {
        channels.emplace (channel.getId(), channel);
    }

    const std::set<juce::String> melodic = findMelodicChannels (project);
    std::vector<SongNote> result;
    for (const Clip& clip : project.getClips())
    {
        const Pattern pattern = clip.getKind() == "pattern" ? project.findPattern (clip.getRefId()) : Pattern();
        if (!pattern.isValid() || clip.isMuted() || mutedTracks[clip.getTrack()])
            continue;

        const double speed = clip.getSpeed();
        const int pitch = getClipPitch (clip);
        const std::vector<ClipPart> parts = getClipParts (clip, pattern);
        for (const NoteList& list : pattern.getNoteLists())
        {
            const std::map<juce::String, Channel>::const_iterator channel = channels.find (list.getChannelId());
            if (channel == channels.end() || !pattern.isHeard (list, channel->second.isMuted()))
                continue;

            const bool drum = melodic.count (channel->first) == 0;
            const std::vector<NoteSpan> spans = getSpans (list.getNotes());
            for (const ClipPart& part : parts)
            {
                const juce::int64 shift = part.played - part.pattern.getStart();
                const auto toSong = [&clip, shift, speed] (double tick)
                { return static_cast<double> (clip.getStart()) + (tick + static_cast<double> (shift)) / speed; };
                for (HeardNote& note : traceNotes (cutSpans (spans, part.pattern, project.getSwing())).heard)
                {
                    note.span.start = std::llround (toSong (static_cast<double> (note.span.start)));
                    note.span.end = std::llround (toSong (static_cast<double> (note.span.end)));
                    note.span.key += pitch;
                    for (PitchPoint& point : note.points)
                    {
                        point.tick = toSong (point.tick);
                        point.key += static_cast<float> (pitch);
                    }
                    result.push_back ({std::move (note), channel->second.getColourValue(), clip.getTrack(), channel->first, drum});
                }
            }
        }
    }

    std::stable_sort (result.begin(), result.end(),
                      [] (const SongNote& a, const SongNote& b) { return a.note.span.start < b.note.span.start; });
    return result;
}

double SmoothTick::update (const TransportState& transport)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double elapsed = now - std::exchange (lastMs, now);
    const double tick = static_cast<double> (transport.tick);
    const double predicted = shown + elapsed * transport.bpm * static_cast<double> (kPpq) / 60000.0;
    const bool isLost = !transport.playing || std::abs (tick - predicted) > kLargestDrift;
    shown = isLost ? tick : predicted + (tick - predicted) * kSmoothing;
    return shown;
}
} // namespace syntra
