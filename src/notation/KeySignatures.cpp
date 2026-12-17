#include "notation/KeySignatures.h"

#include <algorithm>
#include <array>

namespace syntra
{
namespace
{
    constexpr int kFlattest = -5;
    constexpr int kSharpest = 6;
    constexpr int kToleratedPercent = 10;
    const juce::String kFifthsOrder ("FCGDAEB");

    int getFifthsPosition (int key) { return (key * 7) % 12; }

    int countForeignKeys (const std::vector<int>& keys, int fifths)
    {
        return static_cast<int> (
            std::ranges::count_if (keys, [fifths] (int key) { return (getFifthsPosition (key) - (fifths - 1) + 24) % 12 > 6; }));
    }
} // namespace

int getKeySignature (const Scale& scale)
{
    if (!scale.isActive())
        return 0;

    const int majorRoot = (scale.getRoot() + 12 - scale.getStepsAboveMajor()) % 12;
    return (majorRoot * 7 + 5) % 12 - 5;
}

int findKeySignature (const std::vector<int>& keys, const std::vector<int>& suggestions)
{
    int best = 0;
    int fewest = countForeignKeys (keys, 0);
    for (int distance = 1; distance <= kSharpest; ++distance)
    {
        for (const int fifths : {distance, -distance})
        {
            const int foreign = fifths >= kFlattest ? countForeignKeys (keys, fifths) : fewest;
            if (foreign < fewest)
            {
                best = fifths;
                fewest = foreign;
            }
        }
    }

    const int tolerated = fewest + static_cast<int> (keys.size()) * kToleratedPercent / 100;
    for (const int suggestion : suggestions)
    {
        if (countForeignKeys (keys, suggestion) <= tolerated)
            return suggestion;
    }
    return best;
}

int getKeyAlter (const juce::String& step, int fifths)
{
    const int position = kFifthsOrder.indexOf (step);
    if (fifths > 0)
        return position < fifths ? 1 : 0;

    return 6 - position < -fifths ? -1 : 0;
}

SpelledKey spellKey (int key, int fifths)
{
    static constexpr std::array<int, 7> kNaturals{5, 0, 7, 2, 9, 4, 11};
    const int lowest = fifths - 3;
    int position = getFifthsPosition (key);
    while (position >= lowest + 12)
    {
        position -= 12;
    }
    while (position < lowest)
    {
        position += 12;
    }
    if (position > 12)
    {
        position -= 12;
    }
    if (position < -8)
    {
        position += 12;
    }

    const int index = (position + 15) % 7;
    const int alter = (position + 15) / 7 - 2;
    return {kFifthsOrder.substring (index, index + 1), alter, (key - alter - kNaturals[static_cast<size_t> (index)]) / 12 - 1};
}
} // namespace syntra
