#include "notation/Score.h"

#include "engine/ProcessorRegistry.h"
#include "engine/Sequence.h"
#include "instruments/SampledInstrument.h"
#include "instruments/Sampler.h"
#include "instruments/SoundLibrary.h"
#include "io/MusicXml.h"
#include "notation/KeySignatures.h"
#include "notation/WrittenScore.h"

#include <algorithm>
#include <numeric>
#include <optional>

namespace syntra
{
namespace
{
    constexpr int kMiddleC = 60;
    constexpr int kBassClefPitch = 57;
    constexpr int kLowHand = 53;
    constexpr int kHighHand = 67;
    constexpr int kHandPercent = 10;
    constexpr int kOtherDrum = 76;

    struct DrumName
    {
        const char* word;
        int key;
    };

    const std::vector<DrumName> kDrumNames{{"kick", 36},
                                           {"rim", 37},
                                           {"snare", 38},
                                           {"clap", 39},
                                           {"hat", 42},
                                           {"hihat", 42},
                                           {"tom", 47},
                                           {"crash", 49},
                                           {"cymbal", 49},
                                           {"becken", 49},
                                           {"ride", 51},
                                           {"tambourine", 54},
                                           {"tamb", 54},
                                           {"cowbell", 56},
                                           {"shaker", 70},
                                           {"perc", kOtherDrum},
                                           {"percussion", kOtherDrum}};

    std::optional<int> findDrumByName (const juce::String& name)
    {
        juce::StringArray words;
        words.addTokens (name.toLowerCase(), " -_.,()/0123456789", {});
        if (words.contains ("open") && (words.contains ("hat") || words.contains ("hihat")))
            return 46;

        for (const DrumName& drum : kDrumNames)
        {
            for (const juce::String& word : words)
            {
                if (word == drum.word || word == juce::String (drum.word) + "s")
                    return drum.key;
            }
        }
        return std::nullopt;
    }

    struct ChannelNotes
    {
        Channel channel;
        std::vector<ScoreNote> notes;
        juce::String clef;
        int fifths = 0;
        bool isDrums = false;
    };

    bool hasSingleKey (const std::vector<ScoreNote>& notes)
    {
        return std::ranges::all_of (notes, [&notes] (const ScoreNote& note) { return note.key == notes.front().key; });
    }

    void detectDrums (ChannelNotes& part)
    {
        part.isDrums = isDrumKit (part.channel) || part.clef == "percussion";
        if (part.isDrums || !hasSingleKey (part.notes))
            return;

        const std::optional<int> drum = findDrumKey (part.channel);
        part.isDrums = drum.has_value();
        if (!part.isDrums)
            return;

        for (ScoreNote& note : part.notes)
        {
            note.key = *drum;
        }
    }

    void readSettings (const Project& project, const SheetOptions& options, ChannelNotes& part)
    {
        for (const Pattern& pattern : project.getPatterns())
        {
            if (!options.isSong && pattern.getId() != options.patternId)
                continue;

            for (const NoteList& list : pattern.getNoteLists())
            {
                if (list.getChannelId() != part.channel.getId() || list.getNotes().empty())
                    continue;

                part.fifths = part.fifths != 0 ? part.fifths : list.getKeySig();
                part.clef = part.clef.isEmpty() && list.getTree().hasProperty (ids::clef) ? list.getClef() : part.clef;
            }
        }
    }

    std::vector<ChannelNotes> collectNotes (Project& project, const SheetOptions& options, const CompiledSequence& sequence)
    {
        const std::vector<Channel> channels = project.getChannels();
        std::vector<ChannelNotes> parts (channels.size());
        for (size_t i = 0; i < channels.size(); ++i)
        {
            parts[i].channel = channels[i];
        }
        for (const SeqEvent& event : sequence.events)
        {
            if (event.isNoteOn() && juce::isPositiveAndBelow (event.channel, static_cast<int> (parts.size())))
            {
                parts[static_cast<size_t> (event.channel)].notes.push_back (
                    {event.tick, event.tick + event.length, event.key, static_cast<float> (event.velocity) / 127.0f});
            }
        }
        std::erase_if (parts,
                       [&options] (const ChannelNotes& part)
                       {
                           const bool isWanted = options.channelId.isEmpty() || part.channel.getId() == options.channelId;
                           return part.notes.empty() || !isWanted;
                       });
        for (ChannelNotes& part : parts)
        {
            readSettings (project, options, part);
            detectDrums (part);
        }
        return parts;
    }

    int chooseKeySignature (Project& project, const std::vector<ChannelNotes>& parts)
    {
        std::vector<int> keys;
        std::vector<int> suggestions;
        for (const ChannelNotes& part : parts)
        {
            if (part.isDrums)
                continue;

            for (const ScoreNote& note : part.notes)
            {
                keys.push_back (note.key);
            }
            const Scale scale = Scale::loadForChannel (project.getUiState(), part.channel.getId());
            if (part.fifths != 0)
            {
                suggestions.push_back (part.fifths);
            }
            if (scale.isActive())
            {
                suggestions.push_back (getKeySignature (scale));
            }
        }
        return findKeySignature (keys, suggestions);
    }

    juce::String chooseClefFor (const std::vector<ScoreNote>& notes)
    {
        const int sum = std::accumulate (notes.begin(), notes.end(), 0, [] (int total, const ScoreNote& note) { return total + note.key; });
        return sum < kBassClefPitch * static_cast<int> (notes.size()) ? "bass" : "treble";
    }

    bool needsTwoHands (const std::vector<ScoreNote>& notes)
    {
        const std::ptrdiff_t numLow = std::ranges::count_if (notes, [] (const ScoreNote& note) { return note.key < kLowHand; });
        const std::ptrdiff_t numHigh = std::ranges::count_if (notes, [] (const ScoreNote& note) { return note.key > kHighHand; });
        return juce::jmin (numLow, numHigh) * 100 >= std::ssize (notes) * kHandPercent;
    }

    ScorePart createPart (const ChannelNotes& source, juce::int64 end, juce::int64 beat)
    {
        ScorePart part;
        part.name = source.channel.getName();
        const std::vector<ScoreNote> notes = quantize (source.notes, end);
        if (!source.clef.isEmpty() || !needsTwoHands (notes))
        {
            part.staves.push_back ({source.clef.isEmpty() ? chooseClefFor (notes) : source.clef, createVoices (notes, beat)});
            return part;
        }

        std::vector<ScoreNote> high;
        std::vector<ScoreNote> low;
        std::ranges::partition_copy (notes, std::back_inserter (high), std::back_inserter (low),
                                     [] (const ScoreNote& note) { return note.key >= kMiddleC; });
        part.staves.push_back ({"treble", createVoices (high, beat)});
        part.staves.push_back ({"bass", createVoices (low, beat)});
        return part;
    }

    ScorePart createDrumPart (const std::vector<ChannelNotes>& parts, juce::int64 end, juce::int64 beat)
    {
        ScorePart drums;
        drums.isDrums = true;
        std::vector<ScoreNote> hits;
        for (const ChannelNotes& part : parts)
        {
            if (!part.isDrums)
                continue;

            drums.name = hits.empty() ? part.channel.getName() : TRANS ("Drums");
            const std::vector<ScoreNote> notes = quantize (part.notes, end);
            hits.insert (hits.end(), notes.begin(), notes.end());
        }
        if (!hits.empty())
        {
            drums.staves.push_back ({"percussion", {createDrumVoice (hits, beat)}});
        }
        return drums;
    }
} // namespace

int Score::countStaves() const
{
    return std::accumulate (parts.begin(), parts.end(), 0,
                            [] (int total, const ScorePart& part) { return total + static_cast<int> (part.staves.size()); });
}

bool isDrumKit (const Channel& channel)
{
    return channel.getProcessorType() == makeBuiltinProcessorType (SampledInstrument::kTypeId) &&
           SampledInstrument::readBank (channel.getProcessorState()) == SoundLibrary::kDrumBank;
}

std::optional<int> findDrumKey (const Channel& channel)
{
    const std::optional<int> named = findDrumByName (channel.getName());
    const bool isSampler = channel.getProcessorType() == makeBuiltinProcessorType (Sampler::kTypeId);
    return named.has_value() || !isSampler ? named : std::optional<int> (kOtherDrum);
}

juce::String chooseClef (const Channel& channel)
{
    if (isDrumKit (channel))
        return "percussion";
    if (channel.getProcessorType() != makeBuiltinProcessorType (SampledInstrument::kTypeId))
        return "treble";

    const int program = SampledInstrument::readProgram (channel.getProcessorState());
    const auto isBetween = [program] (int first, int last) { return program >= first && program <= last; };
    if (isBetween (0, 7) || isBetween (16, 23) || program == 46)
        return "grand";
    if (isBetween (32, 39) || isBetween (42, 43) || isBetween (57, 58) || program == 47 || program == 70)
        return "bass";

    return program == 41 ? "alto" : "treble";
}

DrumSign getDrumSign (int drumKey)
{
    switch (drumKey)
    {
    case 35:
    case 36:
        return {"F", 4, "normal"};
    case 37:
        return {"C", 5, "x"};
    case 38:
    case 40:
        return {"C", 5, "normal"};
    case 39:
        return {"C", 5, "diamond"};
    case 41:
    case 43:
        return {"A", 4, "normal"};
    case 45:
    case 47:
        return {"D", 5, "normal"};
    case 48:
    case 50:
        return {"E", 5, "normal"};
    case 42:
        return {"G", 5, "x"};
    case 44:
        return {"D", 4, "x"};
    case 46:
        return {"G", 5, "circle-x"};
    case 49:
    case 52:
    case 55:
    case 57:
        return {"A", 5, "x"};
    case 51:
    case 59:
        return {"F", 5, "x"};
    case 53:
        return {"F", 5, "diamond"};
    case 54:
        return {"E", 5, "x"};
    case 56:
        return {"E", 5, "triangle"};
    default:
        return {"B", 4, "x"};
    }
}

juce::Result createScore (Project& project, const SheetOptions& options, Score& score)
{
    const std::vector<Channel> channels = project.getChannels();
    ChannelPlayMap map;
    for (size_t i = 0; i < channels.size(); ++i)
    {
        map[channels[i].getId()] = {static_cast<int> (i), 0};
    }
    const Pattern pattern = options.isSong ? Pattern() : project.findPattern (options.patternId);
    if (!options.isSong && !pattern.isValid())
        return juce::Result::fail ("Unknown pattern");
    const Pattern sheet = options.isSong ? joinPatterns (project) : pattern;
    if (sheet.isSheetMusic())
    {
        WrittenScore exact = createWrittenScore (project, sheet, options.channelId);
        transposeForPlayers (project, options.isConcertPitch, exact);
        score = exact.score;
        score.title = options.title;
        return exact.notes.empty() ? juce::Result::fail ("There are no notes to export") : juce::Result::ok();
    }

    const CompiledSequence sequence = options.isSong ? compileSong (project, map, 0.0f) : compilePattern (pattern, map, 0.0f);
    const std::vector<ChannelNotes> parts = collectNotes (project, options, sequence);
    if (parts.empty())
        return juce::Result::fail ("There are no notes to export");

    score = {};
    score.title = options.title;
    score.bpm = project.getBpm();
    score.meter = {juce::jmax (1, project.getTimeSigNumerator()), juce::jmax (1, project.getTimeSigDenominator())};
    const juce::int64 measure = score.meter.getMeasure();
    score.numMeasures = static_cast<int> (juce::jmax<juce::int64> (1, (sequence.length + measure - 1) / measure));
    score.fifths = chooseKeySignature (project, parts);

    const juce::int64 end = score.numMeasures * measure;
    const juce::int64 beat = score.meter.getBeat();
    for (const ChannelNotes& part : parts)
    {
        if (!part.isDrums)
        {
            const io::InstrumentTransposition transposition = io::findTransposition (part.channel);
            const bool isWritten = transposition.isTransposing() && !options.isConcertPitch;
            ChannelNotes written = part;
            for (ScoreNote& note : written.notes)
            {
                note.key = isWritten ? transposition.toWritten (note.key) : note.key;
            }
            ScorePart created = createPart (written, end, beat);
            created.fifths = isWritten ? io::shiftKeySignature (score.fifths, transposition.getWrittenFifthsShift()) : score.fifths;
            created.transposition = isWritten ? transposition : io::InstrumentTransposition();
            const bool namesKey = transposition.key.isNotEmpty() && !created.name.containsIgnoreCase (" in " + transposition.key);
            created.name = namesKey ? created.name + " in " + transposition.key : created.name;
            score.parts.push_back (created);
        }
    }
    const ScorePart drums = createDrumPart (parts, end, beat);
    if (!drums.staves.empty())
    {
        score.parts.push_back (drums);
    }
    return juce::Result::ok();
}

juce::Result exportSheetMusicXml (Project& project, const SheetOptions& options, const juce::File& file)
{
    Score score;
    const juce::Result created = createScore (project, options, score);
    if (created.failed())
        return created;
    if (!file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create " + file.getParentDirectory().getFullPathName());

    return io::writeScore (*createScoreXml (score), file);
}
} // namespace syntra
