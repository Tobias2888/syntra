#pragma once

#include "instruments/KeySounds.h"
#include "model/FileFormat.h"

namespace syntra
{
inline const juce::String kPackExtension{".sntpack"};
inline const juce::String kPackDescription{"pack.xml"};

const FileFormat& getPackFormat();

struct PackInstrument
{
    juce::String id;
    juce::String name;
    bool playsToEnd = false;
    std::array<juce::String, KeySounds::kNumKeys> files;
    int transposition = 0;
};

struct SoundPack
{
    juce::String id;
    juce::String name;
    juce::String author;
    juce::StringArray sounds;
    std::vector<PackInstrument> instruments;
    juce::File folder;

    bool isEmpty() const { return sounds.isEmpty() && instruments.empty(); }
    juce::File getFile (const juce::String& entry) const { return folder.getChildFile (entry); }
    PackInstrument* findInstrument (const juce::String& instrumentId);
    const PackInstrument* findInstrument (const juce::String& instrumentId) const;
    KeySounds getKeySounds (const PackInstrument& instrument) const;
    juce::StringArray getEntries() const;

    juce::String toXml() const;
    static std::optional<SoundPack> fromXml (const juce::String& text, juce::String& error);
};
} // namespace syntra
