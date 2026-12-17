#include "ui/Transposition.h"

#include <algorithm>
#include <limits>
#include <map>

namespace syntra
{
namespace
{
    const juce::Identifier kTonality ("tonality");
    constexpr int kUnknown = -1;
    constexpr int kMajor = 0;
    constexpr int kMinor = 1;
    constexpr int kOctave = 12;
    constexpr int kNumKeys = 128;

    int getTonality (const Scale& scale) { return (scale.getRoot() - scale.getStepsAboveMajor() + kOctave) % kOctave; }

    int getStoredTonality (const Note& note) { return note.getTree().getProperty (kTonality, kUnknown); }

    int countForeignNotes (const std::vector<Note>& notes, const Scale& scale)
    {
        const Scale major (kMajor, getTonality (scale));
        return static_cast<int> (std::ranges::count_if (notes, [&scale, &major] (const Note& note)
                                                        { return !scale.contains (note.getKey()) && !major.contains (note.getKey()); }));
    }

    double getRootWeight (const std::vector<Note>& notes, int root)
    {
        double weight = 0.0;
        for (const Note& note : notes)
        {
            const int step = (note.getKey() - root + kOctave) % kOctave;
            const double importance = step == 0 ? 2.0 : (step == 7 ? 1.0 : 0.0);
            weight += importance * static_cast<double> (note.getLength());
        }

        return weight;
    }

    KeyGuess findKey (const std::vector<Note>& notes, const std::vector<int>& types, int expected)
    {
        struct Candidate
        {
            Scale scale;
            int foreign;
            double weight;
        };

        std::vector<Candidate> candidates;
        int fewest = std::numeric_limits<int>::max();
        for (const int type : types)
        {
            for (int root = 0; root < kOctave; ++root)
            {
                const Scale scale (type, root);
                candidates.push_back ({scale, countForeignNotes (notes, scale), getRootWeight (notes, root)});
                fewest = juce::jmin (fewest, candidates.back().foreign);
            }
        }

        const int tolerated = fewest + juce::jmax (1, static_cast<int> (notes.size()) / 10);
        const auto isExpected = [expected, tolerated] (const Candidate& candidate)
        { return getTonality (candidate.scale) == expected && candidate.foreign <= tolerated; };
        const bool isKnown = std::ranges::any_of (candidates, isExpected);
        std::erase_if (candidates, [&isExpected, isKnown, fewest] (const Candidate& candidate)
                       { return isKnown ? !isExpected (candidate) : candidate.foreign > fewest; });
        return {std::ranges::max_element (candidates, {}, &Candidate::weight)->scale, isKnown};
    }
} // namespace

void rememberKeys (const Project& project, const juce::String& channelId, const Scale& scale)
{
    if (!scale.isActive())
        return;

    for (Pattern& pattern : project.getPatterns())
    {
        const NoteList list = pattern.getNoteList (channelId, false, nullptr);
        if (!list.isValid())
            continue;

        std::vector<Note> notes = list.getNotes();
        std::erase_if (notes, [] (const Note& note) { return getStoredTonality (note) != kUnknown; });
        const Scale written = findKey (notes, {scale.getType()}, getTonality (scale)).scale;
        for (const Note& note : notes)
        {
            setWrittenKey (note, written, nullptr);
        }
    }
}

KeyGuess guessKey (const std::vector<Note>& notes, const Scale& channelScale)
{
    std::map<int, std::vector<Note>> groups;
    for (const Note& note : notes)
    {
        groups[getStoredTonality (note)].push_back (note);
    }
    if (groups.empty())
        return {channelScale.isActive() ? channelScale : Scale (kMajor, 0), channelScale.isActive()};

    const auto& [stored, group] = *std::ranges::max_element (groups, {}, [] (const auto& entry) { return entry.second.size(); });
    if (!channelScale.isActive())
        return findKey (group, {kMajor, kMinor}, stored);

    return findKey (group, {channelScale.getType()}, stored == kUnknown ? getTonality (channelScale) : stored);
}

int getKeyShift (int fromRoot, int toRoot)
{
    const int shift = toRoot - fromRoot;
    if (shift > kOctave / 2)
        return shift - kOctave;

    return shift < -kOctave / 2 ? shift + kOctave : shift;
}

int moveKey (int key, int shift)
{
    const int moved = key + shift;
    if (moved < 0)
        return moved + kOctave;

    return moved >= kNumKeys ? moved - kOctave : moved;
}

void setWrittenKey (Note note, const Scale& scale, juce::UndoManager* undo)
{
    note.getTree().setProperty (kTonality, getTonality (scale), undo);
}
} // namespace syntra
