#include "engine/Sequence.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
#include <set>
#include <tuple>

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
    int eventOrder (const SeqEvent& e) noexcept
    {
        const auto type = e.status & 0xf0;
        if (type == 0x80)
            return 0; // note-offs first
        if (type == 0x90)
            return 2; // note-ons last
        return 1;     // controllers and pitch bend set up the note before it starts
    }

    void sortEvents (std::vector<SeqEvent>& events)
    {
        std::stable_sort (events.begin(), events.end(),
                          [] (const SeqEvent& a, const SeqEvent& b)
                          {
                              if (a.tick != b.tick)
                                  return a.tick < b.tick;
                              return eventOrder (a) < eventOrder (b);
                          });
    }

    juce::uint8 midiByte (int v) { return (juce::uint8) juce::jlimit (0, 127, v); }

    void addPitchBend (std::vector<SeqEvent>& out, juce::int64 tick, int channelIndex, int midiChannel, double semitones)
    {
        const int value = juce::jlimit (0, 16383, 8192 + juce::roundToInt (semitones / kPitchBendRangeSemitones * 8191.0));
        out.push_back (
            {tick, channelIndex, (juce::uint8) (0xe0 | (midiChannel - 1)), (juce::uint8) (value & 0x7f), (juce::uint8) (value >> 7)});
    }

    struct PlacedNote
    {
        juce::int64 start, end;
        int key;
        Note note;
        int midiChannel = 1;
        double bend = 0.0; // current pitch bend in semitones (fine pitch + slides)
    };

    /** Adds the notes of one note list that start in [from, to) of the pattern timeline, shifted by `shift`.
        Plain notes play on MIDI channel 1. Notes with pan, fine pitch or a slide get their own member channel
        (2..16, MPE style) with CC 10 (pan) and pitch bend (range kPitchBendRangeSemitones) before the note-on.
        Slide notes do not start a note: they glide the notes sounding at their start towards their own key. */
    void addNoteList (std::vector<SeqEvent>& out, const NoteList& list, const ChannelPlayInfo& info, float swing, juce::int64 from,
                      juce::int64 to, juce::int64 shift)
    {
        std::vector<PlacedNote> notes, slides;
        for (auto& note : list.getNotes())
        {
            if (note.isMuted())
                continue;
            const auto start = applySwing (note.getStart(), swing);
            if (start < from || start >= to)
                continue;
            PlacedNote p{start, juce::jmin (start + note.getLength(), to), juce::jlimit (0, 127, note.getKey() + info.transpose), note};
            if (p.end <= p.start)
                continue;
            (note.isSlide() ? slides : notes).push_back (p);
        }
        if (notes.empty())
            return;

        auto byStart = [] (const PlacedNote& a, const PlacedNote& b) { return a.start < b.start; };
        std::sort (notes.begin(), notes.end(), byStart);
        std::sort (slides.begin(), slides.end(), byStart);

        auto isSlid = [&] (const PlacedNote& n)
        {
            for (auto& s : slides)
                if (s.start >= n.start && s.start < n.end)
                    return true;
            return false;
        };

        // member channel allocation: a channel is free again once its previous note has ended
        std::array<juce::int64, 17> busyUntil{};
        int nextChannel = 2;
        for (auto& n : notes)
        {
            const bool expressive = n.note.getPan() != 0.0f || n.note.getFinePitch() != 0.0f || isSlid (n);
            if (!expressive)
                continue;
            int chosen = -1;
            for (int i = 0; i < 15 && chosen < 0; ++i)
            {
                const int ch = 2 + (nextChannel - 2 + i) % 15;
                if (busyUntil[(size_t) ch] <= n.start)
                    chosen = ch;
            }
            if (chosen < 0) // all 15 busy: reuse the one that frees up first
            {
                chosen = 2;
                for (int ch = 3; ch <= 16; ++ch)
                    if (busyUntil[(size_t) ch] < busyUntil[(size_t) chosen])
                        chosen = ch;
            }
            nextChannel = chosen + 1 > 16 ? 2 : chosen + 1;
            busyUntil[(size_t) chosen] = n.end;
            n.midiChannel = chosen;
            n.bend = n.note.getFinePitch() / 100.0;
        }

        for (auto& n : notes)
        {
            const auto ch0 = (juce::uint8) (n.midiChannel - 1);
            if (n.midiChannel > 1)
            {
                out.push_back ({n.start + shift, info.index, (juce::uint8) (0xb0 | ch0), 10,
                                midiByte (64 + juce::roundToInt (n.note.getPan() * 63.0f))});
                addPitchBend (out, n.start + shift, info.index, n.midiChannel, n.bend);
            }
            const auto key = (juce::uint8) n.key;
            out.push_back ({n.start + shift, info.index, (juce::uint8) (0x90 | ch0), key,
                            midiByte (juce::jmax (1, juce::roundToInt (n.note.getVelocity() * 127.0f))), n.end - n.start});
            out.push_back (
                {n.end + shift, info.index, (juce::uint8) (0x80 | ch0), key, midiByte (juce::roundToInt (n.note.getRelease() * 127.0f))});
        }

        // slides: pitch bend ramps on the channels of the notes sounding at the slide start
        constexpr juce::int64 rampStep = kPpq / 32;
        for (auto& s : slides)
        {
            for (auto& n : notes)
            {
                if (n.midiChannel < 2 || s.start < n.start || s.start >= n.end)
                    continue;
                const double startBend = n.bend;
                const double target = juce::jlimit (-kPitchBendRangeSemitones, kPitchBendRangeSemitones,
                                                    (double) (s.key - n.key) + n.note.getFinePitch() / 100.0);
                const auto rampEnd = juce::jmin (s.end, n.end);
                const auto length = juce::jmax ((juce::int64) 1, rampEnd - s.start);
                for (juce::int64 t = s.start + rampStep; t < rampEnd; t += rampStep)
                    addPitchBend (out, t + shift, info.index, n.midiChannel,
                                  startBend + (target - startBend) * (double) (t - s.start) / (double) length);
                addPitchBend (out, rampEnd + shift, info.index, n.midiChannel, target);
                n.bend = target;
            }
        }
    }

    /** Adds the notes of `pattern` that fall in [from, to) of the pattern timeline, shifted by `shift`. */
    void addPatternNotes (std::vector<SeqEvent>& out, const Pattern& pattern, const ChannelPlayMap& channels, float swing, juce::int64 from,
                          juce::int64 to, juce::int64 shift)
    {
        for (auto& list : pattern.getNoteLists())
        {
            auto it = channels.find (list.getChannelId());
            if (it == channels.end() || it->second.index < 0 || !it->second.plays (pattern, list))
                continue;
            addNoteList (out, list, it->second, swing, from, to, shift);
        }
    }

    void addScaledClip (std::vector<SeqEvent>& out, const Pattern& pattern, const ChannelPlayMap& channels, float swing, const Clip& clip,
                        double speed)
    {
        std::vector<SeqEvent> events;
        const juce::int64 patternLength = juce::jmax ((juce::int64) 1, pattern.getLengthTicks());
        const juce::int64 length = juce::jmax ((juce::int64) 1, (juce::int64) std::llround ((double) clip.getLength() * speed));
        juce::int64 position = (juce::int64) std::llround ((double) clip.getOffset() * speed) % patternLength;
        for (juce::int64 done = 0, guard = 0; done < length && guard < 4096; ++guard)
        {
            const juce::int64 segment = juce::jmin (patternLength - position, length - done);
            addPatternNotes (events, pattern, channels, swing, position, position + segment, done - position);
            done += segment;
            position = 0;
        }

        const juce::String mode = clip.getStretchMode();
        const int pitch = mode == "none" || mode == "resample" ? 0 : juce::jlimit (-48, 48, juce::roundToInt (clip.getPitchSemis()));
        const bool movesNotesOnly = mode == "notes";
        const NoteStretch stretch{(float) speed, NoteStretch::getMode (mode), (juce::int8) pitch};
        std::set<int> recordings;
        for (const ChannelPlayMap::value_type& channel : channels)
        {
            if (channel.second.playsRecordings && !movesNotesOnly)
            {
                recordings.insert (channel.second.index);
            }
        }

        const auto scale = [speed] (juce::int64 tick) { return (juce::int64) std::llround ((double) tick / speed); };
        for (SeqEvent event : events)
        {
            const juce::int64 tick = event.tick;
            if (recordings.count (event.channel) > 0)
            {
                event.stretch = stretch;
            }
            else if (event.isNoteOn() || event.isNoteOff())
            {
                event.key = midiByte (event.key + pitch);
            }
            event.tick = clip.getStart() + juce::jmin (scale (tick), clip.getLength());
            event.length = event.length > 0 ? juce::jmax ((juce::int64) 1, scale (tick + event.length) - scale (tick)) : 0;
            out.push_back (event);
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

        // The clip shows the pattern timeline from `offset` for `length` ticks; the pattern repeats to fill the clip.
        const auto patternLength = juce::jmax ((juce::int64) 1, it->second.getLengthTicks());
        const double speed = clip.getSpeed();
        const bool transposes = NoteStretch::getMode (clip.getStretchMode()) > 0 || clip.getStretchMode() == "notes";
        if (std::abs (speed - 1.0) > 1.0e-6 || (transposes && juce::roundToInt (clip.getPitchSemis()) != 0))
        {
            addScaledClip (seq.events, it->second, channels, swing, clip, speed);
            continue;
        }
        auto patternPos = clip.getOffset() % patternLength;
        for (juce::int64 inClip = 0, guard = 0; inClip < clip.getLength() && guard < 4096; ++guard)
        {
            const auto segment = juce::jmin (patternLength - patternPos, clip.getLength() - inClip);
            addPatternNotes (seq.events, it->second, channels, swing, patternPos, patternPos + segment,
                             clip.getStart() + inClip - patternPos);
            inClip += segment;
            patternPos = 0;
        }
    }

    const juce::int64 bar = (juce::int64) kPpq * project.getTimeSigNumerator() * 4 / juce::jmax (1, project.getTimeSigDenominator());
    seq.length = juce::jmax (bar, ((songEnd + bar - 1) / bar) * bar);
    sortEvents (seq.events);
    return seq;
}

void holdOverlappingNotes (CompiledSequence& sequence)
{
    struct HeldKey
    {
        int numDown = 0;
        std::vector<size_t> starts;
        std::vector<size_t> ends;
    };

    std::map<std::tuple<int, int, int>, HeldKey> heldKeys;
    bool hasChanges = false;
    for (size_t i = 0; i < sequence.events.size(); ++i)
    {
        const SeqEvent& event = sequence.events[i];
        if (!event.isNoteOn() && !event.isNoteOff())
            continue;

        HeldKey& held = heldKeys[{event.channel, event.midiChannel(), event.key}];
        if (event.isNoteOn())
        {
            ++held.numDown;
            held.starts.push_back (i);
            continue;
        }

        held.ends.push_back (i);
        if (--held.numDown > 0)
            continue;

        const juce::int64 end = event.tick;
        hasChanges = hasChanges || held.starts.size() > 1;
        for (const size_t start : held.starts)
        {
            sequence.events[start].length = end - sequence.events[start].tick;
        }
        for (const size_t note : held.ends)
        {
            sequence.events[note].tick = end;
        }
        held = {};
    }
    if (hasChanges)
    {
        sortEvents (sequence.events);
    }
}

float ClipLevel::levelAt (double tick) const noexcept
{
    float level = gain;
    if (fadeIn > 0)
    {
        level *= juce::jlimit (0.0f, 1.0f, (float) ((tick - (double) start) / (double) fadeIn));
    }
    if (fadeOut > 0)
    {
        level *= juce::jlimit (0.0f, 1.0f, (float) (((double) end - tick) / (double) fadeOut));
    }
    return level;
}

std::map<int, std::vector<ClipLevel>> compileClipLevels (const Project& project, const ChannelPlayMap& channels)
{
    std::map<int, bool> mutedTracks;
    for (const Track& track : project.getTracks())
    {
        mutedTracks[track.getIndex()] = track.isMuted();
    }

    std::map<int, std::vector<ClipLevel>> levels;
    std::set<int> changed;
    for (const Clip& clip : project.getClips())
    {
        if (clip.getKind() != "pattern" || clip.isMuted() || mutedTracks[clip.getTrack()])
            continue;

        const ClipLevel level{clip.getStart(), clip.getStart() + clip.getLength(), clip.getFadeIn(), clip.getFadeOut(),
                              juce::Decibels::decibelsToGain (clip.getGainDb())};
        const bool isChanged = level.fadeIn > 0 || level.fadeOut > 0 || std::abs (level.gain - 1.0f) > 1.0e-5f;
        const Pattern pattern = project.findPattern (clip.getRefId());
        if (!pattern.isValid())
            continue;

        for (const NoteList& list : pattern.getNoteLists())
        {
            const ChannelPlayMap::const_iterator found = channels.find (list.getChannelId());
            if (found == channels.end() || found->second.index < 0 || list.getNotes().empty() || !found->second.plays (pattern, list))
                continue;

            levels[found->second.index].push_back (level);
            if (isChanged)
            {
                changed.insert (found->second.index);
            }
        }
    }

    for (std::map<int, std::vector<ClipLevel>>::iterator it = levels.begin(); it != levels.end();)
    {
        it = changed.count (it->first) > 0 ? std::next (it) : levels.erase (it);
    }
    return levels;
}

float AutomationSegment::valueAt (double tick) const noexcept
{
    if (shape == 1)
        return from;
    const bool cut = curveEnd > curveStart;
    const double a = (double) (cut ? curveStart : start), b = (double) (cut ? curveEnd : end);
    if (b <= a)
        return to;
    double x = juce::jlimit (0.0, 1.0, (tick - a) / (b - a));
    if (shape == 2)
        x = x * x * (3.0 - 2.0 * x);
    else if (tension > 0.001f)
        x = std::pow (x, 1.0 + 4.0 * tension);
    else if (tension < -0.001f)
        x = 1.0 - std::pow (1.0 - x, 1.0 - 4.0 * tension);
    return from + (to - from) * (float) x;
}

bool AutomationLane::valueAt (double tick, float& value) const noexcept
{
    if (segments.empty() || tick < (double) segments.front().start)
        return false;
    // last segment starting at or before tick
    auto it = std::upper_bound (segments.begin(), segments.end(), tick,
                                [] (double t, const AutomationSegment& s) { return t < (double) s.start; });
    const auto& seg = *std::prev (it);
    // after the segment the value holds where it ended
    value = seg.valueAt (juce::jmin (tick, (double) seg.end));
    return true;
}

AutomationLane compileAutomation (const Automation& automation, const std::vector<Clip>& clips)
{
    AutomationLane lane;
    auto points = automation.getPoints();
    std::sort (points.begin(), points.end(), [] (const AutomationPoint& a, const AutomationPoint& b) { return a.getTick() < b.getTick(); });
    if (points.empty())
        return lane;

    auto shapeOf = [] (const AutomationPoint& p) { return p.getShape() == "hold" ? 1 : p.getShape() == "smooth" ? 2 : 0; };
    // value of the curve at an automation-timeline tick
    auto valueAt = [&] (juce::int64 t)
    {
        AutomationLane single;
        for (size_t i = 0; i + 1 < points.size(); ++i)
            single.segments.push_back ({points[i].getTick(), points[i + 1].getTick(), points[i].getValue(), points[i + 1].getValue(),
                                        points[i].getTension(), shapeOf (points[i])});
        if (t <= points.front().getTick())
            return points.front().getValue();
        if (t >= points.back().getTick())
            return points.back().getValue();
        float v = points.back().getValue();
        single.valueAt ((double) t, v);
        return v;
    };

    for (auto& clip : clips)
    {
        if (clip.getKind() != "automation" || clip.getRefId() != automation.getId() || clip.isMuted())
            continue;
        const auto from = clip.getOffset(), to = clip.getOffset() + clip.getLength();
        const auto shift = clip.getStart() - clip.getOffset();

        // break points inside the clip, plus the clip edges
        std::vector<juce::int64> ticks{from};
        for (auto& p : points)
            if (p.getTick() > from && p.getTick() < to)
                ticks.push_back (p.getTick());
        ticks.push_back (to);

        for (size_t i = 0; i + 1 < ticks.size(); ++i)
        {
            const auto a = ticks[i], b = ticks[i + 1];
            AutomationSegment seg;
            seg.start = a + shift;
            seg.end = b + shift;
            seg.shape = 1; // before the first / after the last point: constant
            seg.from = seg.to = valueAt (a);
            // the curve between the two points around this piece: keep its full span, the clip only cuts it
            for (size_t k = 0; k + 1 < points.size(); ++k)
                if (points[k].getTick() <= a && points[k + 1].getTick() > a)
                {
                    seg.shape = shapeOf (points[k]);
                    seg.tension = points[k].getTension();
                    seg.from = points[k].getValue();
                    seg.to = seg.shape == 1 ? seg.from : points[k + 1].getValue();
                    seg.curveStart = points[k].getTick() + shift;
                    seg.curveEnd = points[k + 1].getTick() + shift;
                }
            lane.segments.push_back (seg);
        }
    }

    std::sort (lane.segments.begin(), lane.segments.end(),
               [] (const AutomationSegment& a, const AutomationSegment& b) { return a.start < b.start; });
    return lane;
}
} // namespace syntra
