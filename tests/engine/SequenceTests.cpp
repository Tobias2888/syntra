#include "engine/Sequence.h"

#include <catch2/catch_test_macros.hpp>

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
