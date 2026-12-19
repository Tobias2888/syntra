#pragma once

#include "ui/Assets.h"

namespace syntra
{
class SampledInstrument;

struct PreviewNote
{
    double start;
    double length;
    int key;
};

struct InstrumentSound
{
    int bank = 0;
    int program = 0;

    juce::String toValue() const;
    static std::optional<InstrumentSound> fromValue (const juce::String& value);
};

struct InstrumentAsset
{
    Asset asset;
    juce::String group;
    juce::String searchText;
};

std::vector<InstrumentAsset> getInstrumentAssets();
void addInstrumentMenus (juce::PopupMenu& menu, const std::function<void (const Asset&)>& choose);

void playInstrument (UiContext& context, const Asset& asset);
juce::AudioBuffer<float> renderInstrumentPreview (SampledInstrument& instrument, const InstrumentSound& sound, double sampleRate);

juce::AudioBuffer<float> renderPreviewNotes (SampledInstrument& instrument, const std::vector<PreviewNote>& notes, double seconds,
                                             double sampleRate);
void playPreview (UiContext& context, std::function<juce::AudioBuffer<float> (double sampleRate)> render);

juce::String getSoundsStatus();
void downloadSounds();
void askToDownloadSounds (UiContext& context);
void reloadInstruments (UiContext& context);
} // namespace syntra
