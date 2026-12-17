#include "ui/Scale.h"

#include <array>
#include <vector>

namespace syntra
{
namespace
{
    const juce::Identifier kScaleType ("scaleType");
    const juce::Identifier kScaleRoot ("scaleRoot");
    const juce::Identifier kScales ("SCALES");
    const juce::Identifier kScale ("SCALE");
    const juce::Identifier kChannel ("channel");

    struct ScaleShape
    {
        const char* id;
        const char* name;
        std::vector<int> steps;
        int stepsAboveMajor = 0;
    };

    const std::vector<ScaleShape>& getShapes()
    {
        static const std::vector<ScaleShape> shapes{{"major", NEEDS_TRANS ("Major"), {0, 2, 4, 5, 7, 9, 11}},
                                                    {"minor", NEEDS_TRANS ("Minor"), {0, 2, 3, 5, 7, 8, 10}, 9},
                                                    {"harmonicMinor", NEEDS_TRANS ("Harmonic minor"), {0, 2, 3, 5, 7, 8, 11}, 9},
                                                    {"melodicMinor", NEEDS_TRANS ("Melodic minor"), {0, 2, 3, 5, 7, 9, 11}, 9},
                                                    {"majorPentatonic", NEEDS_TRANS ("Major pentatonic"), {0, 2, 4, 7, 9}},
                                                    {"minorPentatonic", NEEDS_TRANS ("Minor pentatonic"), {0, 3, 5, 7, 10}, 9},
                                                    {"blues", NEEDS_TRANS ("Blues"), {0, 3, 5, 6, 7, 10}, 9},
                                                    {"dorian", NEEDS_TRANS ("Dorian"), {0, 2, 3, 5, 7, 9, 10}, 2},
                                                    {"phrygian", NEEDS_TRANS ("Phrygian"), {0, 1, 3, 5, 7, 8, 10}, 4},
                                                    {"lydian", NEEDS_TRANS ("Lydian"), {0, 2, 4, 6, 7, 9, 11}, 5},
                                                    {"mixolydian", NEEDS_TRANS ("Mixolydian"), {0, 2, 4, 5, 7, 9, 10}, 7}};
        return shapes;
    }
} // namespace

Scale::Scale (int scaleType, int scaleRoot)
    : type (juce::isPositiveAndBelow (scaleType, static_cast<int> (getShapes().size())) ? scaleType : -1)
    , root (juce::jlimit (0, 11, scaleRoot))
{
}

Scale Scale::load (const juce::ValueTree& uiState)
{
    const juce::String id = uiState[kScaleType].toString();
    const std::vector<ScaleShape>& shapes = getShapes();
    for (size_t i = 0; i < shapes.size(); ++i)
    {
        if (id == shapes[i].id)
            return {static_cast<int> (i), uiState[kScaleRoot]};
    }

    return {-1, uiState[kScaleRoot]};
}

void Scale::store (juce::ValueTree uiState, juce::UndoManager* undo) const
{
    uiState.setProperty (kScaleType, isActive() ? juce::String (getShapes()[static_cast<size_t> (type)].id) : juce::String(), undo);
    uiState.setProperty (kScaleRoot, root, undo);
}

bool Scale::isStoredIn (const juce::ValueTree& node) { return node.hasType (kScales); }

Scale Scale::loadForChannel (const juce::ValueTree& uiState, const juce::String& channelId)
{
    const juce::ValueTree own = uiState.getChildWithName (kScales).getChildWithProperty (kChannel, channelId);
    return load (own.isValid() ? own : uiState);
}

void Scale::storeForChannel (juce::ValueTree uiState, const juce::String& channelId, juce::UndoManager* undo) const
{
    juce::ValueTree scales = uiState.getOrCreateChildWithName (kScales, nullptr);
    juce::ValueTree own = scales.getChildWithProperty (kChannel, channelId);
    if (own.isValid())
    {
        store (own, undo);
        return;
    }

    own = juce::ValueTree (kScale, {{kChannel, channelId}});
    store (own);
    scales.appendChild (own, undo);
}

juce::StringArray Scale::getTypeNames()
{
    juce::StringArray names;
    for (const ScaleShape& shape : getShapes())
    {
        names.add (TRANS (shape.name));
    }

    return names;
}

juce::StringArray Scale::getRootNames() { return {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; }

bool Scale::contains (int key) const
{
    if (!isActive())
        return true;

    const std::vector<int>& steps = getShapes()[static_cast<size_t> (type)].steps;
    return std::find (steps.begin(), steps.end(), (key - root + 12) % 12) != steps.end();
}

int Scale::getStepsAboveMajor() const { return isActive() ? getShapes()[static_cast<size_t> (type)].stepsAboveMajor : 0; }

bool Scale::isRoot (int key) const { return isActive() && (key - root + 12) % 12 == 0; }

juce::String Scale::getName() const { return isActive() ? getRootNames()[root] + " " + getTypeNames()[type] : juce::String(); }
} // namespace syntra
