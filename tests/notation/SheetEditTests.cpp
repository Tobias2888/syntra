#include "../SheetProject.h"
#include "model/SheetGrid.h"
#include "notation/SheetConversion.h"
#include "notation/SheetEdit.h"
#include "notation/SheetGeometry.h"
#include "notation/SheetMusic.h"
#include "ui/ChannelActions.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <random>

using namespace syntra;

namespace
{
constexpr juce::int64 kBar = kPpq * 4;

struct SheetFixture
{
    Note add (juce::int64 start, juce::int64 length, int key) { return list.addNote (start, length, key, 0.8f, nullptr); }
    SheetLane getLane (int staff = 0, int voice = 0) const { return {list, staff, voice, true}; }

    std::unique_ptr<Project> project = createSheetProject();
    Channel channel = project->getChannels().front();
    Pattern pattern = project->getCurrentPattern();
    NoteList list = pattern.getNoteList (channel.getId(), true, nullptr);
};

juce::int64 getEnd (const Note& note) { return note.getStart() + note.getLength(); }

int countElements (const juce::XmlElement& xml, const juce::String& name)
{
    int count = xml.hasTagName (name) ? 1 : 0;
    for (const juce::XmlElement* child : xml.getChildIterator())
    {
        count += countElements (*child, name);
    }
    return count;
}

std::map<int, juce::int64> sumVoices (const juce::XmlElement& measure)
{
    std::map<int, juce::int64> sums;
    for (const juce::XmlElement* note : measure.getChildWithTagNameIterator ("note"))
    {
        if (note->getChildByName ("chord") == nullptr)
        {
            const int voice = note->getChildElementAllSubText ("voice", "1").getIntValue();
            sums[voice] += note->getChildElementAllSubText ("duration", "0").getLargeIntValue();
        }
    }
    return sums;
}
} // namespace

TEST_CASE ("Notes on the sheet grid stay where they are", "[sheet]")
{
    SheetFixture sheet;
    sheet.add (0, kPpq, 60);
    sheet.add (kPpq, kPpq * 3 / 2, 62);
    sheet.add (kPpq * 3, kPpq / 3, 64);
    sheet.add (kPpq * 3 + kPpq / 3, kPpq / 3, 65);
    sheet.add (kPpq * 3 + kPpq * 2 / 3, kPpq / 3, 67);

    CHECK (fitToSheet (sheet.list, nullptr) == 0);
}

TEST_CASE ("Notes at any offset are moved to the sheet grid", "[sheet]")
{
    SheetFixture sheet;
    std::mt19937 random (7);
    std::uniform_int_distribution<int> start (0, static_cast<int> (kBar * 4));
    std::uniform_int_distribution<int> length (1, 2000);
    std::uniform_int_distribution<int> key (40, 80);
    for (int i = 0; i < 300; ++i)
    {
        sheet.add (start (random), length (random), key (random));
    }
    fitToSheet (sheet.list, nullptr);

    CHECK_FALSE (sheet.list.getNotes().empty());
    for (const Note& note : sheet.list.getNotes())
    {
        CHECK (isOnSheetGrid (note.getStart()));
        CHECK (isOnSheetGrid (getEnd (note)));
        CHECK (note.getLength() > 0);
    }
    CHECK (fitToSheet (sheet.list, nullptr) == 0);
}

TEST_CASE ("A loosely played triplet stays a triplet", "[sheet]")
{
    SheetFixture sheet;
    sheet.add (7, 310, 60);
    sheet.add (331, 300, 62);
    sheet.add (650, 305, 64);
    fitToSheet (sheet.list, nullptr);

    const std::vector<Note> notes = sheet.list.getNotes();
    REQUIRE (notes.size() == 3);
    CHECK (notes[0].getStart() == 0);
    CHECK (notes[1].getStart() == 320);
    CHECK (notes[2].getStart() == 640);
}

TEST_CASE ("Every measure of written music is full", "[sheet]")
{
    SheetFixture sheet;
    std::mt19937 random (11);
    std::uniform_int_distribution<int> start (0, static_cast<int> (kBar * 7));
    std::uniform_int_distribution<int> length (60, 3000);
    std::uniform_int_distribution<int> key (30, 90);
    std::uniform_int_distribution<int> voice (0, 1);
    for (int i = 0; i < 120; ++i)
    {
        sheet.add (start (random), length (random), key (random)).setVoice (voice (random), nullptr);
    }
    fitToSheet (sheet.list, nullptr);

    const WrittenScore written = createWrittenScore (*sheet.project, sheet.pattern);
    std::vector<ScoreSymbol> symbols;
    const std::unique_ptr<juce::XmlElement> xml = createScoreXml (written.score, &symbols);
    const juce::XmlElement* part = xml->getChildByName ("part");
    REQUIRE (part != nullptr);
    std::optional<juce::int64> full;
    for (const juce::XmlElement* measure : part->getChildWithTagNameIterator ("measure"))
    {
        for (const auto& [number, sum] : sumVoices (*measure))
        {
            full = full.value_or (sum);
            CHECK (sum == *full);
        }
    }
    CHECK (full.has_value());

    std::set<int> drawn;
    for (const ScoreSymbol& symbol : symbols)
    {
        if (!symbol.isRest())
        {
            drawn.insert (symbol.note);
        }
    }
    CHECK (drawn.size() == written.notes.size());
    CHECK (written.notes.size() == sheet.list.getNotes().size());
}

TEST_CASE ("Triplets are written as triplets", "[sheet]")
{
    SheetFixture sheet;
    for (int i = 0; i < 3; ++i)
    {
        sheet.add (i * kPpq / 3, kPpq / 3, 72 + i);
    }
    const std::unique_ptr<juce::XmlElement> xml = createScoreXml (createWrittenScore (*sheet.project, sheet.pattern).score);

    CHECK (countElements (*xml, "time-modification") == 3);
    CHECK (countElements (*xml, "tuplet") == 2);
}

TEST_CASE ("Writing a note replaces what was there", "[sheet]")
{
    SheetFixture sheet;
    sheet.add (0, kPpq * 4, 72);
    const Note other = sheet.add (0, kPpq * 4, 40);
    writeNote (sheet.getLane(), {kPpq, kPpq, 76}, false, nullptr);

    for (const Note& note : sheet.getLane().getNotes())
    {
        const bool overlaps = note.getStart() < kPpq * 2 && getEnd (note) > kPpq;
        CHECK ((!overlaps || note.getKey() == 76));
    }
    CHECK (other.getLength() == kPpq * 4);
}

TEST_CASE ("Writing onto a note adds to the chord", "[sheet]")
{
    SheetFixture sheet;
    writeNote (sheet.getLane(), {0, kPpq, 72}, true, nullptr);
    writeNote (sheet.getLane(), {0, kPpq, 76}, true, nullptr);

    CHECK (sheet.getLane().getChordAt (0).size() == 2);
    writeNote (sheet.getLane(), {0, kPpq, 79}, false, nullptr);
    CHECK (sheet.getLane().getChordAt (0).size() == 1);
}

TEST_CASE ("Steps follow the key signature", "[sheet]")
{
    SheetFixture sheet;
    std::vector<Note> notes{sheet.add (0, kPpq, 64)};

    REQUIRE (moveDiatonic (notes, 1, 1, nullptr));
    CHECK (notes.front().getKey() == 66);
    REQUIRE (moveDiatonic (notes, 1, 1, nullptr));
    CHECK (notes.front().getKey() == 67);
    setAccidental (notes, -1, 1, nullptr);
    CHECK (notes.front().getKey() == 66);
    CHECK (hasAccidental (notes.front(), -1, 1));
}

TEST_CASE ("Tying joins notes of the same pitch", "[sheet]")
{
    SheetFixture sheet;
    const Note first = sheet.add (0, kPpq, 72);
    sheet.add (kPpq, kPpq, 72);

    REQUIRE (tieToNext ({first}, true, nullptr));
    CHECK (sheet.list.getNotes().size() == 1);
    CHECK (first.getLength() == kPpq * 2);
}

TEST_CASE ("Copied notes keep their distance", "[sheet]")
{
    SheetFixture sheet;
    const std::vector<Note> notes{sheet.add (0, kPpq, 72), sheet.add (kPpq * 2, kPpq, 74)};
    const juce::ValueTree block = copySheetNotes (notes, {0, kPpq * 3});
    const std::vector<Note> pasted = pasteSheetNotes (sheet.getLane(), block, kBar, nullptr);

    REQUIRE (pasted.size() == 2);
    CHECK (getSheetBlockLength (block) == kPpq * 3);
    CHECK (pasted[1].getStart() - pasted[0].getStart() == kPpq * 2);
    CHECK (sheet.list.getNotes().size() == 4);
}

TEST_CASE ("Converting a pattern is one step that can be undone", "[sheet]")
{
    const std::unique_ptr<Project> project = createDemoProject();
    const juce::ValueTree before = project->getStateCopy();
    const Pattern pattern = project->getPatterns().back();
    CHECK_FALSE (pattern.isSheetMusic());

    const SheetConversion expected = previewSheetConversion (*project, pattern);
    CHECK (project->getStateCopy().isEquivalentTo (before));

    project->getUndoManager().beginNewTransaction();
    const SheetConversion done = convertToSheet (*project, pattern, &project->getUndoManager());
    CHECK (pattern.isSheetMusic());
    CHECK_FALSE (project->getPatterns().front().isSheetMusic());
    CHECK (done.numNotes > 0);
    CHECK (done.numMoved == expected.numMoved);
    for (const NoteList& list : pattern.getNoteLists())
    {
        for (const Note& note : list.getNotes())
        {
            CHECK (isOnSheetGrid (note.getStart()));
            CHECK_FALSE (note.isSlide());
        }
    }

    REQUIRE (project->getUndoManager().undo());
    CHECK (project->getStateCopy().isEquivalentTo (before));
}

TEST_CASE ("Drawn notes can be found again", "[sheet]")
{
    SheetFixture sheet;
    sheet.add (0, kPpq, 72);
    sheet.add (kPpq, kPpq, 74);
    sheet.add (kPpq * 2, kPpq * 4, 76);
    sheet.add (0, kPpq * 4, 48);
    const WrittenScore written = createWrittenScore (*sheet.project, sheet.pattern);
    std::vector<SheetPage> pages;
    std::vector<ScoreSymbol> symbols;
    SheetRenderer renderer;
    REQUIRE (renderer.render (written.score, pages, &symbols).wasOk());
    REQUIRE_FALSE (pages.empty());

    SheetGeometry geometry;
    geometry.update (written, pages, symbols);
    for (size_t i = 0; i < geometry.getSymbols().size(); ++i)
    {
        const ScoreSymbol& symbol = geometry.getSymbols()[i];
        const std::optional<juce::Rectangle<float>> bounds = geometry.getBounds (i);
        REQUIRE (bounds.has_value());
        if (symbol.isRest())
            continue;

        const SheetPlace place{*geometry.getPage (i), bounds->getCentre()};
        const std::optional<size_t> found = geometry.findSymbol (place);
        REQUIRE (found.has_value());
        CHECK (geometry.getSymbols()[*found].note == symbol.note);

        const std::optional<SheetSpot> spot = geometry.findSpot (place, kPpq);
        REQUIRE (spot.has_value());
        CHECK (spot->tick == symbol.start);
        CHECK (spot->staff == symbol.staff);
    }
}

TEST_CASE ("Every pattern has its own editor", "[sheet]")
{
    const std::unique_ptr<Project> project = createSheetProject();
    const Pattern sheet = project->getCurrentPattern();
    const Pattern roll = project->addPattern ("Roll", nullptr);
    const Pattern clone = clonePattern (*project, sheet, nullptr);
    const Project copy (project->getStateCopy());

    CHECK (copy.findPattern (sheet.getId()).isSheetMusic());
    CHECK (copy.findPattern (clone.getId()).isSheetMusic());
    CHECK_FALSE (copy.findPattern (roll.getId()).isSheetMusic());
}

TEST_CASE ("Notes from the piano roll fit when they are pasted into sheet music", "[sheet]")
{
    SheetFixture sheet;
    Pattern roll = sheet.project->addPattern ("Roll", nullptr);
    const juce::StringArray ids{sheet.channel.getId()};
    roll.getNoteList (ids[0], true, nullptr).addNote (37, 411, 65, 0.8f, nullptr);

    pasteBlock (sheet.pattern, ids, 0, copyBlock (roll, ids, 0, kBar), nullptr);
    REQUIRE (sheet.list.getNotes().size() == 1);
    CHECK (isOnSheetGrid (sheet.list.getNotes().front().getStart()));

    pasteBlock (roll, ids, kBar, copyBlock (roll, ids, 0, kBar), nullptr);
    CHECK (roll.getNoteList (ids[0], false, nullptr).getNotes().back().getStart() == kBar + 37);
}

TEST_CASE ("A song is only written exactly if all of its patterns are sheet music", "[sheet]")
{
    SheetFixture sheet;
    sheet.add (0, kPpq, 60);
    sheet.project->addClip ("pattern", sheet.pattern.getId(), 0, 0, kBar * 2, nullptr);
    CHECK (joinPatterns (*sheet.project).isSheetMusic());

    const Pattern roll = sheet.project->addPattern ("Roll", nullptr);
    sheet.project->addClip ("pattern", roll.getId(), 1, 0, kBar, nullptr);
    CHECK_FALSE (joinPatterns (*sheet.project).isSheetMusic());
}
