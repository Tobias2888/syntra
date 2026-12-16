#include "engine/EngineFacade.h"
#include "ui/DemoProject.h"
#include "ui/NoteLane.h"
#include "ui/NoteToolWindow.h"
#include "ui/NoteTools.h"
#include "ui/SyntraLookAndFeel.h"
#include "ui/UiContext.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;
using namespace syntra::notetools;

namespace
{
constexpr juce::int64 kStep = kPpq / 4;

struct NoteFixture
{
    NoteFixture() : list (juce::ValueTree (ids::NOTELIST)) {}

    Note add (juce::int64 start, juce::int64 length, int key = 60) { return list.addNote (start, length, key, 0.5f, nullptr); }

    std::vector<Note> sorted() const
    {
        std::vector<Note> notes = list.getNotes();
        std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.getStart() < b.getStart(); });
        return notes;
    }

    NoteList list;
    juce::UndoManager undo;
};
} // namespace

TEST_CASE ("Quantize moves notes towards the grid", "[ui][notetools]")
{
    NoteFixture f;
    const Note early = f.add (kStep - 40, kStep);
    const Note late = f.add (2 * kStep + 100, kStep + 30);

    SECTION ("full strength moves the starts and keeps the lengths")
    {
        quantize (f.list.getNotes(), {kStep, 1.0, true, false}, &f.undo);
        CHECK (early.getStart() == kStep);
        CHECK (late.getStart() == 2 * kStep);
        CHECK (late.getLength() == kStep + 30);
    }
    SECTION ("half strength moves them halfway")
    {
        quantize (f.list.getNotes(), {kStep, 0.5, true, false}, &f.undo);
        CHECK (early.getStart() == kStep - 20);
        CHECK (late.getStart() == 2 * kStep + 50);
    }
    SECTION ("ends can be moved too")
    {
        quantize (f.list.getNotes(), {kStep, 1.0, true, true}, &f.undo);
        CHECK (late.getStart() == 2 * kStep);
        CHECK (late.getStart() + late.getLength() == 4 * kStep);
    }
    SECTION ("a note never becomes empty")
    {
        const Note tiny = f.add (5 * kStep + 10, 20);
        quantize ({tiny}, {kStep, 1.0, true, true}, &f.undo);
        CHECK (tiny.getStart() == 5 * kStep);
        CHECK (tiny.getLength() == kStep);
    }
}

TEST_CASE ("Legato fills the gaps and keeps chords together", "[ui][notetools]")
{
    NoteFixture f;
    const Note first = f.add (0, 100, 60);
    const Note chord = f.add (0, 50, 64);
    const Note second = f.add (kPpq, 100);
    const Note last = f.add (2 * kPpq, 100);
    legato (f.list.getNotes(), &f.undo);
    CHECK (first.getLength() == kPpq);
    CHECK (chord.getLength() == kPpq);
    CHECK (second.getLength() == kPpq);
    CHECK (last.getLength() == 100);
}

TEST_CASE ("Chop and slice cut notes into pieces", "[ui][notetools]")
{
    NoteFixture f;
    const Note note = f.add (kStep, kPpq + 60, 62);
    Note (note).setPan (0.5f, nullptr);

    SECTION ("chop")
    {
        const std::vector<Note> pieces = chop (f.list, {note}, kStep, &f.undo);
        CHECK (pieces.size() == 5);
        const std::vector<Note> notes = f.sorted();
        REQUIRE (notes.size() == 5);
        CHECK (notes[0].getLength() == kStep);
        CHECK (notes[3].getStart() == 4 * kStep);
        CHECK (notes.back().getLength() == 60);
        CHECK (notes.back().getKey() == 62);
        CHECK (notes.back().getPan() == 0.5f);
        CHECK (f.undo.undo());
        CHECK (f.list.getNotes().size() == 1);
        CHECK (note.getLength() == kPpq + 60);
    }
    SECTION ("slice")
    {
        const std::vector<Note> right = slice (f.list, f.list.getNotes(), 2 * kStep, &f.undo);
        REQUIRE (right.size() == 1);
        CHECK (note.getLength() == kStep);
        CHECK (right.front().getStart() == 2 * kStep);
        CHECK (right.front().getLength() == kPpq + 60 - kStep);
        CHECK (slice (f.list, f.list.getNotes(), kStep, &f.undo).empty());
    }
}

TEST_CASE ("Flip mirrors notes in time and pitch", "[ui][notetools]")
{
    NoteFixture f;
    const Note a = f.add (0, kStep, 60);
    const Note b = f.add (kPpq, 2 * kStep, 67);
    flipTime (f.list.getNotes(), &f.undo);
    CHECK (a.getStart() == kPpq + kStep);
    CHECK (b.getStart() == 0);
    flipPitch (f.list.getNotes(), &f.undo);
    CHECK (a.getKey() == 67);
    CHECK (b.getKey() == 60);
}

TEST_CASE ("Randomize stays inside its limits and repeats with the same variation", "[ui][notetools]")
{
    NoteFixture f;
    for (int i = 0; i < 16; ++i)
    {
        f.add (kPpq + i * kStep, kStep, 60 + i);
    }
    const RandomOptions options{40, 0.2, 0.5, 7};
    randomize (f.list.getNotes(), options, &f.undo);
    std::vector<juce::int64> first;
    for (const Note& note : f.list.getNotes())
    {
        const juce::int64 original = kPpq + (note.getKey() - 60) * kStep;
        CHECK (std::abs (note.getStart() - original) <= 40);
        CHECK (note.getVelocity() >= 0.3f - 1.0e-4f);
        CHECK (note.getVelocity() <= 0.7f + 1.0e-4f);
        CHECK (note.getLength() >= kStep / 2);
        CHECK (note.getLength() <= kStep * 3 / 2);
        first.push_back (note.getStart());
    }

    f.undo.beginNewTransaction();
    CHECK (f.undo.undo());
    randomize (f.list.getNotes(), options, &f.undo);
    std::vector<juce::int64> second;
    for (const Note& note : f.list.getNotes())
    {
        second.push_back (note.getStart());
    }
    CHECK (first == second);
}

TEST_CASE ("Notes are moved into the scale", "[ui][notetools]")
{
    NoteFixture f;
    const Scale cMajor (0, 0);
    for (int key = 48; key < 72; ++key)
    {
        f.add (0, kStep, key);
    }
    limitToScale (f.list.getNotes(), cMajor, &f.undo);
    for (const Note& note : f.list.getNotes())
    {
        CHECK (cMajor.contains (note.getKey()));
    }
    CHECK (findNearestKeyInScale (61, cMajor) == 60);
    CHECK (findNearestKeyInScale (66, cMajor) == 65);
    CHECK (findNearestKeyInScale (61, Scale()) == 61);
}

TEST_CASE ("The tool window previews and makes one undo step", "[ui][notetools]")
{
    SyntraLookAndFeel lookAndFeel;
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    std::unique_ptr<Project> demo = createDemoProject();
    Project& project = *demo;
    std::unique_ptr<EngineFacade> engine = createFakeEngine (project.getState());
    UiContext context (project, *engine);
    Pattern pattern = project.getPatterns().front();
    NoteList list = pattern.getNoteList ("channel", true, nullptr);
    const Note note = list.addNote (kStep * 3 + 40, kPpq + 60, 60, 0.5f, nullptr);
    project.getUndoManager().clearUndoHistory();

    std::vector<double> settings;
    const NoteToolWindow::Apply apply =
        [] (NoteList noteList, const std::vector<Note>& notes, const std::vector<double>& values, juce::UndoManager* undo)
    { return chop (noteList, notes, static_cast<juce::int64> (values[0]), undo); };
    std::vector<Note> accepted;
    {
        NoteToolWindow window (context, "Chop", list, {note}, {{"Step", {kStep, kPpq}, static_cast<double> (kStep), nullptr}}, settings,
                               apply);
        CHECK (list.getNotes().size() == 5);
        window.setValue (0, static_cast<double> (kPpq));
        CHECK (list.getNotes().size() == 2);
        CHECK_FALSE (project.getUndoManager().canUndo());

        window.onAccept = [&accepted] (const std::vector<Note>& result) { accepted = result; };
        window.accept();
    }
    CHECK (list.getNotes().size() == 2);
    CHECK (accepted.size() == 2);
    CHECK (settings.front() == static_cast<double> (kPpq));
    CHECK (project.getUndoManager().undo());
    CHECK (list.getNotes().size() == 1);
    CHECK (note.getLength() == kPpq + 60);

    {
        NoteToolWindow window (context, "Chop", list, {note}, {{"Step", {kStep, kPpq}, static_cast<double> (kStep), nullptr}}, settings,
                               apply);
        CHECK (list.getNotes().size() == 2);
    }
    CHECK (list.getNotes().size() == 1);
    CHECK (list.getNotes().front() == note);
    CHECK (note.getLength() == kPpq + 60);
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

TEST_CASE ("Chord stamps build the right keys", "[ui][notetools]")
{
    const Scale none;
    CHECK (getChordKeys (60, Chord::Major, none) == std::vector<int>{60, 64, 67});
    CHECK (getChordKeys (60, Chord::MinorSeventh, none) == std::vector<int>{60, 63, 67, 70});
    CHECK (getChordKeys (60, Chord::Power, none) == std::vector<int>{60, 67, 72});
    CHECK (getChordKeys (62, Chord::ScaleTriad, Scale (0, 0)) == std::vector<int>{62, 65, 69});
    CHECK (getChordKeys (71, Chord::ScaleSeventh, Scale (0, 0)) == std::vector<int>{71, 74, 77, 81});
    CHECK (getChordKeys (60, Chord::ScaleTriad, none) == std::vector<int>{60, 64, 67});
    CHECK (getChordKeys (125, Chord::Major, none) == std::vector<int>{125});
    CHECK (getChordNames().size() == static_cast<int> (Chord::ScaleSeventh) + 1);
}

TEST_CASE ("Arpeggiate turns chords into runs", "[ui][notetools]")
{
    NoteFixture f;
    f.add (0, kPpq, 64);
    f.add (0, kPpq, 60);
    f.add (0, kPpq, 67);
    const auto keysOf = [] (std::vector<Note> notes)
    {
        std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.getStart() < b.getStart(); });
        std::vector<int> keys;
        for (const Note& note : notes)
        {
            keys.push_back (note.getKey());
        }
        return keys;
    };

    ArpOptions options;
    options.step = kPpq / 8;
    SECTION ("up")
    {
        const std::vector<Note> run = arpeggiate (f.list, f.list.getNotes(), options, &f.undo);
        CHECK (keysOf (run) == std::vector<int>{60, 64, 67, 60, 64, 67, 60, 64});
        CHECK (f.list.getNotes().size() == 8);
        CHECK (run.front().getLength() == juce::roundToInt (kPpq / 8 * 0.9));
        CHECK (f.undo.undo());
        CHECK (keysOf (f.list.getNotes()) == std::vector<int>{64, 60, 67});
    }
    SECTION ("up and down over two octaves")
    {
        options.order = ArpOptions::Order::UpDown;
        options.octaves = 2;
        options.step = kPpq / 4;
        CHECK (keysOf (arpeggiate (f.list, f.list.getNotes(), options, &f.undo)) == std::vector<int>{60, 64, 67, 72});
        options.step = kPpq / 16;
        CHECK (keysOf (arpeggiate (f.list, f.list.getNotes(), options, &f.undo)).size() == 16);
    }
    SECTION ("down")
    {
        options.order = ArpOptions::Order::Down;
        options.step = kPpq / 4;
        CHECK (keysOf (arpeggiate (f.list, f.list.getNotes(), options, &f.undo)) == std::vector<int>{67, 64, 60, 67});
    }
}

TEST_CASE ("Note lanes map settings to 0..1", "[ui][notetools]")
{
    NoteFixture f;
    const Note note = f.add (0, kStep);
    CHECK (getLaneValue (note, NoteLane::Pan) == 0.5f);
    CHECK (getLaneValue (note, NoteLane::FinePitch) == 0.5f);
    setLaneValue (note, NoteLane::Pan, 0.0f, nullptr);
    CHECK (note.getPan() == -1.0f);
    setLaneValue (note, NoteLane::FinePitch, 0.75f, nullptr);
    CHECK (note.getFinePitch() == 50.0f);
    setLaneValue (note, NoteLane::Velocity, 0.0f, nullptr);
    CHECK (note.getVelocity() == 0.01f);
    setLaneValue (note, NoteLane::Release, 0.25f, nullptr);
    CHECK (note.getRelease() == 0.25f);
    CHECK (formatLaneValue (NoteLane::FinePitch, 0.75f).startsWith ("+50"));
    CHECK (hasCentre (NoteLane::Pan));
    CHECK_FALSE (hasCentre (NoteLane::Release));
    CHECK (getNoteColour (0, juce::Colours::red) == juce::Colours::red);
    CHECK (getNoteColour (3, juce::Colours::red) != getNoteColour (4, juce::Colours::red));
}
