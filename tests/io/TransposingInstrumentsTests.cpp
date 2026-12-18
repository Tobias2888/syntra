#include "engine/ProcessorRegistry.h"
#include "io/MusicXml.h"
#include "io/TransposingInstruments.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
/** The stored state of the built-in General MIDI instrument playing `program` of `bank`. */
juce::String makeSoundState (int bank, int program)
{
    juce::ValueTree root ("SYNTRA_PROCESSOR");
    juce::ValueTree extra ("EXTRA");
    extra.setProperty ("bank", bank, nullptr);
    extra.setProperty ("program", program, nullptr);
    root.appendChild (extra, nullptr);
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*root.createXml(), block);
    return block.toBase64Encoding();
}

Channel addSoundChannel (Project& project, const juce::String& name, int bank, int program)
{
    Channel channel = project.addChannel (name, "builtin:multisampler", nullptr);
    channel.getTree().setProperty ("processorState", makeSoundState (bank, program), nullptr);
    return channel;
}

const char* const kTenorSaxScore = R"(<?xml version="1.0" encoding="UTF-8"?>
<score-partwise version="4.0">
  <part-list><score-part id="P1"><part-name>Tenor Sax</part-name></score-part></part-list>
  <part id="P1"><measure number="1">
    <attributes><divisions>1</divisions><key><fifths>2</fifths></key><time><beats>4</beats><beat-type>4</beat-type></time>
      <clef><sign>G</sign><line>2</line></clef>
      <transpose><diatonic>-1</diatonic><chromatic>-2</chromatic><octave-change>-1</octave-change></transpose></attributes>
    <note><pitch><step>D</step><octave>5</octave></pitch><duration>4</duration><type>whole</type></note>
  </measure></part>
</score-partwise>)";
} // namespace

TEST_CASE ("Transposing instruments know how their notes are written", "[io][musicxml][transpose]")
{
    const io::InstrumentTransposition trumpet = io::findTransposition (56);
    CHECK (trumpet.chromatic == -2);
    CHECK (trumpet.toWritten (60) == 62);                                     // a sounding C is written as D
    CHECK (io::shiftKeySignature (0, trumpet.getWrittenFifthsShift()) == 2);  // C major -> D major
    CHECK (io::shiftKeySignature (6, trumpet.getWrittenFifthsShift()) == -4); // F sharp major -> A flat, not G sharp major

    CHECK (io::findTransposition (60).chromatic == -7); // horn in F
    CHECK (io::findTransposition (65).chromatic == -9); // alto sax in E flat
    CHECK (io::findTransposition (65).getWrittenFifthsShift() == 3);
    CHECK (io::findTransposition (66).getOctaves() == -1);    // tenor sax: B flat and an octave
    CHECK (io::findTransposition (24).chromatic == -12);      // guitar sounds an octave lower
    CHECK (io::findTransposition (72).chromatic == 12);       // piccolo an octave higher
    CHECK_FALSE (io::findTransposition (73).isTransposing()); // flute
    CHECK_FALSE (io::findTransposition (0).isTransposing());  // piano
    CHECK_FALSE (io::findTransposition (-1).isTransposing());

    auto project = Project::createDefault();
    CHECK (io::findGmProgram (addSoundChannel (*project, "Trumpet", 0, 56)) == 56);
    CHECK (io::findGmProgram (addSoundChannel (*project, "Drums", 128, 0)) == 128);
    CHECK (io::findGmProgram (project->addChannel ("Tone", "builtin:testtone", nullptr)) == -1);
}

TEST_CASE ("MusicXML writes transposing instruments at written pitch and reads them back at sounding pitch", "[io][musicxml][transpose]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    const Channel trumpet = addSoundChannel (*project, "Trumpet", 0, 56);
    const Channel flute = addSoundChannel (*project, "Flute", 0, 73);
    Pattern pattern = project->getCurrentPattern();
    for (const Channel& channel : {trumpet, flute})
        pattern.getNoteList (channel.getId(), true, nullptr).addNote (0, kPpq * 4, 60, 0.8f, nullptr);

    juce::TemporaryFile file (".musicxml");
    REQUIRE (io::exportMusicXml (*project, {}, file.getFile()).wasOk());
    const auto score = juce::parseXML (file.getFile());
    REQUIRE (score != nullptr);

    std::vector<juce::XmlElement*> parts;
    for (auto* part : score->getChildWithTagNameIterator ("part"))
        parts.push_back (part);
    REQUIRE (parts.size() == 2);
    const auto firstNote = [] (juce::XmlElement* part) { return part->getChildByName ("measure")->getChildByName ("note"); };
    const auto attributes = [] (juce::XmlElement* part) { return part->getChildByName ("measure")->getChildByName ("attributes"); };

    // the trumpet part reads D in D major, and says it sounds a major second lower
    CHECK (firstNote (parts[0])->getChildByName ("pitch")->getChildElementAllSubText ("step", {}) == "D");
    CHECK (firstNote (parts[0])->getChildByName ("pitch")->getChildElementAllSubText ("octave", {}) == "4");
    CHECK (attributes (parts[0])->getChildByName ("key")->getChildElementAllSubText ("fifths", {}) == "2");
    const auto* transpose = attributes (parts[0])->getChildByName ("transpose");
    REQUIRE (transpose != nullptr);
    CHECK (transpose->getChildElementAllSubText ("chromatic", {}) == "-2");
    CHECK (transpose->getChildElementAllSubText ("diatonic", {}) == "-1");
    CHECK (transpose->getChildByName ("octave-change") == nullptr);

    // the flute is written as it sounds
    CHECK (firstNote (parts[1])->getChildByName ("pitch")->getChildElementAllSubText ("step", {}) == "C");
    CHECK (attributes (parts[1])->getChildByName ("transpose") == nullptr);
    CHECK (file.getFile().loadFileAsString().contains ("<midi-program>57</midi-program>"));

    auto imported = Project::createDefault();
    io::MusicXmlImportResult result;
    REQUIRE (io::importMusicXml (*imported, file.getFile(), {"builtin:testtone", false}, nullptr, &result).wasOk());
    REQUIRE (result.channelIds.size() == 2);
    CHECK (result.instruments == std::vector<int>{56, 73});
    Pattern back = imported->findPattern (result.patternId);
    for (const juce::String& id : result.channelIds)
    {
        const NoteList list = back.getNoteList (id, false, nullptr);
        REQUIRE (list.getNotes().size() == 1);
        CHECK (list.getNotes().front().getKey() == 60);
        CHECK (list.getKeySig() == 0);
    }
}

TEST_CASE ("MusicXML import plays a tenor sax part an octave and a second below the written notes", "[io][musicxml][transpose]")
{
    registerCoreBuiltins();
    juce::TemporaryFile file (".musicxml");
    REQUIRE (file.getFile().replaceWithText (kTenorSaxScore));
    auto project = Project::createDefault();
    io::MusicXmlImportResult result;
    REQUIRE (io::importMusicXml (*project, file.getFile(), {"builtin:testtone", false}, nullptr, &result).wasOk());
    const NoteList list = project->findPattern (result.patternId).getNoteList (result.channelIds[0], false, nullptr);
    REQUIRE (list.getNotes().size() == 1);
    CHECK (list.getNotes().front().getKey() == 60); // written D5 sounds as C4
    CHECK (list.getKeySig() == 0);                  // written D major is C major
}
