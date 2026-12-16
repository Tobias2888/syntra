#include "engine/ProcessorRegistry.h"
#include "io/MusicXml.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

TEST_CASE ("MusicXML export writes triplets and they import back exactly", "[io][musicxml]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Piano", "builtin:testtone", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (2 * 3840, nullptr);
    using N = std::array<juce::int64, 3>;                                     // start, length, key
    std::vector<N> written{{0, 320, 60},     {320, 320, 62},  {640, 320, 64}, // beat 1: eighth triplets
                           {960, 480, 65},   {1440, 480, 67},                 // beat 2: straight eighths
                           {1920, 640, 69},  {2560, 320, 71},                 // beat 3: quarter + eighth triplet
                           {2880, 160, 72},  {3040, 160, 74}, {3200, 160, 76},
                           {3360, 160, 77},  {3520, 160, 79}, {3680, 160, 81},  // 16th triplets
                           {3840, 1920, 60}, {5760, 960, 62}, {6720, 960, 64}}; // bar 2: straight
    auto list = pattern.getNoteList (ch.getId(), true, nullptr);
    for (auto& [s, l, k] : written)
        list.addNote (s, l, (int) k, 0.8f, nullptr);
    // slightly late "played" triplets are still recognised
    list.getNotes()[1].setStart (330, nullptr);

    juce::TemporaryFile file (".musicxml");
    REQUIRE (io::exportMusicXml (*project, {}, file.getFile()).wasOk());
    auto score = juce::parseXML (file.getFile());
    REQUIRE (score != nullptr);
    int modified = 0, bracketStarts = 0, bracketStops = 0;
    for (auto* part : score->getChildWithTagNameIterator ("part"))
        for (auto* measure : part->getChildWithTagNameIterator ("measure"))
            for (auto* note : measure->getChildWithTagNameIterator ("note"))
            {
                modified += note->getChildByName ("time-modification") != nullptr ? 1 : 0;
                if (auto* notations = note->getChildByName ("notations"))
                    for (auto* tuplet : notations->getChildWithTagNameIterator ("tuplet"))
                        (tuplet->getStringAttribute ("type") == "start" ? bracketStarts : bracketStops)++;
            }
    CHECK (modified == 3 + 2 + 6);
    CHECK (bracketStarts == 3);
    CHECK (bracketStops == 3);

    auto imported = Project::createDefault();
    io::MusicXmlImportResult r;
    REQUIRE (io::importMusicXml (*imported, file.getFile(), {}, nullptr, &r).wasOk());
    std::vector<N> back;
    for (auto& n : imported->findPattern (r.patternId).getNoteList (r.channelIds[0], false, nullptr).getNotes())
        back.push_back ({n.getStart(), n.getLength(), n.getKey()});
    std::sort (back.begin(), back.end());
    CHECK (back == written);
}
