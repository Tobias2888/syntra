#include "engine/ProcessorRegistry.h"
#include "io/MusicXml.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
using NoteTuple = std::tuple<juce::int64, juce::int64, int>; // start, length, key

std::vector<NoteTuple> notesOf (const Project& project, const juce::String& patternId, const juce::String& channelId)
{
    std::vector<NoteTuple> out;
    for (auto& n : project.findPattern (patternId).getNoteList (channelId, false, nullptr).getNotes())
        out.emplace_back (n.getStart(), n.getLength(), n.getKey());
    std::sort (out.begin(), out.end());
    return out;
}
} // namespace

TEST_CASE ("MusicXML export and import round-trip notes, chords, ties and metadata", "[io][musicxml]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setName ("Song", nullptr);
    project->setBpm (96.0, nullptr);
    project->setTimeSig (3, 4, nullptr);
    auto piano = project->addChannel ("Piano", "builtin:testtone", nullptr);
    auto bass = project->addChannel ("Bass", "builtin:testtone", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (3 * 960 * 2, nullptr); // two bars of 3/4

    auto list = pattern.getNoteList (piano.getId(), true, nullptr);
    list.setKeySig (-3, nullptr);
    const std::vector<NoteTuple> pianoNotes{{0, 960, 60},           {0, 960, 63}, {0, 960, 67}, // C minor chord
                                            {960, 480, 70},                                     // B flat eighth
                                            {1440, 1440 + 480, 72},                             // C crossing the barline (tied)
                                            {960 * 4, 960 * 2, 58}};                            // in bar 2, overlapping the tie
    for (auto& [s, l, k] : pianoNotes)
        list.addNote (s, l, k, 0.8f, nullptr);

    auto bassList = pattern.getNoteList (bass.getId(), true, nullptr);
    bassList.setClef ("bass", nullptr);
    bassList.addNote (0, 960 * 6, 36, 0.8f, nullptr); // two whole bars, tied

    juce::TemporaryFile file (".musicxml");
    io::MusicXmlExportOptions options;
    REQUIRE (io::exportMusicXml (*project, options, file.getFile()).wasOk());

    const auto xml = file.getFile().loadFileAsString();
    CHECK (xml.contains ("<!DOCTYPE score-partwise"));
    CHECK (xml.contains ("<chord/>"));
    CHECK (xml.contains ("<tie type=\"start\"/>"));
    CHECK (xml.contains ("<fifths>-3</fifths>"));
    CHECK (xml.contains ("<step>B</step>")); // B flat spelled with flats in a flat key
    CHECK (xml.contains ("<alter>-1</alter>"));
    CHECK (xml.contains ("<sign>F</sign>"));
    CHECK (xml.contains ("<per-minute>96</per-minute>")); // no "96.00"

    auto target = Project::createDefault();
    io::MusicXmlImportResult result;
    REQUIRE (io::importMusicXml (*target, file.getFile(), {}, nullptr, &result).wasOk());
    REQUIRE (result.channelIds.size() == 2);
    CHECK (target->getBpm() == 96.0);
    CHECK (result.title == "Song");
    CHECK (target->getTimeSigNumerator() == 3);
    CHECK (target->findChannel (result.channelIds[0]).getName() == "Piano");

    auto expected = pianoNotes;
    std::sort (expected.begin(), expected.end());
    CHECK (notesOf (*target, result.patternId, result.channelIds[0]) == expected);
    CHECK (notesOf (*target, result.patternId, result.channelIds[1]) == std::vector<NoteTuple>{{0, 960 * 6, 36}});
    auto importedList = target->findPattern (result.patternId).getNoteList (result.channelIds[0], false, nullptr);
    CHECK (importedList.getKeySig() == -3);
    CHECK (target->findPattern (result.patternId).getNoteList (result.channelIds[1], false, nullptr).getClef() == "bass");
    CHECK (target->findPattern (result.patternId).getLengthTicks() == 960 * 6);
}

TEST_CASE ("MusicXML import handles voices, divisions, grace notes and .mxl", "[io][musicxml]")
{
    registerCoreBuiltins();
    const juce::String score = R"(<?xml version="1.0"?>
<score-partwise version="3.1">
  <part-list><score-part id="P1"><part-name>Flute</part-name></score-part></part-list>
  <part id="P1">
    <measure number="1">
      <attributes><divisions>2</divisions><time><beats>2</beats><beat-type>4</beat-type></time></attributes>
      <direction><sound tempo="140"/></direction>
      <note><grace/><pitch><step>D</step><octave>5</octave></pitch><voice>1</voice><type>eighth</type></note>
      <note><pitch><step>C</step><octave>5</octave></pitch><duration>2</duration><voice>1</voice></note>
      <note><pitch><step>E</step><octave>5</octave></pitch><duration>2</duration><tie type="start"/><voice>1</voice></note>
      <backup><duration>4</duration></backup>
      <note><pitch><step>F</step><alter>1</alter><octave>3</octave></pitch><duration>4</duration><voice>2</voice></note>
    </measure>
    <measure number="2">
      <note><pitch><step>E</step><octave>5</octave></pitch><duration>1</duration><tie type="stop"/><voice>1</voice></note>
      <note><rest/><duration>1</duration><voice>1</voice></note>
      <note><pitch><step>G</step><octave>4</octave></pitch><duration>1</duration><voice>1</voice></note>
      <note><chord/><pitch><step>B</step><octave>4</octave></pitch><duration>1</duration><voice>1</voice></note>
    </measure>
  </part>
</score-partwise>)";

    juce::TemporaryFile folder;
    folder.getFile().createDirectory();
    const auto plain = folder.getFile().getChildFile ("flute.xml");
    REQUIRE (plain.replaceWithText (score));

    // the same score compressed
    const auto mxl = folder.getFile().getChildFile ("flute.mxl");
    {
        juce::ZipFile::Builder builder;
        const auto container = folder.getFile().getChildFile ("container.xml");
        REQUIRE (container.replaceWithText (
            R"(<?xml version="1.0"?><container><rootfiles><rootfile full-path="score/flute.xml"/></rootfiles></container>)"));
        builder.addFile (container, 9, "META-INF/container.xml");
        builder.addFile (plain, 9, "score/flute.xml");
        juce::FileOutputStream out (mxl);
        REQUIRE (builder.writeToStream (out, nullptr));
    }

    for (auto& file : {plain, mxl})
    {
        INFO (file.getFileName());
        auto project = Project::createDefault();
        io::MusicXmlImportResult result;
        REQUIRE (io::importMusicXml (*project, file, {}, nullptr, &result).wasOk());
        CHECK (result.warnings.size() == 1); // the grace note
        CHECK (project->getBpm() == 140.0);
        CHECK (project->getTimeSigNumerator() == 2);
        // divisions 2: duration 2 = a quarter (960 ticks); the tied E is 1.5 beats; voice 2 starts at 0
        const std::vector<NoteTuple> expected{
            {0, 960, 72}, {0, 1920, 54}, {960, 960 + 480, 76}, {1920 + 960, 480, 67}, {1920 + 960, 480, 71}};
        CHECK (notesOf (*project, result.patternId, result.channelIds[0]) == expected);
    }

    // not MusicXML
    auto project = Project::createDefault();
    const auto bogus = folder.getFile().getChildFile ("x.xml");
    REQUIRE (bogus.replaceWithText ("<html/>"));
    CHECK (io::importMusicXml (*project, bogus, {}, nullptr).failed());
}
