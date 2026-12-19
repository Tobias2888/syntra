#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <memory>
#include <vector>

namespace syntra
{
struct ProgramEnvelope
{
    float delay = 0.0f;
    float attack = 0.0f;
    float hold = 0.0f;
    float decay = 0.0f;
    float sustain = 1.0f;
    float release = 0.0f;
    float keyToHold = 0.0f;
    float keyToDecay = 0.0f;
};

struct SampleRegion
{
    enum class Loop
    {
        None,
        Always,
        WhileHeld
    };

    std::shared_ptr<const juce::AudioBuffer<float>> audio;
    double sampleRate = 44100.0;
    int lowKey = 0;
    int highKey = 127;
    int lowVelocity = 0;
    int highVelocity = 127;
    float rootKey = 60.0f;
    float keyScale = 1.0f;
    double start = 0.0;
    double end = 0.0;
    Loop loop = Loop::None;
    double loopStart = 0.0;
    double loopEnd = 0.0;
    float gain = 1.0f;
    float left = 1.0f;
    float right = 1.0f;
    int chokeGroup = 0;
    bool playsToEnd = false;
    ProgramEnvelope volume;
    ProgramEnvelope modulation;
    float modulationToPitch = 0.0f;
    float modulationToFilter = 0.0f;
    float filterFrequency = 20000.0f;
    float filterResonance = 0.0f;
    float vibratoDelay = 0.0f;
    float vibratoRate = 5.5f;
    float vibratoToPitch = 0.0f;
    float tremoloDelay = 0.0f;
    float tremoloRate = 5.5f;
    float tremoloToPitch = 0.0f;
    float tremoloToFilter = 0.0f;
    float tremoloToVolume = 0.0f;
};

struct SampleProgram
{
    std::vector<SampleRegion> regions;
    float gain = 1.0f;
    int lowestKey = 127;
    int highestKey = 0;
    double tailSeconds = 0.0;
};
} // namespace syntra
