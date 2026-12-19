#include "content/StarterKit.h"
#include "engine/Engine.h"
#include "instruments/Instruments.h"
#include "instruments/Sampler.h"
#include "io/Render.h"
#include "ui/Assets.h"
#include "ui/ChangeTracker.h"
#include "ui/ChannelActions.h"
#include "ui/ChannelRack.h"
#include "ui/ClickAway.h"
#include "ui/ClipProperties.h"
#include "ui/DemoProject.h"
#include "ui/DockLayout.h"
#include "ui/FolderList.h"
#include "ui/InstrumentPanel.h"
#include "ui/Localisation.h"
#include "ui/MainComponent.h"
#include "ui/NoteToolWindow.h"
#include "ui/ObjectActions.h"
#include "ui/PanGesture.h"
#include "ui/PatternProperties.h"
#include "ui/PianoRoll.h"
#include "ui/PlaylistView.h"
#include "ui/Scale.h"
#include "ui/SettingsView.h"
#include "ui/StretchSettings.h"
#include "ui/SyntraLookAndFeel.h"
#include "ui/TempoDetection.h"
#include "ui/VelocityLfo.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <set>

using namespace syntra;

namespace
{
const juce::ModifierKeys kLeft (juce::ModifierKeys::leftButtonModifier);
const juce::ModifierKeys kRight (juce::ModifierKeys::rightButtonModifier);

struct UiFixture
{
    UiFixture() { juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel); }
    ~UiFixture() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

    SyntraLookAndFeel lookAndFeel;
    std::unique_ptr<Project> project = createDemoProject();
    std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    UiContext context{*project, *engine};
};

juce::MouseEvent makeEvent (juce::Component& target, juce::Point<float> position, juce::Point<float> down, juce::ModifierKeys mods)
{
    const juce::Time now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            position,
            mods,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            &target,
            &target,
            now,
            down,
            now,
            1,
            position != down};
}

void drag (juce::Component& root, juce::Point<int> from, juce::Point<int> to, juce::ModifierKeys mods = kLeft)
{
    root.setVisible (true);
    juce::Component* target = root.getComponentAt (from);
    REQUIRE (target != nullptr);
    const juce::Point<float> start = target->getLocalPoint (&root, from).toFloat();
    const juce::Point<float> end = target->getLocalPoint (&root, to).toFloat();
    target->mouseDown (makeEvent (*target, start, start, mods));
    if (start != end)
    {
        target->mouseDrag (makeEvent (*target, end, start, mods));
    }
    target->mouseUp (makeEvent (*target, end, start, mods));
}

void hover (juce::Component& target)
{
    const juce::Point<float> position (2.0f, 2.0f);
    target.mouseEnter (makeEvent (target, position, position, {}));
    target.mouseMove (makeEvent (target, position.translated (6.0f, 6.0f), position, {}));
}

void click (juce::Component& root, juce::Point<int> position, juce::ModifierKeys mods = kLeft) { drag (root, position, position, mods); }

size_t countNotes (Pattern pattern, const Channel& channel)
{
    const NoteList list = pattern.getNoteList (channel.getId(), false, nullptr);
    return list.isValid() ? list.getNotes().size() : 0;
}
} // namespace

TEST_CASE ("Clicking and dragging steps edits the pattern and can be undone", "[ui][rack]")
{
    UiFixture ui;
    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    const Pattern drums = ui.project->getPatterns().front();
    const Channel kick = ui.project->getChannels().front();
    const size_t before = countNotes (drums, kick);
    const int stepWidth = 18;
    const juce::Point<int> secondStep (218 + stepWidth + stepWidth / 2, 61);

    click (rack, secondStep);
    CHECK (countNotes (drums, kick) == before + 1);
    click (rack, secondStep);
    CHECK (countNotes (drums, kick) == before);

    drag (rack, secondStep, secondStep.translated (stepWidth, 0));
    CHECK (countNotes (drums, kick) == before + 2);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (countNotes (drums, kick) == before);
}

TEST_CASE ("The piano roll adds, moves and deletes notes", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->getChannels().back();
    const Pattern lead = ui.project->getPatterns().back();
    ui.context.selectPattern (lead.getId());
    ui.context.selectChannel (pad.getId());
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    REQUIRE (countNotes (lead, pad) == 0);

    const juce::Point<int> position (150, 200);
    click (roll, position);
    REQUIRE (countNotes (lead, pad) == 1);

    Pattern pattern = lead;
    const Note note = pattern.getNoteList (pad.getId(), false, nullptr).getNotes().front();
    const juce::int64 start = note.getStart();
    const int key = note.getKey();
    CHECK (start % (kPpq / 4) == 0);

    const juce::Point<int> middle = position.translated (16, 0);
    drag (roll, middle, middle.translated (42, -30));
    CHECK (note.getStart() == start + kPpq);
    CHECK (note.getKey() == key + 2);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (note.getStart() == start);
    CHECK (note.getKey() == key);

    click (roll, position, kRight);
    CHECK (countNotes (lead, pad) == 0);
}

TEST_CASE ("The playlist places, moves and deletes clips", "[ui][playlist]")
{
    UiFixture ui;
    PlaylistView playlist (ui.context);
    playlist.setSize (760, 460);
    const size_t before = ui.project->getClips().size();
    const juce::Point<int> emptyTrack (300, 36 + 22 + 48 * 5 + 24);

    click (playlist, emptyTrack);
    REQUIRE (ui.project->getClips().size() == before + 1);
    const Clip clip = ui.project->getClips().back();
    CHECK (clip.getTrack() == 5);
    CHECK (clip.getStart() % (kPpq * 4) == 0);
    CHECK (clip.getRefId() == ui.context.getSelectedPattern().getId());

    const juce::int64 start = clip.getStart();
    drag (playlist, emptyTrack, emptyTrack.translated (96, 48));
    CHECK (clip.getStart() == start + kPpq * 8);
    CHECK (clip.getTrack() == 6);

    click (playlist, emptyTrack.translated (96, 48), kRight);
    CHECK (ui.project->getClips().size() == before);
}

TEST_CASE ("Every panel renders through the UI bridge", "[ui][screenshot]")
{
    UiFixture ui;
    MainComponent main (*ui.project, *ui.engine);
    REQUIRE (mcp::getUiBridge() == &main);

    for (const juce::Point<int> size : {juce::Point<int> (1600, 920), juce::Point<int> (1180, 700), juce::Point<int> (400, 200)})
    {
        main.setSize (size.x, size.y);
        for (const char* panel : {"main", "browser", "channel_rack", "piano_roll", "playlist", "mixer"})
        {
            INFO (panel << " " << size.x);
            CHECK (main.screenshot (panel).isValid());
        }
    }

    CHECK (main.screenshot ("unknown").isNull());
    main.selectPattern (ui.project->getPatterns().back().getId());
    CHECK (ui.context.getSelectedPattern().getName() == "Lead");
}

TEST_CASE ("The interface copes with an empty project", "[ui][screenshot]")
{
    UiFixture ui;
    const std::unique_ptr<Project> empty = std::make_unique<Project>();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (empty->getState());
    MainComponent main (*empty, *engine);
    CHECK (main.screenshot ("main").isValid());

    for (const char* panel : {"channel_rack", "piano_roll", "playlist", "mixer"})
    {
        CHECK (main.screenshot (panel).isValid());
    }
}

TEST_CASE ("Panel visibility is remembered in the project", "[ui][workspace]")
{
    UiFixture ui;
    {
        MainComponent main (*ui.project, *ui.engine);
        CHECK (main.keyPressed (juce::KeyPress ('5', juce::ModifierKeys::commandModifier, 0)));
    }

    Workspace workspace (ui.context);
    workspace.addPanel (PanelId::Mixer, "Mixer", Icon::Mixer, std::make_unique<juce::Component>());
    workspace.addPanel (PanelId::Playlist, "Playlist", Icon::Playlist, std::make_unique<juce::Component>());
    workspace.restoreLayout();
    CHECK_FALSE (workspace.isPanelOpen (PanelId::Mixer));
    CHECK (workspace.isPanelOpen (PanelId::Playlist));

    workspace.resetLayout();
    CHECK (workspace.isPanelOpen (PanelId::Mixer));
}

TEST_CASE ("Docked panels can be moved, floated and put back", "[ui][workspace]")
{
    UiFixture ui;
    Workspace workspace (ui.context);
    for (const PanelId id : {PanelId::ChannelRack, PanelId::Playlist, PanelId::PianoRoll, PanelId::Mixer, PanelId::Browser})
    {
        workspace.addPanel (id, "Panel", Icon::Mixer, std::make_unique<juce::Component>());
    }
    workspace.setSize (1600, 860);
    workspace.restoreLayout();
    const auto boundsOf = [&workspace] (PanelId id) { return workspace.getContent (id)->getParentComponent()->getBounds(); };

    const juce::Rectangle<int> mixer = boundsOf (PanelId::Mixer);
    const juce::Rectangle<int> playlist = boundsOf (PanelId::Playlist);
    workspace.toggleFloating (PanelId::Mixer);
    CHECK (workspace.isPanelFloating (PanelId::Mixer));
    CHECK (boundsOf (PanelId::Playlist).getHeight() > playlist.getHeight());
    workspace.toggleFloating (PanelId::Mixer);
    CHECK (boundsOf (PanelId::Mixer) == mixer);
    CHECK (boundsOf (PanelId::Playlist) == playlist);

    const juce::Point<int> gap (playlist.getCentreX(), playlist.getBottom() + 2);
    drag (workspace, gap, gap.translated (0, 100));
    CHECK (boundsOf (PanelId::Playlist).getHeight() == playlist.getHeight() + 100);
    CHECK (boundsOf (PanelId::Mixer).getHeight() == mixer.getHeight() - 100);

    const juce::Point<int> title = boundsOf (PanelId::Mixer).getPosition().translated (80, 12);
    const juce::Rectangle<int> rack = boundsOf (PanelId::ChannelRack);
    drag (workspace, title, {rack.getX() + 30, rack.getCentreY()});
    CHECK (boundsOf (PanelId::Mixer).getRight() < boundsOf (PanelId::ChannelRack).getX());
    CHECK (boundsOf (PanelId::Mixer).getY() == rack.getY());

    workspace.dockPanel (PanelId::Mixer, PanelId::Playlist, DockZone::Centre);
    CHECK (workspace.getContent (PanelId::Mixer)->getParentComponent()->isVisible());
    CHECK_FALSE (workspace.getContent (PanelId::Playlist)->getParentComponent()->isVisible());
    workspace.togglePanel (PanelId::Playlist);
    CHECK (workspace.getContent (PanelId::Playlist)->getParentComponent()->isVisible());
}

TEST_CASE ("An undocked panel keeps its place and size in the project", "[ui][workspace]")
{
    UiFixture ui;
    juce::Rectangle<int> floating;
    for (int pass = 0; pass < 2; ++pass)
    {
        Workspace workspace (ui.context);
        for (const PanelId id : {PanelId::ChannelRack, PanelId::Playlist, PanelId::PianoRoll, PanelId::Mixer, PanelId::Browser})
        {
            workspace.addPanel (id, "Panel", Icon::Mixer, std::make_unique<juce::Component>());
        }
        workspace.setSize (1600, 860);
        workspace.restoreLayout();
        if (pass == 0)
        {
            workspace.toggleFloating (PanelId::PianoRoll);
            floating = workspace.getContent (PanelId::PianoRoll)->getParentComponent()->getBounds();
        }

        CHECK (workspace.isPanelFloating (PanelId::PianoRoll));
        CHECK (workspace.getContent (PanelId::PianoRoll)->getParentComponent()->getBounds() == floating);

        workspace.toggleFullscreen (PanelId::PianoRoll);
        CHECK (workspace.getContent (PanelId::PianoRoll)->getParentComponent()->getBounds() == workspace.getLocalBounds());
        workspace.toggleFullscreen (PanelId::PianoRoll);
        CHECK (workspace.getContent (PanelId::PianoRoll)->getParentComponent()->getBounds() == floating);
    }
}

TEST_CASE ("A damaged dock layout is rejected", "[ui][workspace]")
{
    DockLayout layout;
    const juce::ValueTree valid = layout.createState();
    CHECK (layout.restore (valid));
    CHECK_FALSE (layout.restore ({}));

    juce::ValueTree broken = valid.createCopy();
    broken.getChild (0).removeChild (0, nullptr);
    CHECK_FALSE (layout.restore (broken));
}

TEST_CASE ("Right-click resets a control and hovering shows its value", "[ui][controls]")
{
    UiFixture ui;
    Knob knob (ui.context, "Volume", {0.0, 1.0}, 0.8);
    knob.setSize (30, 30);
    knob.textFromValueFunction = formatFader;
    float edited = -1.0f;
    knob.onEdit = [&edited] (float value, juce::UndoManager*) { edited = value; };
    knob.showValue (0.3);

    click (knob, {15, 15}, kRight);
    CHECK (knob.getValue() == 0.8);
    CHECK (edited == 0.8f);
    CHECK (knob.getTooltip() == "Volume (0.0 dB)");
    knob.setHint ("How loud it is");
    CHECK (knob.getTooltip() == "Volume (0.0 dB)\nHow loud it is");
}

TEST_CASE ("Right-click resets a knob with a menu and Ctrl+right-click opens the menu", "[ui][controls]")
{
    UiFixture ui;
    Knob knob (ui.context, "Volume", {0.0, 1.0}, 0.8);
    knob.setSize (30, 30);
    int menus = 0;
    knob.onMenu = [&menus] { ++menus; };
    knob.showValue (0.3);
    CHECK (knob.getTooltip().contains ("Ctrl+right click"));

    click (knob, {15, 15}, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier | juce::ModifierKeys::ctrlModifier));
    CHECK (menus == 1);
    CHECK (knob.getValue() == 0.3);
    click (knob, {15, 15}, kRight);
    CHECK (menus == 1);
    CHECK (knob.getValue() == 0.8);
}

TEST_CASE ("Soloing a channel only affects the open pattern", "[ui][rack]")
{
    UiFixture ui;
    std::vector<Channel> channels = ui.project->getChannels();
    const auto isHeard = [&] (size_t index) { return ui.context.isChannelHeard (channels[index].getId()); };
    Pattern first = ui.project->addPattern ("First", nullptr);
    Pattern second = ui.project->addPattern ("Second", nullptr);
    for (size_t i = 0; i < 3; ++i)
    {
        first.getNoteList (channels[i].getId(), true, nullptr);
        second.getNoteList (channels[i].getId(), true, nullptr);
    }
    ui.context.selectPattern (first.getId());
    channels[2].setMuted (true, nullptr);

    ui.context.toggleChannelSolo (channels[2].getId());
    CHECK (isHeard (2));
    CHECK_FALSE (isHeard (0));
    CHECK (channels[2].isMuted());
    CHECK_FALSE (channels[0].isMuted());

    ui.context.selectPattern (second.getId());
    CHECK_FALSE (second.hasSolo());
    CHECK (isHeard (0));
    CHECK_FALSE (isHeard (2));

    ui.context.selectPattern (first.getId());
    ui.context.toggleChannelSolo (channels[0].getId());
    CHECK (isHeard (0));
    CHECK_FALSE (isHeard (2));
    ui.context.toggleChannel (channels[1].getId(), nullptr);
    CHECK (isHeard (0));
    CHECK (isHeard (1));
    ui.context.toggleChannelSolo (channels[0].getId());
    CHECK (isHeard (0));
    CHECK_FALSE (isHeard (1));
    ui.context.toggleChannelSolo (channels[0].getId());
    CHECK_FALSE (first.hasSolo());
    CHECK (isHeard (1));
    CHECK_FALSE (isHeard (2));
}

TEST_CASE ("A solo does not move to another pattern with its channel", "[ui][rack]")
{
    UiFixture ui;
    const juce::String id = ui.project->getChannels().front().getId();
    Pattern source = ui.project->addPattern ("Source", nullptr);
    Pattern target = ui.project->addPattern ("Target", nullptr);
    NoteList list = source.getNoteList (id, true, nullptr);
    list.addNote (0, kPpq, 60, 0.8f, nullptr);
    list.setSolo (true, nullptr);
    copyToPattern (source, id, target, id, nullptr);
    CHECK (target.getNoteList (id, false, nullptr).getNotes().size() == 1);
    CHECK_FALSE (target.hasSolo());
}

TEST_CASE ("Channel actions edit steps and channels", "[ui][rack]")
{
    UiFixture ui;
    const Pattern drums = ui.project->getPatterns().front();
    const Channel kick = ui.project->getChannels().front();
    juce::UndoManager* undo = ui.context.beginEdit ("Fill");
    fillSteps (drums, kick.getId(), 2, 0, undo);
    CHECK (countNotes (drums, kick) == 8);
    fillSteps (drums, kick.getId(), 4, 2, undo);
    CHECK (countNotes (drums, kick) == 4);

    Pattern pattern = drums;
    const Note first = pattern.getNoteList (kick.getId(), false, nullptr).getNotes().front();
    rotateNotes (drums, kick.getId(), -3 * kStepTicks, undo);
    CHECK (first.getStart() == drums.getLengthTicks() - kStepTicks);

    const Channel clone = cloneChannel (*ui.project, kick, undo);
    CHECK (ui.project->getChannels()[1].getId() == clone.getId());
    CHECK (clone.getId() != kick.getId());
    pasteNotes (drums, clone.getId(), copyNotes (drums, kick.getId()), undo);
    CHECK (countNotes (drums, clone) == 4);
    CHECK (findFreeInsert (*ui.project) == 9);
}

TEST_CASE ("Shift while placing a note resizes it and Alt ignores the grid", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->getChannels().back();
    ui.context.selectChannel (pad.getId());
    Pattern pattern = ui.context.getSelectedPattern();
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);

    const juce::ModifierKeys shift (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    drag (roll, {150, 200}, {234, 200}, shift);
    REQUIRE (countNotes (pattern, pad) == 1);
    const Note note = pattern.getNoteList (pad.getId(), false, nullptr).getNotes().front();
    CHECK (note.getLength() == kStepTicks * 9);

    const juce::int64 start = note.getStart();
    const juce::ModifierKeys alt (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    drag (roll, {160, 200}, {163, 200}, alt);
    CHECK (note.getStart() > start);
    CHECK (note.getStart() < start + kStepTicks);
}

TEST_CASE ("Both edges of notes can be pulled and selected notes come first", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->addChannel ("Violin", "builtin:testtone", nullptr);
    Pattern pattern = ui.project->addPattern ("Edges", nullptr);
    ui.project->setCurrentPattern (pattern.getId());
    ui.context.selectChannel (pad.getId());
    NoteList list = pattern.getNoteList (pad.getId(), true, nullptr);
    const Note first = list.addNote (kPpq, kPpq, 60, 0.8f, nullptr);
    const Note second = list.addNote (kPpq * 2, kPpq, 60, 0.8f, nullptr);
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);

    const int y = 36 + 22 + (460 - 36 - 22 - 72 - 12) / 2;
    const auto getX = [] (juce::int64 tick) { return 62 + juce::roundToInt (static_cast<double> (tick) * 0.044); };
    const int step = getX (kStepTicks * 2) - getX (0);
    const auto hasShape = [] (const Note& note, juce::int64 start, juce::int64 end)
    { return note.getStart() == start && note.getStart() + note.getLength() == end; };
    const int firstEdge = getX (kPpq) + 2;
    const int meeting = getX (kPpq * 2);

    SECTION ("The start moves and the end stays")
    {
        drag (roll, {firstEdge, y}, {firstEdge - step, y});
        CHECK (hasShape (first, kPpq / 2, kPpq * 2));
        CHECK (ui.project->getUndoManager().undo());
        CHECK (hasShape (first, kPpq, kPpq * 2));
        drag (roll, {firstEdge, y}, {firstEdge + step, y});
        CHECK (hasShape (first, kPpq + kPpq / 2, kPpq * 2));
    }

    SECTION ("A note keeps one step and stays in the pattern")
    {
        drag (roll, {firstEdge, y}, {firstEdge + step * 10, y});
        CHECK (hasShape (first, kPpq * 2 - kStepTicks, kPpq * 2));
        CHECK (ui.project->getUndoManager().undo());
        drag (roll, {firstEdge, y}, {firstEdge - step * 10, y});
        CHECK (hasShape (first, 0, kPpq * 2));
    }

    SECTION ("Without a selection the note under the mouse is pulled")
    {
        drag (roll, {meeting + 2, y}, {meeting + 2 + step, y});
        CHECK (hasShape (first, kPpq, kPpq * 2));
        CHECK (hasShape (second, kPpq * 2 + kPpq / 2, kPpq * 3));
    }

    SECTION ("The selected left note comes first")
    {
        click (roll, {getX (kPpq + kPpq / 2), y});
        drag (roll, {meeting + 2, y}, {meeting + 2 + step, y});
        CHECK (hasShape (first, kPpq, kPpq * 2 + kPpq / 2));
        CHECK (hasShape (second, kPpq * 2, kPpq * 3));
    }

    SECTION ("The selected right note comes first")
    {
        click (roll, {getX (kPpq * 2 + kPpq / 2), y});
        drag (roll, {meeting - 2, y}, {meeting - 2 - step, y});
        CHECK (hasShape (first, kPpq, kPpq * 2));
        CHECK (hasShape (second, kPpq + kPpq / 2, kPpq * 3));
    }

    SECTION ("The middle still moves the note")
    {
        click (roll, {getX (kPpq + kPpq / 2), y});
        const int middle = getX (kPpq * 2 + kPpq / 2);
        drag (roll, {middle, y}, {middle + step, y});
        CHECK (hasShape (second, kPpq * 2 + kPpq / 2, kPpq * 3 + kPpq / 2));
    }
}

TEST_CASE ("Pulling an edge stretches the selected notes together or one by one", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->addChannel ("Violin", "builtin:testtone", nullptr);
    Pattern pattern = ui.project->addPattern ("Stretch", nullptr);
    ui.project->setCurrentPattern (pattern.getId());
    ui.context.selectChannel (pad.getId());
    NoteList list = pattern.getNoteList (pad.getId(), true, nullptr);
    const Note first = list.addNote (kPpq, kPpq, 60, 0.8f, nullptr);
    const Note second = list.addNote (kPpq * 2, kPpq, 60, 0.8f, nullptr);
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    REQUIRE (roll.runCommand (EditCommand::SelectAll));

    const int y = 36 + 22 + (460 - 36 - 22 - 72 - 12) / 2;
    const auto getX = [] (juce::int64 tick) { return 62 + juce::roundToInt (static_cast<double> (tick) * 0.044); };
    const int beat = getX (kPpq) - getX (0);
    const auto hasShape = [] (const Note& note, juce::int64 start, juce::int64 end)
    { return note.getStart() == start && note.getStart() + note.getLength() == end; };
    const juce::Point<int> end (getX (kPpq * 3) - 2, y);
    const juce::Point<int> start (getX (kPpq) + 2, y);
    const juce::ModifierKeys shift = kLeft.withFlags (juce::ModifierKeys::shiftModifier);
    const bool together = GENERATE (true, false);
    ui.context.stretchesTogether = together;
    const juce::ModifierKeys grouped = together ? kLeft : shift;
    const juce::ModifierKeys single = together ? shift : kLeft;

    SECTION ("Squeezing from the end keeps the start of the selection")
    {
        drag (roll, end, end.translated (-beat, 0), grouped);
        CHECK (hasShape (first, kPpq, kPpq + kPpq / 2));
        CHECK (hasShape (second, kPpq + kPpq / 2, kPpq * 2));
        CHECK (ui.project->getUndoManager().undo());
        CHECK (hasShape (first, kPpq, kPpq * 2));
        CHECK (hasShape (second, kPpq * 2, kPpq * 3));
    }

    SECTION ("Stretching from the start keeps the end and stops at zero")
    {
        drag (roll, start, start.translated (-beat, 0), grouped);
        CHECK (hasShape (first, 0, kPpq + kPpq / 2));
        CHECK (hasShape (second, kPpq + kPpq / 2, kPpq * 3));
        CHECK (ui.project->getUndoManager().undo());
        drag (roll, start, start.translated (beat * 8, 0), grouped);
        CHECK (hasShape (first, kPpq * 3 - 60, kPpq * 3 - 30));
        CHECK (hasShape (second, kPpq * 3 - 30, kPpq * 3));
    }

    SECTION ("One by one every note keeps its start")
    {
        drag (roll, end, end.translated (-beat / 2, 0), single);
        CHECK (hasShape (first, kPpq, kPpq + kPpq / 2));
        CHECK (hasShape (second, kPpq * 2, kPpq * 2 + kPpq / 2));
    }

    SECTION ("Switching while pulling starts again from the original notes")
    {
        roll.setVisible (true);
        juce::Component* canvas = roll.getComponentAt (end);
        REQUIRE (canvas != nullptr);
        const juce::Point<float> from = canvas->getLocalPoint (&roll, end).toFloat();
        const juce::Point<float> to = from.translated (static_cast<float> (-beat / 2), 0.0f);
        canvas->mouseDown (makeEvent (*canvas, from, from, kLeft));
        canvas->mouseDrag (makeEvent (*canvas, to, from, grouped));
        canvas->mouseDrag (makeEvent (*canvas, to, from, single));
        canvas->mouseUp (makeEvent (*canvas, to, from, single));
        CHECK (hasShape (first, kPpq, kPpq + kPpq / 2));
        CHECK (hasShape (second, kPpq * 2, kPpq * 2 + kPpq / 2));
    }
}

static void dragAndHold (juce::Component& root, juce::Point<int> from, juce::Point<int> to, int repeats)
{
    root.setVisible (true);
    juce::Component* target = root.getComponentAt (from);
    REQUIRE (target != nullptr);
    const juce::Point<float> start = target->getLocalPoint (&root, from).toFloat();
    const juce::Point<float> end = target->getLocalPoint (&root, to).toFloat();
    target->mouseDown (makeEvent (*target, start, start, kLeft));
    for (int i = 0; i < repeats; ++i)
    {
        target->mouseDrag (makeEvent (*target, end, start, kLeft));
        juce::Thread::sleep (10);
    }
    target->mouseUp (makeEvent (*target, end, start, kLeft));
}

TEST_CASE ("Dragging notes past the edge scrolls the piano roll along", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->addChannel ("Violin", "builtin:testtone", nullptr);
    Pattern pattern = ui.project->addPattern ("Scroll", nullptr);
    ui.project->setCurrentPattern (pattern.getId());
    ui.context.selectChannel (pad.getId());
    const Note note = pattern.getNoteList (pad.getId(), true, nullptr).addNote (0, kPpq, 60, 0.8f, nullptr);
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    const int height = 460 - 36 - 22 - 72 - 12;
    const juce::Point<int> middle (62 + 20, 36 + 22 + height / 2);

    SECTION ("Down by octaves")
    {
        dragAndHold (roll, middle, {middle.x, 36 + 22 + height + 40}, 60);
        CHECK (note.getKey() <= 60 - 36);
        CHECK (note.getStart() == 0);
        CHECK (ui.project->getUndoManager().undo());
        CHECK (note.getKey() == 60);
    }
    SECTION ("Up stops at the highest key")
    {
        dragAndHold (roll, middle, {middle.x, 10}, 150);
        CHECK (note.getKey() == 127);
    }
    SECTION ("To the right")
    {
        dragAndHold (roll, middle, {639, middle.y}, 40);
        CHECK (note.getStart() > static_cast<juce::int64> (640.0 / 0.044));
        CHECK (note.getKey() == 60);
    }
    SECTION ("A normal drag does not scroll")
    {
        dragAndHold (roll, middle, middle.translated (0, 60), 20);
        const int moved = 60 - note.getKey();
        CHECK (moved >= 2);
        CHECK (moved <= 8);
    }
}

TEST_CASE ("Dragging a note back to its old key plays it again", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->addChannel ("Violin", "builtin:testtone", nullptr);
    Pattern pattern = ui.project->addPattern ("Preview", nullptr);
    ui.project->setCurrentPattern (pattern.getId());
    ui.context.selectChannel (pad.getId());
    const Note note = pattern.getNoteList (pad.getId(), true, nullptr).addNote (0, kPpq, 60, 0.8f, nullptr);
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    roll.setVisible (true);
    const juce::Point<int> middle (62 + 20, 36 + 22 + (460 - 36 - 22 - 72 - 12) / 2);
    juce::Component* target = roll.getComponentAt (middle);
    REQUIRE (target != nullptr);
    const juce::Point<float> start = target->getLocalPoint (&roll, middle).toFloat();

    target->mouseDown (makeEvent (*target, start, start, kLeft));
    CHECK (ui.context.isNoteDown (pad.getId(), 60));
    const auto dragTo = [&] (float offset, const std::function<bool()>& isDone)
    {
        target->mouseDrag (makeEvent (*target, start.translated (0.0f, offset), start, kLeft));
        for (int i = 0; i < 200 && !isDone(); ++i)
        {
            juce::Thread::sleep (5);
            juce::Timer::callPendingTimersSynchronously();
        }
    };

    dragTo (40.0f, [&] { return note.getKey() < 60; });
    const int moved = note.getKey();
    REQUIRE (moved < 60);
    CHECK (ui.context.isNoteDown (pad.getId(), moved));
    CHECK_FALSE (ui.context.isNoteDown (pad.getId(), 60));

    dragTo (1.0f, [&] { return note.getKey() == 60; });
    CHECK (note.getKey() == 60);
    CHECK (ui.context.isNoteDown (pad.getId(), 60));
    CHECK_FALSE (ui.context.isNoteDown (pad.getId(), moved));
    target->mouseUp (makeEvent (*target, start, start, kLeft));
    CHECK_FALSE (ui.context.isNoteDown (pad.getId(), 60));
}

TEST_CASE ("Dragging in the timeline past the edge scrolls along", "[ui][timeline]")
{
    UiFixture ui;
    Pattern pattern = ui.project->addPattern ("Long", nullptr);
    pattern.setLengthTicks (kPpq * 4 * 16, nullptr);
    ui.project->setCurrentPattern (pattern.getId());
    ui.context.selectChannel (ui.project->getChannels().front().getId());
    const juce::ModifierKeys right (juce::ModifierKeys::rightButtonModifier);
    const auto check = [&] (juce::Component& view, juce::Point<int> from, PlayMode mode)
    {
        view.setVisible (true);
        juce::Component* target = view.getComponentAt (from);
        REQUIRE (target != nullptr);
        const juce::Point<float> start = target->getLocalPoint (&view, from).toFloat();
        const auto hold = [&] (int x, juce::ModifierKeys mods, int repeats)
        {
            const juce::Point<float> end = target->getLocalPoint (&view, juce::Point<int> (x, from.y)).toFloat();
            target->mouseDown (makeEvent (*target, start, start, mods));
            for (int i = 0; i < repeats; ++i)
            {
                target->mouseDrag (makeEvent (*target, end, start, mods));
                juce::Thread::sleep (10);
            }
            const juce::int64 tick = ui.engine->getTransportState().tick;
            target->mouseUp (makeEvent (*target, end, start, mods));
            return tick;
        };

        const int outside = view.getWidth() + 60;
        const juce::int64 once = hold (outside, kLeft, 1);
        const juce::int64 far = hold (outside, kLeft, 40);
        CHECK (far > once);
        CHECK (hold (0, kLeft, 80) == 0);

        hold (outside, right, 1);
        const juce::int64 shortLoop = ui.context.getLoop (mode).getEnd();
        hold (outside, right, 40);
        CHECK (ui.context.getLoop (mode).getEnd() > shortLoop);
    };

    SECTION ("Playlist")
    {
        PlaylistView playlist (ui.context);
        playlist.setSize (800, 300);
        check (playlist, {400, 36 + 10}, PlayMode::Song);
    }
    SECTION ("Piano roll")
    {
        PianoRoll roll (ui.context);
        roll.setSize (640, 460);
        ui.context.setPlayMode (PlayMode::Pattern);
        check (roll, {300, 36 + 10}, PlayMode::Pattern);
    }
    SECTION ("Channel rack")
    {
        ChannelRack rack (ui.context);
        rack.setSize (700, 400);
        check (rack, {400, 30 + 9}, PlayMode::Pattern);
    }
}

TEST_CASE ("Ctrl snaps dragged notes to the grid", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->addChannel ("Violin", "builtin:testtone", nullptr);
    Pattern pattern = ui.project->addPattern ("Snap", nullptr);
    ui.project->setCurrentPattern (pattern.getId());
    ui.context.selectChannel (pad.getId());
    NoteList list = pattern.getNoteList (pad.getId(), true, nullptr);
    const juce::int64 off = 50;
    const juce::int64 start = kPpq + off;
    const juce::int64 end = kPpq * 2 + off * 2;
    const Note note = list.addNote (start, end - start, 60, 0.8f, nullptr);
    const Note other = list.addNote (kPpq * 4 + off, kPpq, 60, 0.8f, nullptr);
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);

    const int y = 36 + 22 + (460 - 36 - 22 - 72 - 12) / 2;
    const auto getX = [] (juce::int64 tick) { return 62 + juce::roundToInt (static_cast<double> (tick) * 0.044); };
    const int step = getX (kStepTicks * 2) - getX (0);
    const juce::ModifierKeys ctrl (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier |
                                   juce::ModifierKeys::commandModifier);
    const auto getEnd = [&note] { return note.getStart() + note.getLength(); };
    const juce::Point<int> left (getX (start) + 3, y);
    const juce::Point<int> right (getX (end) - 3, y);
    const juce::Point<int> middle (getX ((start + end) / 2), y);

    SECTION ("Both edges")
    {
        drag (roll, right, right.translated (step, 0));
        CHECK (getEnd() == end + kPpq / 2);
        CHECK (ui.project->getUndoManager().undo());
        drag (roll, right, right.translated (step, 0), ctrl);
        CHECK (getEnd() == kPpq * 2 + kPpq / 2);
        CHECK (note.getStart() == start);
        CHECK (ui.project->getUndoManager().undo());
        drag (roll, left, left.translated (-step, 0), ctrl);
        CHECK (note.getStart() == kPpq / 2);
        CHECK (getEnd() == end);
    }

    SECTION ("A note never disappears")
    {
        drag (roll, right, right.translated (-step * 8, 0), ctrl);
        CHECK (getEnd() == kPpq + kStepTicks);
        CHECK (ui.project->getUndoManager().undo());
        drag (roll, left, left.translated (step * 8, 0), ctrl);
        CHECK (note.getStart() == kPpq * 2);
        CHECK (getEnd() == end);
    }

    SECTION ("Moving takes the selection along")
    {
        click (roll, middle);
        click (roll, {getX (kPpq * 4 + kPpq / 2), y}, ctrl);
        drag (roll, middle, middle.translated (step, 0), ctrl);
        CHECK (note.getStart() == kPpq + kPpq / 2);
        CHECK (note.getLength() == end - start);
        CHECK (other.getStart() == kPpq * 4 + kPpq / 2);
        drag (roll, middle.translated (step, 0), middle.translated (-step * 9, 0), ctrl);
        CHECK (note.getStart() == 0);
    }

    SECTION ("A click still changes the selection")
    {
        click (roll, middle, ctrl);
        CHECK (roll.runCommand (EditCommand::Delete));
        CHECK (countNotes (pattern, pad) == 1);
        CHECK (list.getNotes().front() == other);
    }
}

TEST_CASE ("Sounds can be added to the rack and the playlist", "[ui][assets]")
{
    registerInstrumentBuiltins();
    UiFixture ui;
    const juce::TemporaryFile folder;
    REQUIRE (createStarterKit (folder.getFile()));
    const juce::File sound = folder.getFile().getChildFile ("Snare.wav");
    const Asset asset{Asset::Kind::Sound, sound.getFullPathName(), "Snare"};
    const std::optional<Asset> copy = Asset::fromDescription (asset.toDescription());
    REQUIRE (copy.has_value());
    CHECK (copy->value == asset.value);
    CHECK_FALSE (Asset::fromDescription ("something else").has_value());

    const size_t channels = ui.project->getChannels().size();
    const size_t patterns = ui.project->getPatterns().size();
    juce::UndoManager* undo = ui.context.beginEdit ("Drop");
    const Clip first = addAssetClip (ui.context, *copy, 6, 0, undo);
    const Clip second = addAssetClip (ui.context, *copy, 6, kPpq * 4, undo);
    CHECK (first.getRefId() == second.getRefId());
    CHECK (first.getKind() == "audio");
    CHECK (ui.project->getAudioFiles().size() == 1);
    CHECK (ui.project->getChannels().size() == channels);
    CHECK (ui.project->getPatterns().size() == patterns);
    CHECK (first.getLength() == secondsToTicks (getSoundSeconds (sound), ui.project->getBpm()));
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getAudioFiles().empty());
    folder.getFile().deleteRecursively();
}

TEST_CASE ("Letter shortcuts work in lower case, as Linux reports them", "[ui][shortcuts]")
{
    UiFixture ui;
    MainComponent main (*ui.project, *ui.engine);
    int saves = 0;
    main.fileActions.save = [&saves] { ++saves; };
    const Channel kick = ui.project->getChannels().front();
    Channel (kick).setMuted (true, ui.context.beginEdit ("Mute"));

    CHECK (main.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::commandModifier, 0)));
    CHECK_FALSE (kick.isMuted());
    CHECK (main.keyPressed (juce::KeyPress ('S', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::commandModifier, 0)));
    CHECK (saves == 1);
}

TEST_CASE ("Pulling the line in the channel rack changes the pattern length", "[ui][rack]")
{
    UiFixture ui;
    ChannelRack rack (ui.context);
    rack.setSize (900, 340);
    const Pattern drums = ui.project->getPatterns().front();
    const juce::int64 bar = kPpq * 4;
    REQUIRE (drums.getLengthTicks() == bar);

    const juce::Point<int> line (218 + 304 + 2, 100);
    drag (rack, line, line.translated (290, 0));
    CHECK (drums.getLengthTicks() == bar * 2);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (drums.getLengthTicks() == bar);

    const juce::ModifierKeys alt (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    ChannelRack beats (ui.context);
    beats.setSize (900, 340);
    drag (beats, line, line.translated (76, 0));
    CHECK (drums.getLengthTicks() == bar + kPpq);
    CHECK (ui.project->getUndoManager().undo());

    ChannelRack refreshed (ui.context);
    refreshed.setSize (900, 340);
    drag (refreshed, line, line.translated (-40, 0), alt);
    CHECK (drums.getLengthTicks() == bar - kStepTicks * 2);
}

TEST_CASE ("Pulling a long pattern shorter keeps the line out of the channel names", "[ui][rack]")
{
    UiFixture ui;
    Pattern drums = ui.project->getPatterns().front();
    drums.setLengthTicks (kPpq * 4 * 8, nullptr);
    ChannelRack rack (ui.context);
    rack.setSize (900, 340);
    rack.setVisible (true);
    juce::MouseWheelDetails wheel{};
    wheel.deltaX = -20.0f;
    rack.mouseWheelMove (makeEvent (rack, {400.0f, 100.0f}, {400.0f, 100.0f}, {}), wheel);

    juce::Component* line = nullptr;
    for (juce::Component* child : rack.getChildren())
    {
        line = child->getWidth() == 11 && child->isVisible() ? child : line;
    }
    REQUIRE (line != nullptr);
    const int grabbedAt = line->getBounds().getCentreX();
    REQUIRE (grabbedAt > 800);
    const auto pullTo = [&rack, line] (int x)
    {
        const juce::Point<float> position = line->getLocalPoint (&rack, juce::Point<int> (x, 100)).toFloat();
        line->mouseDrag (makeEvent (*line, position, position.translated (1.0f, 0.0f), kLeft));
    };
    const juce::Point<float> middle = line->getLocalBounds().getCentre().toFloat();
    line->mouseDown (makeEvent (*line, middle, middle, kLeft));
    pullTo (grabbedAt - 1);
    const juce::int64 before = drums.getLengthTicks();
    rack.scrollWhilePulling();
    CHECK (drums.getLengthTicks() == before);

    pullTo (100);
    CHECK (line->getBounds().getCentreX() >= 218);
    for (int i = 0; i < 1000; ++i)
    {
        rack.scrollWhilePulling();
        REQUIRE (line->getBounds().getCentreX() >= 218);
    }
    CHECK (drums.getLengthTicks() == kPpq);
    line->mouseUp (makeEvent (*line, middle, middle, kLeft));
}

TEST_CASE ("The timeline of the channel rack ends with the pattern", "[ui][rack]")
{
    SyntraLookAndFeel lookAndFeel;
    UiFixture ui;
    Pattern drums = ui.project->getPatterns().front();
    const auto findEnd = [&]
    {
        ChannelRack rack (ui.context);
        rack.setLookAndFeel (&lookAndFeel);
        rack.setSize (900, 340);
        const juce::Image image = rack.createComponentSnapshot (rack.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        const juce::Colour header = lookAndFeel.findColour (themePanelHeader);
        int end = 218;
        for (int x = 218; x < image.getWidth(); ++x)
        {
            end = image.getPixelAt (x, 31) == header ? x + 1 : end;
        }
        rack.setLookAndFeel (nullptr);
        return end;
    };
    CHECK (std::abs (findEnd() - (218 + 304)) <= 1);
    drums.setLengthTicks (kPpq * 6, nullptr);
    CHECK (std::abs (findEnd() - (218 + 456)) <= 1);
}

TEST_CASE ("Every pattern has its own channels", "[ui][rack][patterns]")
{
    registerInstrumentBuiltins();
    UiFixture ui;
    const std::vector<Pattern> patterns = ui.project->getPatterns();
    const std::vector<Channel> channels = ui.project->getChannels();
    const Pattern drums = patterns[0];
    const Pattern bass = patterns[1];
    const auto count = [&ui] (const Pattern& pattern) { return getPatternChannels (*ui.project, pattern).size(); };
    REQUIRE (count (drums) == 4);
    REQUIRE (count (bass) == 1);

    SECTION ("a new instrument only joins the open pattern")
    {
        addAssetChannel (ui.context, {Asset::Kind::Sound, "/missing/Snare.wav", "Snare"}, ui.context.beginEdit ("Add"));
        CHECK (count (drums) == 5);
        CHECK (count (bass) == 1);
    }
    SECTION ("opening a pattern selects one of its channels")
    {
        ui.context.selectPattern (bass.getId());
        CHECK (ui.context.getSelectedChannel() == channels[4]);
    }
    SECTION ("removing keeps the channel in other patterns and deletes it with the last one")
    {
        const juce::String kick = channels[0].getId();
        addToPattern (bass, kick, nullptr);
        removeChannelFromPattern (ui.context, kick);
        CHECK_FALSE (isInPattern (drums, kick));
        CHECK (ui.project->findChannel (kick).isValid());
        CHECK (ui.project->getUndoManager().undo());
        CHECK (countNotes (drums, channels[0]) > 0);

        removeChannelFromPattern (ui.context, channels[1].getId());
        CHECK_FALSE (ui.project->findChannel (channels[1].getId()).isValid());
    }
    SECTION ("channels keep their order among the shown ones")
    {
        addToPattern (bass, channels[0].getId(), nullptr);
        addToPattern (bass, channels[7].getId(), nullptr);
        placeChannel (*ui.project, bass, channels[7], 0, nullptr);
        std::vector<Channel> shown = getPatternChannels (*ui.project, bass);
        CHECK (shown.front() == channels[7]);
        placeChannel (*ui.project, bass, channels[7], 3, nullptr);
        shown = getPatternChannels (*ui.project, bass);
        CHECK (shown.back() == channels[7]);
        CHECK (shown.front() == channels[0]);
    }
}

TEST_CASE ("Instruments can be dropped on the pattern list without opening the pattern", "[ui][playlist][patterns]")
{
    registerInstrumentBuiltins();
    UiFixture ui;
    PlaylistView playlist (ui.context);
    playlist.setSize (760, 460);
    playlist.setVisible (true);
    juce::Component* picker = playlist.getComponentAt (60, 60);
    juce::DragAndDropTarget* target = dynamic_cast<juce::DragAndDropTarget*> (picker);
    REQUIRE (target != nullptr);

    const std::vector<Pattern> patterns = ui.project->getPatterns();
    const Channel kick = ui.project->getChannels().front();
    const Asset channel{Asset::Kind::Channel, kick.getId(), kick.getName()};
    const Asset sound{Asset::Kind::Sound, "/missing/Snare.wav", "Snare"};
    CHECK (target->isInterestedInDragSource ({channel.toDescription(), picker, {}}));
    CHECK_FALSE (target->isInterestedInDragSource ({Asset{Asset::Kind::Effect, "x", "x"}.toDescription(), picker, {}}));

    target->itemDropped ({channel.toDescription(), picker, {30, 60}});
    CHECK_FALSE (isInPattern (patterns[1], kick.getId()));
    const std::vector<Channel> bassChannels = getPatternChannels (*ui.project, patterns[1]);
    const std::vector<Channel>::const_iterator copy = std::find_if (bassChannels.begin(), bassChannels.end(), [&kick] (const Channel& other)
                                                                    { return other.getName() == kick.getName(); });
    REQUIRE (copy != bassChannels.end());
    CHECK (countNotes (patterns[0], kick) > 0);
    CHECK (countNotes (patterns[1], *copy) == countNotes (patterns[0], kick));
    CHECK (ui.context.getSelectedPattern() == patterns[0]);

    target->itemDropped ({sound.toDescription(), picker, {30, 60}});
    CHECK (getPatternChannels (*ui.project, patterns[1]).size() == 3);
    CHECK (getPatternChannels (*ui.project, patterns[0]).size() == 4);

    target->itemDropped ({sound.toDescription(), picker, {30, 400}});
    REQUIRE (ui.project->getPatterns().size() == patterns.size() + 1);
    CHECK (ui.context.getSelectedPattern() == ui.project->getPatterns().back());
    CHECK (getPatternChannels (*ui.project, ui.context.getSelectedPattern()).size() == 1);
}

TEST_CASE ("Copying a channel brings its notes along", "[ui][rack][patterns]")
{
    registerInstrumentBuiltins();
    UiFixture ui;
    const std::vector<Pattern> patterns = ui.project->getPatterns();
    const Pattern drums = patterns[0];
    const Channel kick = ui.project->getChannels().front();
    const size_t numNotes = countNotes (drums, kick);
    REQUIRE (numNotes > 0);
    const Asset asset{Asset::Kind::Channel, kick.getId(), kick.getName()};

    SECTION ("a duplicate in the same pattern has its own copy")
    {
        const Channel clone = cloneChannel (*ui.project, kick, nullptr);
        copyToPattern (drums, kick.getId(), drums, clone.getId(), nullptr);
        CHECK (countNotes (drums, clone) == numNotes);
        Pattern pattern = drums;
        pattern.getNoteList (clone.getId(), false, nullptr).clear (nullptr);
        CHECK (countNotes (drums, kick) == numNotes);
    }
    SECTION ("a new pattern gets the notes and the length")
    {
        Pattern source = drums;
        source.setLengthTicks (kPpq * 16, nullptr);
        const Pattern created = addAssetPattern (ui.context, asset, ui.context.beginEdit ("Add"));
        const std::vector<Channel> copies = getPatternChannels (*ui.project, created);
        REQUIRE (copies.size() == 1);
        CHECK (copies.front() != kick);
        CHECK (countNotes (created, copies.front()) == numNotes);
        CHECK (created.getLengthTicks() == kPpq * 16);
        CHECK (ui.project->getUndoManager().undo());
        CHECK (ui.project->getPatterns().size() == patterns.size());
    }
    SECTION ("another pattern gets its own channel that survives the original")
    {
        Channel copy = addAssetToPattern (ui.context, asset, patterns[1], ui.context.beginEdit ("Add"));
        CHECK (copy != kick);
        CHECK (countNotes (patterns[1], copy) == numNotes);
        copy.setVolume (0.1f, nullptr);
        CHECK (kick.getVolume() != copy.getVolume());
        deleteChannel (ui.context, kick.getId());
        CHECK (ui.project->findChannel (copy.getId()).isValid());
        CHECK (countNotes (patterns[1], copy) == numNotes);
    }
    SECTION ("a shared channel stays the same until it is made unique")
    {
        Asset shared = asset;
        shared.sharesChannel = true;
        CHECK (addAssetToPattern (ui.context, shared, patterns[1], nullptr) == kick);
        CHECK (isInPattern (patterns[1], kick.getId()));

        const size_t numChannels = ui.project->getChannels().size();
        makeChannelUnique (ui.context, kick.getId());
        const Channel own = ui.context.getSelectedChannel();
        CHECK (own != kick);
        CHECK_FALSE (isInPattern (drums, kick.getId()));
        CHECK (countNotes (drums, own) == numNotes);
        CHECK (countNotes (patterns[1], kick) == numNotes);
        makeChannelUnique (ui.context, own.getId());
        CHECK (ui.project->getChannels().size() == numChannels + 1);
        CHECK (ui.project->getUndoManager().undo());
        CHECK (isInPattern (drums, kick.getId()));
        CHECK (ui.project->getChannels().size() == numChannels);
    }
    SECTION ("notes that are already there stay")
    {
        Pattern target = patterns[1];
        target.getNoteList (kick.getId(), true, nullptr).addNote (0, kStepTicks, 48, 0.5f, nullptr);
        addAssetToPattern (ui.context, asset, target, nullptr);
        CHECK (countNotes (target, kick) == 1);
        CHECK (target.getNoteList (kick.getId(), false, nullptr).getNotes().front().getKey() == 48);
    }
}

TEST_CASE ("Sounds dropped between two channels are inserted there", "[ui][rack]")
{
    registerInstrumentBuiltins();
    UiFixture ui;
    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    const Asset asset{Asset::Kind::Sound, "/missing/Snare.wav", "Snare"};
    const std::vector<Channel> before = ui.project->getChannels();

    rack.itemDropped ({asset.toDescription(), &rack, {100, 48 + 26 * 2 + 3}});
    CHECK (ui.project->getChannels().size() == before.size() + 1);
    CHECK (ui.project->getChannels()[2].getName() == "Snare");
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getChannels().size() == before.size());

    rack.itemDropped ({asset.toDescription(), &rack, {100, 50}});
    CHECK (ui.project->getChannels().front().getName() == "Snare");
    ChannelRack refreshed (ui.context);
    refreshed.setSize (670, 340);
    refreshed.itemDropped ({asset.toDescription(), &refreshed, {100, 300}});
    CHECK (ui.project->getChannels().back().getName() == "Snare");
}

TEST_CASE ("The view follows the playhead within the scroll limits", "[ui][follow]")
{
    TimeGrid grid;
    grid.pixelsPerTick = 0.1;
    const float width = 100.0f;
    const double end = 5000.0;

    CHECK_FALSE (grid.follow (FollowMode::Centre, 300.0, width, end));
    CHECK (grid.follow (FollowMode::Centre, 1500.0, width, end));
    CHECK (juce::approximatelyEqual (grid.scrollTick, 1000.0));
    CHECK (grid.follow (FollowMode::Centre, 4900.0, width, end));
    CHECK (juce::approximatelyEqual (grid.scrollTick, 4000.0));

    grid.scrollTick = 0.0;
    CHECK_FALSE (grid.follow (FollowMode::Page, 900.0, width, end));
    CHECK (grid.follow (FollowMode::Page, 960.0, width, end));
    CHECK (grid.scrollTick > 900.0);

    grid.scrollTick = 0.0;
    CHECK_FALSE (grid.follow (FollowMode::Edge, 840.0, width, end));
    CHECK (grid.follow (FollowMode::Edge, 900.0, width, end));
    CHECK (juce::approximatelyEqual (grid.scrollTick, 50.0));
    CHECK_FALSE (grid.follow (FollowMode::Off, 4000.0, width, end));

    grid.scrollTick = 0.0;
    CHECK_FALSE (grid.follow (FollowMode::Start, 140.0, width, end));
    CHECK (grid.follow (FollowMode::Start, 1150.0, width, end));
    CHECK (juce::approximatelyEqual (grid.scrollTick, 1000.0));
}

TEST_CASE ("Starting playback ends the pause after scrolling by hand", "[ui][follow]")
{
    UiFixture ui;
    FollowPause pause (ui.context);
    CHECK_FALSE (pause.isActive());
    pause.begin();
    CHECK (pause.isActive());
    ui.context.togglePlay();
    CHECK_FALSE (pause.isActive());
    pause.begin();
    CHECK (pause.isActive());
    CHECK (ui.context.restart());
    CHECK_FALSE (pause.isActive());
    pause.begin();
    pause.end();
    CHECK_FALSE (pause.isActive());
}

TEST_CASE ("Shift makes value changes much finer", "[ui][controls]")
{
    UiFixture ui;
    const juce::ModifierKeys shift (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    ValueBox tempo (ui.context, "Tempo", {10.0, 999.0}, 0.1, 130.0, 1.0);
    tempo.setSize (62, 28);
    drag (tempo, {30, 20}, {30, -20});
    CHECK (std::abs (tempo.getValue() - 134.0) < 0.01);
    tempo.setValue (130.4, juce::dontSendNotification);
    drag (tempo, {30, 20}, {30, -20}, shift);
    CHECK (std::abs (tempo.getValue() - 130.8) < 0.01);
    tempo.setValue (130.4, juce::dontSendNotification);
    drag (tempo, {30, 20}, {30, -20}, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier));
    CHECK (std::abs (tempo.getValue() - 134.0) < 0.01);

    ParameterSlider fader (ui.context, "Volume", juce::Slider::LinearVertical, {0.0, 1.0}, 0.8);
    fader.setSize (24, 220);
    click (fader, {12, 200}, shift);
    CHECK (std::abs (fader.getValue() - 0.8) < 0.01);
    click (fader, {12, 200});
    CHECK (fader.getValue() < 0.2);
}

TEST_CASE ("Endless dragging counts every movement once", "[ui][controls]")
{
    const juce::Rectangle<float> screen (0.0f, 0.0f, 1200.0f, 900.0f);
    EndlessDrag drag;
    juce::Point<float> cursor (400.0f, 160.0f);
    drag.start (cursor);

    std::optional<juce::Point<float>> requested;
    int delay = 0;
    int numMoves = 0;
    float total = 0.0f;
    for (int i = 0; i < 300; ++i)
    {
        cursor.y -= 12.0f;
        total += drag.move (cursor, screen,
                            [&] (juce::Point<float> position)
                            {
                                requested = position;
                                delay = 5;
                                ++numMoves;
                            })
                     .y;
        if (requested.has_value() && --delay == 0)
        {
            cursor = *requested;
            requested.reset();
        }
    }
    CHECK (numMoves > 3);
    CHECK (std::abs (total + 3600.0f) < 0.5f);
}

TEST_CASE ("Knobs and faders scroll, snap and slow down", "[ui][controls]")
{
    UiFixture ui;
    const juce::ModifierKeys none;
    const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
    const juce::ModifierKeys control (juce::ModifierKeys::commandModifier);
    const juce::Point<float> centre (12.0f, 12.0f);
    juce::MouseWheelDetails up{0.0f, 0.2f, false, false, false};
    juce::MouseWheelDetails down{0.0f, -0.2f, false, false, false};

    Knob knob (ui.context, "Pan", {-1.0, 1.0}, 0.0);
    knob.setSize (24, 24);
    knob.setValue (0.43, juce::dontSendNotification);
    knob.mouseWheelMove (makeEvent (knob, centre, centre, none), up);
    CHECK (std::abs (knob.getValue() - 0.43) < 0.0001);

    hover (knob);
    knob.mouseWheelMove (makeEvent (knob, centre, centre, none), up);
    CHECK (std::abs (knob.getValue() - 0.47) < 0.0001);
    knob.mouseWheelMove (makeEvent (knob, centre, centre, shift), down);
    CHECK (std::abs (knob.getValue() - 0.466) < 0.0001);
    knob.mouseWheelMove (makeEvent (knob, centre, centre, control), up);
    CHECK (std::abs (knob.getValue() - 0.5) < 0.0001);
    knob.mouseWheelMove (makeEvent (knob, centre, centre, control), up);
    CHECK (std::abs (knob.getValue() - 0.6) < 0.0001);
    knob.setValue (0.01, juce::dontSendNotification);
    knob.mouseWheelMove (makeEvent (knob, centre, centre, none), down);
    CHECK (std::abs (knob.getValue()) < 0.0001);
    knob.mouseWheelMove (makeEvent (knob, centre, centre, none), down);
    CHECK (std::abs (knob.getValue() + 0.04) < 0.0001);

    ui.context.scrolling.knobs = false;
    knob.mouseWheelMove (makeEvent (knob, centre, centre, none), up);
    CHECK (std::abs (knob.getValue() + 0.04) < 0.0001);

    const juce::ModifierKeys dragControl (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
    drag (knob, {12, 12}, {12, -20}, dragControl);
    CHECK (std::abs (knob.getValue() * 10.0 - std::round (knob.getValue() * 10.0)) < 0.0001);
    CHECK (knob.getValue() > 0.05);

    ParameterSlider fader (ui.context, "Volume", juce::Slider::LinearVertical, {0.0, 1.0}, 0.8);
    fader.setSize (24, 220);
    hover (fader);
    fader.mouseWheelMove (makeEvent (fader, centre, centre, none), up);
    CHECK (std::abs (fader.getValue() - 0.82) < 0.0001);
    ui.context.scrolling.sliders = false;
    fader.mouseWheelMove (makeEvent (fader, centre, centre, none), up);
    CHECK (std::abs (fader.getValue() - 0.82) < 0.0001);
    fader.setValue (0.8, juce::dontSendNotification);
    const juce::Point<int> thumb (12, juce::roundToInt (fader.getPositionOfValue (0.8)));
    drag (fader, thumb, thumb.translated (0, 57), dragControl);
    CHECK (fader.getValue() < 0.7);
    CHECK (std::abs (fader.getValue() * 20.0 - std::round (fader.getValue() * 20.0)) < 0.0001);
}

TEST_CASE ("The tempo can be dragged, scrolled and typed", "[ui][controls]")
{
    UiFixture ui;
    ValueBox tempo (ui.context, "Tempo", {10.0, 999.0}, 0.1, 130.0, 1.0);
    tempo.setNumDecimalPlacesToDisplay (1);
    tempo.setSize (62, 28);
    tempo.setDirectEntry (true);

    tempo.setValue (12.0, juce::dontSendNotification);
    const juce::Point<float> start (30.0f, 10.0f);
    tempo.mouseDown (makeEvent (tempo, start, start, kLeft));
    tempo.mouseDrag (makeEvent (tempo, start.translated (0.0f, 500.0f), start, kLeft));
    CHECK (std::abs (tempo.getValue() - 10.0) < 0.01);
    tempo.mouseDrag (makeEvent (tempo, start.translated (0.0f, 480.0f), start, kLeft));
    tempo.mouseUp (makeEvent (tempo, start.translated (0.0f, 480.0f), start, kLeft));
    CHECK (std::abs (tempo.getValue() - 12.0) < 0.01);

    const juce::ModifierKeys none;
    juce::MouseWheelDetails wheel{0.0f, 0.2f, false, false, false};
    hover (tempo);
    tempo.setValue (130.4, juce::dontSendNotification);
    tempo.mouseWheelMove (makeEvent (tempo, start, start, none), wheel);
    CHECK (std::abs (tempo.getValue() - 131.0) < 0.01);
    tempo.mouseWheelMove (makeEvent (tempo, start, start, none), wheel);
    CHECK (std::abs (tempo.getValue() - 132.0) < 0.01);
    wheel.deltaY = -0.2f;
    tempo.setValue (130.4, juce::dontSendNotification);
    tempo.mouseWheelMove (makeEvent (tempo, start, start, none), wheel);
    CHECK (std::abs (tempo.getValue() - 130.0) < 0.01);

    for (const std::pair<const char*, double>& entry :
         {std::pair<const char*, double> ("95,5", 95.5), {"5000", 999.0}, {"", 999.0}, {".", 999.0}, {"1", 10.0}})
    {
        tempo.mouseDoubleClick (makeEvent (tempo, start, start, kLeft));
        REQUIRE (tempo.isTyping());
        juce::TextEditor* editor = dynamic_cast<juce::TextEditor*> (tempo.getChildComponent (tempo.getNumChildComponents() - 1));
        REQUIRE (editor != nullptr);
        editor->setText (entry.first);
        editor->onReturnKey();
        CHECK_FALSE (tempo.isTyping());
        CHECK (std::abs (tempo.getValue() - entry.second) < 0.01);
    }
}

TEST_CASE ("Every panel has a button that maximizes it and brings it back", "[ui][workspace]")
{
    UiFixture ui;
    Workspace workspace (ui.context);
    for (const PanelId id : {PanelId::Browser, PanelId::ChannelRack, PanelId::PianoRoll, PanelId::Mixer, PanelId::Playlist})
    {
        workspace.addPanel (id, "Panel", Icon::Mixer, std::make_unique<juce::Component>());
    }
    workspace.setSize (1200, 700);
    workspace.restoreLayout();
    const auto findButton = [&workspace] (PanelId id, const juce::String& tooltip) -> juce::Button*
    {
        for (juce::Component* child : workspace.getContent (id)->getParentComponent()->getChildren())
        {
            juce::Button* button = dynamic_cast<juce::Button*> (child);
            if (button != nullptr && button->getTooltip() == tooltip)
                return button;
        }
        return nullptr;
    };

    const bool floats = GENERATE (false, true);
    for (const PanelId id : {PanelId::Browser, PanelId::ChannelRack, PanelId::PianoRoll, PanelId::Mixer, PanelId::Playlist})
    {
        const juce::Component* panel = workspace.getContent (id)->getParentComponent();
        if (workspace.isPanelFloating (id) != floats)
        {
            workspace.toggleFloating (id);
        }
        const juce::Rectangle<int> before = panel->getBounds();
        juce::Button* maximise = findButton (id, "Maximize");
        REQUIRE (maximise != nullptr);
        maximise->onClick();
        CHECK (workspace.isPanelFullscreen (id));
        CHECK (panel->getBounds() == workspace.getLocalBounds());
        juce::Button* restore = findButton (id, "Restore size");
        REQUIRE (restore == maximise);
        restore->onClick();
        CHECK_FALSE (workspace.isPanelFullscreen (id));
        CHECK (workspace.isPanelFloating (id) == floats);
        CHECK (panel->getBounds() == before);
    }
}

TEST_CASE ("Fullscreen is temporary and gives way to other panels", "[ui][workspace]")
{
    UiFixture ui;
    Workspace workspace (ui.context);
    for (const PanelId id : {PanelId::Browser, PanelId::ChannelRack, PanelId::PianoRoll, PanelId::Mixer, PanelId::Playlist})
    {
        workspace.addPanel (id, "Panel", Icon::Mixer, std::make_unique<juce::Component>());
    }
    workspace.setSize (1200, 700);
    workspace.restoreLayout();
    const juce::Component* mixer = workspace.getContent (PanelId::Mixer)->getParentComponent();
    const juce::Rectangle<int> docked = mixer->getBounds();

    workspace.toggleFullscreen (PanelId::Mixer);
    CHECK (mixer->getBounds() == workspace.getLocalBounds());
    const juce::Component* playlist = workspace.getContent (PanelId::Playlist)->getParentComponent();
    CHECK (workspace.getIndexOfChildComponent (mixer) > workspace.getIndexOfChildComponent (playlist));
    workspace.toggleFullscreen (PanelId::Mixer);
    CHECK (mixer->getBounds() == docked);

    workspace.toggleFullscreen (PanelId::Mixer);
    workspace.togglePanel (PanelId::PianoRoll);
    CHECK (workspace.isPanelOpen (PanelId::PianoRoll));
    CHECK (mixer->getBounds() == docked);

    workspace.toggleFullscreen (PanelId::Mixer);
    workspace.toggleFloating (PanelId::Mixer);
    CHECK (workspace.isPanelFloating (PanelId::Mixer));
    CHECK_FALSE (workspace.isPanelFullscreen (PanelId::Mixer));
    workspace.toggleAlwaysOnTop (PanelId::Mixer);
    CHECK (mixer->isAlwaysOnTop());
    workspace.toggleFloating (PanelId::Mixer);
    CHECK (mixer->getBounds() == docked);
    CHECK_FALSE (mixer->isAlwaysOnTop());
}

TEST_CASE ("Ctrl+click selects several clips and an empty spot clears the selection", "[ui][playlist]")
{
    UiFixture ui;
    PlaylistView playlist (ui.context);
    playlist.setSize (760, 460);
    const juce::ModifierKeys ctrl (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier |
                                   juce::ModifierKeys::commandModifier);
    const juce::KeyPress deleteKey (juce::KeyPress::deleteKey);
    const int y = 36 + 22 + 48 * 5 + 24;
    const size_t before = ui.project->getClips().size();
    const std::array<juce::Point<int>, 3> spots{juce::Point<int> (264, y), juce::Point<int> (360, y), juce::Point<int> (456, y)};
    for (const juce::Point<int> spot : spots)
    {
        click (playlist, spot);
    }
    REQUIRE (ui.project->getClips().size() == before + 3);
    const std::vector<Clip> clips = ui.project->getClips();
    const Clip first = clips[before];
    const Clip second = clips[before + 1];
    const Clip third = clips[before + 2];
    const juce::int64 bar = kPpq * 4;
    juce::Component* canvas = playlist.getComponentAt (spots[0]);

    click (playlist, spots[0], ctrl);
    const juce::int64 firstStart = first.getStart();
    const juce::int64 secondStart = second.getStart();
    const juce::int64 thirdStart = third.getStart();
    drag (playlist, spots[2], spots[2].translated (48, 48));
    CHECK (first.getStart() == firstStart + bar);
    CHECK (first.getTrack() == 6);
    CHECK (second.getStart() == secondStart);
    CHECK (third.getStart() == thirdStart + bar);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (first.getStart() == firstStart);

    SECTION ("a plain click leaves one clip selected")
    {
        click (playlist, spots[0]);
        CHECK (canvas->keyPressed (deleteKey));
        CHECK (ui.project->getClips().size() == before + 2);
        CHECK_FALSE (first.getTree().getParent().isValid());
    }
    SECTION ("Ctrl+click removes a clip from the selection")
    {
        click (playlist, spots[0], ctrl);
        CHECK (canvas->keyPressed (deleteKey));
        CHECK (ui.project->getClips().size() == before + 2);
        CHECK_FALSE (third.getTree().getParent().isValid());
    }
    SECTION ("Ctrl+click on an empty spot clears the selection")
    {
        click (playlist, spots[0].translated (48, 48), ctrl);
        CHECK_FALSE (canvas->keyPressed (deleteKey));
        CHECK (ui.project->getClips().size() == before + 3);
    }
}

TEST_CASE ("Ctrl+click selects several notes and an empty spot clears the selection", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->getChannels().back();
    const Pattern lead = ui.project->getPatterns().back();
    ui.context.selectPattern (lead.getId());
    ui.context.selectChannel (pad.getId());
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    const juce::ModifierKeys ctrl (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier |
                                   juce::ModifierKeys::commandModifier);
    const juce::KeyPress deleteKey (juce::KeyPress::deleteKey);
    const juce::Point<int> left (110, 200);
    const juce::Point<int> right (250, 200);
    click (roll, left);
    click (roll, right);
    juce::Component* canvas = roll.getComponentAt (left);
    REQUIRE (countNotes (lead, pad) == 2);
    click (roll, left, ctrl);

    SECTION ("both notes are selected")
    {
        CHECK (canvas->keyPressed (deleteKey));
        CHECK (countNotes (lead, pad) == 0);
    }
    SECTION ("a plain click leaves one note selected")
    {
        click (roll, left);
        CHECK (canvas->keyPressed (deleteKey));
        CHECK (countNotes (lead, pad) == 1);
    }
    SECTION ("Ctrl+click removes a note from the selection")
    {
        click (roll, left, ctrl);
        CHECK (canvas->keyPressed (deleteKey));
        CHECK (countNotes (lead, pad) == 1);
    }
    SECTION ("Ctrl+click on an empty spot clears the selection")
    {
        click (roll, {400, 120}, ctrl);
        CHECK (canvas->keyPressed (deleteKey));
        CHECK (countNotes (lead, pad) == 2);
    }
}

TEST_CASE ("Channels and patterns can be reordered", "[ui][reorder]")
{
    UiFixture ui;
    const std::vector<Channel> channels = ui.project->getChannels();
    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    drag (rack, {150, 61}, {3000, 48 + 26 * 3});
    CHECK (ui.project->getChannels()[2].getId() == channels[0].getId());
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getChannels()[0].getId() == channels[0].getId());

    const std::vector<Pattern> patterns = ui.project->getPatterns();
    PlaylistView playlist (ui.context);
    playlist.setSize (760, 460);
    drag (playlist, {60, 36 + 140}, {-900, 36 + 42});
    CHECK (ui.project->getPatterns()[1].getId() == patterns[3].getId());
    CHECK (ui.project->getPatterns()[3].getId() == patterns[2].getId());
}

TEST_CASE ("Arrow keys work in every panel", "[ui][shortcuts]")
{
    UiFixture ui;
    const juce::ModifierKeys none;
    const juce::ModifierKeys alt (juce::ModifierKeys::altModifier);
    const juce::ModifierKeys shift (juce::ModifierKeys::shiftModifier);
    const juce::ModifierKeys command (juce::ModifierKeys::commandModifier);
    const juce::Point<int> left (-1, 0);
    const juce::Point<int> right (1, 0);
    const juce::Point<int> up (0, -1);
    const juce::Point<int> down (0, 1);

    SECTION ("channel rack")
    {
        const std::vector<Channel> channels = ui.project->getChannels();
        ChannelRack rack (ui.context);
        rack.setSize (670, 340);
        rack.arrowPressed (down, none);
        CHECK (ui.context.getSelectedChannel().getId() == channels[1].getId());
        rack.arrowPressed (up, none);
        rack.arrowPressed (up, none);
        CHECK (ui.context.getSelectedChannel().getId() == channels[0].getId());
        rack.arrowPressed (down, alt);
        CHECK (ui.project->getChannels()[1].getId() == channels[0].getId());
        CHECK (ui.context.getSelectedChannel().getId() == channels[0].getId());
    }
    SECTION ("piano roll")
    {
        const Channel pad = ui.project->getChannels().back();
        ui.context.selectPattern (ui.project->getPatterns().back().getId());
        ui.context.selectChannel (pad.getId());
        PianoRoll roll (ui.context);
        roll.setSize (640, 460);
        click (roll, {150, 200});
        Pattern pattern = ui.context.getSelectedPattern();
        const Note note = pattern.getNoteList (pad.getId(), false, nullptr).getNotes().front();
        const juce::int64 start = note.getStart();
        const juce::int64 length = note.getLength();
        const int key = note.getKey();
        roll.arrowPressed (right, none);
        CHECK (note.getStart() == start + kStepTicks);
        roll.arrowPressed (left, alt);
        CHECK (note.getStart() == start + kStepTicks - 10);
        roll.arrowPressed (right, command);
        CHECK (note.getStart() == start + kStepTicks);
        roll.arrowPressed (left, alt);
        roll.arrowPressed (left, command);
        CHECK (note.getStart() == start);
        roll.arrowPressed (right, none);
        roll.arrowPressed (right, shift);
        CHECK (note.getLength() == length + kStepTicks);
        roll.arrowPressed (up, none);
        CHECK (note.getKey() == key + 1);
    }
    SECTION ("playlist")
    {
        PlaylistView playlist (ui.context);
        playlist.setSize (760, 460);
        playlist.arrowPressed (down, none);
        CHECK (ui.context.getSelectedPattern().getId() == ui.project->getPatterns()[1].getId());
        click (playlist, {300, 36 + 22 + 48 * 5 + 24});
        const Clip clip = ui.project->getClips().back();
        const juce::int64 start = clip.getStart();
        const juce::int64 length = clip.getLength();
        playlist.arrowPressed (right, none);
        playlist.arrowPressed (down, none);
        CHECK (clip.getStart() == start + kPpq * 4);
        CHECK (clip.getTrack() == 6);
        playlist.arrowPressed (left, shift);
        CHECK (clip.getLength() == length - kPpq * 4);
        const juce::int64 line = clip.getStart();
        playlist.arrowPressed (right, alt);
        CHECK (clip.getStart() == line + 10);
        playlist.arrowPressed (left, command);
        CHECK (clip.getStart() == line);
        playlist.arrowPressed (right, alt);
        playlist.arrowPressed (right, command);
        CHECK (clip.getStart() == line + kPpq * 4);
        playlist.arrowPressed (up, command);
        CHECK (clip.getStart() == line + kPpq * 4);
        CHECK (clip.getTrack() == 5);
    }
    SECTION ("mixer, through the main window")
    {
        MainComponent main (*ui.project, *ui.engine);
        main.showPanel ("mixer");
        CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
        CHECK (ui.context.getSelectedInsert() == 1);
    }
}

TEST_CASE ("Synth knobs and presets change the sound, can be undone and are stored in the project", "[ui][instrument]")
{
    registerInstrumentBuiltins();
    UiFixture ui;
    const Channel lead = ui.project->getChannels()[6];
    ui.context.selectChannel (lead.getId());
    InstrumentPanel panel (ui.context);
    panel.setSize (680, 480);
    BuiltinProcessor* synth = dynamic_cast<BuiltinProcessor*> (ui.engine->getChannelProcessor (lead.getId()));
    REQUIRE (synth != nullptr);
    juce::RangedAudioParameter* cutoff = synth->getParameterState().getParameter ("filter_cutoff");
    juce::Component* control = panel.findControl ("filter_cutoff");
    REQUIRE (control != nullptr);

    const float before = cutoff->getValue();
    const juce::String stored = lead.getProcessorState();
    const juce::Point<int> centre = control->getLocalBounds().withTrimmedBottom (16).getCentre();
    drag (*control, centre, centre.translated (0, -60));
    const float edited = cutoff->getValue();
    CHECK (edited > before);
    CHECK (lead.getProcessorState() != stored);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (std::abs (cutoff->getValue() - before) < 1.0e-4f);
    CHECK (ui.project->getUndoManager().redo());
    CHECK (std::abs (cutoff->getValue() - edited) < 1.0e-4f);

    panel.loadPreset (4);
    CHECK (synth->getParameterState().getRawParameterValue ("unison_voices")->load() == 7.0f);
    const std::unique_ptr<juce::AudioProcessor> copy = createProcessorForType (lead.getProcessorType());
    REQUIRE (restoreProcessorState (*copy, lead.getProcessorState()));
    CHECK (dynamic_cast<BuiltinProcessor*> (copy.get())->getParameterState().getRawParameterValue ("unison_voices")->load() == 7.0f);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (synth->getParameterState().getRawParameterValue ("unison_voices")->load() == 1.0f);
}

TEST_CASE ("A layout saved before the instrument panel existed still loads", "[ui][workspace]")
{
    juce::ValueTree state = DockLayout().createState();
    const std::function<void (juce::ValueTree)> strip = [&strip] (juce::ValueTree node)
    {
        if (node["panels"].toString() == "2 5")
        {
            node.setProperty ("panels", "2", nullptr);
        }
        for (const juce::ValueTree& child : node)
        {
            strip (child);
        }
    };
    strip (state);
    DockLayout layout;
    REQUIRE (layout.restore (state));
    const DockLayout::Arrangement arrangement = layout.arrange ({0, 0, 1000, 800}, [] (PanelId id) { return id == PanelId::Instrument; });
    REQUIRE (arrangement.stacks.size() == 1);
    CHECK (arrangement.stacks.front().active == PanelId::Instrument);
}

TEST_CASE ("The on-screen keyboard shows every note that is played on its channel", "[ui][instrument]")
{
    registerInstrumentBuiltins();
    UiFixture ui;
    const juce::String bass = ui.project->getChannels()[4].getId();
    const juce::String lead = ui.project->getChannels()[6].getId();
    ui.context.selectChannel (bass);
    InstrumentPanel panel (ui.context);
    panel.setSize (680, 480);

    ui.context.playNote (bass, 60, 0.8f, true);
    ui.context.playNote (lead, 64, 0.8f, true);
    CHECK (panel.isKeyShown (60));
    CHECK_FALSE (panel.isKeyShown (64));
    CHECK (ui.context.isNoteDown (bass, 60));

    ui.context.playNote (bass, 60, 0.0f, false);
    ui.context.playNote (lead, 64, 0.0f, false);
    CHECK_FALSE (panel.isKeyShown (60));
    CHECK_FALSE (ui.context.isNoteDown (bass, 60));
}

TEST_CASE ("Play uses the panel that was selected last", "[ui][workspace]")
{
    UiFixture ui;
    Workspace workspace (ui.context);
    for (const PanelId id : {PanelId::ChannelRack, PanelId::Playlist, PanelId::PianoRoll, PanelId::Mixer})
    {
        workspace.addPanel (id, "Panel", Icon::Mixer, std::make_unique<juce::Component>());
    }
    workspace.setSize (1600, 860);
    workspace.restoreLayout();
    const auto press = [&workspace] (PanelId id)
    {
        juce::Component& window = *workspace.getContent (id)->getParentComponent();
        window.mouseDown (makeEvent (window, {200.0f, 60.0f}, {200.0f, 60.0f}, juce::ModifierKeys::leftButtonModifier));
    };
    const auto mode = [&ui] { return ui.engine->getTransportState().mode; };

    press (PanelId::Playlist);
    CHECK (workspace.getActivePanel() == PanelId::Playlist);
    CHECK (mode() == PlayMode::Song);
    press (PanelId::Mixer);
    CHECK (mode() == PlayMode::Song);

    ui.context.togglePlay();
    CHECK (ui.engine->getTransportState().playing);
    press (PanelId::ChannelRack);
    CHECK (mode() == PlayMode::Song);
    ui.context.togglePlay();
    CHECK_FALSE (ui.engine->getTransportState().playing);
    CHECK (mode() == PlayMode::Pattern);

    ui.context.setPlayMode (PlayMode::Song);
    ui.context.togglePlay();
    CHECK (mode() == PlayMode::Song);
    ui.context.stop();

    ui.context.playsSelectedPanel = false;
    press (PanelId::PianoRoll);
    CHECK (workspace.getActivePanel() == PanelId::PianoRoll);
    CHECK (mode() == PlayMode::Song);
}

TEST_CASE ("The pattern can be shortened in the piano roll", "[ui][pianoroll]")
{
    UiFixture ui;
    const Pattern drums = ui.project->getPatterns().front();
    ui.context.selectPattern (drums.getId());
    ui.context.selectChannel (ui.project->getChannels().back().getId());
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    const juce::int64 bar = kPpq * 4;
    const int barWidth = 169;
    const juce::Point<int> end (62 + barWidth, 46);
    REQUIRE (drums.getLengthTicks() == bar);

    drag (roll, end, end.translated (barWidth / 4, 0));
    CHECK (drums.getLengthTicks() == bar + kPpq);
    CHECK (ui.project->getUndoManager().undo());
    drag (roll, end, end.translated (barWidth * 2, 0));
    CHECK (drums.getLengthTicks() == bar * 3);
    drag (roll, end.translated (barWidth * 2, 0), end.translated (barWidth, 60));
    CHECK (drums.getLengthTicks() == bar * 2);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (drums.getLengthTicks() == bar * 3);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (drums.getLengthTicks() == bar);
}

TEST_CASE ("A key dragged into the grid places its note", "[ui][pianoroll]")
{
    UiFixture ui;
    Pattern drums = ui.project->getPatterns().front();
    const Channel channel = ui.project->getChannels().back();
    ui.context.selectPattern (drums.getId());
    ui.context.selectChannel (channel.getId());
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    const auto getNotes = [&drums, &channel]
    {
        const NoteList list = drums.getNoteList (channel.getId(), false, nullptr);
        return list.isValid() ? list.getNotes() : std::vector<Note>();
    };
    REQUIRE (getNotes().empty());

    drag (roll, {10, 160}, {30, 160});
    CHECK (getNotes().empty());
    drag (roll, {10, 160}, {62 + 45, 190});
    REQUIRE (getNotes().size() == 1);
    CHECK (getNotes().front().getStart() == kPpq);
    const int key = getNotes().front().getKey();

    drag (roll, {10, 160}, {62 + 85, 120});
    REQUIRE (getNotes().size() == 2);
    CHECK (getNotes().back().getStart() == kPpq * 2);
    CHECK (getNotes().back().getKey() == key);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (getNotes().size() == 1);
}

TEST_CASE ("Moving a note out and back in one go keeps the pattern length", "[ui][pianoroll]")
{
    UiFixture ui;
    const Pattern drums = ui.project->getPatterns().front();
    ui.context.selectPattern (drums.getId());
    ui.context.selectChannel (ui.project->getChannels().back().getId());
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    roll.setVisible (true);
    const juce::int64 bar = kPpq * 4;
    const juce::Point<int> position (80, 200);
    juce::Component* canvas = roll.getComponentAt (position);
    const juce::Point<float> start = canvas->getLocalPoint (&roll, position).toFloat();

    canvas->mouseDown (makeEvent (*canvas, start, start, kLeft));
    canvas->mouseDrag (makeEvent (*canvas, start.translated (300.0f, 0.0f), start, kLeft));
    CHECK (drums.getLengthTicks() > bar);
    canvas->mouseDrag (makeEvent (*canvas, start.translated (20.0f, 0.0f), start, kLeft));
    canvas->mouseUp (makeEvent (*canvas, start.translated (20.0f, 0.0f), start, kLeft));
    CHECK (drums.getLengthTicks() == bar);
}

TEST_CASE ("Preferences are stored and broken values are ignored", "[ui][settings]")
{
    const juce::TemporaryFile temporary (".settings");
    juce::PropertiesFile file (temporary.getFile(), juce::PropertiesFile::Options());
    const Preferences defaults = Preferences::load (file);
    CHECK (defaults.playsSelectedPanel);
    CHECK (defaults.scalePercent == 100);
    CHECK (defaults.language == LanguageChoice::System);

    Preferences changed;
    changed.language = LanguageChoice::German;
    changed.followMode = FollowMode::Start;
    CHECK_FALSE (Preferences::load (file).notesFollowMode.has_value());
    changed.notesFollowMode = FollowMode::Page;
    changed.playsSelectedPanel = false;
    changed.asksBeforeDeleting = true;
    changed.scalePercent = 125;
    changed.store (file);
    const Preferences loaded = Preferences::load (file);
    CHECK (loaded.getLanguage() == Language::German);
    CHECK (loaded.followMode == FollowMode::Start);
    CHECK (loaded.notesFollowMode == FollowMode::Page);
    CHECK_FALSE (loaded.playsSelectedPanel);
    CHECK (loaded.asksBeforeDeleting);
    CHECK (loaded.scalePercent == 125);

    file.setValue ("interfaceScale", 9000);
    file.setValue ("followMode", 77);
    CHECK (Preferences::load (file).scalePercent == 200);
    CHECK (Preferences::load (file).followMode == FollowMode::Start);
}

static juce::Component* getOptions (const SettingsView& view, SettingsView::Page id)
{
    juce::Component* page = view.getPage (id);
    const juce::Viewport* scroller = dynamic_cast<juce::Viewport*> (page);
    return scroller != nullptr ? scroller->getViewedComponent() : page;
}

TEST_CASE ("The settings show one page at a time and report changes", "[ui][settings]")
{
    UiFixture ui;
    SettingsView view (ui.engine->getDeviceManager(), {});
    CHECK (view.getPage (SettingsView::Page::General)->isVisible());
    view.showPage (SettingsView::Page::Audio);
    CHECK_FALSE (view.getPage (SettingsView::Page::General)->isVisible());
    CHECK (view.getPage (SettingsView::Page::Audio)->isVisible());

    Preferences reported;
    view.onChanged = [&reported] (const Preferences& changed) { reported = changed; };
    for (juce::Component* child : getOptions (view, SettingsView::Page::General)->getChildren())
    {
        juce::ToggleButton* button = dynamic_cast<juce::ToggleButton*> (child);
        if (button != nullptr)
        {
            button->setToggleState (false, juce::dontSendNotification);
            button->onClick();
        }
    }
    CHECK_FALSE (reported.playsSelectedPanel);
}

TEST_CASE ("The settings pages show all their rows", "[ui][settings]")
{
    UiFixture ui;
    setLanguage (GENERATE (Language::English, Language::German));
    SettingsView view (ui.engine->getDeviceManager(), {});
    for (const SettingsView::Page id : {SettingsView::Page::General, SettingsView::Page::Recording})
    {
        view.showPage (id);
        const juce::Component* page = getOptions (view, id);
        for (const juce::Component* child : page->getChildren())
        {
            if (!child->isVisible())
                continue;

            CHECK (child->getBottom() <= page->getHeight());
        }
    }
    setLanguage (Language::English);
}

TEST_CASE ("A block of steps can be selected, pasted repeatedly and duplicated", "[ui][rack]")
{
    UiFixture ui;
    Pattern drums = ui.project->getPatterns().front();
    const Channel kick = ui.project->getChannels()[0];
    const Channel clap = ui.project->getChannels()[1];
    const juce::int64 bar = kPpq * 4;
    ChannelRack rack (ui.context);
    rack.setSize (900, 340);
    const size_t kicks = countNotes (drums, kick);
    const size_t claps = countNotes (drums, clap);
    REQUIRE (kicks > 0);
    REQUIRE (claps > 0);

    CHECK (rack.runCommand (EditCommand::Duplicate));
    CHECK (drums.getLengthTicks() == bar * 2);
    CHECK (countNotes (drums, kick) == kicks * 2);
    CHECK (countNotes (drums, clap) == claps * 2);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (drums.getLengthTicks() == bar);
    CHECK (countNotes (drums, kick) == kicks);

    ChannelRack selecting (ui.context);
    selecting.setSize (900, 340);
    const juce::ModifierKeys control (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
    drag (selecting, {226, 48}, {226 + 60, 48}, control);
    CHECK (countNotes (drums, kick) == kicks);
    CHECK (selecting.runCommand (EditCommand::Copy));
    CHECK (selecting.runCommand (EditCommand::Paste));
    CHECK (selecting.runCommand (EditCommand::Paste));
    CHECK (drums.getLengthTicks() == bar);

    const NoteList list = drums.getNoteList (kick.getId(), false, nullptr);
    std::set<juce::int64> starts;
    for (const Note& note : list.getNotes())
    {
        starts.insert (note.getStart());
    }
    CHECK (starts.size() == list.getNotes().size());
    CHECK (starts.count (0) == 1);
    CHECK (starts.count (kPpq) == 1);
    CHECK (starts.count (kPpq * 2) == 1);
    CHECK (countNotes (drums, clap) == claps);

    CHECK (selecting.runCommand (EditCommand::Delete));
    CHECK (countNotes (drums, kick) == starts.size() - 1);
}

TEST_CASE ("Ctrl+B repeats notes by a musical length", "[ui][pianoroll]")
{
    UiFixture ui;
    Pattern drums = ui.project->getPatterns().front();
    const Channel pad = ui.project->getChannels().back();
    const juce::int64 bar = kPpq * 4;
    NoteList list = drums.getNoteList (pad.getId(), true, nullptr);
    for (int beat = 0; beat < 4; ++beat)
    {
        list.addNote (beat * kPpq, kPpq / 4, 60 + beat, 0.5f, nullptr);
    }
    CHECK (findRepeatLength (list.getNotes(), kPpq / 4, kPpq, bar) == bar);
    CHECK (findRepeatLength ({list.getNotes().front()}, kPpq / 4, kPpq, bar) == kPpq / 4);

    ui.context.selectPattern (drums.getId());
    ui.context.selectChannel (pad.getId());
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    CHECK (roll.runCommand (EditCommand::Duplicate));
    CHECK (roll.runCommand (EditCommand::Duplicate));
    CHECK (countNotes (drums, pad) == 12);
    CHECK (drums.getLengthTicks() == bar * 3);
    const Note last = list.getNotes().back();
    CHECK (last.getStart() == bar * 2 + kPpq * 3);
    CHECK (last.getKey() == 63);
    CHECK (juce::approximatelyEqual (last.getVelocity(), 0.5f));

    CHECK (roll.runCommand (EditCommand::Copy));
    CHECK (roll.runCommand (EditCommand::Paste));
    CHECK (roll.runCommand (EditCommand::Paste));
    CHECK (countNotes (drums, pad) == 20);
    CHECK (drums.getLengthTicks() == bar * 5);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (countNotes (drums, pad) == 16);
}

TEST_CASE ("Clips can be copied, pasted and duplicated", "[ui][playlist]")
{
    UiFixture ui;
    for (const Clip& clip : ui.project->getClips())
    {
        ui.project->removeClip (clip.getId(), nullptr);
    }
    const Pattern drums = ui.project->getPatterns().front();
    Clip original = ui.project->addClip ("pattern", drums.getId(), 2, kPpq * 4, kPpq * 4, nullptr);
    original.setMuted (true, nullptr);
    PlaylistView playlist (ui.context);
    playlist.setSize (900, 460);

    CHECK (playlist.runCommand (EditCommand::Duplicate));
    CHECK (playlist.runCommand (EditCommand::Duplicate));
    std::vector<Clip> clips = ui.project->getClips();
    REQUIRE (clips.size() == 3);
    CHECK (clips[2].getStart() == kPpq * 12);
    CHECK (clips[2].getTrack() == 2);
    CHECK (clips[2].isMuted());
    CHECK (clips[2].getId() != clips[0].getId());

    CHECK (playlist.runCommand (EditCommand::Cut));
    CHECK (ui.project->getClips().size() == 2);
    CHECK (playlist.runCommand (EditCommand::Paste));
    CHECK (playlist.runCommand (EditCommand::Paste));
    clips = ui.project->getClips();
    REQUIRE (clips.size() == 4);
    CHECK (clips[2].getStart() == kPpq * 12);
    CHECK (clips[3].getStart() == kPpq * 16);
}

TEST_CASE ("Clips on a muted track are drawn in grey", "[ui][playlist]")
{
    UiFixture ui;
    PlaylistView playlist (ui.context);
    playlist.setSize (1200, 600);
    const auto measureColour = [&playlist]
    {
        const juce::Image image = playlist.createComponentSnapshot (playlist.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        float strongest = 0.0f;
        for (int x = 400; x < image.getWidth() - 20; ++x)
        {
            for (int y = 60; y < image.getHeight() - 20; ++y)
            {
                const juce::Colour pixel = image.getPixelAt (x, y);
                strongest = juce::jmax (strongest, pixel.getSaturation() * pixel.getBrightness());
            }
        }

        return strongest;
    };

    const float coloured = measureColour();
    for (Track track : ui.project->getTracks())
    {
        track.setMuted (true, nullptr);
    }
    CHECK (coloured > 0.4f);
    CHECK (measureColour() < 0.2f);
}

TEST_CASE ("Song and pattern have their own loop and the engine gets the one that plays", "[ui][loop]")
{
    UiFixture ui;
    const juce::int64 bar = kPpq * 4;
    const Pattern drums = ui.project->getPatterns().front();
    ui.context.selectPattern (drums.getId());
    const auto engineLoop = [&ui]
    {
        const TransportState state = ui.engine->getTransportState();
        return juce::Range<juce::int64> (state.loopStart, state.loopEnd);
    };

    ui.context.setPlayMode (PlayMode::Song);
    ui.context.setLoop (PlayMode::Song, {bar * 4, bar * 8});
    ui.context.setLoop (PlayMode::Pattern, {kPpq, kPpq * 9});
    CHECK (engineLoop() == juce::Range<juce::int64> (bar * 4, bar * 8));

    ui.context.setPlayMode (PlayMode::Pattern);
    CHECK (engineLoop() == juce::Range<juce::int64> (kPpq, bar));
    ui.context.selectPattern (ui.project->getPatterns().back().getId());
    CHECK (ui.context.getLoop (PlayMode::Pattern).isEmpty());
    ui.context.togglePlay();
    CHECK (engineLoop().isEmpty());
    ui.context.stop();

    ui.context.setPlayMode (PlayMode::Song);
    ui.context.setLoop (PlayMode::Song, {});
    CHECK (engineLoop().isEmpty());
}

TEST_CASE ("Loops are drawn, resized and removed in the top bars", "[ui][loop]")
{
    UiFixture ui;
    const juce::int64 bar = kPpq * 4;
    ui.context.selectPattern (ui.project->getPatterns().front().getId());
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    const juce::Point<int> ruler (62, 46);
    const auto loop = [&ui] { return ui.context.getLoop (PlayMode::Pattern); };

    drag (roll, ruler.translated (50, 0), ruler.translated (80, 0), kRight);
    CHECK (loop() == juce::Range<juce::int64> (kPpq, kPpq * 2));
    drag (roll, ruler.translated (84, 0), ruler.translated (126, 0));
    CHECK (loop() == juce::Range<juce::int64> (kPpq, kPpq * 3));
    drag (roll, ruler.translated (42, 0), ruler.translated (2, 0));
    CHECK (loop() == juce::Range<juce::int64> (0, kPpq * 3));
    click (roll, ruler.translated (70, 0), kRight);
    CHECK (loop().isEmpty());

    PlaylistView playlist (ui.context);
    playlist.setSize (900, 460);
    const juce::ModifierKeys control (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
    drag (playlist, {400, 54}, {480, 54}, control);
    const juce::Range<juce::int64> song = ui.context.getLoop (PlayMode::Song);
    CHECK_FALSE (song.isEmpty());
    CHECK (song.getStart() % bar == 0);
    CHECK (song.getEnd() % bar == 0);
}

TEST_CASE ("Resetting a settings page only changes that page", "[ui][settings]")
{
    UiFixture ui;
    Preferences changed;
    changed.language = LanguageChoice::German;
    changed.followMode = FollowMode::Off;
    changed.playsSelectedPanel = false;
    changed.scalePercent = 90;
    SettingsView view (ui.engine->getDeviceManager(), changed);
    Preferences reported;
    view.onChanged = [&reported] (const Preferences& preferences) { reported = preferences; };

    view.showPage (SettingsView::Page::Graphics);
    view.resetPage (SettingsView::Page::Graphics);
    CHECK (reported.scalePercent == 100);
    CHECK (reported.followMode == FollowMode::Off);
    CHECK (reported.language == LanguageChoice::German);
    CHECK (view.getPage (SettingsView::Page::Graphics)->isVisible());

    view.resetPage (SettingsView::Page::General);
    CHECK (reported.language == LanguageChoice::System);
    CHECK (reported.followMode == FollowMode::Centre);
    CHECK (reported.playsSelectedPanel);
    CHECK_FALSE (view.getPage (SettingsView::Page::General)->isVisible());
}

TEST_CASE ("The MCP section shows the address and token only while MCP is on", "[ui][settings]")
{
    UiFixture ui;
    McpAccess access{"http://127.0.0.1:47800/mcp", "0123456789abcdef", {}};
    SettingsView view (ui.engine->getDeviceManager(), {}, [&access] { return access; });
    Preferences reported;
    view.onChanged = [&reported] (const Preferences& preferences) { reported = preferences; };

    const auto countShown = [&view]
    {
        const juce::Array<juce::Component*>& children = getOptions (view, SettingsView::Page::General)->getChildren();
        return std::count_if (children.begin(), children.end(), [] (const juce::Component* child) { return child->isVisible(); });
    };
    const auto toggle = [&view] (bool on)
    {
        for (juce::Component* child : getOptions (view, SettingsView::Page::General)->getChildren())
        {
            juce::ToggleButton* button = dynamic_cast<juce::ToggleButton*> (child);
            if (button != nullptr && button->getButtonText() == "Enable MCP")
            {
                button->setToggleState (on, juce::dontSendNotification);
                button->onClick();
                return;
            }
        }
        FAIL ("No MCP switch");
    };
    const std::ptrdiff_t numOff = countShown();
    const int heightOff = getOptions (view, SettingsView::Page::General)->getHeight();

    toggle (true);
    CHECK (reported.runsMcp);
    CHECK (countShown() == numOff + 2);
    CHECK (getOptions (view, SettingsView::Page::General)->getHeight() > heightOff);
    toggle (false);
    CHECK_FALSE (reported.runsMcp);
    CHECK (countShown() == numOff);
    CHECK (getOptions (view, SettingsView::Page::General)->getHeight() == heightOff);

    access = {{}, {}, "Port in use"};
    toggle (true);
    CHECK (countShown() == numOff);
    view.resetPage (SettingsView::Page::General);
    CHECK_FALSE (reported.runsMcp);
}

TEST_CASE ("A MIDI keyboard lights up the keys of the selected channel", "[ui][midi]")
{
    UiFixture ui;
    const std::vector<Channel> channels = ui.project->getChannels();
    REQUIRE (channels.size() > 1);
    const juce::String first = channels[0].getId();
    const juce::String second = channels[1].getId();

    ui.context.selectChannel (second);
    CHECK (ui.project->getSelectedChannel().getId() == second);

    ui.context.handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOn (1, 64, 0.8f));
    ui.context.showKeyboardNotes();
    CHECK (ui.context.isNoteDown (second, 64));

    ui.context.selectChannel (first);
    ui.context.handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOff (1, 64));
    ui.context.showKeyboardNotes();
    CHECK_FALSE (ui.context.isNoteDown (second, 64));
    CHECK_FALSE (ui.context.isNoteDown (first, 64));
}

TEST_CASE ("Ctrl+click selects single steps in the channel rack", "[ui][rack]")
{
    UiFixture ui;
    ChannelRack rack (ui.context);
    rack.setSize (900, 340);
    Pattern drums = ui.project->getPatterns().front();
    const Channel kick = ui.project->getChannels()[0];
    const Channel hat = ui.project->getChannels()[2];
    const juce::ModifierKeys ctrl (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier |
                                   juce::ModifierKeys::commandModifier);
    const juce::Point<int> firstKick (218 + 9, 61);
    const juce::Point<int> firstHat (218 + 9, 61 + 52);
    const juce::Point<int> thirdHat = firstHat.translated (36, 0);
    const size_t kicks = countNotes (drums, kick);
    const size_t hats = countNotes (drums, hat);

    click (rack, firstKick, ctrl);
    click (rack, thirdHat, ctrl);
    SECTION ("deleting only touches the selected steps")
    {
        CHECK (rack.runCommand (EditCommand::Delete));
        CHECK (countNotes (drums, kick) == kicks - 1);
        CHECK (countNotes (drums, hat) == hats - 1);
        CHECK (ui.project->getUndoManager().undo());
        CHECK (countNotes (drums, kick) == kicks);
    }
    SECTION ("a second click removes a step from the selection")
    {
        click (rack, firstKick, ctrl);
        CHECK (rack.runCommand (EditCommand::Delete));
        CHECK (countNotes (drums, kick) == kicks);
        CHECK (countNotes (drums, hat) == hats - 1);
    }
    SECTION ("duplicating keeps steps that were not selected")
    {
        CHECK (rack.runCommand (EditCommand::Duplicate));
        CHECK (countNotes (drums, kick) == kicks);
        CHECK (countNotes (drums, hat) == hats);
        CHECK (rack.runCommand (EditCommand::Delete));
        CHECK (countNotes (drums, kick) == kicks - 1);
        CHECK (countNotes (drums, hat) == hats - 1);
    }
}

TEST_CASE ("A loop that fits the view is centred and does not scroll", "[ui][follow]")
{
    TimeGrid grid;
    grid.pixelsPerTick = 0.1;
    CHECK (grid.follow (FollowMode::Centre, 4000.0, 400.0f, 100000.0, {4000.0, 6000.0}));
    CHECK (juce::approximatelyEqual (grid.scrollTick, 3000.0));
    for (const double tick : {4100.0, 5000.0, 5999.0})
    {
        CHECK_FALSE (grid.follow (FollowMode::Centre, tick, 400.0f, 100000.0, {4000.0, 6000.0}));
    }

    CHECK (grid.follow (FollowMode::Centre, 19000.0, 400.0f, 100000.0, {4000.0, 20000.0}));
    CHECK (juce::approximatelyEqual (grid.scrollTick, 16200.0));
    CHECK_FALSE (grid.follow (FollowMode::Off, 5000.0, 400.0f, 100000.0, {4000.0, 6000.0}));
}

TEST_CASE ("Scales know their notes and are stored in the project", "[ui][scale]")
{
    UiFixture ui;
    CHECK_FALSE (ui.context.getScale().isActive());
    CHECK (ui.context.getScale().contains (61));

    const int minor = Scale::getTypeNames().indexOf (TRANS ("Minor"));
    ui.context.setScale ({minor, 9});
    const Scale scale = ui.context.getScale();
    CHECK (scale.isRoot (69));
    for (const int key : {69, 71, 72, 74, 76, 77, 79, 0})
    {
        CHECK (scale.contains (key));
    }
    for (const int key : {70, 73, 75, 78, 80})
    {
        CHECK_FALSE (scale.contains (key));
    }
}

TEST_CASE ("Every channel remembers its own scale", "[ui][scale]")
{
    UiFixture ui;
    const Channel violin = ui.project->addChannel ("Violin", "builtin:testtone", nullptr);
    const Channel bass = ui.project->addChannel ("Bass", "builtin:testtone", nullptr);
    Scale (0, 1).store (ui.project->getUiState());
    ChangeTracker changes (*ui.project);
    ui.context.selectChannel (violin.getId());
    CHECK (ui.context.getScale().isRoot (61));
    CHECK_FALSE (changes.hasChanges());

    ui.context.setScale ({0, 2});
    CHECK (changes.hasChanges());
    ui.context.selectChannel (bass.getId());
    CHECK (ui.context.getScale().isRoot (61));
    ui.context.setScale ({-1, 0});
    ui.context.selectChannel (violin.getId());
    CHECK (ui.context.getScale().isRoot (62));
    ui.context.selectChannel (bass.getId());
    CHECK_FALSE (ui.context.getScale().isActive());

    ui.context.selectChannel (cloneChannel (*ui.project, violin, nullptr).getId());
    CHECK (ui.context.getScale().isRoot (62));

    juce::String error;
    const std::unique_ptr<Project> loaded = Project::fromXmlString (ui.project->toXmlString(), error);
    REQUIRE (loaded != nullptr);
    CHECK (Scale::loadForChannel (loaded->getUiState(), violin.getId()).isRoot (62));
}

TEST_CASE ("Slide notes are drawn over notes and bend the sound", "[ui][pianoroll][slide]")
{
    registerCoreBuiltins();
    registerInstrumentBuiltins();
    UiFixture ui;
    Project project;
    project.setBpm (120.0, nullptr);
    const Channel channel = project.addChannel ("Synth", makeBuiltinProcessorType ("synth"), nullptr);
    Pattern pattern = project.addPattern ("Lead", nullptr);
    pattern.setLengthTicks (kPpq * 4, nullptr);
    project.setCurrentPattern (pattern.getId());
    pattern.getNoteList (channel.getId(), true, nullptr).addNote (0, kPpq * 4, 60, 0.8f, nullptr);
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (project.getState());
    UiContext context (project, *engine);
    PianoRoll roll (context);
    roll.setSize (640, 460);

    const juce::Point<int> onNote (8 + 62 + 42, 36 + 22 + (460 - 36 - 22 - 72 - 12) / 2);
    click (roll, onNote);
    REQUIRE (countNotes (pattern, channel) == 1);
    roll.toggleSlideMode();
    click (roll, onNote);
    REQUIRE (countNotes (pattern, channel) == 2);
    Note slide = pattern.getNoteList (channel.getId(), false, nullptr).getNotes()[1];
    CHECK (slide.isSlide());

    slide.setStart (kPpq, nullptr);
    slide.setLength (kPpq, nullptr);
    slide.setKey (72, nullptr);
    io::RenderOptions options;
    options.mode = PlayMode::Pattern;
    juce::AudioBuffer<float> audio;
    REQUIRE (io::renderToBuffer (project, options, audio).wasOk());
    const auto findPeriod = [&audio] (int start)
    {
        const float* data = audio.getReadPointer (0, start);
        int best = 0;
        double bestScore = -1.0;
        for (int lag = 60; lag < 260; ++lag)
        {
            double score = 0.0;
            for (int i = 0; i < 4800; ++i)
            {
                score += static_cast<double> (data[i] * data[i + lag]);
            }
            if (score > bestScore * 1.02)
            {
                bestScore = score;
                best = lag;
            }
        }
        return best;
    };
    CHECK (std::abs (findPeriod (12000) - 183) <= 3);
    CHECK (std::abs (findPeriod (60000) - 92) <= 3);
}

TEST_CASE ("Pause keeps the position and stop returns to the loop", "[ui][transport]")
{
    UiFixture ui;
    MainComponent main (*ui.project, *ui.engine);
    const juce::KeyPress space (juce::KeyPress::spaceKey);
    const juce::KeyPress ctrlSpace (juce::KeyPress::spaceKey, juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::commandModifier, 0);
    ui.engine->setPositionTicks (500);
    CHECK (main.keyPressed (space));
    CHECK (ui.engine->getTransportState().playing);
    CHECK (main.keyPressed (ctrlSpace));
    CHECK_FALSE (ui.engine->getTransportState().playing);
    CHECK (ui.engine->getTransportState().tick >= 500);

    Preferences swapped;
    swapped.spacePauses = true;
    main.setPreferences (swapped);
    ui.engine->setPositionTicks (700);
    CHECK (main.keyPressed (ctrlSpace));
    CHECK (main.keyPressed (space));
    CHECK_FALSE (ui.engine->getTransportState().playing);
    CHECK (ui.engine->getTransportState().tick >= 700);

    ui.context.setLoop (ui.engine->getTransportState().mode, {960, 1920});
    ui.context.rewind();
    CHECK (ui.engine->getTransportState().tick == 960);
}

TEST_CASE ("Recording does not loop and the pattern grows with the take", "[ui][recording]")
{
    UiFixture ui;
    const juce::int64 bar = kPpq * 4;
    Pattern drums = ui.project->getPatterns().front();
    const juce::String kick = ui.project->getChannels().front().getId();
    REQUIRE (drums.getLengthTicks() == bar);
    RecordingOptions options;
    options.countInBars = 0;
    ui.context.recording.setOptions (options);
    ui.context.setPlayMode (PlayMode::Pattern);
    ui.context.selectPattern (drums.getId());
    ui.context.toggleRecording();
    CHECK (ui.engine->getTransportState().loopEnd > bar * 1000);

    ui.context.togglePlay();
    ui.engine->setPositionTicks (bar - 10);
    ui.context.recording.update();
    CHECK (drums.getLengthTicks() == bar * 2);
    ui.engine->setPositionTicks (bar * 2 - 10);
    ui.context.recording.update();
    CHECK (drums.getLengthTicks() == bar * 3);

    SECTION ("the length fits the recorded notes")
    {
        ui.engine->setPositionTicks (bar + kPpq);
        ui.context.performNote (kick, 64, 0.8f, true);
        ui.engine->setPositionTicks (bar + kPpq * 2);
        ui.context.performNote (kick, 64, 0.0f, false);
        ui.context.togglePlay();
        juce::Thread::sleep (300);
        ui.context.recording.update();
        CHECK (drums.getLengthTicks() == bar * 2);
        CHECK (ui.project->getUndoManager().undo());
        CHECK (drums.getLengthTicks() == bar);
    }
    SECTION ("an empty take leaves the pattern as it was")
    {
        ui.context.togglePlay();
        juce::Thread::sleep (300);
        ui.context.recording.update();
        CHECK (drums.getLengthTicks() == bar);
    }
    SECTION ("a length chosen while recording stays")
    {
        drums.setLengthTicks (bar * 5, nullptr);
        ui.context.togglePlay();
        juce::Thread::sleep (300);
        ui.context.recording.update();
        CHECK (drums.getLengthTicks() == bar * 5);
    }

    ui.context.toggleRecording();
    CHECK (ui.engine->getTransportState().loopEnd == 0);
}

TEST_CASE ("Recording stops at the end of a loop section", "[ui][recording]")
{
    UiFixture ui;
    Pattern pattern = ui.project->getPatterns().front();
    const juce::int64 length = pattern.getLengthTicks();
    const juce::String kick = ui.project->getChannels().front().getId();
    RecordingOptions options;
    options.countInBars = 0;
    ui.context.recording.setOptions (options);
    ui.context.setPlayMode (PlayMode::Pattern);
    ui.context.selectPattern (pattern.getId());
    ui.context.setLoop (PlayMode::Pattern, {kPpq * 2, length});
    ui.context.toggleRecording();
    ui.context.togglePlay();
    CHECK (ui.engine->getTransportState().tick >= kPpq * 2);

    ui.engine->setPositionTicks (kPpq * 3);
    ui.context.recording.update();
    ui.context.performNote (kick, 64, 0.8f, true);
    ui.engine->setPositionTicks (length);
    ui.context.recording.update();
    const TransportState transport = ui.engine->getTransportState();
    CHECK_FALSE (transport.playing);
    CHECK (transport.tick == kPpq * 2);
    CHECK (ui.context.recording.isArmed());
    CHECK (pattern.getLengthTicks() == length);
    const Note held = pattern.getNoteList (kick, false, nullptr).getNotes().back();
    CHECK (held.getKey() == 64);
    CHECK (held.getStart() + held.getLength() >= length - 2);
    ui.context.toggleRecording();
}

TEST_CASE ("Playback returns to the start point and can be restarted", "[ui][transport]")
{
    UiFixture ui;
    MainComponent main (*ui.project, *ui.engine);
    main.setSize (1400, 900);
    UiContext& context = ui.context;
    const juce::int64 bar = kPpq * 4;
    const auto tick = [&ui] { return ui.engine->getTransportState().tick; };
    const juce::KeyPress restart ('r', juce::ModifierKeys::shiftModifier, 'R');
    context.setPlayMode (PlayMode::Song);
    CHECK_FALSE (main.keyPressed (restart));

    context.setStartPoint (PlayMode::Song, bar * 3);
    CHECK (context.getStartPoint (PlayMode::Pattern) == 0);
    context.togglePlay();
    ui.engine->setPositionTicks (bar * 6);
    context.togglePlay();
    CHECK (tick() == bar * 3);
    context.togglePause();
    ui.engine->setPositionTicks (bar * 6);
    context.togglePause();
    CHECK (tick() == bar * 3);
    CHECK_FALSE (ui.engine->getTransportState().playing);

    context.togglePlay();
    ui.engine->setPositionTicks (bar * 6);
    CHECK_FALSE (main.keyPressed (juce::KeyPress ('r', juce::ModifierKeys(), 'r')));
    CHECK (tick() >= bar * 6);
    CHECK (main.keyPressed (restart));
    CHECK (ui.engine->getTransportState().playing);
    CHECK (tick() < bar * 4);
    context.rewind();
    CHECK (tick() == bar * 3);
    context.rewind();
    CHECK (tick() == 0);

    RecordingOptions options;
    options.countInBars = 1;
    context.recording.setOptions (options);
    context.toggleRecording();
    context.togglePlay();
    context.recording.finishCountIn();
    ui.engine->setPositionTicks (bar * 6);
    CHECK (context.restart());
    CHECK (context.recording.isCountingIn());
    CHECK (tick() == bar * 3);
    context.stop();
    context.toggleRecording();
}

TEST_CASE ("Loops continue at the start point if the setting is on", "[ui][transport]")
{
    UiFixture ui;
    UiContext& context = ui.context;
    context.loopsFromStartPoint = GENERATE (true, false);
    const juce::int64 expected = context.loopsFromStartPoint ? kPpq * 2 : 0;
    context.setPlayMode (PlayMode::Pattern);
    context.setLoop (PlayMode::Pattern, {0, kPpq * 3});
    context.setStartPoint (PlayMode::Pattern, kPpq * 2);
    context.togglePlay();
    ui.engine->setPositionTicks (kPpq * 3);
    const juce::int64 tick = ui.engine->getTransportState().tick;
    CHECK (tick >= expected);
    CHECK (tick < expected + kPpq);
    context.stop();
}

TEST_CASE ("A rack without channels shows no start point", "[ui][channelrack]")
{
    UiFixture ui;
    const Pattern empty = ui.project->addPattern ("Empty", nullptr);
    ui.context.selectPattern (empty.getId());
    ChannelRack rack (ui.context);
    rack.setSize (740, 330);
    const auto countAccent = [&rack]
    {
        const juce::Image image = rack.createComponentSnapshot (rack.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        const juce::Colour accent = rack.findColour (themeAccent);
        int count = 0;
        for (int x = 0; x < image.getWidth(); ++x)
        {
            count += image.getPixelAt (x, image.getHeight() / 2) == accent ? 1 : 0;
        }
        return count;
    };

    const int before = countAccent();
    ui.context.setStartPoint (PlayMode::Pattern, kPpq);
    REQUIRE (ui.context.getStartPoint (PlayMode::Pattern) == kPpq);
    CHECK (countAccent() == before);
}

TEST_CASE ("A double click on the timeline places and removes the start point", "[ui][transport]")
{
    UiFixture ui;
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    const juce::Point<int> ruler (62, 46);
    const auto doubleClick = [&roll] (juce::Point<int> position)
    {
        juce::Component* target = roll.getComponentAt (position);
        const juce::Point<float> local = target->getLocalPoint (&roll, position).toFloat();
        target->mouseDoubleClick (makeEvent (*target, local, local, kLeft));
    };
    const auto point = [&ui] { return ui.context.getStartPoint (PlayMode::Pattern); };

    roll.setVisible (true);
    doubleClick (ruler.translated (84, 0));
    CHECK (point() == kPpq * 2);
    doubleClick (ruler.translated (42, 0));
    CHECK (point() == kPpq);
    doubleClick (ruler.translated (43, 0));
    CHECK (point() == 0);
    doubleClick (ruler.translated (84, 0));
    click (roll, ruler.translated (20, 0), kRight);
    CHECK (point() == 0);
}

TEST_CASE ("Recording can silence the other channels and restores them", "[ui][recording]")
{
    UiFixture ui;
    RecordingOptions options;
    options.playsOtherChannels = false;
    options.countInBars = 0;
    options.quantizeTicks = 240;
    std::vector<Channel> channels = ui.project->getChannels();
    channels[2].setMuted (true, nullptr);
    ui.context.selectChannel (channels[0].getId());
    ui.context.recording.setOptions (options);

    ui.context.toggleRecording();
    CHECK (ui.project->getRecordQuantize() == 240);
    CHECK_FALSE (ui.engine->getTransportState().playing);
    CHECK_FALSE (channels[1].isMuted());

    ui.context.togglePlay();
    CHECK (ui.engine->getTransportState().recording);
    CHECK_FALSE (channels[0].isMuted());
    CHECK (channels[1].isMuted());
    ui.context.selectChannel (channels[1].getId());
    ui.context.recording.update();
    CHECK (channels[0].isMuted());
    CHECK_FALSE (channels[1].isMuted());

    ui.context.togglePlay();
    CHECK_FALSE (channels[0].isMuted());
    CHECK_FALSE (channels[1].isMuted());
    CHECK (channels[2].isMuted());
}

TEST_CASE ("Recording settings and the project folder are stored", "[ui][settings]")
{
    const juce::TemporaryFile temporary (".settings");
    juce::PropertiesFile file (temporary.getFile(), juce::PropertiesFile::Options());
    CHECK (Preferences::load (file).projectFolder == Preferences::getDefaultProjectFolder());

    Preferences changed;
    changed.projectFolder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("songs");
    changed.spacePauses = true;
    changed.loopsFromStartPoint = false;
    changed.slicesOnce = false;
    changed.stretchesTogether = false;
    changed.scrolling.enabled = false;
    changed.scrolling.sliders = false;
    changed.recording.countInBars = 2;
    changed.recording.metronome = false;
    changed.recording.quantizeTicks = 240;
    changed.store (file);
    const Preferences loaded = Preferences::load (file);
    CHECK (loaded.projectFolder == changed.projectFolder);
    CHECK (loaded.spacePauses);
    CHECK_FALSE (loaded.loopsFromStartPoint);
    CHECK_FALSE (loaded.slicesOnce);
    CHECK_FALSE (loaded.stretchesTogether);
    CHECK_FALSE (loaded.scrolling.enabled);
    CHECK_FALSE (loaded.scrolling.sliders);
    CHECK (loaded.scrolling.knobs);
    CHECK (loaded.recording.countInBars == 2);
    CHECK_FALSE (loaded.recording.metronome);
    CHECK (loaded.recording.quantizeTicks == 240);
}

TEST_CASE ("The first alternative folder that exists replaces a missing project folder", "[ui][settings]")
{
    const juce::TemporaryFile root;
    const juce::File drive = root.getFile().getChildFile ("drive");
    const juce::File second = root.getFile().getChildFile ("second");
    const juce::File third = root.getFile().getChildFile ("third");
    REQUIRE (second.createDirectory().wasOk());
    REQUIRE (third.createDirectory().wasOk());

    Preferences preferences;
    preferences.projectFolder = drive;
    CHECK (preferences.getActiveProjectFolder() == drive);
    preferences.alternativeFolders = {root.getFile().getChildFile ("missing").getFullPathName(), third.getFullPathName(),
                                      second.getFullPathName()};
    CHECK (preferences.getActiveProjectFolder() == third);
    preferences.alternativeFolders.move (2, 0);
    CHECK (preferences.getActiveProjectFolder() == second);

    const juce::TemporaryFile temporary (".settings");
    juce::PropertiesFile file (temporary.getFile(), juce::PropertiesFile::Options());
    preferences.store (file);
    CHECK (Preferences::load (file).alternativeFolders == preferences.alternativeFolders);

    REQUIRE (drive.createDirectory().wasOk());
    CHECK (preferences.getActiveProjectFolder() == drive);
    CHECK (root.getFile().deleteRecursively());
}

TEST_CASE ("Alternative folders can be dragged into another order and removed", "[ui][settings]")
{
    FolderList list ({"/a", "/b", "/c"});
    list.setSize (400, list.getNeededHeight());
    juce::StringArray reported;
    list.onChanged = [&reported] (const juce::StringArray& folders) { reported = folders; };
    const int row = FolderList::kRowHeight;

    drag (list, {100, row / 2}, {100, row * 3 - 2});
    CHECK (reported == juce::StringArray ({"/b", "/c", "/a"}));
    drag (list, {100, row * 2 + row / 2}, {100, 2});
    CHECK (reported == juce::StringArray ({"/a", "/b", "/c"}));
    click (list, {390, row + row / 2});
    CHECK (reported == juce::StringArray ({"/a", "/c"}));
    list.addFolder ("/d");
    CHECK (reported == juce::StringArray ({"/a", "/c", "/d"}));
}

TEST_CASE ("The settings page grows with the list of alternative folders", "[ui][settings]")
{
    UiFixture ui;
    Preferences preferences;
    SettingsView view (ui.engine->getDeviceManager(), preferences);
    FolderList* list = nullptr;
    juce::Component* page = getOptions (view, SettingsView::Page::General);
    for (juce::Component* child : page->getChildren())
    {
        FolderList* found = dynamic_cast<FolderList*> (child);
        list = found != nullptr ? found : list;
    }
    REQUIRE (list != nullptr);
    view.onChanged = [&preferences] (const Preferences& changed) { preferences = changed; };

    for (int i = 0; i < 12; ++i)
    {
        list->addFolder ("/folder" + juce::String (i));
    }
    CHECK (preferences.alternativeFolders.size() == 12);
    CHECK (list->getHeight() == list->getNeededHeight());
    for (const juce::Component* child : page->getChildren())
    {
        if (!child->isVisible())
            continue;

        CHECK (child->getBottom() <= page->getHeight());
    }
}

TEST_CASE ("Panning follows the mouse exactly when it moves by fractions of a pixel", "[ui][pan]")
{
    const juce::ModifierKeys middle (juce::ModifierKeys::middleButtonModifier);
    juce::Component area;
    area.setSize (400, 200);
    int position = 100;
    PanGesture pan (area,
                    [&position] (juce::Point<float> delta) { position = juce::roundToInt (static_cast<float> (position) + delta.x); });
    pan.getArea = [&area] { return area.getLocalBounds().withTrimmedTop (50); };
    const juce::Point<float> start (200.0f, 100.0f);
    const auto move = [&] (float step)
    {
        pan.mouseDown (makeEvent (area, start, start, middle));
        for (int i = 1; i <= 80; ++i)
        {
            pan.mouseDrag (makeEvent (area, start.translated (step * static_cast<float> (i), 0.0f), start, middle));
        }
        pan.mouseUp (makeEvent (area, start, start, middle));
    };

    move (0.5f);
    CHECK (position == 140);
    move (-0.5f);
    CHECK (position == 100);

    const juce::Point<float> outside (200.0f, 20.0f);
    pan.mouseDown (makeEvent (area, outside, outside, middle));
    pan.mouseDrag (makeEvent (area, outside.translated (30.0f, 0.0f), outside, middle));
    CHECK (position == 100);
}

TEST_CASE ("Small scroll movements below the channels move the steps equally in both directions", "[ui][rack]")
{
    UiFixture ui;
    Pattern pattern = ui.project->getPatterns().front();
    pattern.setLengthTicks (kPpq * 64, nullptr);
    ui.context.selectPattern (pattern.getId());
    ChannelRack rack (ui.context);
    rack.setSize (670, 400);
    rack.setVisible (true);
    const juce::ScrollBar* bar = nullptr;
    for (const juce::Component* child : rack.getChildren())
    {
        const juce::ScrollBar* found = dynamic_cast<const juce::ScrollBar*> (child);
        bar = found != nullptr ? found : bar;
    }
    REQUIRE (bar != nullptr);

    const juce::Point<int> empty (400, 340);
    REQUIRE (rack.getComponentAt (empty) == &rack);
    const auto scroll = [&rack, empty] (float pixels)
    {
        const juce::MouseWheelDetails wheel{-pixels / 400.0f, 0.0f, false, true, false};
        for (int i = 0; i < 100; ++i)
        {
            rack.mouseWheelMove (makeEvent (rack, empty.toFloat(), empty.toFloat(), {}), wheel);
        }
    };
    scroll (0.5f);
    CHECK (std::abs (bar->getCurrentRangeStart() - 50.0) <= 1.0);
    scroll (-0.3f);
    CHECK (std::abs (bar->getCurrentRangeStart() - 20.0) <= 1.0);
}

TEST_CASE ("Notes played with the on-screen keys are recorded", "[ui][recording]")
{
    UiFixture ui;
    RecordingOptions options;
    options.countInBars = 0;
    ui.context.recording.setOptions (options);
    const Channel channel = ui.project->getChannels().front();
    Pattern pattern = ui.context.getSelectedPattern();
    pattern.getNoteList (channel.getId(), true, nullptr).clear (nullptr);
    const auto getNotes = [&] { return pattern.getNoteList (channel.getId(), true, nullptr).getNotes(); };

    ui.context.performNote (channel.getId(), 62, 0.8f, true);
    ui.context.performNote (channel.getId(), 62, 0.0f, false);
    CHECK (getNotes().empty());

    ui.context.toggleRecording();
    ui.context.togglePlay();
    ui.context.playNote (channel.getId(), 50, 0.8f, true);
    ui.context.playNote (channel.getId(), 50, 0.0f, false);
    ui.context.performNote (channel.getId(), 64, 0.8f, true);
    juce::Thread::sleep (30);
    ui.context.performNote (channel.getId(), 64, 0.0f, false);
    REQUIRE (getNotes().size() == 1);
    CHECK (getNotes().front().getKey() == 64);

    ui.context.performNote (channel.getId(), 67, 0.8f, true);
    juce::Thread::sleep (30);
    ui.context.togglePlay();
    CHECK (getNotes().size() == 2);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (getNotes().empty());
}

TEST_CASE ("Notes played just before the count-in ends are kept", "[ui][recording]")
{
    UiFixture ui;
    const Channel channel = ui.project->getChannels().front();
    Pattern pattern = ui.context.getSelectedPattern();
    pattern.getNoteList (channel.getId(), true, nullptr).clear (nullptr);
    const auto getNotes = [&] { return pattern.getNoteList (channel.getId(), true, nullptr).getNotes(); };
    ui.project->setBpm (30.0, nullptr);
    ui.context.toggleRecording();
    ui.context.togglePlay();
    REQUIRE (ui.context.recording.isCountingIn());

    SECTION ("half a beat before the start")
    {
        ui.context.recording.keyboardNote (channel.getId(), 60, 0.5f, true, juce::Time::getMillisecondCounter());
        juce::Thread::sleep (20);
        ui.context.recording.finishCountIn();
        REQUIRE (ui.engine->getTransportState().playing);
        juce::Thread::sleep (20);
        ui.context.recording.keyboardNote (channel.getId(), 60, 0.0f, false, juce::Time::getMillisecondCounter());
        REQUIRE (getNotes().size() == 1);
        CHECK (getNotes().front().getStart() == 0);
    }
    SECTION ("pressed and released before the start")
    {
        ui.context.performNote (channel.getId(), 60, 0.5f, true);
        juce::Thread::sleep (20);
        ui.context.performNote (channel.getId(), 60, 0.0f, false);
        CHECK (getNotes().empty());
        ui.context.recording.finishCountIn();
        REQUIRE (getNotes().size() == 1);
        CHECK (getNotes().front().getStart() == 0);
    }
    SECTION ("much too early")
    {
        ui.context.recording.keyboardNote (channel.getId(), 60, 0.5f, true, juce::Time::getMillisecondCounter() - 1200);
        ui.context.recording.finishCountIn();
        ui.context.recording.keyboardNote (channel.getId(), 60, 0.0f, false, juce::Time::getMillisecondCounter());
        CHECK (getNotes().empty());
    }
    SECTION ("the engine records keyboard notes after the start itself")
    {
        ui.context.recording.finishCountIn();
        juce::Thread::sleep (5);
        ui.context.recording.keyboardNote (channel.getId(), 60, 0.5f, true, juce::Time::getMillisecondCounter());
        ui.context.recording.keyboardNote (channel.getId(), 60, 0.0f, false, juce::Time::getMillisecondCounter());
        CHECK (getNotes().empty());
    }
}

TEST_CASE ("A previewed sound can be stopped", "[ui][browser]")
{
    UiFixture ui;
    ui.context.stopSound();
    CHECK_FALSE (ui.context.isSoundStarted());
    ui.context.playSound (juce::File());
    CHECK (ui.context.isSoundStarted());
    ui.context.stopSound();
    CHECK_FALSE (ui.context.isSoundStarted());
}

TEST_CASE ("Shortening a sound and moving the playhead both stop it", "[ui][browser]")
{
    const juce::TemporaryFile file (".wav");
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = file.getFile().createOutputStream();
        const std::unique_ptr<juce::AudioFormatWriter> writer = format.createWriterFor (
            stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> audio (1, 48000 * 4);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            audio.setSample (0, i, 0.5f * std::sin (static_cast<float> (i) * 0.06f));
        }
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    registerCoreBuiltins();
    registerInstrumentBuiltins();
    const std::unique_ptr<Project> project = Project::createDefault();
    project->setBpm (60.0, nullptr);
    EngineOptions options;
    options.openAudioDevice = false;
    Engine engine (project->getState(), project->getUndoManager(), options);
    UiContext context (*project, engine);
    const Asset asset{Asset::Kind::Sound, file.getFile().getFullPathName(), "Long"};
    Clip clip = addAssetClip (context, asset, 0, 0, nullptr);
    const Pattern silence = project->addPattern ("Silence", nullptr);
    project->addClip ("pattern", silence.getId(), 1, 0, kPpq * 64, nullptr);
    engine.setPlayMode (PlayMode::Song);

    SECTION ("the clip ends after one second")
    {
        clip.setLength (kPpq, nullptr);
        engine.rebuildNow();
        engine.play();
        juce::AudioBuffer<float> playing (2, 43200);
        engine.renderOffline (playing);
        CHECK (playing.getRMSLevel (0, 24000, 12000) > 0.01f);
        juce::AudioBuffer<float> release (2, 9600);
        engine.renderOffline (release);
        juce::AudioBuffer<float> after (2, 24000);
        engine.renderOffline (after);
        CHECK (after.getMagnitude (0, 24000) < 0.0001f);
    }
    SECTION ("the playhead moves past the clip")
    {
        engine.rebuildNow();
        engine.play();
        juce::AudioBuffer<float> playing (2, 48000);
        engine.renderOffline (playing);
        CHECK (playing.getRMSLevel (0, 24000, 12000) > 0.01f);
        engine.setPositionTicks (kPpq * 16);
        juce::AudioBuffer<float> release (2, 9600);
        engine.renderOffline (release);
        juce::AudioBuffer<float> after (2, 24000);
        engine.renderOffline (after);
        CHECK (after.getMagnitude (0, 24000) < 0.0001f);
    }
}

namespace
{
struct ClipFixture : UiFixture
{
    ClipFixture() : playlist (context)
    {
        registerInstrumentBuiltins();
        playlist.setSize (900, 500);
        y = 36 + 22 + 48 * 6 + 24;
        clip = project->addClip ("pattern", project->getPatterns().front().getId(), 6, kPpq * 4, kPpq * 8, nullptr);
    }

    int xOf (juce::int64 tick) const { return 128 + 112 + juce::roundToInt (static_cast<double> (tick) * 0.0125); }

    PlaylistView playlist;
    Clip clip;
    int y = 0;
};
} // namespace

TEST_CASE ("Shift or the stretch button make the edges of a clip change its speed", "[ui][playlist]")
{
    ClipFixture ui;
    const juce::Point<int> right (ui.xOf (kPpq * 12) - 2, ui.y);
    const juce::Point<int> left (ui.xOf (kPpq * 4) + 2, ui.y);

    SECTION ("without them the right edge trims")
    {
        drag (ui.playlist, right, right.translated (-48, 0));
        CHECK (ui.clip.getLength() == kPpq * 4);
        CHECK (ui.clip.getSpeed() == 1.0);
    }
    SECTION ("holding Shift")
    {
        drag (ui.playlist, right, right.translated (-48, 0), kLeft.withFlags (juce::ModifierKeys::shiftModifier));
        CHECK (ui.clip.getLength() == kPpq * 4);
        CHECK (ui.clip.getSpeed() == 2.0);
        CHECK (ui.project->getUndoManager().undo());
        CHECK (ui.clip.getLength() == kPpq * 8);
        CHECK (ui.clip.getSpeed() == 1.0);
    }
    SECTION ("with the button")
    {
        ui.playlist.toggleStretch();
        drag (ui.playlist, right, right.translated (96, 0));
        CHECK (ui.clip.getLength() == kPpq * 16);
        CHECK (ui.clip.getSpeed() == 0.5);
        drag (ui.playlist, left, left.translated (-48, 0));
        CHECK (ui.clip.getStart() == 0);
        CHECK (ui.clip.getLength() == kPpq * 20);
        CHECK (std::abs (ui.clip.getSpeed() - 0.4) < 1.0e-9);
    }
    SECTION ("the left edge trims and cannot go past the start of the content")
    {
        drag (ui.playlist, left, left.translated (48, 0));
        CHECK (ui.clip.getStart() == kPpq * 8);
        CHECK (ui.clip.getOffset() == kPpq * 4);
        CHECK (ui.clip.getLength() == kPpq * 4);
        const juce::Point<int> moved = left.translated (48, 0);
        drag (ui.playlist, moved, moved.translated (-96, 0));
        CHECK (ui.clip.getStart() == kPpq * 4);
        CHECK (ui.clip.getOffset() == 0);
        CHECK (ui.clip.getLength() == kPpq * 8);
    }
}

TEST_CASE ("The clip window changes mode, pitch, length and mixer track", "[ui][playlist]")
{
    ClipFixture ui;
    const AudioFile file = ui.project->addAudioFile ("/missing/Loop.wav", nullptr);
    Clip clip = ui.project->addClip ("audio", file.getId(), 7, 0, kPpq * 4, nullptr);
    ClipProperties window (ui.context, clip);
    CHECK (window.getModes().getSelectedItemIndex() == 0);

    window.getLength().setValue (2.0, juce::sendNotificationSync);
    CHECK (clip.getStretchMode() == "resample");
    CHECK (std::abs (clip.getSpeed() - 0.5) < 1.0e-6);
    CHECK (clip.getLength() == kPpq * 8);

    window.getPitch().setValue (3.0, juce::sendNotificationSync);
    CHECK (clip.getStretchMode() == "stretch");
    CHECK (clip.getPitchSemis() == 3.0f);

    window.getModes().setSelectedItemIndex (2, juce::sendNotificationSync);
    CHECK (clip.getStretchMode() == "transient");
    CHECK (clip.getPitchSemis() == 3.0f);
    window.getModes().setSelectedItemIndex (0, juce::sendNotificationSync);
    CHECK (clip.getStretchMode() == "resample");
    CHECK (clip.getPitchSemis() == 0.0f);
    CHECK (clip.getLength() == kPpq * 8);

    window.getMixerTracks().setSelectedItemIndex (2, juce::sendNotificationSync);
    CHECK (clip.getMixerInsert() == 2);
}

TEST_CASE ("Changing the speed back and forth restores the length exactly", "[ui][playlist]")
{
    ClipFixture ui;
    ui.clip.setLength (101, nullptr);
    ClipSpeed speed;
    for (const double value : {10.0, 3.0, 0.1, 7.7, 1.0})
    {
        speed.set (ui.clip, value, nullptr);
    }
    CHECK (ui.clip.getLength() == 101);
}

TEST_CASE ("The tempo of a loop is guessed from its length and name", "[ui][playlist]")
{
    const std::vector<TempoGuess> loop = guessTempos (8.0, 0.0);
    REQUIRE (loop.size() == 2);
    CHECK (loop.front().bpm == 60.0);
    CHECK (loop.back().bpm == 120.0);
    CHECK (loop.back().beats == 16);
    const std::vector<TempoGuess> named = guessTempos (8.0, findTempoInName ("Drums_90_BPM_dry"));
    REQUIRE (named.size() == 3);
    CHECK (named.front().bpm == 90.0);
    CHECK (guessTempos (0.0, 90.0).empty());
}

TEST_CASE ("Double clicking the pattern name in the rack renames the pattern", "[ui][rack]")
{
    UiFixture ui;
    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    Pattern pattern = ui.context.getSelectedPattern();
    const juce::Point<float> position (40.0f, 15.0f);
    rack.mouseDoubleClick (makeEvent (rack, position, position, kLeft));
    NameEditor* editor = nullptr;
    for (juce::Component* child : rack.getChildren())
    {
        NameEditor* candidate = dynamic_cast<NameEditor*> (child);
        editor = candidate != nullptr ? candidate : editor;
    }
    REQUIRE (editor != nullptr);
    CHECK (editor->isVisible());
    CHECK (editor->getText() == pattern.getName());
    editor->setText ("Verse", juce::dontSendNotification);
    editor->onReturnKey();
    CHECK (pattern.getName() == "Verse");
    CHECK_FALSE (editor->isVisible());
    CHECK (ui.project->getUndoManager().undo());
    CHECK (pattern.getName() != "Verse");
}

namespace
{
juce::AudioBuffer<float> createBeat (double bpm, double seconds, bool hasDrums, bool hasTone)
{
    constexpr double rate = 44100.0;
    juce::AudioBuffer<float> audio (1, static_cast<int> (rate * seconds));
    audio.clear();
    juce::Random random (7);
    const double step = 60.0 / bpm / 4.0;
    for (int hit = 0; hasDrums && hit * step < seconds; ++hit)
    {
        const int inBar = hit % 16;
        const bool kick = inBar == 0 || inBar == 7 || inBar == 8 || inBar == 10;
        const bool snare = inBar == 4 || inBar == 12;
        const bool hat = inBar % 2 == 0;
        const int start = static_cast<int> (hit * step * rate);
        for (int i = 0; i < 6000 && start + i < audio.getNumSamples(); ++i)
        {
            const float t = static_cast<float> (i / rate);
            const float noise = random.nextFloat() * 2.0f - 1.0f;
            float value = kick ? 0.8f * std::sin (330.0f * t) * std::exp (-t * 20.0f) : 0.0f;
            value += snare ? 0.5f * noise * std::exp (-t * 25.0f) : 0.0f;
            value += hat ? 0.15f * noise * std::exp (-t * 80.0f) : 0.0f;
            audio.addSample (0, start + i, value);
        }
    }
    for (int i = 0; hasTone && i < audio.getNumSamples(); ++i)
    {
        const double t = i / rate;
        audio.addSample (0, i, 0.15f * static_cast<float> (std::sin (t * 1382.0) + std::sin (t * 1741.0)));
    }
    return audio;
}
} // namespace

TEST_CASE ("The tempo of drum loops and longer recordings is detected", "[ui][tempo]")
{
    for (const double bpm : {72.0, 87.0, 93.5, 100.0, 120.0, 128.0, 140.0, 174.0})
    {
        INFO ("tempo " << bpm);
        for (const double bars : {1.0, 2.0, 4.0})
        {
            const double loop = detectTempo (createBeat (bpm, bars * 240.0 / bpm, true, true), 44100.0, true);
            CHECK (std::abs (foldTempo (loop, bpm) - bpm) < 0.02);
        }
        const double song = detectTempo (createBeat (bpm, 45.3, true, true), 44100.0, false);
        CHECK (std::abs (foldTempo (song, bpm) - bpm) < 0.05);
    }
}

TEST_CASE ("Sounds without a beat have no tempo", "[ui][tempo]")
{
    CHECK (detectTempo (createBeat (120.0, 6.0, false, true), 44100.0, true) == 0.0);
    CHECK (detectTempo (createBeat (120.0, 6.0, false, false), 44100.0, true) == 0.0);

    juce::AudioBuffer<float> hit (1, 44100 * 3);
    juce::AudioBuffer<float> noise (1, 44100 * 8);
    juce::Random random (3);
    for (int i = 0; i < hit.getNumSamples(); ++i)
    {
        hit.setSample (0, i, (random.nextFloat() - 0.5f) * std::exp (-static_cast<float> (i) / 12000.0f));
    }
    for (int i = 0; i < noise.getNumSamples(); ++i)
    {
        noise.setSample (0, i, random.nextFloat() - 0.5f);
    }
    CHECK (detectTempo (hit, 44100.0, true) == 0.0);
    CHECK (detectTempo (noise, 44100.0, true) == 0.0);
}

TEST_CASE ("Half and double tempo count as the same beat", "[ui][tempo]")
{
    CHECK (foldTempo (70.0, 140.0) == 140.0);
    CHECK (foldTempo (174.0, 90.0) == 87.0);
    CHECK (foldTempo (100.0, 120.0) == 100.0);
    CHECK (foldTempo (0.0, 120.0) == 0.0);
}

TEST_CASE ("Match BPM stretches dropped sounds to the song", "[ui][tempo]")
{
    ClipFixture ui;
    ui.project->setBpm (130.0, nullptr);
    const juce::TemporaryFile folder;
    REQUIRE (folder.getFile().createDirectory().wasOk());
    const juce::File sound = folder.getFile().getChildFile ("Loop.wav");
    {
        const juce::AudioBuffer<float> audio = createBeat (100.0, 4.8, true, false);
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = sound.createOutputStream();
        const std::unique_ptr<juce::AudioFormatWriter> writer = format.createWriterFor (
            stream, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
    const Asset asset{Asset::Kind::Sound, sound.getFullPathName(), "Loop"};

    const Clip matched = addAssetClip (ui.context, asset, 7, 0, nullptr);
    CHECK (std::abs (static_cast<double> (matched.getLength() - kPpq * 8)) <= 1.0);
    CHECK (matched.getStretchMode() == "stretch");
    CHECK (std::abs (matched.getSpeed() - 1.3) < 0.001);

    ui.context.matchesTempo = false;
    const Clip original = addAssetClip (ui.context, asset, 8, 0, nullptr);
    CHECK (original.getSpeed() == 1.0);
    CHECK (original.getLength() == secondsToTicks (4.8, 130.0));
    folder.getFile().deleteRecursively();
}

namespace
{
void writeSound (const juce::File& file, const juce::AudioBuffer<float>& audio)
{
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    const std::unique_ptr<juce::AudioFormatWriter> writer = format.createWriterFor (
        stream, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (audio.getNumChannels()).withBitsPerSample (16));
    REQUIRE (writer != nullptr);
    writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}
} // namespace

TEST_CASE ("Clicking away from an input field ends typing", "[ui]")
{
    juce::Component window;
    juce::Component panel;
    juce::Component box;
    juce::Component other;
    juce::Component menu;
    juce::TextEditor editor;
    window.setWantsKeyboardFocus (true);
    window.addAndMakeVisible (panel);
    window.addAndMakeVisible (other);
    panel.addAndMakeVisible (box);
    box.addAndMakeVisible (editor);

    CHECK (ClickAway::endsTyping (editor, other, nullptr));
    CHECK (ClickAway::endsTyping (editor, box, nullptr));
    CHECK (ClickAway::endsTyping (editor, other, &window));
    CHECK_FALSE (ClickAway::endsTyping (editor, editor, nullptr));
    CHECK_FALSE (ClickAway::endsTyping (editor, *editor.getChildComponent (0), nullptr));
    CHECK_FALSE (ClickAway::endsTyping (editor, menu, &menu));
    CHECK_FALSE (ClickAway::endsTyping (other, box, nullptr));
    CHECK (ClickAway::findNextFocus (editor, other) == &window);
    CHECK (ClickAway::findNextFocus (editor, menu) == nullptr);
}

TEST_CASE ("The handles of a clip stand out from a blue pattern", "[ui][playlist]")
{
    SyntraLookAndFeel lookAndFeel;
    ClipFixture ui;
    ui.playlist.setLookAndFeel (&lookAndFeel);
    ui.playlist.setVisible (true);
    ui.project->getPatterns().front().setColour (juce::Colour (0xff4a9fd8), nullptr);
    const juce::Point<int> middle (ui.xOf (kPpq * 8), ui.y);
    juce::Component* canvas = ui.playlist.getComponentAt (middle);
    REQUIRE (canvas != nullptr);
    const juce::Point<float> position = canvas->getLocalPoint (&ui.playlist, middle).toFloat();
    canvas->mouseMove (makeEvent (*canvas, position, position, {}));

    const juce::Image image = ui.playlist.createComponentSnapshot (ui.playlist.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
    const juce::Colour expected = lookAndFeel.findColour (themeText);
    const int top = 36 + 22 + 48 * 6;
    CHECK (image.getPixelAt (ui.xOf (kPpq * 4) + 4, top + 19) == expected);
    CHECK (image.getPixelAt (ui.xOf (kPpq * 12) - 5, top + 19) == expected);
    CHECK (image.getPixelAt (middle.x, top + 43) == expected);
    ui.playlist.setLookAndFeel (nullptr);
}

TEST_CASE ("Handles on an audio clip change its volume and fades", "[ui][playlist]")
{
    ClipFixture ui;
    const AudioFile file = ui.project->addAudioFile ("/missing/Loop.wav", nullptr);
    Clip clip = ui.project->addClip ("audio", file.getId(), 7, kPpq * 4, kPpq * 8, nullptr);
    const int top = 36 + 22 + 48 * 7;
    const int left = ui.xOf (kPpq * 4);
    const juce::Point<int> fadeIn (left + 5, top + 19);
    const juce::Point<int> fadeOut (ui.xOf (kPpq * 12) - 5, top + 19);
    const juce::Point<int> gain (left + 48, top + 43);

    drag (ui.playlist, fadeIn, fadeIn.translated (24, 0));
    CHECK (clip.getFadeIn() == kPpq * 2);
    drag (ui.playlist, fadeOut, fadeOut.translated (-12, 0));
    CHECK (clip.getFadeOut() == kPpq);
    drag (ui.playlist, gain, gain.translated (0, 30));
    CHECK (std::abs (clip.getGainDb() + 6.0f) < 0.1f);
    CHECK (clip.getStart() == kPpq * 4);
    CHECK (clip.getLength() == kPpq * 8);

    click (ui.playlist, gain, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
    CHECK (clip.getGainDb() == 0.0f);
    click (ui.playlist, {left + 24 + 5, top + 19}, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
    CHECK (clip.getFadeIn() == 0);
    CHECK (clip.getTree().getParent().isValid());
}

TEST_CASE ("Tracks are selected and renamed at their name and muted at their light", "[ui][playlist]")
{
    ClipFixture ui;
    const int y = 36 + 22 + 48 + 24;
    const Track track = ui.project->getTracks()[1];
    click (ui.playlist, {128 + 40, y});
    CHECK_FALSE (track.isMuted());
    click (ui.playlist, {128 + 100, y});
    CHECK (track.isMuted());

    click (ui.playlist, {128 + 40, y});
    ui.playlist.renameSelectedPattern();
    NameEditor* editor = nullptr;
    for (juce::Component* child : ui.playlist.getComponentAt (128 + 300, 400)->getChildren())
    {
        NameEditor* candidate = dynamic_cast<NameEditor*> (child);
        editor = candidate != nullptr ? candidate : editor;
    }
    REQUIRE (editor != nullptr);
    CHECK (editor->getText() == track.getName());
    editor->setText ("Vocals", juce::dontSendNotification);
    editor->onReturnKey();
    CHECK (track.getName() == "Vocals");
}

TEST_CASE ("Stretching at the edge uses the chosen modes", "[ui][playlist]")
{
    ClipFixture ui;
    const juce::ModifierKeys shift = kLeft.withFlags (juce::ModifierKeys::shiftModifier);
    int changes = 0;
    ui.context.optionsChanged = [&changes] { ++changes; };
    StretchSettings settings (ui.context);
    CHECK (settings.getSoundModes().getNumItems() == 4);
    CHECK (settings.getPatternModes().getNumItems() == 5);
    settings.getSoundModes().setSelectedItemIndex (2, juce::sendNotificationSync);
    settings.getPatternModes().setSelectedItemIndex (4, juce::sendNotificationSync);
    CHECK (changes == 2);

    const juce::Point<int> right (ui.xOf (kPpq * 12) - 2, ui.y);
    drag (ui.playlist, right, right.translated (48, 0), shift);
    CHECK (ui.clip.getStretchMode() == "notes");

    const AudioFile file = ui.project->addAudioFile ("/missing/Loop.wav", nullptr);
    const Clip sound = ui.project->addClip ("audio", file.getId(), 7, kPpq * 4, kPpq * 8, nullptr);
    drag (ui.playlist, right.translated (0, 48), right.translated (48, 48), shift);
    CHECK (sound.getStretchMode() == "transient");
    CHECK (sound.getLength() == kPpq * 12);
}

TEST_CASE ("The window of a pattern clip changes its speed and pitch", "[ui][playlist]")
{
    ClipFixture ui;
    ClipProperties window (ui.context, ui.clip);
    CHECK (window.getModes().getNumItems() == 5);
    window.getVolume().setValue (-6.0, juce::sendNotificationSync);
    CHECK (std::abs (ui.clip.getGainDb() + 6.0f) < 0.01f);
    window.getLength().setValue (2.0, juce::sendNotificationSync);
    CHECK (std::abs (ui.clip.getSpeed() - 0.5) < 1.0e-6);
    CHECK (ui.clip.getLength() == kPpq * 16);
    window.getPitch().setValue (2.6, juce::sendNotificationSync);
    CHECK (ui.clip.getPitchSemis() == 3.0f);
    CHECK (ui.clip.getStretchMode() == "stretch");
    CHECK (std::abs (ui.clip.getSpeed() - 0.5) < 1.0e-6);
}

TEST_CASE ("Silence around a dropped sound is cut off, loops stay whole", "[ui][assets]")
{
    ClipFixture ui;
    ui.project->setBpm (120.0, nullptr);
    const juce::TemporaryFile folder;
    REQUIRE (folder.getFile().createDirectory().wasOk());
    juce::AudioBuffer<float> audio (1, 44100 * 4);
    audio.clear();
    for (int i = 44100; i < 88200; ++i)
    {
        audio.setSample (0, i, 0.4f * std::sin (static_cast<float> (i) * 0.05f));
    }
    const juce::File tone = folder.getFile().getChildFile ("Tone.wav");
    writeSound (tone, audio);
    const Clip clip = addAssetClip (ui.context, {Asset::Kind::Sound, tone.getFullPathName(), "Tone"}, 7, 0, nullptr);
    CHECK (std::abs (static_cast<double> (clip.getOffset()) - kPpq * 2.0) < kPpq * 0.01);
    CHECK (std::abs (static_cast<double> (clip.getLength()) - kPpq * 2.0) < kPpq * 0.06);

    const juce::File loop = folder.getFile().getChildFile ("Loop.wav");
    writeSound (loop, createBeat (120.0, 4.0, true, false));
    const Clip whole = addAssetClip (ui.context, {Asset::Kind::Sound, loop.getFullPathName(), "Loop"}, 8, 0, nullptr);
    CHECK (whole.getOffset() == 0);
    CHECK (whole.getLength() == kPpq * 8);
    folder.getFile().deleteRecursively();
}

TEST_CASE ("Sounds can be dropped from the file manager", "[ui][assets]")
{
    registerInstrumentBuiltins();
    ClipFixture ui;
    const juce::TemporaryFile folder;
    REQUIRE (createStarterKit (folder.getFile()));
    const juce::StringArray files{folder.getFile().getChildFile ("Snare.wav").getFullPathName(),
                                  folder.getFile().getChildFile ("Kick.wav").getFullPathName(), "/somewhere/notes.txt"};
    CHECK (findSoundFiles (files).size() == 2);

    ui.playlist.setVisible (true);
    juce::FileDragAndDropTarget* timeline = dynamic_cast<juce::FileDragAndDropTarget*> (ui.playlist.getComponentAt (128 + 300, 400));
    REQUIRE (timeline != nullptr);
    CHECK (timeline->isInterestedInFileDrag (files));
    CHECK_FALSE (timeline->isInterestedInFileDrag ({"/somewhere/song.snt"}));
    const size_t clips = ui.project->getClips().size();
    timeline->fileDragMove (files, 112 + 60, 22 + 48 * 7 + 10);
    timeline->filesDropped (files, 112 + 60, 22 + 48 * 7 + 10);
    REQUIRE (ui.project->getClips().size() == clips + 2);
    CHECK (ui.project->getClips()[clips].getTrack() == 7);
    CHECK (ui.project->getClips()[clips + 1].getTrack() == 8);
    CHECK (ui.project->getClips()[clips].getStart() == kPpq * 4);

    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    const size_t channels = ui.project->getChannels().size();
    rack.filesDropped (files, 100, 300);
    CHECK (ui.project->getChannels().size() == channels + 2);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getChannels().size() == channels);
    folder.getFile().deleteRecursively();
}

TEST_CASE ("The velocity wave previews, cancels and is one undo step", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel channel = ui.project->getChannels().front();
    Pattern pattern = ui.project->addPattern ("Wave", nullptr);
    NoteList list = pattern.getNoteList (channel.getId(), true, nullptr);
    for (int i = 0; i < 5; ++i)
    {
        list.addNote (i * kPpq, kPpq / 2, 60, 0.9f, nullptr);
    }
    const std::vector<Note> notes = list.getNotes();
    const auto hasVelocities = [&notes] (std::array<float, 5> expected)
    {
        for (size_t i = 0; i < expected.size(); ++i)
        {
            if (std::abs (notes[i].getVelocity() - expected[i]) > 0.005f)
                return false;
        }
        return true;
    };
    const std::array<float, 5> before{0.9f, 0.9f, 0.9f, 0.9f, 0.9f};
    const std::array<float, 5> wave{0.7f, 0.95f, 0.7f, 0.45f, 0.7f};

    LfoSettings settings;
    {
        VelocityLfo lfo (ui.context, notes, settings);
        CHECK (hasVelocities (wave));
    }
    CHECK (hasVelocities (before));

    {
        VelocityLfo lfo (ui.context, notes, settings);
        lfo.accept();
    }
    CHECK (hasVelocities (wave));
    CHECK (ui.project->getUndoManager().undo());
    CHECK (hasVelocities (before));

    settings.usesEnd = true;
    settings.start = {0.2, 0.0, 1.0};
    settings.end = {1.0, 0.0, 1.0};
    VelocityLfo lfo (ui.context, notes, settings);
    CHECK (hasVelocities ({0.2f, 0.4f, 0.6f, 0.8f, 1.0f}));
    lfo.getStartValue().setValue (0.6, juce::sendNotificationSync);
    CHECK (hasVelocities ({0.6f, 0.7f, 0.8f, 0.9f, 1.0f}));
    lfo.reset();
    CHECK (hasVelocities (wave));
    CHECK_FALSE (lfo.getEndButton().getToggleState());
    lfo.getShapes().setSelectedItemIndex (2, juce::sendNotificationSync);
    CHECK (hasVelocities ({0.95f, 0.95f, 0.45f, 0.45f, 0.95f}));
}

TEST_CASE ("The velocity area is resized at its upper edge", "[ui][pianoroll]")
{
    UiFixture ui;
    int saves = 0;
    ui.context.optionsChanged = [&saves] { ++saves; };
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    const juce::Point<int> edge (200, 460 - 12 - 72);
    drag (roll, edge, edge.translated (0, -50));
    CHECK (ui.context.velocityHeight == 122);
    CHECK (saves == 1);
    drag (roll, edge.translated (0, -50), {200, 440});
    CHECK (ui.context.velocityHeight == 48);
    drag (roll, {200, 460 - 12 - 48}, {200, 5});
    CHECK (ui.context.velocityHeight == 460 - 36 - 12 - 22 - 60);
}

TEST_CASE ("Making a clip unique copies its pattern", "[ui][playlist]")
{
    ClipFixture ui;
    const Pattern pattern = ui.project->findPattern (ui.clip.getRefId());
    const size_t patterns = ui.project->getPatterns().size();
    for (const Clip& clip : ui.project->getClips())
    {
        if (clip != ui.clip)
        {
            ui.project->removeClip (clip.getId(), nullptr);
        }
    }
    CHECK_FALSE (canMakeUnique (ui.context, {ui.clip}));
    const Clip other = ui.project->addClip ("pattern", pattern.getId(), 8, 0, kPpq * 4, nullptr);
    const Clip third = ui.project->addClip ("pattern", pattern.getId(), 9, 0, kPpq * 4, nullptr);
    REQUIRE (canMakeUnique (ui.context, {ui.clip}));
    CHECK_FALSE (canMakeUnique (ui.context, {ui.clip, other, third}));

    makeClipsUnique (ui.context, {ui.clip, other});
    CHECK (ui.project->getPatterns().size() == patterns + 1);
    CHECK (ui.clip.getRefId() != pattern.getId());
    CHECK (other.getRefId() == ui.clip.getRefId());
    CHECK (third.getRefId() == pattern.getId());
    CHECK (ui.context.getSelectedPattern().getId() == ui.clip.getRefId());
    CHECK (ui.context.getSelectedPattern().getName() == pattern.getName() + " #2");
    makeClipsUnique (ui.context, {other});
    CHECK (ui.project->findPattern (other.getRefId()).getName() == pattern.getName() + " #3");

    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.clip.getRefId() == pattern.getId());
    CHECK (ui.project->getPatterns().size() == patterns);
}

TEST_CASE ("The window of a pattern renames it and opens its panels", "[ui][playlist]")
{
    ClipFixture ui;
    const Pattern pattern = ui.project->findPattern (ui.clip.getRefId());
    std::vector<PanelId> opened;
    int closed = 0;
    ui.context.showPanel = [&opened] (PanelId id) { opened.push_back (id); };
    PatternProperties window (ui.context, pattern);
    window.onClose = [&closed] { ++closed; };
    window.getHeader().getName().setText ("Intro", juce::sendNotificationSync);
    CHECK (pattern.getName() == "Intro");
    window.getHeader().getRackButton().onClick();
    window.getHeader().getPianoButton().onClick();
    CHECK (opened == std::vector<PanelId>{PanelId::ChannelRack, PanelId::PianoRoll});
    CHECK (closed == 2);
    const size_t patterns = ui.project->getPatterns().size();
    window.getCloneButton().onClick();
    CHECK (ui.project->getPatterns().size() == patterns + 1);
}

TEST_CASE ("Dragging across lights sets them all like the first one", "[ui]")
{
    juce::Component area;
    area.setSize (100, 300);
    area.setVisible (true);
    std::array<bool, 6> states{false, true, false, false, false, false};
    std::vector<std::unique_ptr<LedButton>> lights;
    for (size_t i = 0; i < states.size(); ++i)
    {
        lights.push_back (std::make_unique<LedButton> ("Light", themeMeter));
        lights[i]->setBounds (10, static_cast<int> (i) * 40, 20, 20);
        ToggleSweep::add (
            *lights[i], i == 3 ? "other" : "lights", [&states, i] { return states[i]; }, [&states, i] { states[i] = !states[i]; });
        area.addAndMakeVisible (*lights[i]);
    }

    ToggleSweep sweep (area, ToggleSweep::Direction::Vertical);
    states[0] = true;
    sweep.mouseDown (makeEvent (*lights[0], {10, 10}, {10, 10}, kLeft));
    sweep.mouseDrag (makeEvent (*lights[0], {70, 175}, {10, 10}, kLeft));
    CHECK (states == std::array<bool, 6>{true, true, true, false, true, false});
    sweep.mouseUp (makeEvent (*lights[0], {70, 175}, {10, 10}, kLeft));
    sweep.mouseDrag (makeEvent (*lights[0], {10, 210}, {10, 10}, kLeft));
    CHECK_FALSE (states[5]);
}

TEST_CASE ("Dragging down the playlist mutes every track on the way in one step", "[ui][playlist]")
{
    ClipFixture ui;
    const int y = 36 + 22 + 24;
    drag (ui.playlist, {128 + 100, y}, {128 + 60, y + 48 * 3});
    const std::vector<Track> tracks = ui.project->getTracks();
    CHECK (tracks[0].isMuted());
    CHECK (tracks[3].isMuted());
    CHECK_FALSE (tracks[4].isMuted());
    CHECK (ui.project->getUndoManager().undo());
    CHECK_FALSE (tracks[0].isMuted());
    CHECK_FALSE (tracks[2].isMuted());
}

TEST_CASE ("Beside a black key the piano roll plays the white keys", "[ui][pianoroll]")
{
    UiFixture ui;
    const juce::String channel = ui.context.getSelectedChannel().getId();
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    roll.setVisible (true);
    const auto getKeyAt = [&] (int x, int y)
    {
        juce::Component* target = roll.getComponentAt (x, y);
        const juce::Point<float> local = target->getLocalPoint (&roll, juce::Point<int> (x, y)).toFloat();
        target->mouseDown (makeEvent (*target, local, local, kLeft));
        int pressed = -1;
        for (int key = 0; key < 128; ++key)
        {
            pressed = ui.context.isNoteDown (channel, key) ? key : pressed;
        }
        target->mouseUp (makeEvent (*target, local, local, kLeft));
        return pressed;
    };

    int numBlack = 0;
    for (int y = 80; y < 300; ++y)
    {
        const int left = getKeyAt (10, y);
        const int right = getKeyAt (55, y);
        REQUIRE (left >= 0);
        CHECK_FALSE (juce::MidiMessage::isMidiNoteBlack (right));
        CHECK (std::abs (left - right) == (juce::MidiMessage::isMidiNoteBlack (left) ? 1 : 0));
        numBlack += juce::MidiMessage::isMidiNoteBlack (left) ? 1 : 0;
    }
    CHECK (numBlack > 50);
}

TEST_CASE ("The piano roll's tools change the selected notes or all notes", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->getChannels().back();
    const Pattern lead = ui.project->getPatterns().back();
    ui.context.selectPattern (lead.getId());
    ui.context.selectChannel (pad.getId());
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    Pattern pattern = lead;
    NoteList list = pattern.getNoteList (pad.getId(), true, nullptr);
    const Note note = list.addNote (kPpq / 4 + 50, kPpq / 2, 60, 0.5f, nullptr);
    roll.runCommand (EditCommand::SelectAll);
    const juce::ModifierKeys command (juce::ModifierKeys::commandModifier);

    CHECK (roll.shortcutPressed (juce::KeyPress ('q', command, 0)));
    CHECK (note.getStart() == kPpq / 4);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (note.getStart() == kPpq / 4 + 50);

    CHECK (roll.shortcutPressed (juce::KeyPress ('u', command, 0)));
    CHECK (list.getNotes().size() == 2);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (list.getNotes().size() == 1);

    CHECK_FALSE (roll.shortcutPressed (juce::KeyPress ('l', command, 0)));
    CHECK_FALSE (roll.runTool (8));

    CHECK (roll.runTool (2));
    NoteToolWindow* window = roll.getToolWindow();
    REQUIRE (window != nullptr);
    window->setValue (1, 0.5);
    CHECK (note.getStart() == kPpq / 4 + 25);
    window->accept();
    CHECK (note.getStart() == kPpq / 4 + 25);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (note.getStart() == kPpq / 4 + 50);
}

TEST_CASE ("The chord stamp places and moves whole chords", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->getChannels().back();
    const Pattern lead = ui.project->getPatterns().back();
    ui.context.selectPattern (lead.getId());
    ui.context.selectChannel (pad.getId());
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    roll.setChord (1);

    const juce::Point<int> position (150, 200);
    drag (roll, position, position.translated (42, 0));
    Pattern pattern = lead;
    const std::vector<Note> notes = pattern.getNoteList (pad.getId(), false, nullptr).getNotes();
    REQUIRE (notes.size() == 3);
    CHECK (notes[1].getKey() == notes[0].getKey() + 3);
    CHECK (notes[2].getKey() == notes[0].getKey() + 7);
    for (const Note& note : notes)
    {
        CHECK (note.getStart() == notes[0].getStart());
        CHECK (note.getStart() >= kPpq);
    }
    CHECK (ui.project->getUndoManager().undo());
    CHECK (countNotes (lead, pad) == 0);

    roll.setChord (-1);
    click (roll, position);
    CHECK (countNotes (lead, pad) == 1);
}

TEST_CASE ("The piano roll edits pan, release, fine pitch and colours of notes", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->getChannels().back();
    const Pattern lead = ui.project->getPatterns().back();
    ui.context.selectPattern (lead.getId());
    ui.context.selectChannel (pad.getId());
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    roll.setVisible (true);
    const juce::Point<int> position (150, 200);
    click (roll, position);
    Pattern pattern = lead;
    NoteList list = pattern.getNoteList (pad.getId(), false, nullptr);
    REQUIRE (list.getNotes().size() == 1);
    const Note note = list.getNotes().front();
    juce::Component* canvas = roll.getComponentAt (position);

    SECTION ("the lane shows the chosen setting")
    {
        roll.setLane (NoteLane::Pan);
        for (int column = 100; column < 200; column += 2)
        {
            click (roll, {column, 381});
            if (!juce::approximatelyEqual (note.getPan(), 0.0f))
                break;
        }
        CHECK (note.getPan() > 0.8f);
        CHECK (note.getVelocity() == 0.78f);
        CHECK (ui.project->getUndoManager().undo());
        CHECK (note.getPan() == 0.0f);
    }
    SECTION ("a double click opens the note's settings")
    {
        const juce::Point<float> local = canvas->getLocalPoint (&roll, position).toFloat();
        canvas->mouseDoubleClick (makeEvent (*canvas, local, local, kLeft));
        CHECK (roll.getToolWindow() == nullptr);
        Note (note).setColourIndex (0, nullptr);
        juce::Thread::sleep (1100);
        canvas->mouseDoubleClick (makeEvent (*canvas, local, local, kLeft));
        NoteToolWindow* window = roll.getToolWindow();
        REQUIRE (window != nullptr);
        CHECK (window->getValue (0) == static_cast<double> (note.getKey()));
        const int key = note.getKey();
        window->setValue (3, 1.0);
        window->setValue (5, 3.0);
        CHECK (note.getRelease() == 1.0f);
        window->accept();
        CHECK (note.getKey() == key);
        CHECK (note.getColourIndex() == 3);
        CHECK (note.getVelocity() == 0.78f);
        CHECK (ui.project->getUndoManager().undo());
        CHECK (note.getRelease() == 0.5f);
        CHECK (note.getColourIndex() == 0);
    }
    SECTION ("colours for new notes, colouring and selecting by colour")
    {
        CHECK (roll.runTool (100 + 4));
        click (roll, position.translated (84, 0));
        REQUIRE (list.getNotes().size() == 2);
        CHECK (list.getNotes().back().getColourIndex() == 4);
        roll.runCommand (EditCommand::SelectAll);
        CHECK (roll.runTool (200 + 2));
        for (const Note& each : list.getNotes())
        {
            CHECK (each.getColourIndex() == 2);
        }
        CHECK (ui.project->getUndoManager().undo());
        CHECK (roll.runTool (300 + 4));
        CHECK (roll.runCommand (EditCommand::Delete));
        CHECK (list.getNotes().size() == 1);
        CHECK (list.getNotes().front().getColourIndex() == 0);
    }
}

TEST_CASE ("The piano roll copies notes with Shift+drag and selects with double clicks", "[ui][pianoroll]")
{
    UiFixture ui;
    const Channel pad = ui.project->getChannels().back();
    const Pattern lead = ui.project->getPatterns().back();
    ui.context.selectPattern (lead.getId());
    ui.context.selectChannel (pad.getId());
    PianoRoll roll (ui.context);
    roll.setSize (640, 460);
    roll.setVisible (true);
    Pattern pattern = lead;
    const juce::Point<int> position (150, 200);
    juce::Component* canvas = roll.getComponentAt (position);
    const juce::KeyPress deleteKey (juce::KeyPress::deleteKey);
    const auto notes = [&] { return pattern.getNoteList (pad.getId(), true, nullptr).getNotes(); };

    SECTION ("Shift+drag copies notes")
    {
        click (roll, position);
        const juce::ModifierKeys shift (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
        drag (roll, position.translated (5, 0), position.translated (5 + 84, 0), shift);
        std::vector<Note> copies = notes();
        REQUIRE (copies.size() == 2);
        std::sort (copies.begin(), copies.end(), [] (const Note& a, const Note& b) { return a.getStart() < b.getStart(); });
        CHECK (copies[1].getStart() > copies[0].getStart());
        CHECK (ui.project->getUndoManager().undo());
        CHECK (notes().size() == 1);
    }
    SECTION ("a double click on a key selects its notes")
    {
        click (roll, position);
        click (roll, position.translated (120, 0));
        click (roll, position.translated (60, -30));
        const juce::Point<float> key = canvas->getLocalPoint (&roll, juce::Point<int> (30, 200)).toFloat();
        canvas->mouseDoubleClick (makeEvent (*canvas, key, key, kLeft));
        CHECK (canvas->keyPressed (deleteKey));
        REQUIRE (notes().size() == 1);
    }
    SECTION ("a double click on another channel's note switches to it")
    {
        click (roll, position);
        const Note own = notes().front();
        const Channel other = ui.project->getChannels().front();
        pattern.getNoteList (other.getId(), true, nullptr).addNote (own.getStart(), own.getLength(), own.getKey(), 0.8f, nullptr);
        pattern.getNoteList (pad.getId(), false, nullptr).removeNote (own, nullptr);
        const juce::Point<float> local = canvas->getLocalPoint (&roll, position.translated (8, 0)).toFloat();
        canvas->mouseDoubleClick (makeEvent (*canvas, local, local, kLeft));
        CHECK (ui.context.getSelectedChannel().getId() == other.getId());
    }
}
