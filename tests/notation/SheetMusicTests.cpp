#include "engine/ProcessorRegistry.h"
#include "instruments/Instruments.h"
#include "instruments/SampledInstrument.h"
#include "io/ProjectFile.h"
#include "notation/KeySignatures.h"
#include "notation/SheetMusic.h"
#include "ui/DemoProject.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <memory>
#include <string>
#include <vector>

using namespace syntra;

namespace
{
constexpr int kMinor = 1;
constexpr int kDorian = 7;

std::unique_ptr<Project> createTune (int numBars)
{
    registerCoreBuiltins();
    registerInstrumentBuiltins();
    std::unique_ptr<Project> project = Project::createDefault();
    const Channel violin = project->addChannel ("Violin", "builtin:testtone", nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.setLengthTicks (static_cast<juce::int64> (numBars) * 4 * kPpq, nullptr);
    NoteList notes = pattern.getNoteList (violin.getId(), true, nullptr);
    const std::vector<int> keys{62, 64, 66, 67, 69, 71, 73, 74};
    for (int i = 0; i < numBars * 8; ++i)
    {
        notes.addNote (i * kPpq / 2, kPpq / 2, keys[static_cast<size_t> (i) % keys.size()], 0.8f, nullptr);
    }
    return project;
}

SheetOptions getPatternOptions (const Project& project)
{
    SheetOptions options;
    options.isSong = false;
    options.patternId = project.getCurrentPattern().getId();
    options.title = "Tune";
    return options;
}

std::unique_ptr<Project> createSong (const juce::String& name, const std::vector<ScoreNote>& notes)
{
    registerCoreBuiltins();
    registerInstrumentBuiltins();
    std::unique_ptr<Project> project = Project::createDefault();
    const Channel channel = project->addChannel (name, "builtin:testtone", nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.setLengthTicks (kPpq * 4, nullptr);
    NoteList list = pattern.getNoteList (channel.getId(), true, nullptr);
    for (const ScoreNote& note : notes)
    {
        list.addNote (note.start, note.end - note.start, note.key, note.velocity, nullptr);
    }
    return project;
}

Score getScore (Project& project)
{
    Score score;
    REQUIRE (createScore (project, getPatternOptions (project), score).wasOk());
    return score;
}

juce::String describe (const ScoreVoice& voice)
{
    juce::StringArray chords;
    for (const ScoreChord& chord : voice)
    {
        chords.add (juce::String (chord.start * 4 / kPpq) + "-" + juce::String (chord.end * 4 / kPpq));
    }
    return chords.joinIntoString (" ");
}

juce::String describeValues (int start, int end, const ScoreMeter& meter, bool isRest = false)
{
    juce::StringArray values;
    for (const NoteValue& value : splitDuration (start * kPpq / 4, end * kPpq / 4, meter, isRest))
    {
        values.add (juce::String (value.type) + (value.isDotted ? "." : ""));
    }
    return values.joinIntoString (" ");
}
} // namespace

TEST_CASE ("A pattern becomes a page of sheet music inside the margins", "[notation]")
{
    const std::unique_ptr<Project> project = createTune (4);
    std::vector<SheetPage> pages;
    const juce::Result result = renderSheet (*project, getPatternOptions (*project), pages);
    INFO (result.getErrorMessage());
    REQUIRE (result.wasOk());
    REQUIRE (pages.size() == 1);
    CHECK (pages[0].shapes.size() > 60);

    juce::Rectangle<float> bounds;
    for (const SheetShape& shape : pages[0].shapes)
    {
        bounds = bounds.isEmpty() ? shape.path.getBounds() : bounds.getUnion (shape.path.getBounds());
    }
    CHECK (juce::Rectangle<float> (pages[0].size.x, pages[0].size.y).reduced (20.0f).contains (bounds));
    CHECK (bounds.getWidth() > pages[0].size.x * 0.7f);
}

TEST_CASE ("Long music needs more pages and the PDF contains all of them", "[notation]")
{
    const std::unique_ptr<Project> project = createTune (120);
    std::vector<SheetPage> pages;
    REQUIRE (renderSheet (*project, getPatternOptions (*project), pages).wasOk());
    CHECK (pages.size() > 1);

    const juce::TemporaryFile file (".pdf");
    REQUIRE (exportSheetPdf (*project, getPatternOptions (*project), file.getFile()).wasOk());
    juce::MemoryBlock data;
    REQUIRE (file.getFile().loadFileAsData (data));
    const std::string pdf (data.begin(), data.end());
    CHECK (pdf.starts_with ("%PDF-1.4"));
    CHECK (pdf.find ("/Count " + std::to_string (pages.size()) + " ") != std::string::npos);
    CHECK (pdf.ends_with ("%%EOF\n"));
}

TEST_CASE ("Without notes there is no sheet music", "[notation]")
{
    registerCoreBuiltins();
    const std::unique_ptr<Project> project = Project::createDefault();
    const juce::TemporaryFile file (".pdf");
    const juce::Result result = exportSheetPdf (*project, getPatternOptions (*project), file.getFile());
    CHECK (result.failed());
    CHECK (result.getErrorMessage().startsWith ("There are no notes"));
    CHECK_FALSE (file.getFile().exists());
}

TEST_CASE ("The scale of a channel decides the key signature", "[notation]")
{
    CHECK (getKeySignature ({}) == 0);
    CHECK (getKeySignature (Scale (0, 0)) == 0);
    CHECK (getKeySignature (Scale (0, 2)) == 2);
    CHECK (getKeySignature (Scale (0, 5)) == -1);
    CHECK (getKeySignature (Scale (kMinor, 9)) == 0);
    CHECK (getKeySignature (Scale (kMinor, 0)) == -3);
    CHECK (getKeySignature (Scale (kMinor, 4)) == 1);
    CHECK (getKeySignature (Scale (kDorian, 2)) == 0);
}

TEST_CASE ("Beams join notes and accidentals appear only where needed", "[notation]")
{
    const std::unique_ptr<Project> project = createTune (1);
    Score score = getScore (*project);
    CHECK (score.fifths == 2);
    const juce::String inD = createScoreXml (score)->toString();
    CHECK (inD.contains ("<beam number=\"1\">begin</beam>"));
    CHECK (inD.contains ("<beam number=\"1\">end</beam>"));
    CHECK_FALSE (inD.contains ("<accidental>"));

    score.fifths = 0;
    CHECK (createScoreXml (score)->toString().contains ("<accidental>sharp</accidental>"));
}

TEST_CASE ("Short steps are written as plain beats", "[notation]")
{
    const std::unique_ptr<Project> project = createSong ("Lead", {{0, 240, 60}, {960, 1200, 62}, {1440, 1680, 64}, {1920, 2160, 60}});
    const Score score = getScore (*project);
    REQUIRE (score.parts.size() == 1);
    REQUIRE (score.parts[0].staves[0].voices.size() == 1);
    CHECK (describe (score.parts[0].staves[0].voices[0]) == "0-4 4-6 6-8 8-12");
    CHECK_FALSE (createScoreXml (score)->toString().contains ("16th"));
}

TEST_CASE ("Sloppily played notes become a clean rhythm", "[notation]")
{
    const std::unique_ptr<Project> project = createSong ("Lead", {{14, 1120, 60}, {31, 1050, 64}, {971, 1730, 62}, {1893, 3700, 65}});
    const Score score = getScore (*project);
    REQUIRE (score.parts[0].staves[0].voices.size() == 1);
    CHECK (describe (score.parts[0].staves[0].voices[0]) == "0-4 4-8 8-16");
    CHECK (score.parts[0].staves[0].voices[0][0].keys == std::vector<int>{60, 64});
}

TEST_CASE ("A long note under a melody gets its own voice", "[notation]")
{
    const std::unique_ptr<Project> project =
        createSong ("Violin", {{0, 3840, 62}, {0, 960, 74}, {960, 1920, 76}, {1920, 2880, 78}, {2880, 3840, 79}});
    const Score score = getScore (*project);
    REQUIRE (score.parts[0].staves[0].voices.size() == 2);
    CHECK (describe (score.parts[0].staves[0].voices[0]) == "0-4 4-8 8-12 12-16");
    CHECK (describe (score.parts[0].staves[0].voices[1]) == "0-16");
    CHECK_FALSE (createScoreXml (score)->toString().contains ("<tie "));
}

TEST_CASE ("Wide piano music gets two staves", "[notation]")
{
    const std::unique_ptr<Project> project = createSong ("Piano", {{0, 1920, 40}, {0, 960, 72}, {960, 1920, 76}, {1920, 3840, 43}});
    const Score score = getScore (*project);
    REQUIRE (score.parts[0].staves.size() == 2);
    CHECK (score.parts[0].staves[0].clef == "treble");
    CHECK (score.parts[0].staves[1].clef == "bass");
}

TEST_CASE ("All drums share one drum staff", "[notation]")
{
    const std::unique_ptr<Project> project = createDemoProject();
    Score score;
    REQUIRE (createScore (*project, {}, score).wasOk());
    REQUIRE (score.parts.size() == 4);
    CHECK (score.parts.back().isDrums);
    CHECK (score.parts.back().staves[0].clef == "percussion");
    const juce::String xml = createScoreXml (score)->toString();
    CHECK (xml.contains ("<notehead>x</notehead>"));
    CHECK (xml.contains ("<notehead>circle-x</notehead>"));
    CHECK (xml.contains ("<midi-unpitched>37</midi-unpitched>"));
    CHECK (SampledInstrument::readBank (SampledInstrument::createState (128, 0)) == 128);
    CHECK (SampledInstrument::readBank (SampledInstrument::createState (0, 40)) == 0);
}

TEST_CASE ("Note values show where the beats are", "[notation]")
{
    const ScoreMeter common{4, 4};
    CHECK (describeValues (0, 16, common) == "whole");
    CHECK (describeValues (0, 6, common) == "quarter.");
    CHECK (describeValues (3, 6, common) == "16th eighth");
    CHECK (describeValues (6, 10, common) == "eighth eighth");
    CHECK (describeValues (2, 6, common) == "quarter");
    CHECK (describeValues (2, 8, common, true) == "eighth quarter");
    const ScoreMeter compound{6, 8};
    CHECK (describeValues (0, 12, compound) == "half.");
    CHECK (describeValues (0, 6, compound) == "quarter.");
    CHECK (describeValues (4, 8, compound) == "eighth eighth");
}

TEST_CASE ("Every span is written completely in every time signature", "[notation]")
{
    for (const ScoreMeter& meter :
         {ScoreMeter{4, 4}, ScoreMeter{3, 4}, ScoreMeter{6, 8}, ScoreMeter{7, 8}, ScoreMeter{5, 4}, ScoreMeter{2, 2}})
    {
        const juce::int64 step = kPpq / 8;
        for (juce::int64 start = 0; start < meter.getMeasure(); start += step)
        {
            for (juce::int64 end = start + step; end <= meter.getMeasure(); end += step)
            {
                for (const bool isRest : {false, true})
                {
                    juce::int64 total = 0;
                    for (const NoteValue& value : splitDuration (start, end, meter, isRest))
                    {
                        total += value.ticks;
                    }
                    REQUIRE (total == end - start);
                }
            }
        }
    }
}

TEST_CASE ("Keys are spelled to match the key signature", "[notation]")
{
    const auto spell = [] (int key, int fifths)
    {
        const SpelledKey spelled = spellKey (key, fifths);
        return spelled.step + juce::String (spelled.alter) + "/" + juce::String (spelled.octave);
    };
    CHECK (spell (60, 0) == "C0/4");
    CHECK (spell (70, 0) == "B-1/4");
    CHECK (spell (66, 0) == "F1/4");
    CHECK (spell (65, 6) == "E1/4");
    CHECK (spell (63, -3) == "E-1/4");
    CHECK (spell (66, -2) == "F1/4");
    for (int fifths = -5; fifths <= 6; ++fifths)
    {
        for (int key = 24; key < 108; ++key)
        {
            const SpelledKey spelled = spellKey (key, fifths);
            const int natural = std::array<int, 7>{9, 11, 0, 2, 4, 5, 7}[static_cast<size_t> (spelled.step[0] - 'A')];
            CHECK ((spelled.octave + 1) * 12 + natural + spelled.alter == key);
            CHECK (std::abs (spelled.alter) <= 1);
        }
    }
    CHECK (findKeySignature ({60, 62, 64, 65, 67, 69, 71}, {}) == 0);
    CHECK (findKeySignature ({63, 65, 68, 59, 66, 70}, {6}) == 6);
    CHECK (findKeySignature ({60, 62, 64, 65, 67, 69, 71}, {6}) == 0);
}

TEST_CASE ("Sheet music pictures", "[.sheetpictures]")
{
    const juce::File folder (juce::SystemStats::getEnvironmentVariable ("SYNTRA_PICTURE_FOLDER", {}));
    const std::unique_ptr<Project> tune = createTune (12);
    Scale (0, 2).storeForChannel (tune->getUiState(), tune->getChannels().back().getId());
    NoteList notes = tune->getCurrentPattern().getNoteList (tune->getChannels().back().getId(), false, nullptr);
    notes.addNote (kPpq / 4, kPpq / 4, 80, 0.8f, nullptr);
    notes.addNote (kPpq * 7, kPpq * 5, 58, 0.8f, nullptr);
    CHECK (exportSheetPdf (*tune, getPatternOptions (*tune), folder.getChildFile ("tune.pdf")).wasOk());

    const juce::File songFile (juce::SystemStats::getEnvironmentVariable ("SYNTRA_SONG", {}));
    if (songFile.existsAsFile())
    {
        juce::String error;
        const std::unique_ptr<Project> song = io::loadProject (songFile, error);
        REQUIRE (song != nullptr);
        SheetOptions songOptions;
        songOptions.title = songFile.getFileNameWithoutExtension();
        songOptions.isSong = !song->getClips().empty();
        songOptions.patternId = song->getCurrentPattern().getId();
        CHECK (exportSheetPdf (*song, songOptions, folder.getChildFile ("song.pdf")).wasOk());
    }

    const std::unique_ptr<Project> demo = createDemoProject();
    SheetOptions options;
    options.title = juce::String::fromUTF8 ("Übung für Geige");
    const juce::Result result = exportSheetPdf (*demo, options, folder.getChildFile ("demo.pdf"));
    INFO (result.getErrorMessage());
    CHECK (result.wasOk());
}
