#include "instruments/Instruments.h"
#include "ui/ChannelActions.h"
#include "ui/ChannelRack.h"
#include "ui/DemoProject.h"
#include "ui/InstrumentPanel.h"
#include "ui/MainComponent.h"
#include "ui/MixerView.h"
#include "ui/ObjectActions.h"
#include "ui/PianoRoll.h"
#include "ui/PlaylistView.h"
#include "ui/SyntraLookAndFeel.h"
#include "ui/Workspace.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace syntra;

namespace
{
const juce::Point<int> kLeftward (-1, 0);
const juce::Point<int> kRightward (1, 0);
const juce::Point<int> kUpward (0, -1);
const juce::Point<int> kDownward (0, 1);
const juce::ModifierKeys kNone;
const juce::ModifierKeys kShift (juce::ModifierKeys::shiftModifier);

struct KeyboardFixture
{
    KeyboardFixture() { juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel); }
    ~KeyboardFixture() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

    std::vector<Note> getNotes (const Channel& channel)
    {
        Pattern pattern = context.getSelectedPattern();
        const NoteList list = pattern.getNoteList (channel.getId(), false, nullptr);
        return list.isValid() ? list.getNotes() : std::vector<Note>();
    }

    SyntraLookAndFeel lookAndFeel;
    std::unique_ptr<Project> project = createDemoProject();
    std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    UiContext context{*project, *engine};
};
} // namespace

TEST_CASE ("The nearest neighbour lies in the pressed direction", "[ui][keyboard]")
{
    const std::vector<juce::Rectangle<int>> areas{{0, 0, 100, 100}, {100, 0, 100, 100}, {0, 100, 200, 100}, {200, 0, 50, 200}};
    CHECK (findNeighbour (areas, 0, kRightward) == 1);
    CHECK (findNeighbour (areas, 1, kRightward) == 3);
    CHECK (findNeighbour (areas, 0, kDownward) == 2);
    CHECK (findNeighbour (areas, 3, kRightward) == -1);
    CHECK (findNeighbour (areas, 0, kUpward) == -1);
    CHECK (findNeighbour ({}, 0, kUpward) == -1);
}

TEST_CASE ("The mixer is played with the arrow keys", "[ui][keyboard]")
{
    KeyboardFixture ui;
    MixerView mixer (ui.context);
    mixer.setSize (760, 400);
    MixerInsert master = ui.project->getInsert (0);
    const float before = master.getVolume();

    mixer.arrowPressed (kDownward, kNone);
    CHECK (master.getVolume() < before);
    mixer.arrowPressed (kUpward, kNone);
    CHECK (std::abs (master.getVolume() - before) < 0.001f);
    mixer.arrowPressed (kRightward, kNone);
    CHECK (ui.context.getSelectedInsert() == 1);

    CHECK (mixer.enterPressed());
    CHECK (mixer.enterPressed());
    const float first = ui.project->getInsert (1).getVolume();
    mixer.arrowPressed (kDownward, kShift);
    CHECK (ui.project->getInsert (1).getVolume() < first);
    CHECK (ui.project->getInsert (1).getVolume() > first - 0.01f);
    CHECK (mixer.escapePressed());

    mixer.arrowPressed (kUpward, kNone);
    mixer.enterPressed();
    mixer.arrowPressed (kRightward, kNone);
    CHECK (ui.project->getInsert (1).getPan() > 0.0f);
    CHECK (ui.context.getSelectedInsert() == 1);
    CHECK (mixer.escapePressed());
    CHECK (mixer.escapePressed());
    CHECK_FALSE (mixer.escapePressed());
    mixer.arrowPressed (kRightward, kNone);
    CHECK (ui.context.getSelectedInsert() == 2);
}

TEST_CASE ("Steps and channel knobs are edited with the keyboard", "[ui][keyboard]")
{
    KeyboardFixture ui;
    ui.context.selectPattern (ui.project->getPatterns().front().getId());
    const Channel kick = ui.project->getChannels().front();
    ui.context.selectChannel (kick.getId());
    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    const size_t before = ui.getNotes (kick).size();

    CHECK (rack.enterPressed());
    CHECK (ui.getNotes (kick).size() == before);
    rack.arrowPressed (kRightward, kNone);
    rack.enterPressed();
    const size_t toggled = ui.getNotes (kick).size();
    CHECK (toggled != before);
    rack.enterPressed();
    CHECK (ui.getNotes (kick).size() == before);

    for (int i = 0; i < 4; ++i)
    {
        rack.arrowPressed (kLeftward, kNone);
    }
    const float volume = ui.project->getChannels().front().getVolume();
    rack.enterPressed();
    rack.arrowPressed (kDownward, kNone);
    CHECK (ui.project->getChannels().front().getVolume() < volume);
    CHECK (ui.context.getSelectedChannel().getId() == kick.getId());
    CHECK (rack.escapePressed());
    rack.arrowPressed (kDownward, kNone);
    CHECK (ui.context.getSelectedChannel().getId() != kick.getId());
    CHECK (rack.escapePressed());
    CHECK_FALSE (rack.escapePressed());
}

TEST_CASE ("Shift and the arrow keys select steps", "[ui][keyboard]")
{
    KeyboardFixture ui;
    ui.context.selectPattern (ui.project->getPatterns().front().getId());
    const Channel kick = ui.project->getChannels().front();
    ui.context.selectChannel (kick.getId());
    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    REQUIRE_FALSE (ui.getNotes (kick).empty());

    rack.enterPressed();
    for (int i = 0; i < 15; ++i)
    {
        rack.arrowPressed (kRightward, kShift);
    }
    CHECK (rack.runCommand (EditCommand::Delete));
    CHECK (ui.getNotes (kick).empty());
}

TEST_CASE ("Notes are placed, moved and deleted with the keyboard", "[ui][keyboard]")
{
    KeyboardFixture ui;
    const Channel kick = ui.project->getChannels().front();
    ui.context.selectPattern (ui.project->addPattern ("Keys", nullptr).getId());
    ui.context.selectChannel (kick.getId());
    PianoRoll roll (ui.context);
    roll.setSize (800, 460);

    CHECK (roll.enterPressed());
    CHECK (ui.getNotes (kick).empty());
    roll.arrowPressed (kRightward, kNone);
    roll.enterPressed();
    REQUIRE (ui.getNotes (kick).size() == 1);
    const Note note = ui.getNotes (kick).front();
    const int key = note.getKey();
    CHECK (note.getStart() == kPpq / 4);

    roll.enterPressed();
    roll.arrowPressed (kUpward, kNone);
    roll.arrowPressed (kRightward, kNone);
    CHECK (note.getKey() == key + 1);
    CHECK (note.getStart() == kPpq / 2);
    CHECK (roll.enterPressed());
    roll.arrowPressed (kUpward, kNone);
    CHECK (note.getKey() == key + 1);
    roll.arrowPressed (kDownward, kNone);
    CHECK (roll.runCommand (EditCommand::Delete));
    CHECK (ui.getNotes (kick).empty());
}

TEST_CASE ("Clips are placed with the keyboard and the pattern list is reached from the timeline", "[ui][keyboard]")
{
    KeyboardFixture ui;
    PlaylistView playlist (ui.context);
    playlist.setSize (900, 460);
    const std::vector<Pattern> patterns = ui.project->getPatterns();
    const int track = static_cast<int> (ui.project->getTracks().size()) - 1;
    const size_t before = ui.project->getClips().size();

    playlist.arrowPressed (kDownward, kNone);
    CHECK (ui.context.getSelectedPattern().getId() == patterns[1].getId());
    playlist.arrowPressed (kRightward, kNone);
    for (int i = 0; i < track; ++i)
    {
        playlist.arrowPressed (kDownward, kNone);
    }
    CHECK (ui.context.getSelectedPattern().getId() == patterns[1].getId());
    playlist.arrowPressed (kRightward, kNone);
    playlist.enterPressed();
    REQUIRE (ui.project->getClips().size() == before + 1);
    const Clip clip = ui.project->getClips().back();
    CHECK (clip.getTrack() == track);
    CHECK (clip.getStart() == kPpq * 4);
    CHECK (clip.getRefId() == patterns[1].getId());

    playlist.arrowPressed (kLeftward, kNone);
    playlist.arrowPressed (kLeftward, kNone);
    playlist.enterPressed();
    CHECK (ui.project->getTracks().back().isMuted());
    playlist.arrowPressed (kLeftward, kNone);
    playlist.arrowPressed (kUpward, kNone);
    CHECK (ui.context.getSelectedPattern().getId() == patterns[0].getId());
}

TEST_CASE ("Synth controls are reached with the keyboard", "[ui][keyboard]")
{
    registerInstrumentBuiltins();
    KeyboardFixture ui;
    const Channel lead = ui.project->getChannels()[6];
    ui.context.selectChannel (lead.getId());
    InstrumentPanel panel (ui.context);
    panel.setSize (680, 480);
    BuiltinProcessor* synth = dynamic_cast<BuiltinProcessor*> (ui.engine->getChannelProcessor (lead.getId()));
    REQUIRE (synth != nullptr);
    const auto getState = [synth]
    {
        std::vector<float> values;
        for (const juce::AudioProcessorParameter* parameter : synth->getParameters())
        {
            values.push_back (parameter->getValue());
        }
        return values;
    };

    const std::vector<float> before = getState();
    panel.arrowPressed (kDownward, kNone);
    panel.arrowPressed (kDownward, kNone);
    CHECK (getState() == before);
    for (int i = 0; i < 6 && getState() == before; ++i)
    {
        panel.enterPressed();
        panel.arrowPressed (kUpward, kNone);
        panel.arrowPressed (kDownward, kNone);
        panel.arrowPressed (kDownward, kNone);
        panel.escapePressed();
        panel.arrowPressed (kRightward, kNone);
    }
    CHECK (getState() != before);
}

TEST_CASE ("Tab and the arrow keys choose a panel", "[ui][keyboard]")
{
    KeyboardFixture ui;
    Workspace workspace (ui.context);
    const std::array<PanelId, 4> ids{PanelId::ChannelRack, PanelId::Playlist, PanelId::PianoRoll, PanelId::Mixer};
    for (const PanelId id : ids)
    {
        workspace.addPanel (id, "Panel", Icon::Note, std::make_unique<juce::Component>());
    }
    workspace.setSize (1200, 800);
    workspace.resetLayout();
    workspace.selectPanel (PanelId::ChannelRack);

    workspace.stepChoice (1);
    CHECK (workspace.getChoice() == PanelId::ChannelRack);
    std::set<PanelId> seen;
    for (size_t i = 0; i < ids.size(); ++i)
    {
        workspace.stepChoice (1);
        seen.insert (*workspace.getChoice());
    }
    CHECK (seen.size() == ids.size());
    CHECK (workspace.getActivePanel() == PanelId::ChannelRack);

    workspace.stepChoice (1);
    const std::optional<PanelId> other = workspace.getChoice();
    workspace.finishChoosing (false);
    CHECK_FALSE (workspace.isChoosing());
    CHECK (workspace.getActivePanel() == PanelId::ChannelRack);

    workspace.stepChoice (1);
    workspace.stepChoice (1);
    workspace.finishChoosing (true);
    CHECK (other.has_value());
    CHECK (workspace.getActivePanel() != PanelId::ChannelRack);

    workspace.toggleFullscreen (PanelId::Mixer);
    workspace.stepChoice (1);
    CHECK_FALSE (workspace.isPanelFullscreen (PanelId::Mixer));
    workspace.finishChoosing (false);
    CHECK (workspace.isPanelFullscreen (PanelId::Mixer));
}

TEST_CASE ("The main window sends Tab, Enter and Escape to the panels", "[ui][keyboard]")
{
    KeyboardFixture ui;
    MainComponent main (*ui.project, *ui.engine);
    main.setSize (1400, 900);
    main.showPanel ("mixer");
    const float before = ui.project->getInsert (0).getVolume();
    CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (ui.project->getInsert (0).getVolume() < before);

    CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::tabKey)));
    const float changed = ui.project->getInsert (0).getVolume();
    CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (juce::approximatelyEqual (ui.project->getInsert (0).getVolume(), changed));
    CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (ui.project->getInsert (0).getVolume() > changed);
    CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK (main.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
}

TEST_CASE ("Deleting a channel or pattern asks first", "[ui][delete]")
{
    KeyboardFixture ui;
    ui.context.asksBeforeDeleting = true;
    juce::String message;
    int answer = 0;
    ui.context.showMessage = [&] (const juce::MessageBoxOptions& options, std::function<void (int)> onResult)
    {
        message = options.getMessage();
        onResult (answer);
    };

    SECTION ("channel")
    {
        ChannelRack rack (ui.context);
        rack.setSize (670, 340);
        const std::vector<Channel> channels = ui.project->getChannels();
        ui.context.selectChannel (channels[1].getId());
        CHECK (rack.runCommand (EditCommand::Delete));
        CHECK (message.contains ("\"" + channels[1].getName() + "\""));
        CHECK (ui.project->getChannels().size() == channels.size());

        answer = 1;
        CHECK (rack.runCommand (EditCommand::Delete));
        CHECK (ui.project->getChannels().size() == channels.size() - 1);
        CHECK (ui.context.getSelectedChannel().getId() == channels[2].getId());
        CHECK (ui.project->getUndoManager().undo());
        CHECK (ui.project->getChannels()[1].getId() == channels[1].getId());
    }
    SECTION ("pattern")
    {
        PlaylistView playlist (ui.context);
        playlist.setSize (760, 460);
        const std::vector<Pattern> patterns = ui.project->getPatterns();
        const size_t clips = ui.project->getClips().size();
        ui.context.selectPattern (patterns.front().getId());
        CHECK (playlist.runCommand (EditCommand::Delete));
        CHECK (message.contains ("\"" + patterns.front().getName() + "\""));
        CHECK (ui.project->getPatterns().size() == patterns.size());

        answer = 1;
        CHECK (playlist.runCommand (EditCommand::Delete));
        CHECK (ui.project->getPatterns().size() == patterns.size() - 1);
        CHECK (ui.project->getClips().size() < clips);
        CHECK (ui.context.getSelectedPattern().getId() == patterns[1].getId());
        CHECK (ui.project->getUndoManager().undo());
        CHECK (ui.project->getPatterns().size() == patterns.size());
        CHECK (ui.project->getClips().size() == clips);
    }
    SECTION ("the last pattern is replaced by an empty one")
    {
        for (const Pattern& pattern : ui.project->getPatterns())
        {
            deletePattern (ui.context, pattern.getId());
        }
        REQUIRE (ui.project->getPatterns().size() == 1);
        CHECK (ui.context.getSelectedPattern().getId() == ui.project->getPatterns().front().getId());
    }
}

TEST_CASE ("Deleting a channel or pattern does not ask by default and can be undone", "[ui][delete]")
{
    KeyboardFixture ui;
    int questions = 0;
    ui.context.showMessage = [&questions] (const juce::MessageBoxOptions&, std::function<void (int)>) { ++questions; };
    const size_t channels = ui.project->getChannels().size();
    const size_t patterns = ui.project->getPatterns().size();

    askToDeleteChannel (ui.context, ui.project->getChannels().front().getId());
    CHECK (ui.project->getChannels().size() == channels - 1);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getChannels().size() == channels);

    askToDeletePattern (ui.context, ui.project->getPatterns().front().getId());
    CHECK (ui.project->getPatterns().size() == patterns - 1);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (ui.project->getPatterns().size() == patterns);
    CHECK (questions == 0);
}

TEST_CASE ("A cloned pattern has the same notes and its own id", "[ui][delete]")
{
    KeyboardFixture ui;
    Pattern source = ui.project->getPatterns().front();
    Pattern clone = clonePattern (*ui.project, source, nullptr);
    const Channel kick = ui.project->getChannels().front();
    CHECK (clone.getId() != source.getId());
    CHECK (ui.project->getPatterns()[1].getId() == clone.getId());
    CHECK (clone.getLengthTicks() == source.getLengthTicks());
    CHECK (clone.getNoteList (kick.getId(), false, nullptr).getNotes().size() ==
           source.getNoteList (kick.getId(), false, nullptr).getNotes().size());
}

TEST_CASE ("The arrow keys jump through the song when nothing is selected", "[ui][keyboard]")
{
    KeyboardFixture ui;
    PlaylistView playlist (ui.context);
    playlist.setSize (900, 460);
    ui.context.setPlayMode (PlayMode::Song);
    ui.engine->setPositionTicks (0);
    const double bpm = ui.engine->getTransportState().bpm;
    const juce::int64 jump = std::llround (5.0 * bpm / 60.0 * kPpq);
    const std::vector<Clip> clips = ui.project->getClips();
    const juce::int64 firstStart = clips.front().getStart();

    playlist.arrowPressed (kRightward, kNone);
    CHECK (ui.engine->getTransportState().tick == jump);
    playlist.arrowPressed (kRightward, kNone);
    CHECK (ui.engine->getTransportState().tick == jump * 2);
    playlist.arrowPressed (kLeftward, kNone);
    CHECK (ui.engine->getTransportState().tick == jump);
    playlist.arrowPressed (kLeftward, kNone);
    playlist.arrowPressed (kLeftward, kNone);
    CHECK (ui.engine->getTransportState().tick == 0);

    playlist.enterPressed();
    playlist.escapePressed();
    playlist.runCommand (EditCommand::SelectAll);
    playlist.arrowPressed (kRightward, kNone);
    CHECK (ui.engine->getTransportState().tick == 0);
    CHECK (clips.front().getStart() > firstStart);
}

TEST_CASE ("The arrow keys jump by bars or beats in a short pattern", "[ui][keyboard]")
{
    KeyboardFixture ui;
    const std::vector<Pattern> patterns = ui.project->getPatterns();
    PianoRoll roll (ui.context);
    roll.setSize (800, 460);
    ui.context.setPlayMode (PlayMode::Pattern);

    ui.context.selectPattern (patterns.back().getId());
    REQUIRE (patterns.back().getLengthTicks() == kPpq * 16);
    ui.engine->setPositionTicks (0);
    roll.arrowPressed (kRightward, kNone);
    CHECK (ui.engine->getTransportState().tick == kPpq * 4);

    ui.context.selectPattern (patterns.front().getId());
    REQUIRE (patterns.front().getLengthTicks() == kPpq * 4);
    ui.engine->setPositionTicks (0);
    roll.arrowPressed (kRightward, kNone);
    CHECK (ui.engine->getTransportState().tick == kPpq);
    roll.arrowPressed (kLeftward, kNone);
    CHECK (ui.engine->getTransportState().tick == 0);
}

TEST_CASE ("Ctrl+Shift+A releases the selection", "[ui][keyboard]")
{
    KeyboardFixture ui;
    MainComponent main (*ui.project, *ui.engine);
    main.setSize (1180, 700);
    const juce::KeyPress selectAll ('a', juce::ModifierKeys::commandModifier, 0);
    const juce::KeyPress deselectAll ('a', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    const juce::KeyPress cut ('x', juce::ModifierKeys::commandModifier, 0);
    const size_t clips = ui.project->getClips().size();
    const char* panel = GENERATE ("playlist", "piano_roll", "channel_rack");
    main.showPanel (panel);
    const juce::String wanted (panel);
    REQUIRE (main.getWorkspace().getActivePanel() ==
             (wanted == "playlist" ? PanelId::Playlist : (wanted == "piano_roll" ? PanelId::PianoRoll : PanelId::ChannelRack)));
    const juce::String notes = main.getContext().getSelectedPattern().getTree().toXmlString();
    INFO (panel);
    CHECK (main.keyPressed (selectAll));
    CHECK (main.keyPressed (deselectAll));
    CHECK_FALSE (main.keyPressed (cut));
    CHECK (ui.project->getClips().size() == clips);
    CHECK (main.getContext().getSelectedPattern().getTree().toXmlString() == notes);
    CHECK (main.keyPressed (selectAll));
    CHECK (main.keyPressed (cut));
}

TEST_CASE ("Ctrl and the arrow keys move the selected notes by octaves", "[ui][keyboard]")
{
    KeyboardFixture ui;
    const juce::ModifierKeys control (juce::ModifierKeys::commandModifier);
    const Channel lead = ui.project->getChannels()[6];
    ui.context.selectPattern (ui.project->getPatterns()[3].getId());
    ui.context.selectChannel (lead.getId());
    PianoRoll roll (ui.context);
    roll.setSize (700, 400);
    const int key = ui.getNotes (lead).front().getKey();
    REQUIRE (roll.runCommand (EditCommand::SelectAll));
    CHECK (roll.arrowPressed (kUpward, control));
    CHECK (ui.getNotes (lead).front().getKey() == key + 12);
    CHECK (roll.arrowPressed (kDownward, control));
    CHECK (roll.arrowPressed (kDownward, control));
    CHECK (ui.getNotes (lead).front().getKey() == key - 12);
    CHECK (roll.arrowPressed (kUpward, kNone));
    CHECK (ui.getNotes (lead).front().getKey() == key - 11);
}
