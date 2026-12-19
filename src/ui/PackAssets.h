#pragma once

#include "content/PackLibrary.h"
#include "ui/Assets.h"

namespace syntra
{
bool isPackInstrument (const juce::String& value);
std::optional<KeySounds> findPackInstrument (const juce::String& value);
std::vector<Asset> getPackInstruments (const SoundPack& pack);
std::vector<Asset> getPackSounds (const SoundPack& pack);
void addPackMenu (juce::PopupMenu& menu, const std::function<void (const Asset&)>& choose);

juce::AudioBuffer<float> renderPackKey (const KeySounds& sounds, int key, double sampleRate);
void playPackKey (UiContext& context, const KeySounds& sounds, int key);
void playPackInstrument (UiContext& context, const KeySounds& sounds);
} // namespace syntra
