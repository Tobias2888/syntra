#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace syntra
{
struct PianoKeys
{
    static constexpr int kNumKeys = 128;
    static constexpr float kBlackKeyShare = 0.62f;

    juce::Rectangle<float> area;
    float keyHeight = 15.0f;
    std::function<float (int key)> keyToY;
    std::function<std::optional<juce::Colour> (int key)> getPressedColour;
    std::function<void (int key, juce::Rectangle<float> blackArea)> paintMark;

    void paint (juce::Graphics& g, juce::Range<int> keys) const;

    static bool isBlack (int key) { return juce::MidiMessage::isMidiNoteBlack (key); }
    static juce::String getName (int key) { return juce::MidiMessage::getMidiNoteName (key, true, true, 4); }
};
} // namespace syntra
