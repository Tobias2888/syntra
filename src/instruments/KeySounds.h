#pragma once

#include "instruments/SampleProgram.h"

#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <optional>

namespace syntra
{
struct KeySounds
{
    static constexpr int kNumKeys = 12;
    static constexpr int kLowestKey = 60;

    juce::String name;
    std::array<juce::String, kNumKeys> files;
    bool playsToEnd = false;
    int transposition = 0;

    bool operator== (const KeySounds& other) const = default;

    bool isEmpty() const;
    std::optional<int> findSource (int key) const;
    std::shared_ptr<const SampleProgram> load() const;

    void store (juce::ValueTree& tree) const;
    static std::optional<KeySounds> restore (const juce::ValueTree& tree);
    static juce::String getFileProperty (int index) { return "key" + juce::String (index); }
};
} // namespace syntra
