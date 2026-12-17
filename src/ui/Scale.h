#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace syntra
{
class Scale
{
public:
    Scale() = default;
    Scale (int type, int root);

    static bool isStoredIn (const juce::ValueTree& node);
    static Scale load (const juce::ValueTree& uiState);
    static Scale loadForChannel (const juce::ValueTree& uiState, const juce::String& channelId);
    void store (juce::ValueTree uiState, juce::UndoManager* undo = nullptr) const;
    void storeForChannel (juce::ValueTree uiState, const juce::String& channelId, juce::UndoManager* undo = nullptr) const;

    static juce::StringArray getTypeNames();
    static juce::StringArray getRootNames();

    bool isActive() const { return type >= 0; }
    int getType() const { return type; }
    int getRoot() const { return root; }
    int getStepsAboveMajor() const;
    bool contains (int key) const;
    bool isRoot (int key) const;
    juce::String getName() const;

private:
    int type = -1;
    int root = 0;
};
} // namespace syntra
