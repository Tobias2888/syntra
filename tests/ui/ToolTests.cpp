#include "io/Render.h"
#include "ui/ChannelActions.h"
#include "ui/ChannelRack.h"
#include "ui/ClipJoin.h"
#include "ui/ClipTools.h"
#include "ui/DemoProject.h"
#include "ui/MainComponent.h"
#include "ui/NameText.h"
#include "ui/NoteEdits.h"
#include "ui/PianoRoll.h"
#include "ui/PlaylistView.h"
#include "ui/SongNotes.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

using namespace syntra;

namespace
{
constexpr juce::int64 kBar = kPpq * 4;
const juce::ModifierKeys kLeft (juce::ModifierKeys::leftButtonModifier);

struct ToolFixture
{
    ToolFixture()
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        channel = project->addChannel ("Horns", "builtin:synth", nullptr);
        pattern = project->addPattern ("Song part", nullptr);
        pattern.setLengthTicks (kBar, nullptr);
        list = pattern.getNoteList (channel.getId(), true, nullptr);
        context.selectPattern (pattern.getId());
        context.selectChannel (channel.getId());
    }
    ~ToolFixture() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

    Clip addClip (int track, juce::int64 start, juce::int64 length)
    {
        return project->addClip ("pattern", pattern.getId(), track, start, length, nullptr);
    }

    SyntraLookAndFeel lookAndFeel;
    std::unique_ptr<Project> project = createEmptyProject();
    std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    UiContext context{*project, *engine};
    Channel channel;
    Pattern pattern;
    NoteList list;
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

juce::Point<int> getPlaylistPoint (juce::int64 tick, int track)
{
    return {128 + 112 + juce::roundToInt (static_cast<double> (tick) * 0.0125), 36 + 22 + 48 * track + 30};
}
} // namespace

TEST_CASE ("Slide notes bend the note they touch and keep its new pitch", "[ui][slide]")
{
    const std::vector<NoteSpan> spans{{0, 960, 60, 0.8f, false}, {240, 480, 64, 0.8f, true}, {720, 1200, 57, 0.8f, true}, {1500, 1600, 70, 0.8f, true}};
    const NoteTrace trace = traceNotes (spans);
    REQUIRE (trace.heard.size() == 1);
    const HeardNote& note = trace.heard.front();
    CHECK (note.slides());
    CHECK (note.points == std::vector<PitchPoint>{{0.0, 60.0f}, {240.0, 60.0f}, {480.0, 64.0f}, {720.0, 64.0f}, {960.0, 57.0f}});
    CHECK (juce::approximatelyEqual (note.getKeyAt (360.0), 62.0f));
    CHECK (juce::approximatelyEqual (note.getKeyAt (600.0), 64.0f));
    REQUIRE (trace.unheardSlides.size() == 1);
    CHECK (trace.unheardSlides.front().key == 70);
    CHECK (trace.getKeyRange() == juce::Range<float> (57.0f, 70.0f));
}

TEST_CASE ("A slide at the start of a note replaces its pitch at once", "[ui][slide]")
{
    const NoteTrace trace = traceNotes ({{0, 960, 60, 0.8f, false}, {0, 480, 72, 0.8f, true}, {240, 600, 48, 0.8f, true}});
    REQUIRE (trace.heard.size() == 1);
    CHECK (trace.unheardSlides.empty());
    CHECK (trace.heard.front().points == std::vector<PitchPoint>{{0.0, 60.0f}, {240.0, 66.0f}, {600.0, 48.0f}, {960.0, 48.0f}});
}

TEST_CASE ("The notes of the song follow clips, repeats, speed and mutes", "[ui][show]")
{
    ToolFixture ui;
    ui.list.addNote (0, 240, 60, 0.8f, nullptr);
    ui.list.addNote (kPpq * 2, 240, 64, 0.8f, nullptr);
    Clip clip = ui.addClip (2, kBar, kBar + kPpq);
    clip.setOffset (kPpq, nullptr);

    std::vector<SongNote> notes = collectSongNotes (*ui.project);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].note.span.start == kBar + kPpq);
    CHECK (notes[0].note.span.key == 64);
    CHECK (notes[1].note.span.start == kBar + kPpq * 3);
    CHECK (notes[0].track == 2);

    clip.setOffset (0, nullptr);
    clip.setSpeed (2.0, nullptr);
    clip.setLength (kBar / 2, nullptr);
    notes = collectSongNotes (*ui.project);
    REQUIRE (notes.size() == 2);
    CHECK (notes[1].note.span.start == kBar + kPpq);
    CHECK (notes[1].note.span.end == kBar + kPpq + 120);

    clip.setMuted (true, nullptr);
    CHECK (collectSongNotes (*ui.project).empty());
    clip.setMuted (false, nullptr);
    ui.channel.setMuted (true, nullptr);
    CHECK (collectSongNotes (*ui.project).empty());
}

TEST_CASE ("Tracks light up while something sounds on them", "[ui][playlist]")
{
    ToolFixture ui;
    ui.list.addNote (0, kPpq, 60, 0.8f, nullptr);
    ui.addClip (1, 0, kBar);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    TransportState transport;
    transport.playing = true;
    transport.mode = PlayMode::Song;
    transport.tick = kPpq / 2;
    playlist.lightTracks (transport);
    CHECK (juce::exactlyEqual (playlist.getTrackLight (1), 1.0f));
    CHECK (juce::exactlyEqual (playlist.getTrackLight (0), 0.0f));

    transport.tick = kPpq * 2;
    playlist.lightTracks (transport);
    CHECK (playlist.getTrackLight (1) < 1.0f);
    for (int i = 0; i < 60; ++i)
    {
        playlist.lightTracks (transport);
    }
    CHECK (juce::exactlyEqual (playlist.getTrackLight (1), 0.0f));
}

TEST_CASE ("The slice tool cuts every clip the line crosses", "[ui][playlist][tools]")
{
    ToolFixture ui;
    ui.list.addNote (0, 240, 60, 0.8f, nullptr);
    Clip first = ui.addClip (0, 0, kBar * 4);
    first.setFadeOut (kPpq, nullptr);
    ui.addClip (1, 0, kBar * 4);
    ui.addClip (2, 0, kBar * 4);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.getTools().choose (EditTool::Slice);
    drag (playlist, getPlaylistPoint (kBar * 2 + 100, 0), getPlaylistPoint (kBar * 2 + 100, 1));

    const std::vector<Clip> clips = ui.project->getClips();
    REQUIRE (clips.size() == 5);
    CHECK (first.getLength() == kBar * 2);
    CHECK (first.getFadeOut() == 0);
    CHECK (clips[3].getTrack() == 0);
    CHECK (clips[3].getStart() == kBar * 2);
    CHECK (clips[3].getLength() == kBar * 2);
    CHECK (clips[3].getOffset() == kBar * 2);
    CHECK (clips[3].getFadeOut() == kPpq);
    CHECK (clips[4].getTrack() == 1);
    CHECK (clips[3].getId() != first.getId());

    CHECK (collectSongNotes (*ui.project).size() == 12);
    ui.project->getUndoManager().undo();
    CHECK (ui.project->getClips().size() == 3);
    CHECK (first.getLength() == kBar * 4);
}

TEST_CASE ("The slice line follows the mouse and snaps", "[ui][playlist][pianoroll][tools]")
{
    const juce::ModifierKeys ctrl = kLeft.withFlags (juce::ModifierKeys::commandModifier);
    const juce::ModifierKeys alt = kLeft.withFlags (juce::ModifierKeys::altModifier);
    ToolFixture ui;
    Clip clip = ui.addClip (0, 0, kBar * 4);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.getTools().choose (EditTool::Slice);

    SECTION ("the line moves sideways until the button is released")
    {
        drag (playlist, getPlaylistPoint (kBar, 0), getPlaylistPoint (kBar * 2 + kPpq, 0));
        CHECK (clip.getLength() == kBar * 2 + kPpq);
    }
    SECTION ("Ctrl snaps to bars")
    {
        drag (playlist, getPlaylistPoint (kBar, 0), getPlaylistPoint (kBar * 2 + kPpq, 0), ctrl);
        CHECK (clip.getLength() == kBar * 2);
        CHECK (ui.project->getClips().size() == 2);
    }
    SECTION ("Alt ignores the grid")
    {
        drag (playlist, getPlaylistPoint (kBar, 0), getPlaylistPoint (kBar * 2 + kPpq / 2, 0), alt);
        CHECK (clip.getLength() % kPpq != 0);
    }
    SECTION ("hovering shows the line without cutting")
    {
        playlist.setVisible (true);
        const juce::Point<int> position = getPlaylistPoint (kBar * 2, 0);
        juce::Component* canvas = playlist.getComponentAt (position);
        REQUIRE (canvas != nullptr);
        const juce::Point<float> local = canvas->getLocalPoint (&playlist, position).toFloat();
        const auto getColour = [canvas, local]
        {
            const juce::Image image = canvas->createComponentSnapshot (canvas->getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
            return image.getPixelAt (juce::roundToInt (local.x), juce::roundToInt (local.y));
        };
        const juce::Colour before = getColour();
        canvas->mouseMove (makeEvent (*canvas, local, local, {}));
        CHECK (getColour() != before);
        CHECK (ui.project->getClips().size() == 1);
        canvas->mouseExit (makeEvent (*canvas, local, local, {}));
        CHECK (getColour() == before);
    }
    SECTION ("the piano roll does the same")
    {
        ui.pattern.setLengthTicks (kBar * 4, nullptr);
        ui.list.addNote (0, kBar * 4, 60, 0.8f, nullptr);
        PianoRoll roll (ui.context);
        roll.setSize (900, 460);
        roll.getTools().choose (EditTool::Slice);
        const juce::Point<int> start (8 + 62 + 80, 36 + 22 + (460 - 36 - 22 - 72 - 12) / 2);
        drag (roll, start, start.translated (330, 0), ctrl);
        REQUIRE (ui.list.getNotes().size() == 2);
        CHECK (ui.list.getNotes()[0].getLength() % kBar == 0);
    }
}

TEST_CASE ("The slip tool moves the content and keeps the clip", "[ui][playlist][tools]")
{
    ToolFixture ui;
    Clip clip = ui.addClip (0, 0, kBar * 4);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.getTools().choose (EditTool::Slip);
    drag (playlist, getPlaylistPoint (kBar * 2, 0), getPlaylistPoint (kBar * 2 - kPpq, 0));
    CHECK (clip.getStart() == 0);
    CHECK (clip.getLength() == kBar * 4);
    CHECK (clip.getOffset() == kPpq);

    drag (playlist, getPlaylistPoint (kBar * 2, 0), getPlaylistPoint (kBar * 2 + kPpq * 2, 0));
    CHECK (clip.getOffset() == kBar - kPpq);
}

TEST_CASE ("Menus keep shortcuts and descriptions out of the names", "[ui][menu]")
{
    ToolFixture ui;
    const juce::PopupMenu::Item item = createMenuItem ("Quantise", "Alt+Q", "Moves notes onto the grid");
    CHECK (item.text == "Quantise");
    CHECK (item.shortcutKeyDescription == "Alt+Q");
    juce::TooltipClient* client = dynamic_cast<juce::TooltipClient*> (item.customComponent.get());
    REQUIRE (client != nullptr);
    CHECK (client->getTooltip() == "Moves notes onto the grid");
    CHECK (createMenuItem ("Cut", "Ctrl+X").customComponent == nullptr);

    MainComponent main (*ui.project, *ui.engine);
    juce::MenuBarModel& bar = (juce::MenuBarModel&) main;
    int shortcuts = 0;
    for (int index = 0; index < bar.getMenuBarNames().size(); ++index)
    {
        const juce::PopupMenu menu = bar.getMenuForIndex (index, {});
        for (juce::PopupMenu::MenuItemIterator iterator (menu); iterator.next();)
        {
            CHECK_FALSE (iterator.getItem().text.containsChar ('('));
            shortcuts += iterator.getItem().shortcutKeyDescription.isNotEmpty() ? 1 : 0;
        }
    }
    CHECK (shortcuts == 21);
}

TEST_CASE ("Ctrl+wheel stretches the steps of the channel rack", "[ui][rack]")
{
    ToolFixture ui;
    ui.pattern.setLengthTicks (kBar * 8, nullptr);
    ChannelRack rack (ui.context);
    rack.setSize (670, 340);
    rack.setVisible (true);
    const juce::ModifierKeys ctrl (juce::ModifierKeys::commandModifier);
    const juce::Point<float> left (218.0f, 61.0f);
    const auto roll = [&rack, left] (float amount, juce::ModifierKeys mods)
    {
        juce::MouseWheelDetails wheel{};
        wheel.deltaY = amount;
        rack.mouseWheelMove (makeEvent (rack, left, left, mods), wheel);
    };
    const juce::ValueTree before = ui.project->getState().createCopy();

    roll (-0.5f, ctrl);
    const float narrow = rack.getStepWidth();
    CHECK (narrow < ChannelRack::kStepWidth);
    CHECK (ui.project->getState().isEquivalentTo (before));
    const juce::Point<int> fifth (218 + juce::roundToInt (narrow * (4.0f + 4.0f / 18.0f + 0.5f)), 61);
    drag (rack, fifth, fifth);
    REQUIRE (ui.list.getNotes().size() == 1);
    CHECK (ui.list.getNotes()[0].getStart() == kPpq);

    roll (-20.0f, ctrl);
    CHECK (rack.getStepWidth() * 128.0f * 1.06f < 670.0f - 218.0f);
    roll (40.0f, ctrl);
    CHECK (rack.getStepWidth() > ChannelRack::kStepWidth);
    const float widest = rack.getStepWidth();
    roll (1.0f, {});
    CHECK (juce::exactlyEqual (rack.getStepWidth(), widest));
}

TEST_CASE ("The slip tool moves by whole beats with Ctrl", "[ui][playlist][tools]")
{
    ToolFixture ui;
    Clip clip = ui.addClip (0, 0, kBar * 4);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.getTools().choose (EditTool::Slip);
    const juce::Point<int> from = getPlaylistPoint (kBar * 2, 0);
    drag (playlist, from, getPlaylistPoint (kBar * 2 - kPpq * 5 / 4, 0), kLeft.withFlags (juce::ModifierKeys::commandModifier));
    CHECK (clip.getOffset() == kPpq);
}

TEST_CASE ("Join puts sliced clips back together", "[ui][playlist][join]")
{
    ToolFixture ui;
    ui.list.addNote (0, kBar, 60, 0.8f, nullptr);
    Clip clip = ui.addClip (0, kBar, kBar * 4);
    clip.setFadeIn (kPpq, nullptr);
    clip.setFadeOut (kPpq, nullptr);
    const juce::ValueTree before = clip.getTree().createCopy();
    juce::UndoManager* undo = ui.context.beginEdit ("Slice");
    const Clip second = sliceClips (ui.context, {clip}, kBar * 2 + kPpq, undo).front();
    sliceClips (ui.context, {second}, kBar * 3, undo);
    REQUIRE (ui.project->getClips().size() == 3);

    CHECK (findJoinPartner (ui.context, clip) == second);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.runCommand (EditCommand::SelectAll);
    CHECK (playlist.handleToolKey (juce::KeyPress ('j', juce::ModifierKeys::commandModifier, 0)));
    REQUIRE (ui.project->getClips().size() == 1);
    CHECK (ui.project->getPatterns().size() == 2);
    CHECK (ui.project->getClips().front().getTree().isEquivalentTo (before));
    ui.project->getUndoManager().undo();
    CHECK (ui.project->getClips().size() == 3);
}

TEST_CASE ("Join merges clips of different patterns into a clip of its own", "[ui][playlist][join]")
{
    ToolFixture ui;
    ui.list.addNote (0, kPpq, 60, 0.8f, nullptr);
    ui.list.addNote (kPpq * 3, kPpq * 2, 62, 0.8f, nullptr);
    Pattern other = ui.project->addPattern ("Drop", nullptr);
    other.setLengthTicks (kBar, nullptr);
    other.getNoteList (ui.channel.getId(), true, nullptr).addNote (kPpq, kPpq, 72, 0.5f, nullptr);
    const Clip first = ui.addClip (0, kBar, kBar * 2);
    Clip second = ui.project->addClip ("pattern", other.getId(), 1, kBar * 4, kBar, nullptr);
    second.setSpeed (2.0, nullptr);
    const std::vector<SongNote> before = collectSongNotes (*ui.project);

    REQUIRE (canJoinClips (ui.context, {second, first}));
    const std::vector<Clip> joined = joinClips (ui.context, {second, first}, ui.context.beginEdit ("Join"));
    REQUIRE (joined.size() == 1);
    CHECK (ui.project->getClips().size() == 1);
    CHECK (joined.front().getTrack() == 0);
    CHECK (joined.front().getStart() == kBar);
    CHECK (joined.front().getLength() == kBar * 4);
    CHECK (ui.project->findPattern (joined.front().getRefId()).getName() == "Song part + Drop");
    CHECK (ui.pattern.getNoteLists().front().getNotes().size() == 2);
    const Pattern own = ui.project->findPattern (joined.front().getRefId());
    CHECK_FALSE (isListed (own));
    CHECK (getListedPatterns (*ui.project).size() == 3);
    CHECK (ui.context.getSelectedPattern() == ui.pattern);

    const std::vector<SongNote> after = collectSongNotes (*ui.project);
    REQUIRE (after.size() == before.size());
    for (size_t i = 0; i < after.size(); ++i)
    {
        CHECK (after[i].note.span.start == before[i].note.span.start);
        CHECK (after[i].note.span.end == before[i].note.span.end);
        CHECK (after[i].note.span.key == before[i].note.span.key);
    }
    ui.project->getUndoManager().undo();
    CHECK (ui.project->getClips().size() == 2);
    CHECK (ui.project->getPatterns().size() == 3);
}

TEST_CASE ("Patterns that only live in clips stay out of the list", "[ui][playlist][join]")
{
    ToolFixture ui;
    Pattern own = ui.project->addPattern ("Joined", nullptr);
    setListed (own, false, nullptr);
    const Pattern last = ui.project->addPattern ("Last", nullptr);
    moveListedPattern (*ui.project, last, -1, nullptr);
    const std::vector<Pattern> listed = getListedPatterns (*ui.project);
    REQUIRE (listed.size() == 3);
    CHECK (listed[1] == last);
    CHECK (listed[2] == ui.pattern);

    const Clip clip = ui.project->addClip ("pattern", own.getId(), 0, 0, kBar, nullptr);
    removeUnusedPatterns (*ui.project);
    CHECK (ui.project->getPatterns().size() == 4);
    ui.project->removeClip (clip.getId(), nullptr);
    removeUnusedPatterns (*ui.project);
    CHECK (ui.project->getPatterns().size() == 3);
}

TEST_CASE ("Join renders different sounds into a new one", "[ui][playlist][join]")
{
    ToolFixture ui;
    const juce::File folder = juce::File::createTempFile ("join");
    folder.createDirectory();
    ui.context.findRecordingFolder = [folder] { return folder.getChildFile ("Recordings"); };
    const auto addSound = [&ui, &folder] (const juce::String& name, float level, int track, juce::int64 start)
    {
        const juce::File file = folder.getChildFile (name + ".wav");
        juce::AudioBuffer<float> audio (2, 48000);
        for (int channel = 0; channel < 2; ++channel)
        {
            juce::FloatVectorOperations::fill (audio.getWritePointer (channel), level, audio.getNumSamples());
        }
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const std::unique_ptr<juce::AudioFormatWriter> writer = juce::WavAudioFormat().createWriterFor (
            stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        const AudioFile sound = ui.project->addAudioFile (file.getFullPathName(), nullptr);
        return ui.project->addClip ("audio", sound.getId(), track, start, kPpq, nullptr);
    };
    ui.project->setBpm (120.0, nullptr);
    ui.project->setMasterVolume (0.3f, nullptr);
    const Clip first = addSound ("One", 0.5f, 0, kPpq * 2);
    const Clip second = addSound ("Two", 0.25f, 1, kPpq * 4);
    CHECK_FALSE (canJoinClips (ui.context, {first, ui.addClip (3, 0, kBar)}));

    const std::vector<Clip> joined = joinClips (ui.context, {first, second}, ui.context.beginEdit ("Join"));
    REQUIRE (joined.size() == 1);
    CHECK (joined.front().getStart() == kPpq * 2);
    CHECK (joined.front().getLength() == kPpq * 3);
    const juce::File result (ui.project->findAudioFile (joined.front().getRefId()).getPath());
    CHECK (result.getFileName() == "One + Two.wav");
    juce::AudioBuffer<float> audio;
    double rate = 0.0;
    REQUIRE (io::readAudioFile (result, audio, rate).wasOk());
    CHECK (std::abs (audio.getNumSamples() - 72000) < 4);
    CHECK (std::abs (audio.getSample (0, 12000) - 0.5f) < 0.01f);
    CHECK (std::abs (audio.getSample (0, 36000)) < 0.001f);
    CHECK (std::abs (audio.getSample (0, 60000) - 0.25f) < 0.01f);
    folder.deleteRecursively();
}

TEST_CASE ("The channel rack has a timeline", "[ui][rack]")
{
    ToolFixture ui;
    ui.pattern.setLengthTicks (kBar * 4, nullptr);
    ChannelRack rack (ui.context);
    rack.setSize (800, 340);
    const auto getPoint = [] (int beat) { return juce::Point<int> (218 + beat * 76 + 1, 38); };
    drag (rack, getPoint (3), getPoint (5));
    CHECK (ui.engine->getTransportState().tick == kPpq * 5);
    CHECK (ui.engine->getTransportState().mode == PlayMode::Pattern);

    drag (rack, getPoint (1), getPoint (3).translated (-4, 0), juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
    CHECK (ui.context.getLoop (PlayMode::Pattern) == juce::Range<juce::int64> (kPpq, kPpq * 3));
    const juce::Point<float> point = getPoint (2).toFloat();
    rack.mouseDoubleClick (makeEvent (rack, point, point, kLeft));
    CHECK (ui.context.getStartPoint (PlayMode::Pattern) == kPpq * 2);
    CHECK (ui.list.getNotes().empty());
}

TEST_CASE ("The slice tool hands back to the previous tool after a cut", "[ui][playlist][pianoroll][tools]")
{
    ToolFixture ui;
    ui.addClip (0, 0, kBar * 4);
    ui.context.slicesOnce = GENERATE (true, false);
    const EditTool expected = ui.context.slicesOnce ? EditTool::Select : EditTool::Slice;
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.getTools().choose (EditTool::Select);
    playlist.getTools().choose (EditTool::Slice);
    playlist.getTools().choose (EditTool::Slice);
    drag (playlist, getPlaylistPoint (kBar * 2, 3), getPlaylistPoint (kBar * 2, 3));
    CHECK (playlist.getTools().getTool() == EditTool::Slice);
    drag (playlist, getPlaylistPoint (kBar * 2, 0), getPlaylistPoint (kBar * 2, 0));
    CHECK (ui.project->getClips().size() == 2);
    CHECK (playlist.getTools().getTool() == expected);

    ui.list.addNote (0, kBar, 60, 0.8f, nullptr);
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    roll.getTools().choose (EditTool::Select);
    roll.getTools().choose (EditTool::Slice);
    const juce::Point<int> onNote (8 + 62 + 80, 36 + 22 + (460 - 36 - 22 - 72 - 12) / 2);
    drag (roll, onNote, onNote);
    REQUIRE (ui.list.getNotes().size() == 2);
    CHECK (roll.getTools().getTool() == expected);
    CHECK (roll.handleToolKey (juce::KeyPress ('j', juce::ModifierKeys::commandModifier, 0)));
    CHECK (ui.list.getNotes().size() == 1);
    CHECK (ui.list.getNotes().front().getLength() == kBar);
}

TEST_CASE ("Number keys choose the tools", "[ui][playlist][pianoroll][tools]")
{
    ToolFixture ui;
    PlaylistView playlist (ui.context);
    const std::vector<EditTool> order{EditTool::Draw, EditTool::Paint, EditTool::Select, EditTool::Slice, EditTool::Slip, EditTool::Mute};
    for (int i = 0; i < static_cast<int> (order.size()); ++i)
    {
        CHECK (playlist.handleToolKey (juce::KeyPress ('1' + i)));
        CHECK (playlist.getTools().getTool() == order[static_cast<size_t> (i)]);
    }
    CHECK_FALSE (playlist.handleToolKey (juce::KeyPress ('7')));
    CHECK_FALSE (playlist.handleToolKey (juce::KeyPress ('1', juce::ModifierKeys::commandModifier, '1')));
    CHECK (playlist.handleToolKey (juce::KeyPress ('c', juce::ModifierKeys::altModifier, 0)));
    CHECK (playlist.getTools().getTool() == EditTool::Slice);

    PianoRoll roll (ui.context);
    CHECK (roll.handleToolKey (juce::KeyPress ('4')));
    CHECK (roll.getTools().getTool() == EditTool::Slice);
    CHECK_FALSE (roll.handleToolKey (juce::KeyPress ('5')));
    CHECK_FALSE (roll.handleToolKey (juce::KeyPress ('e')));
}

TEST_CASE ("Painting fills a track and muting works by dragging", "[ui][playlist][tools]")
{
    ToolFixture ui;
    ui.addClip (3, kBar * 2, kBar);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.getTools().choose (EditTool::Paint);
    drag (playlist, getPlaylistPoint (100, 3), getPlaylistPoint (kBar * 4 + 100, 3));
    std::vector<Clip> clips = ui.project->getClips();
    REQUIRE (clips.size() == 5);
    std::set<juce::int64> starts;
    for (const Clip& clip : clips)
    {
        CHECK (clip.getTrack() == 3);
        starts.insert (clip.getStart());
    }
    CHECK (starts == std::set<juce::int64>{0, kBar, kBar * 2, kBar * 3, kBar * 4});

    playlist.getTools().choose (EditTool::Mute);
    drag (playlist, getPlaylistPoint (kBar / 2, 3), getPlaylistPoint (kBar * 3 + kBar / 2, 3));
    CHECK (std::count_if (clips.begin(), clips.end(), [] (const Clip& clip) { return clip.isMuted(); }) == 2);
}

TEST_CASE ("Dragging clips past the edge scrolls the playlist along", "[ui][playlist]")
{
    ToolFixture ui;
    const Clip clip = ui.addClip (0, 0, kBar);
    const int lastTrack = ui.project->getTracks().back().getIndex();
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 300);
    playlist.setVisible (true);
    const juce::Point<int> from = getPlaylistPoint (kBar / 2, 0);
    juce::Component* target = playlist.getComponentAt (from);
    REQUIRE (target != nullptr);
    const juce::Point<float> start = target->getLocalPoint (&playlist, from).toFloat();
    const auto hold = [&] (juce::Point<int> to, int repeats)
    {
        const juce::Point<float> end = target->getLocalPoint (&playlist, to).toFloat();
        target->mouseDown (makeEvent (*target, start, start, kLeft));
        for (int i = 0; i < repeats; ++i)
        {
            target->mouseDrag (makeEvent (*target, end, start, kLeft));
            juce::Thread::sleep (10);
        }
        target->mouseUp (makeEvent (*target, end, start, kLeft));
    };

    SECTION ("To the right")
    {
        hold ({799, from.y}, 50);
        CHECK (clip.getStart() > static_cast<juce::int64> (800.0 / 0.05));
        CHECK (clip.getTrack() == 0);
    }
    SECTION ("Down to the last track")
    {
        hold ({from.x, 340}, 400);
        CHECK (clip.getTrack() == lastTrack);
        CHECK (clip.getStart() == 0);
    }
}

TEST_CASE ("Clips that overlap or touch can be crossfaded", "[ui][playlist][tools]")
{
    ToolFixture ui;
    Clip first = ui.addClip (0, 0, kBar);
    Clip second = ui.addClip (1, kBar - kPpq, kBar);
    REQUIRE (findCrossfadePartner (ui.context, first) == second);
    CHECK_FALSE (findCrossfadePartner (ui.context, second).isValid());
    crossfadeClips (ui.context, first, second, nullptr);
    CHECK (first.getFadeOut() == kPpq);
    CHECK (second.getFadeIn() == kPpq);
    CHECK (first.getLength() == kBar);

    second.setStart (kBar, nullptr);
    crossfadeClips (ui.context, first, second, nullptr);
    CHECK (first.getLength() == kBar + kPpq / 2);
    CHECK (first.getFadeOut() == kPpq / 2);
    CHECK (second.getFadeIn() == kPpq / 2);
}

TEST_CASE ("The show view lists every note and the notes can move to the piano", "[ui][show]")
{
    ToolFixture ui;
    ui.list.addNote (0, kPpq, 60, 0.8f, nullptr);
    ui.list.addNote (kPpq * 2, kPpq, 72, 0.8f, nullptr);
    ui.addClip (0, 0, kBar * 2);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    CHECK_FALSE (playlist.isShowingNotes());
    CHECK (playlist.handleToolKey (juce::KeyPress ('v', juce::ModifierKeys::altModifier, 0)));
    CHECK (playlist.isShowingNotes());
    CHECK (playlist.getStage().getNotes().size() == 4);
    CHECK (playlist.getStage().getKeys().contains (60));
    CHECK (playlist.getStage().getKeys().contains (72));

    const size_t clips = ui.project->getClips().size();
    drag (playlist, {400, 200}, {500, 300});
    CHECK_FALSE (playlist.runCommand (EditCommand::Delete));
    CHECK (ui.project->getClips().size() == clips);

    CHECK_FALSE (playlist.getStage().isShowingPiano());
    CHECK (playlist.createComponentSnapshot (playlist.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());
    CHECK (playlist.handleToolKey (juce::KeyPress ('p', juce::ModifierKeys::altModifier, 0)));
    CHECK (playlist.getStage().isShowingPiano());
    playlist.togglePiano();
    playlist.toggleMeetingPiano();
    CHECK (playlist.getStage().isShowingPiano());
    CHECK (playlist.getStage().isMeetingPiano());
    playlist.getStage().showTick (static_cast<double> (kPpq));
    CHECK (playlist.createComponentSnapshot (playlist.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());
    playlist.setShowingNotes (false);
    CHECK_FALSE (playlist.isShowingNotes());
}

TEST_CASE ("The show view shows the start point and the loop section", "[ui][show]")
{
    const SyntraLookAndFeel lookAndFeel;
    ToolFixture ui;
    ui.list.addNote (0, kPpq, 60, 0.8f, nullptr);
    ui.addClip (0, 0, kBar * 4);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.setShowingNotes (true);
    NoteStage& stage = playlist.getStage();
    const auto countPixels = [&stage] (int colourId)
    {
        const juce::Image image = stage.createComponentSnapshot (stage.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        const juce::Colour wanted = stage.findColour (colourId);
        int count = 0;
        for (int x = 0; x < image.getWidth(); ++x)
        {
            for (int y = 0; y < 22; ++y)
            {
                count += image.getPixelAt (x, y) == wanted ? 1 : 0;
            }
        }

        return count;
    };
    CHECK (countPixels (themeAccent) == 0);
    CHECK (countPixels (themeWarning) == 0);

    ui.context.setStartPoint (PlayMode::Song, kBar);
    CHECK (countPixels (themeAccent) > 20);
    ui.context.setLoop (PlayMode::Song, {kBar * 2, kBar * 3});
    CHECK (countPixels (themeWarning) > 20);
    playlist.setShowingNotes (false);
}

TEST_CASE ("The notes view lights up the tracks under the playhead", "[ui][show]")
{
    ToolFixture ui;
    ui.list.addNote (0, kBar, 60, 0.8f, nullptr);
    ui.addClip (1, 0, kBar);
    ui.addClip (3, kBar, kBar);
    ui.addClip (4, 0, kBar).setMuted (true, nullptr);
    PlaylistView playlist (ui.context);
    playlist.setSize (800, 460);
    playlist.setShowingNotes (true);
    NoteStage& stage = playlist.getStage();
    CHECK (stage.getTrackNames().size() == 2);

    ui.engine->setPlayMode (PlayMode::Song);
    ui.engine->play();
    stage.showTick (static_cast<double> (kPpq));
    CHECK (stage.getTrackLight (1) > 0.9f);
    CHECK (stage.getTrackLight (3) < 0.1f);
    stage.showTick (static_cast<double> (kBar + kPpq));
    CHECK (stage.getTrackLight (1) < 0.9f);
    CHECK (stage.getTrackLight (3) > 0.9f);
}

TEST_CASE ("Right-dragging over velocities resets them", "[ui][pianoroll]")
{
    ToolFixture ui;
    for (int i = 0; i < 4; ++i)
    {
        ui.list.addNote (kPpq * i, kPpq / 2, 60, 0.3f, nullptr);
    }
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    const auto getPoint = [] (int beat) { return juce::Point<int> (62 + 3 + juce::roundToInt (beat * kPpq * 0.044), 420); };
    const juce::ModifierKeys right (juce::ModifierKeys::rightButtonModifier);
    const auto countReset = [&ui]
    {
        const std::vector<Note> notes = ui.list.getNotes();
        return std::count_if (notes.begin(), notes.end(), [] (const Note& note) { return std::abs (note.getVelocity() - 0.78f) < 0.001f; });
    };
    drag (roll, getPoint (0), getPoint (0), right);
    CHECK (countReset() == 1);
    drag (roll, getPoint (1), getPoint (3), right);
    CHECK (countReset() == 4);
    ui.project->getUndoManager().undo();
    CHECK (countReset() == 1);
}

TEST_CASE ("The show view gives drums their own lanes", "[ui][show]")
{
    const SyntraLookAndFeel lookAndFeel;
    const std::unique_ptr<Project> project = createDemoProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    UiContext context (*project, *engine);
    PlaylistView playlist (context);
    playlist.setSize (800, 460);
    playlist.setShowingNotes (true);
    CHECK (playlist.getStage().getDrumNames() == juce::StringArray ("Kick", "Clap", "Hi-Hat", "Open Hat"));
    playlist.setShowingNotes (false);
}

TEST_CASE ("A bent note is drawn where it sounds", "[ui][slide]")
{
    const NoteTrace trace = traceNotes ({{0, 100, 60, 0.8f, false}, {40, 60, 70, 0.8f, true}});
    NoteScale scale;
    scale.tickToX = [] (double tick) { return static_cast<float> (tick); };
    scale.keyToY = [] (float key) { return (70.0f - key) * 4.0f + 5.0f; };
    const juce::Path shape = createPitchPath (trace.heard.front(), scale);
    CHECK (shape.contains (20.0f, 45.0f));
    CHECK (shape.contains (50.0f, 25.0f));
    CHECK (shape.contains (80.0f, 5.0f));
    CHECK_FALSE (shape.contains (80.0f, 45.0f));
}

TEST_CASE ("A slide at the end of a note ends in a vertical line", "[ui][slide]")
{
    NoteScale scale;
    scale.tickToX = [] (double tick) { return static_cast<float> (tick); };
    scale.keyToY = [] (float key) { return (100.0f - key) * 4.0f; };
    scale.thickness = 10.0f;
    const int target = GENERATE (54, 57, 63, 66, 80);
    const int start = GENERATE (60, 90);
    const NoteTrace trace = traceNotes ({{0, 100, 60, 0.8f, false}, {start, 100, target, 0.8f, true}});
    const juce::Path shape = createPitchPath (trace.heard.front(), scale);
    const float end = scale.keyToY (static_cast<float> (target));
    const float inside = target > 60 ? end - 4.5f : end + 4.5f;
    CHECK (std::abs (shape.getBounds().getRight() - 100.0f) < 0.01f);
    CHECK (std::abs (shape.getBounds().getX()) < 0.01f);
    CHECK (shape.contains (99.8f, end));
    CHECK (shape.contains (99.8f, inside));
    CHECK (shape.contains (99.8f, end + end - inside));
    CHECK (shape.getBounds().getY() >= juce::jmin (end, 160.0f) - 5.01f);
    CHECK (shape.getBounds().getBottom() <= juce::jmax (end, 160.0f) + 5.01f);
}

TEST_CASE ("The piano roll lights the keys that notes reach", "[ui][pianoroll][show]")
{
    ToolFixture ui;
    ui.list.addNote (0, kBar, 60, 0.8f, nullptr);
    ui.list.addNote (0, kBar, 67, 0.8f, nullptr);
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    ui.engine->setPlayMode (PlayMode::Pattern);
    ui.engine->play();
    roll.followPlayback();
    CHECK (roll.getPlayingKeys().empty());
    roll.toggleMeetingPiano();
    roll.followPlayback();
    CHECK (roll.getPlayingKeys() == std::set<int>{60, 67});
    ui.engine->stop();
    roll.followPlayback();
    CHECK (roll.getPlayingKeys().empty());
}

TEST_CASE ("Note tools cut, join, align and strum notes", "[ui][pianoroll][tools]")
{
    ToolFixture ui;
    Note note = ui.list.addNote (0, kPpq, 60, 0.8f, nullptr);
    sliceNotes (ui.list, ui.list.getNotes(), kPpq / 4, nullptr);
    REQUIRE (ui.list.getNotes().size() == 2);
    CHECK (note.getLength() == kPpq / 4);
    CHECK (ui.list.getNotes()[1].getStart() == kPpq / 4);
    CHECK (ui.list.getNotes()[1].getLength() == kPpq * 3 / 4);

    chopNotes (ui.list, ui.list.getNotes(), kPpq / 4, nullptr);
    CHECK (ui.list.getNotes().size() == 4);
    glueNotes (ui.list, ui.list.getNotes(), nullptr);
    REQUIRE (ui.list.getNotes().size() == 1);
    CHECK (note.getLength() == kPpq);

    note.setStart (70, nullptr);
    Note second = ui.list.addNote (kPpq * 2 - 50, 100, 64, 0.8f, nullptr);
    quantiseNotes (ui.list.getNotes(), kPpq / 4, nullptr);
    CHECK (note.getStart() == 0);
    CHECK (second.getStart() == kPpq * 2);
    joinNotesToNext (ui.list.getNotes(), nullptr);
    CHECK (note.getLength() == kPpq * 2);

    second.setStart (0, nullptr);
    strumNotes (ui.list.getNotes(), 30, nullptr);
    CHECK (note.getStart() == 0);
    CHECK (second.getStart() == 30);
}

TEST_CASE ("The piano roll has slice and paint tools", "[ui][pianoroll][tools]")
{
    ToolFixture ui;
    ui.list.addNote (0, kBar, 60, 0.8f, nullptr);
    PianoRoll roll (ui.context);
    roll.setSize (900, 460);
    const juce::Point<int> onNote (8 + 62 + 80, 36 + 22 + (460 - 36 - 22 - 72 - 12) / 2);
    roll.getTools().choose (EditTool::Slice);
    drag (roll, onNote, onNote);
    REQUIRE (ui.list.getNotes().size() == 2);
    CHECK (ui.list.getNotes()[0].getLength() + ui.list.getNotes()[1].getLength() == kBar);

    roll.getTools().choose (EditTool::Paint);
    drag (roll, onNote.translated (0, 60), onNote.translated (200, 60));
    CHECK (ui.list.getNotes().size() == 4);
    CHECK (roll.handleToolKey (juce::KeyPress ('p', juce::ModifierKeys::altModifier, 0)));
    CHECK (roll.getTools().getTool() == EditTool::Draw);
}
