#include "content/StarterKit.h"
#include "instruments/Instruments.h"
#include "ui/Assets.h"
#include "ui/ChannelActions.h"
#include "ui/ChannelRack.h"
#include "ui/DemoProject.h"
#include "ui/MainComponent.h"
#include "ui/PianoRoll.h"
#include "ui/PlaylistView.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>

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
    const juce::Point<int> secondStep (218 + stepWidth + stepWidth / 2, 43);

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
    ui.context.selectChannel (pad.getId());
    ui.context.selectPattern (lead.getId());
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

    drag (roll, position, position.translated (42, -30));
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
        CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::F9Key)));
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
}

TEST_CASE ("Soloing a channel restores the previous mutes", "[ui][rack]")
{
    UiFixture ui;
    std::vector<Channel> channels = ui.project->getChannels();
    channels[2].setMuted (true, nullptr);

    ui.context.toggleChannelSolo (channels[2].getId());
    CHECK_FALSE (channels[2].isMuted());
    CHECK (channels[0].isMuted());
    ui.context.toggleChannelSolo (channels[0].getId());
    CHECK_FALSE (channels[0].isMuted());
    CHECK (channels[2].isMuted());
    ui.context.toggleChannelSolo (channels[0].getId());
    CHECK_FALSE (channels[0].isMuted());
    CHECK_FALSE (channels[1].isMuted());
    CHECK (channels[2].isMuted());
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
    CHECK (ui.project->getChannels().size() == channels + 1);
    CHECK (ui.project->getPatterns().size() == patterns + 1);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getChannels().size() == channels);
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
    ChannelRack refreshed (ui.context);
    refreshed.setSize (900, 340);
    drag (refreshed, line, line.translated (-40, 0), alt);
    CHECK (drums.getLengthTicks() == bar - kStepTicks * 2);
}

TEST_CASE ("Sounds dropped between two channels are inserted there", "[ui][rack]")
{
    registerInstrumentBuiltins();
    UiFixture ui;
    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    const Asset asset{Asset::Kind::Sound, "/missing/Snare.wav", "Snare"};
    const std::vector<Channel> before = ui.project->getChannels();

    rack.itemDropped ({asset.toDescription(), &rack, {100, 30 + 26 * 2 + 3}});
    CHECK (ui.project->getChannels().size() == before.size() + 1);
    CHECK (ui.project->getChannels()[2].getName() == "Snare");
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getChannels().size() == before.size());

    rack.itemDropped ({asset.toDescription(), &rack, {100, 32}});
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
}

TEST_CASE ("Shift makes value changes much finer", "[ui][controls]")
{
    UiFixture ui;
    const juce::ModifierKeys shift (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    ValueBox tempo (ui.context, "Tempo", {10.0, 999.0}, 0.1, 130.0, 0.25);
    tempo.setSize (62, 28);
    drag (tempo, {30, 20}, {30, -20});
    CHECK (std::abs (tempo.getValue() - 146.0) < 0.2);
    tempo.setValue (130.0, juce::dontSendNotification);
    drag (tempo, {30, 20}, {30, -20}, shift);
    CHECK (std::abs (tempo.getValue() - 131.6) < 0.2);

    ParameterSlider fader (ui.context, "Volume", juce::Slider::LinearVertical, {0.0, 1.0}, 0.8);
    fader.setSize (24, 220);
    click (fader, {12, 200}, shift);
    CHECK (std::abs (fader.getValue() - 0.8) < 0.01);
    click (fader, {12, 200});
    CHECK (fader.getValue() < 0.2);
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
