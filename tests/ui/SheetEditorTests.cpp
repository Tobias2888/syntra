#include "../SheetProject.h"
#include "instruments/Instruments.h"
#include "ui/MainComponent.h"
#include "ui/NotesPanel.h"
#include "ui/ObjectActions.h"
#include "ui/PianoRoll.h"
#include "ui/SheetEditor.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
constexpr juce::int64 kBar = kPpq * 4;
const juce::ModifierKeys kLeft (juce::ModifierKeys::leftButtonModifier);

struct EditorFixture
{
    EditorFixture()
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        editor = std::make_unique<SheetEditor> (context);
        editor->setSize (1000, 700);
    }
    ~EditorFixture()
    {
        editor.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    SheetCanvas& getCanvas() { return editor->getCanvas(); }
    std::vector<Note> getNotes() const { return project->getCurrentPattern().getNoteList (channelId, false, nullptr).getNotes(); }

    juce::MouseEvent makeEvent (juce::Point<float> position, juce::Point<float> down, juce::ModifierKeys mods = kLeft)
    {
        const juce::Time now = juce::Time::getCurrentTime();
        SheetCanvas& canvas = getCanvas();
        return {juce::Desktop::getInstance().getMainMouseSource(),
                position,
                mods,
                0.0f,
                0.0f,
                0.0f,
                0.0f,
                0.0f,
                &canvas,
                &canvas,
                now,
                down,
                now,
                1,
                position != down};
    }

    void drag (juce::Point<float> from, juce::Point<float> to)
    {
        getCanvas().mouseDown (makeEvent (from, from));
        getCanvas().mouseDrag (makeEvent (to, from));
        getCanvas().mouseUp (makeEvent (to, from));
        getCanvas().refresh();
    }

    void click (juce::Point<float> position)
    {
        getCanvas().mouseDown (makeEvent (position, position));
        getCanvas().mouseUp (makeEvent (position, position));
        getCanvas().refresh();
    }

    juce::Point<float> findNote (int key)
    {
        const SheetGeometry& geometry = getCanvas().getGeometry();
        for (size_t i = 0; i < geometry.getSymbols().size(); ++i)
        {
            const ScoreSymbol& symbol = geometry.getSymbols()[i];
            if (!symbol.isRest() && getCanvas().getScore().notes[static_cast<size_t> (symbol.note)].getKey() == key)
                return getCanvas().toScreen ({*geometry.getPage (i), geometry.getBounds (i)->getCentre()});
        }
        return {};
    }

    bool press (int key, int mods = juce::ModifierKeys::altModifier) { return editor->shortcutPressed (juce::KeyPress (key, mods, 0)); }

    SyntraLookAndFeel lookAndFeel;
    std::unique_ptr<Project> project = createSheetProject();
    std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    UiContext context{*project, *engine};
    juce::String channelId = project->getChannels().front().getId();
    std::unique_ptr<SheetEditor> editor;
};
} // namespace

TEST_CASE ("Clicking on the staff writes notes", "[sheet][ui]")
{
    EditorFixture fixture;
    SheetCanvas& canvas = fixture.getCanvas();
    canvas.startWriting();
    REQUIRE (canvas.isWriting());

    const std::optional<SheetCursor> place = canvas.getGeometry().findCursor (0, std::pair (0, 0));
    REQUIRE (place.has_value());
    const float half = canvas.getGeometry().getNoteSpacing() * 0.5f;
    fixture.click (canvas.toScreen ({place->page, {place->x + half, place->y.getStart()}}));

    REQUIRE (fixture.getNotes().size() == 1);
    CHECK (fixture.getNotes().front().getStart() == 0);
    CHECK (fixture.getNotes().front().getLength() == kPpq);
    CHECK (canvas.getCursorTick() == kPpq);
}

TEST_CASE ("Played keys are written at the cursor", "[sheet][ui]")
{
    EditorFixture fixture;
    fixture.getCanvas().startWriting();
    fixture.getCanvas().writeKey (72, false);
    fixture.getCanvas().refresh();
    fixture.getCanvas().writeKey (76, true);
    fixture.getCanvas().refresh();
    fixture.getCanvas().writeRest();
    fixture.getCanvas().writeKey (79, false);

    const std::vector<Note> notes = fixture.getNotes();
    REQUIRE (notes.size() == 3);
    CHECK (notes[0].getStart() == 0);
    CHECK (notes[1].getStart() == 0);
    CHECK (notes[2].getStart() == kPpq * 2);
    CHECK (fixture.getCanvas().getCursorTick() == kPpq * 3);
}

TEST_CASE ("Durations are chosen with Alt and a number", "[sheet][ui]")
{
    EditorFixture fixture;
    CHECK (fixture.press ('4'));
    CHECK (fixture.getCanvas().getTools().getLength() == kPpq / 2);
    CHECK (fixture.press ('.'));
    CHECK (fixture.getCanvas().getTools().getLength() == kPpq * 3 / 4);
    CHECK (fixture.press ('9'));
    CHECK (fixture.getCanvas().getTools().getLength() == kPpq / 3);
    CHECK (fixture.press ('2'));
    CHECK_FALSE (fixture.getCanvas().getTools().isTriplet);
    CHECK_FALSE (fixture.getCanvas().getTools().canBeDotted());
    CHECK_FALSE (fixture.press ('4', juce::ModifierKeys::noModifiers));
    CHECK_FALSE (fixture.press ('N', juce::ModifierKeys::noModifiers));
}

TEST_CASE ("Selected notes are changed", "[sheet][ui]")
{
    EditorFixture fixture;
    const SheetLane lane{fixture.project->getCurrentPattern().getNoteList (fixture.channelId, true, nullptr), 0, 0, true};
    writeNote (lane, {0, kPpq, 72}, false, nullptr);
    writeNote (lane, {kPpq, kPpq, 76}, false, nullptr);
    fixture.getCanvas().refresh();

    fixture.click (fixture.findNote (76));
    REQUIRE (fixture.getCanvas().getSelection().size() == 1);
    CHECK (fixture.getCanvas().getSelection().front().getKey() == 76);

    fixture.getCanvas().arrowPressed ({0, -1}, {});
    CHECK (fixture.getNotes().back().getKey() == 77);
    fixture.getCanvas().arrowPressed ({0, 1}, juce::ModifierKeys (juce::ModifierKeys::commandModifier));
    CHECK (fixture.getNotes().back().getKey() == 65);
    fixture.press ('6');
    CHECK (fixture.getNotes().back().getLength() == kPpq * 2);
    fixture.getCanvas().refresh();
    fixture.getCanvas().runCommand (EditCommand::Delete);
    CHECK (fixture.getNotes().size() == 1);
    fixture.project->getUndoManager().undo();
    CHECK (fixture.getNotes().size() == 2);
}

TEST_CASE ("Dragging a note up raises it along the staff", "[sheet][ui]")
{
    EditorFixture fixture;
    const SheetLane lane{fixture.project->getCurrentPattern().getNoteList (fixture.channelId, true, nullptr), 0, 0, true};
    writeNote (lane, {0, kPpq, 72}, false, nullptr);
    fixture.getCanvas().refresh();
    const juce::Point<float> from = fixture.findNote (72);
    const std::vector<juce::int64> lengths{fixture.getNotes().front().getLength()};
    fixture.drag (from, from.translated (0.0f, -40.0f));

    REQUIRE (fixture.getNotes().size() == 1);
    CHECK (fixture.getNotes().front().getKey() > 72);
    CHECK (fixture.getNotes().front().getStart() == 0);
    CHECK (fixture.getNotes().front().getLength() == lengths.front());
}

TEST_CASE ("Bars are added at the end and removed again", "[sheet][ui]")
{
    EditorFixture fixture;
    const juce::int64 length = fixture.project->getCurrentPattern().getLengthTicks();
    fixture.getCanvas().addMeasure();
    CHECK (fixture.project->getCurrentPattern().getLengthTicks() == length + kBar);
    fixture.getCanvas().refresh();
    fixture.getCanvas().removeMeasure();
    CHECK (fixture.project->getCurrentPattern().getLengthTicks() == length);
}

TEST_CASE ("The notes panel follows the selected pattern", "[sheet][ui]")
{
    EditorFixture fixture;
    NotesPanel panel (fixture.context);
    const juce::String sheetId = fixture.project->getCurrentPattern().getId();
    CHECK (panel.getSheetEditor() != nullptr);
    CHECK (panel.getPianoRoll() == nullptr);

    const Pattern roll = createPattern (fixture.context, false);
    ((juce::AsyncUpdater&) panel).handleUpdateNowIfNeeded();
    CHECK_FALSE (roll.isSheetMusic());
    CHECK (panel.getSheetEditor() == nullptr);
    CHECK (panel.getPianoRoll() != nullptr);

    fixture.context.selectPattern (sheetId);
    ((juce::AsyncUpdater&) panel).handleUpdateNowIfNeeded();
    CHECK (panel.getSheetEditor() != nullptr);
    CHECK (panel.getPianoRoll() == nullptr);

    CHECK (createPattern (fixture.context, true).isSheetMusic());
}

TEST_CASE ("Empty patterns are converted without a question", "[sheet][ui]")
{
    EditorFixture fixture;
    int numQuestions = 0;
    fixture.context.showMessage = [&numQuestions] (const juce::MessageBoxOptions&, const std::function<void (int)>&) { ++numQuestions; };
    const Pattern pattern = createPattern (fixture.context, false);
    askToConvertPattern (fixture.context, pattern.getId());
    CHECK (pattern.isSheetMusic());
    CHECK (numQuestions == 0);
}

TEST_CASE ("A pattern is converted after a question and the panel follows", "[sheet][ui]")
{
    registerCoreBuiltins();
    registerInstrumentBuiltins();
    SyntraLookAndFeel lookAndFeel;
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    {
        const std::unique_ptr<Project> project = createDemoProject();
        const std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
        MainComponent main (*project, *engine);
        main.setSize (1400, 900);
        int answer = 0;
        main.fileActions.showMessage =
            [&answer] (const juce::MessageBoxOptions&, const std::function<void (int)>& onResult) { onResult (answer); };
        juce::MenuBarModel& bar = (juce::MenuBarModel&) main;
        NotesPanel& panel = dynamic_cast<NotesPanel&> (*main.getWorkspace().getContent (PanelId::PianoRoll));
        const auto convert = [&bar, &panel]
        {
            const juce::PopupMenu menu = bar.getMenuForIndex (1, {});
            for (juce::PopupMenu::MenuItemIterator iterator (menu); iterator.next();)
            {
                if (iterator.getItem().text.startsWith ("Convert"))
                {
                    bar.menuItemSelected (iterator.getItem().itemID, 0);
                }
            }
            ((juce::AsyncUpdater&) panel).handleUpdateNowIfNeeded();
        };

        const Pattern pattern = project->getCurrentPattern();
        convert();
        CHECK_FALSE (pattern.isSheetMusic());
        CHECK (panel.getPianoRoll() != nullptr);

        answer = 1;
        convert();
        CHECK (pattern.isSheetMusic());
        CHECK (panel.getSheetEditor() != nullptr);
        CHECK (panel.getParentComponent()->getName() == "Sheet music");

        convert();
        CHECK_FALSE (pattern.isSheetMusic());
        CHECK (panel.getPianoRoll() != nullptr);

        project->getUndoManager().undo();
        project->getUndoManager().undo();
        ((juce::AsyncUpdater&) panel).handleUpdateNowIfNeeded();
        CHECK_FALSE (pattern.isSheetMusic());
        CHECK (panel.getSheetEditor() == nullptr);
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}
