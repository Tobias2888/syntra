#include "model/Migrations.h"
#include "model/Model.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

TEST_CASE ("Default project has the expected structure", "[model]")
{
    auto p = Project::createDefault();
    CHECK (p->getBpm() == 130.0);
    CHECK (p->getTimeSigNumerator() == 4);
    CHECK (p->getPatterns().size() == 1);
    CHECK (p->getTracks().size() == 16);
    CHECK (p->getInserts().size() == 33);
    CHECK (p->getInsert (0).getName() == "Master");
    CHECK (p->getChannels().empty());
    CHECK_FALSE (p->getUndoManager().canUndo());
}

TEST_CASE ("Channels and notes can be added, removed and undone", "[model]")
{
    auto p = Project::createDefault();
    auto& um = p->getUndoManager();

    um.beginNewTransaction ("add channel");
    auto ch = p->addChannel ("Kick", "builtin:testtone", &um);
    REQUIRE (ch.isValid());
    CHECK (p->findChannel (ch.getId()).getName() == "Kick");

    um.beginNewTransaction ("add notes");
    auto pattern = p->getPatterns().front();
    auto list = pattern.getNoteList (ch.getId(), true, &um);
    list.addNote (0, 240, 36, 1.0f, &um);
    list.addNote (960, 240, 36, 0.5f, &um);
    CHECK (list.getNotes().size() == 2);

    um.undo();
    CHECK_FALSE (pattern.getNoteList (ch.getId(), false, nullptr).isValid());
    um.redo();
    CHECK (pattern.getNoteList (ch.getId(), false, nullptr).getNotes().size() == 2);

    um.beginNewTransaction ("remove channel");
    p->removeChannel (ch.getId(), &um);
    CHECK (p->getChannels().empty());
    CHECK_FALSE (pattern.getNoteList (ch.getId(), false, nullptr).isValid()); // notes removed too
    um.undo();
    CHECK (p->getChannels().size() == 1);
    CHECK (pattern.getNoteList (ch.getId(), false, nullptr).getNotes().size() == 2);
}

TEST_CASE ("Setters clamp values", "[model]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Synth", "builtin:testtone", nullptr);
    ch.setVolume (3.0f, nullptr);
    ch.setPan (-5.0f, nullptr);
    CHECK (ch.getVolume() == 1.0f);
    CHECK (ch.getPan() == -1.0f);

    auto note = Note (Note::create (-10, 0, 200, 2.0f));
    CHECK (note.getStart() == 0);
    CHECK (note.getLength() == 1);
    CHECK (note.getKey() == 127);
    CHECK (note.getVelocity() == 1.0f);
}

TEST_CASE ("Automation points stay sorted", "[model]")
{
    auto p = Project::createDefault();
    auto a = p->addAutomation ("master/volume", "Master volume", nullptr);
    a.addPoint (960, 0.5f, nullptr);
    a.addPoint (0, 0.0f, nullptr);
    a.addPoint (480, 1.0f, nullptr);
    auto pts = a.getPoints();
    REQUIRE (pts.size() == 3);
    CHECK (pts[0].getTick() == 0);
    CHECK (pts[1].getTick() == 480);
    CHECK (pts[2].getTick() == 960);
}

TEST_CASE ("Mixer slots and routes", "[model]")
{
    auto p = Project::createDefault();
    auto insert = p->getInsert (1);
    insert.setSlotProcessor (2, "builtin:reverb", nullptr);
    insert.setSlotProcessor (2, "builtin:delay", nullptr); // replaces
    CHECK (insert.getSlots().size() == 1);
    CHECK (insert.getSlot (2).getProcessorType() == "builtin:delay");
    insert.addRoute (0, 0.8f, false, nullptr);
    CHECK (insert.getRoutes().size() == 1);
}

TEST_CASE ("XML round trip preserves the project", "[model]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Bass", "builtin:testtone", nullptr);
    p->getPatterns().front().getNoteList (ch.getId(), true, nullptr).addNote (0, 960, 40, 0.7f, nullptr);
    p->addClip ("pattern", p->getPatterns().front().getId(), 0, 0, 3840, nullptr);
    p->setBpm (98.5, nullptr);

    const auto xml = p->toXmlString();
    juce::String error;
    auto loaded = Project::fromXmlString (xml, error);
    REQUIRE (loaded != nullptr);
    CHECK (error.isEmpty());
    CHECK (loaded->toXmlString() == xml);
    CHECK (loaded->getBpm() == 98.5);

    auto loadedCh = loaded->findChannel (ch.getId());
    REQUIRE (loadedCh.isValid());
    auto notes = loaded->getPatterns().front().getNoteList (ch.getId(), false, nullptr).getNotes();
    REQUIRE (notes.size() == 1);
    CHECK (notes[0].getKey() == 40);
    CHECK (notes[0].getLength() == 960);
    CHECK (loaded->getClips().size() == 1);
}

TEST_CASE ("Loading rejects invalid and newer projects", "[model]")
{
    juce::String error;
    CHECK (Project::fromXmlString ("not xml", error) == nullptr);
    CHECK (error.isNotEmpty());

    error = {};
    CHECK (Project::fromXmlString ("<SOMETHING/>", error) == nullptr);
    CHECK (error.contains ("Not a SYNTRA project"));

    error = {};
    const auto newer = "<PROJECT schemaVersion=\"" + juce::String (kSchemaVersion + 1) + "\"/>";
    CHECK (Project::fromXmlString (newer, error) == nullptr);
    CHECK (error.contains ("update SYNTRA"));
}

TEST_CASE ("Fader law", "[model]")
{
    CHECK (faderToGain (0.8f) == 1.0f);
    CHECK (faderToGain (0.0f) == 0.0f);
    CHECK (std::abs (gainToFader (1.0f) - 0.8f) < 1e-6f);
}

TEST_CASE ("Audio files and the speed of clips are stored in the project", "[model]")
{
    const std::unique_ptr<syntra::Project> project = syntra::Project::createDefault();
    const syntra::AudioFile file = project->addAudioFile ("/sounds/Loop.wav", nullptr);
    CHECK (project->addAudioFile ("/sounds/Loop.wav", nullptr).getId() == file.getId());
    CHECK (project->getAudioFiles().size() == 1);
    CHECK (project->findAudioFile (file.getId()).getName() == "Loop");
    CHECK_FALSE (project->findAudioFile ("missing").isValid());

    syntra::Clip clip = project->addClip ("audio", file.getId(), 0, 0, 960, nullptr);
    CHECK (clip.getSpeed() == 1.0);
    CHECK (clip.getMixerInsert() == 0);
    clip.setSpeed (100.0, nullptr);
    CHECK (clip.getSpeed() == syntra::kMaxClipSpeed);
    clip.setSpeed (0.5, nullptr);
    clip.setMixerInsert (3, nullptr);
    CHECK (clip.getSpeed() == 0.5);
    CHECK (clip.getMixerInsert() == 3);
}

TEST_CASE ("Fades of clips are stored and never negative", "[model]")
{
    const std::unique_ptr<syntra::Project> project = syntra::Project::createDefault();
    syntra::Clip clip = project->addClip ("audio", "file", 0, 0, 960, nullptr);
    CHECK (clip.getFadeIn() == 0);
    CHECK (clip.getFadeOut() == 0);
    clip.setFadeIn (240, nullptr);
    clip.setFadeOut (-5, nullptr);
    CHECK (clip.getFadeIn() == 240);
    CHECK (clip.getFadeOut() == 0);
}

TEST_CASE ("Controller mappings replace duplicates, round-trip and undo", "[model]")
{
    auto p = Project::createDefault();
    auto& um = p->getUndoManager();
    um.beginNewTransaction();
    auto m = p->addControllerMapping ("Keys", 1, 74, "insert:1/slot:0/param:cutoff", &um);
    m.setRange (0.2f, 0.9f, &um);
    p->addControllerMapping ("", 0, 7, "master/volume", &um);
    REQUIRE (p->getControllerMappings().size() == 2);

    // same device, channel and controller: the new mapping replaces the old one
    um.beginNewTransaction();
    p->addControllerMapping ("Keys", 1, 74, "channel:x/pan", &um);
    auto list = p->getControllerMappings();
    REQUIRE (list.size() == 2);
    CHECK (list.back().getTarget() == "channel:x/pan");
    CHECK (list.back().getMin() == 0.0f);
    um.undo();
    list = p->getControllerMappings();
    REQUIRE (list.size() == 2);
    CHECK (list.front().getTarget() == "insert:1/slot:0/param:cutoff");

    juce::String error;
    auto loaded = Project::fromXmlString (p->toXmlString(), error);
    REQUIRE (loaded != nullptr);
    auto again = loaded->getControllerMappings();
    REQUIRE (again.size() == 2);
    CHECK (again[0].getDeviceName() == "Keys");
    CHECK (again[0].getMidiChannel() == 1);
    CHECK (again[0].getCc() == 74);
    CHECK (again[0].getMin() == 0.2f);
    CHECK (again[0].getMax() == 0.9f);

    loaded->removeControllerMapping (again[1].getId(), nullptr);
    CHECK (loaded->getControllerMappings().size() == 1);
}

TEST_CASE ("Input monitoring of armed inserts is on unless switched off (issue #56)", "[model]")
{
    auto p = Project::createDefault();
    auto ins = p->getInsert (1);
    CHECK (ins.isMonitoringInput()); // old projects have no property: monitored, as before
    ins.setMonitoringInput (false, &p->getUndoManager());
    juce::String error;
    auto loaded = Project::fromXmlString (p->toXmlString(), error);
    REQUIRE (loaded != nullptr);
    CHECK_FALSE (loaded->getInsert (1).isMonitoringInput());
}

TEST_CASE ("Time signature changes and the bar map", "[model]")
{
    auto p = Project::createDefault(); // 4/4
    auto& um = p->getUndoManager();
    um.beginNewTransaction();
    p->setTimeSigAt (2, 3, 4, &um); // bars 3-4 in 3/4
    p->setTimeSigAt (4, 6, 8, &um); // from bar 5: 6/8
    p->setTimeSigAt (6, 6, 8, &um); // same as before: not a change in the map
    REQUIRE (p->getTimeSigChanges().size() == 3);

    TimeSignatureMap map (*p);
    REQUIRE (map.getSections().size() == 3);
    CHECK (map.tickOfBar (0) == 0);
    CHECK (map.tickOfBar (2) == 2 * 3840);
    CHECK (map.tickOfBar (3) == 2 * 3840 + 2880);
    CHECK (map.tickOfBar (4) == 2 * 3840 + 2 * 2880);
    CHECK (map.tickOfBar (5) == 2 * 3840 + 2 * 2880 + 2880); // 6/8 = 6 eighths = 2880 ticks
    CHECK (map.barAt (0) == 0);
    CHECK (map.barAt (7679) == 1);
    CHECK (map.barAt (7680) == 2);
    CHECK (map.barAt (10559) == 2);
    CHECK (map.barAt (10560) == 3);
    CHECK (map.barStartAt (12000) == 10560);
    CHECK (map.sectionAt (14000).numerator == 6);
    CHECK (map.sectionAt (14000).beatTicks() == 480);

    // replacing, removing, the base signature, undo and file round trip
    p->setTimeSigAt (2, 5, 4, &um);
    CHECK (p->getTimeSigChanges().size() == 3);
    CHECK (p->getTimeSigChanges().front().getNumerator() == 5);
    p->setTimeSigAt (0, 7, 8, &um);
    CHECK (p->getTimeSigNumerator() == 7);
    juce::String error;
    auto loaded = Project::fromXmlString (p->toXmlString(), error);
    REQUIRE (loaded != nullptr);
    CHECK (TimeSignatureMap (*loaded).tickOfBar (1) == 7 * 480);
    p->removeTimeSigChange (4, &um);
    CHECK (p->getTimeSigChanges().size() == 2);
    um.undo();
    CHECK (p->getTimeSigChanges().empty());
    CHECK (p->getTimeSigNumerator() == 4);
}
