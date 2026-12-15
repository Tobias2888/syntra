#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace syntra
{
class Scale
{
public:
    Scale() = default;
    Scale (int type, int root);

    static Scale load (const juce::ValueTree& uiState);
    void store (juce::ValueTree uiState) const;

    static juce::StringArray getTypeNames();
    static juce::StringArray getRootNames();

    bool isActive() const { return type >= 0; }
    int getType() const { return type; }
    int getRoot() const { return root; }
    bool contains (int key) const;
    bool isRoot (int key) const;
    juce::String getName() const;

private:
    int type = -1;
    int root = 0;
};
} // namespace syntra
