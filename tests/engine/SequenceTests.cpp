#include "engine/Sequence.h"

#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace syntra;

TEST_CASE ("Pattern compiles to sorted on/off events, cut at the pattern end", "[sequence]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Kick", "builtin:testtone", nullptr);
    auto pattern = p->getCurrentPattern();
    pattern.setLengthTicks (3840, nullptr);
    auto list = pattern.getNoteList (ch.getId(), true, nullptr);
    list.addNote (960, 240, 36, 1.0f, nullptr);
    list.addNote (0, 240, 36, 1.0f, nullptr);
    list.addNote (3700, 1000, 40, 1.0f, nullptr); // longer than the pattern

    ChannelPlayMap map{{ch.getId(), {0, 2}}};
    auto seq = compilePattern (pattern, map, 0.0f);
    CHECK (seq.length == 3840);
    REQUIRE (seq.events.size() == 6);
    CHECK (seq.events[0].tick == 0);
    CHECK (seq.events[0].isNoteOn());
    CHECK (seq.events[0].key == 38); // transposed by channel pitch
    CHECK (seq.events[1].tick == 240);
    CHECK (seq.events[5].tick == 3840); // cut at the pattern end
    CHECK_FALSE (seq.events[5].isNoteOn());
    CHECK (seq.lowerBound (961) == 3);
}

TEST_CASE ("Note-offs come before note-ons at the same tick", "[sequence]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Hat", "builtin:testtone", nullptr);
    auto list = p->getCurrentPattern().getNoteList (ch.getId(), true, nullptr);
    list.addNote (240, 240, 42, 1.0f, nullptr);
    list.addNote (0, 240, 42, 1.0f, nullptr);
    auto seq = compilePattern (p->getCurrentPattern(), {{ch.getId(), {0, 0}}}, 0.0f);
    REQUIRE (seq.events.size() == 4);
    CHECK (seq.events[1].tick == 240);
    CHECK_FALSE (seq.events[1].isNoteOn());
    CHECK (seq.events[2].tick == 240);
    CHECK (seq.events[2].isNoteOn());
}

TEST_CASE ("Swing delays only every second 16th", "[sequence]")
{
    CHECK (applySwing (0, 1.0f) == 0);
    CHECK (applySwing (240, 1.0f) == 240 + kMaxSwingTicks);
    CHECK (applySwing (480, 1.0f) == 480);
    CHECK (applySwing (240, 0.5f) == 240 + kMaxSwingTicks / 2);
    CHECK (applySwing (240, 0.0f) == 240);
}

TEST_CASE ("Song mode flattens pattern clips and respects mutes", "[sequence]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Bass", "builtin:testtone", nullptr);
    auto pattern = p->getCurrentPattern();
    pattern.setLengthTicks (3840, nullptr);
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 480, 40, 1.0f, nullptr);
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (1920, 480, 43, 1.0f, nullptr);

    p->addClip ("pattern", pattern.getId(), 0, 0, 3840, nullptr);
    p->addClip ("pattern", pattern.getId(), 1, 3840, 1920, nullptr); // only the first half
    auto muted = p->addClip ("pattern", pattern.getId(), 2, 7680, 3840, nullptr);
    muted.setMuted (true, nullptr);

    auto seq = compileSong (*p, {{ch.getId(), {0, 0}}}, 0.0f);
    CHECK (seq.length == 3840 * 3); // last clip end rounded up to a bar (muted clips count for length)
    REQUIRE (seq.events.size() == 6);
    CHECK (seq.events[4].tick == 3840);
    CHECK (seq.events[4].key == 40);
    CHECK (seq.events[5].tick == 3840 + 480);
}

TEST_CASE ("Empty song is one bar long", "[sequence]")
{
    auto p = Project::createDefault();
    auto seq = compileSong (*p, {}, 0.0f);
    CHECK (seq.length == 3840);
    CHECK (seq.events.empty());
}

namespace
{
std::vector<SeqEvent> eventsOfType (const CompiledSequence& seq, int type)
{
    std::vector<SeqEvent> out;
    for (auto& e : seq.events)
        if ((e.status & 0xf0) == type)
            out.push_back (e);
    return out;
}

int bendValue (const SeqEvent& e) { return e.key | (e.velocity << 7); }
} // namespace

TEST_CASE ("Plain notes use MIDI channel 1 and carry release velocity", "[sequence][expression]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Lead", "builtin:testtone", nullptr);
    auto n = p->getCurrentPattern().getNoteList (ch.getId(), true, nullptr).addNote (0, 480, 60, 1.0f, nullptr);
    n.setRelease (0.25f, nullptr);
    auto seq = compilePattern (p->getCurrentPattern(), {{ch.getId(), {0, 0}}}, 0.0f);
    REQUIRE (seq.events.size() == 2);
    CHECK (seq.events[0].status == 0x90);
    CHECK (seq.events[1].status == 0x80);
    CHECK (seq.events[1].velocity == 32); // 0.25 * 127
}

TEST_CASE ("Pan and fine pitch put a note on its own member channel", "[sequence][expression]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Lead", "builtin:testtone", nullptr);
    auto list = p->getCurrentPattern().getNoteList (ch.getId(), true, nullptr);
    auto a = list.addNote (0, 480, 60, 1.0f, nullptr);
    a.setPan (-1.0f, nullptr);
    auto b = list.addNote (0, 480, 64, 1.0f, nullptr);
    b.setFinePitch (50.0f, nullptr);
    list.addNote (0, 480, 67, 1.0f, nullptr); // plain

    auto seq = compilePattern (p->getCurrentPattern(), {{ch.getId(), {0, 0}}}, 0.0f);
    auto ons = eventsOfType (seq, 0x90);
    REQUIRE (ons.size() == 3);
    std::set<int> channels;
    for (auto& e : ons)
        channels.insert (e.midiChannel());
    CHECK (channels == std::set<int>{1, 2, 3}); // two member channels + channel 1

    // controllers come before the note-ons at the same tick
    CHECK ((seq.events[0].status & 0xf0) != 0x90);
    auto ccs = eventsOfType (seq, 0xb0);
    REQUIRE (ccs.size() == 2);
    bool sawHardLeft = false;
    for (auto& e : ccs)
        sawHardLeft |= e.key == 10 && e.velocity == 1;
    CHECK (sawHardLeft);

    auto bends = eventsOfType (seq, 0xe0);
    REQUIRE (bends.size() == 2);
    bool sawQuarterTone = false;
    for (auto& e : bends)
        sawQuarterTone |= bendValue (e) == 8192 + juce::roundToInt (0.5 / kPitchBendRangeSemitones * 8191.0);
    CHECK (sawQuarterTone);
}

TEST_CASE ("Slide notes glide the sounding note instead of starting a new one", "[sequence][expression]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Bass", "builtin:testtone", nullptr);
    auto list = p->getCurrentPattern().getNoteList (ch.getId(), true, nullptr);
    list.addNote (0, 1920, 40, 1.0f, nullptr);
    auto slide = list.addNote (960, 480, 43, 1.0f, nullptr);
    slide.setSlide (true, nullptr);

    auto seq = compilePattern (p->getCurrentPattern(), {{ch.getId(), {0, 0}}}, 0.0f);
    auto ons = eventsOfType (seq, 0x90);
    REQUIRE (ons.size() == 1); // the slide note itself does not play
    CHECK (ons[0].midiChannel() >= 2);

    auto bends = eventsOfType (seq, 0xe0);
    REQUIRE (bends.size() > 3);
    CHECK (bends.front().tick == 0);
    CHECK (bendValue (bends.front()) == 8192);
    const int target = 8192 + juce::roundToInt (3.0 / kPitchBendRangeSemitones * 8191.0);
    CHECK (bends.back().tick == 960 + 480);
    CHECK (bendValue (bends.back()) == target);
    for (size_t i = 1; i + 1 < bends.size(); ++i) // monotonic glide upwards
        CHECK (bendValue (bends[i]) >= bendValue (bends[i - 1]));
}

TEST_CASE ("Member channels are reused only after their note ends", "[sequence][expression]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Pad", "builtin:testtone", nullptr);
    auto list = p->getCurrentPattern().getNoteList (ch.getId(), true, nullptr);
    for (int i = 0; i < 20; ++i)
        list.addNote (i * 10, 5000, 40 + i, 1.0f, nullptr).setPan (0.5f, nullptr); // 20 overlapping expressive notes
    auto seq = compilePattern (p->getCurrentPattern(), {{ch.getId(), {0, 0}}}, 0.0f);
    auto ons = eventsOfType (seq, 0x90);
    REQUIRE (ons.size() == 20);
    std::set<int> firstFifteen;
    for (size_t i = 0; i < 15; ++i)
        firstFifteen.insert (ons[i].midiChannel());
    CHECK (firstFifteen.size() == 15); // all member channels used before any is shared
    for (auto& e : ons)
        CHECK (e.midiChannel() >= 2);
}

TEST_CASE ("Muted notes are not played and do not slide", "[sequence][expression]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Lead", "builtin:testtone", nullptr);
    auto list = p->getCurrentPattern().getNoteList (ch.getId(), true, nullptr);
    list.addNote (0, 480, 60, 1.0f, nullptr);
    auto muted = list.addNote (480, 480, 62, 1.0f, nullptr);
    muted.setMuted (true, nullptr);
    CHECK (muted.isMuted());
    auto slide = list.addNote (120, 240, 64, 1.0f, nullptr);
    slide.setSlide (true, nullptr);
    slide.setMuted (true, nullptr);

    auto seq = compilePattern (p->getCurrentPattern(), {{ch.getId(), {0, 0}}}, 0.0f);
    REQUIRE (seq.events.size() == 2);
    CHECK (seq.events[0].key == 60);
    CHECK (seq.events[0].status == 0x90); // no member channel: the muted slide does not touch it

    muted.setMuted (false, nullptr);
    CHECK (compilePattern (p->getCurrentPattern(), {{ch.getId(), {0, 0}}}, 0.0f).events.size() == 4);
}

TEST_CASE ("A solo silences the other channels of its own pattern only", "[sequence][solo]")
{
    const std::unique_ptr<Project> project = Project::createDefault();
    const Channel kick = project->addChannel ("Kick", "builtin:testtone", nullptr);
    const Channel bass = project->addChannel ("Bass", "builtin:testtone", nullptr);
    Pattern first = project->addPattern ("First", nullptr);
    Pattern second = project->addPattern ("Second", nullptr);
    for (Pattern* pattern : {&first, &second})
    {
        pattern->setLengthTicks (3840, nullptr);
        pattern->getNoteList (kick.getId(), true, nullptr).addNote (0, 240, 36, 1.0f, nullptr);
        pattern->getNoteList (bass.getId(), true, nullptr).addNote (0, 240, 40, 1.0f, nullptr);
    }
    project->addClip ("pattern", first.getId(), 0, 0, 3840, nullptr);
    project->addClip ("pattern", second.getId(), 0, 3840, 3840, nullptr);
    first.getNoteList (bass.getId(), false, nullptr).setSolo (true, nullptr);

    const auto getNoteOns = [&] (const ChannelPlayMap& channels)
    {
        std::multiset<std::pair<juce::int64, int>> notes;
        for (const SeqEvent& event : compileSong (*project, channels, 0.0f).events)
        {
            if (event.isNoteOn())
            {
                notes.insert ({event.tick, event.channel});
            }
        }
        return notes;
    };
    using Notes = std::multiset<std::pair<juce::int64, int>>;
    const ChannelPlayMap all{{kick.getId(), {0, 0}}, {bass.getId(), {1, 0}}};
    const ChannelPlayMap heard{{kick.getId(), {0, 0, false, true}}, {bass.getId(), {1, 0, false, true}}};
    const ChannelPlayMap mutedBass{{kick.getId(), {0, 0, false, true}}, {bass.getId(), {1, 0, false, true, true}}};
    CHECK (getNoteOns (all).size() == 4);
    CHECK (getNoteOns (heard) == Notes{{0, 1}, {3840, 0}, {3840, 1}});
    CHECK (getNoteOns (mutedBass) == Notes{{0, 1}, {3840, 0}});
    CHECK (project->getSoloedChannelIds() == juce::StringArray (bass.getId()));
}

namespace
{
std::vector<juce::int64> getOffTicks (const CompiledSequence& sequence, int key)
{
    std::vector<juce::int64> ticks;
    for (const SeqEvent& event : sequence.events)
    {
        if (event.isNoteOff() && event.key == key)
        {
            ticks.push_back (event.tick);
        }
    }
    return ticks;
}
} // namespace

TEST_CASE ("A short note does not cut a longer one on the same key", "[sequence]")
{
    const std::unique_ptr<Project> project = Project::createDefault();
    const Channel piano = project->addChannel ("Piano", "builtin:testtone", nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.setLengthTicks (7680, nullptr);
    NoteList list = pattern.getNoteList (piano.getId(), true, nullptr);
    list.addNote (0, 2880, 67, 0.8f, nullptr);
    list.addNote (0, 240, 67, 0.8f, nullptr);
    list.addNote (1920, 240, 67, 0.8f, nullptr);
    list.addNote (2880, 480, 67, 0.8f, nullptr);
    list.addNote (0, 240, 64, 0.8f, nullptr);
    list.addNote (3840, 960, 60, 0.8f, nullptr);
    list.addNote (4320, 960, 60, 0.8f, nullptr);

    CompiledSequence sequence = compilePattern (pattern, {{piano.getId(), {0, 0}}}, 0.0f);
    const std::vector<juce::int64> written{240, 2160, 2880, 3360};
    CHECK (getOffTicks (sequence, 67) == written);

    holdOverlappingNotes (sequence);
    const std::vector<juce::int64> held{2880, 2880, 2880, 3360};
    const std::vector<juce::int64> chained{5280, 5280};
    CHECK (getOffTicks (sequence, 67) == held);
    CHECK (getOffTicks (sequence, 64) == std::vector<juce::int64>{240});
    CHECK (getOffTicks (sequence, 60) == chained);
    REQUIRE (sequence.events.size() == 14);
    for (size_t i = 0; i < sequence.events.size(); ++i)
    {
        const SeqEvent& event = sequence.events[i];
        CHECK ((i == 0 || sequence.events[i - 1].tick <= event.tick));
        CHECK ((!event.isNoteOn() || event.key != 67 || event.tick + event.length == (event.tick < 2880 ? 2880 : 3360)));
        const bool startsAtJoin = event.isNoteOn() && event.tick == 2880;
        CHECK ((!startsAtJoin || sequence.events[i - 1].isNoteOff()));
    }
}
