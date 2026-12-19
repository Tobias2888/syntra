#include "ui/PackAssets.h"

#include "instruments/SampledInstrument.h"
#include "ui/InstrumentSounds.h"

namespace syntra
{
namespace
{
    constexpr double kHeldSeconds = 1.2;
    constexpr double kLongestPreview = 12.0;
    constexpr int kMaximumPreviewKeys = 4;
    const juce::String kValuePrefix ("pack:");

    std::shared_ptr<SampledInstrument> createInstrument (const KeySounds& sounds)
    {
        const std::shared_ptr<SampledInstrument> instrument = std::make_shared<SampledInstrument>();
        restoreProcessorState (*instrument, SampledInstrument::createState (sounds));
        return instrument;
    }
} // namespace

bool isPackInstrument (const juce::String& value) { return value.startsWith (kValuePrefix); }

std::optional<KeySounds> findPackInstrument (const juce::String& value)
{
    const juce::StringArray parts = juce::StringArray::fromTokens (value, ":", {});
    if (!isPackInstrument (value) || parts.size() != 3)
        return std::nullopt;

    const SoundPack* pack = PackLibrary::getInstance().find (parts[1]);
    const PackInstrument* instrument = pack != nullptr ? pack->findInstrument (parts[2]) : nullptr;
    return instrument != nullptr ? std::optional<KeySounds> (pack->getKeySounds (*instrument)) : std::nullopt;
}

std::vector<Asset> getPackInstruments (const SoundPack& pack)
{
    std::vector<Asset> assets;
    for (const PackInstrument& instrument : pack.instruments)
    {
        if (!pack.getKeySounds (instrument).isEmpty())
        {
            assets.push_back ({Asset::Kind::Instrument, kValuePrefix + pack.id + ":" + instrument.id, instrument.name});
        }
    }
    return assets;
}

std::vector<Asset> getPackSounds (const SoundPack& pack)
{
    std::vector<Asset> assets;
    for (const juce::String& sound : pack.sounds)
    {
        const juce::File file = pack.getFile (sound);
        assets.push_back ({Asset::Kind::Sound, file.getFullPathName(), file.getFileNameWithoutExtension()});
    }
    return assets;
}

void addPackMenu (juce::PopupMenu& menu, const std::function<void (const Asset&)>& choose)
{
    juce::PopupMenu packs;
    for (const SoundPack& pack : PackLibrary::getInstance().getPacks())
    {
        juce::PopupMenu instruments;
        for (const Asset& asset : getPackInstruments (pack))
        {
            instruments.addItem (asset.name, [choose, asset] { choose (asset); });
        }
        if (instruments.getNumItems() > 0)
        {
            packs.addSubMenu (pack.name, instruments);
        }
    }
    if (packs.getNumItems() > 0)
    {
        menu.addSeparator();
        menu.addSubMenu (TRANS ("Packs"), packs);
    }
}

juce::AudioBuffer<float> renderPackKey (const KeySounds& sounds, int key, double sampleRate)
{
    const std::shared_ptr<SampledInstrument> instrument = createInstrument (sounds);
    const double shift = std::exp2 ((KeySounds::kLowestKey + sounds.findSource (key).value_or (0) - key) / 12.0);
    const double longest = sounds.playsToEnd ? (instrument->getTailLengthSeconds()) * juce::jmax (1.0, shift) : kHeldSeconds + 0.5;
    return renderPreviewNotes (*instrument, {{0.0, kHeldSeconds, key}}, juce::jmin (kLongestPreview, longest), sampleRate);
}

void playPackKey (UiContext& context, const KeySounds& sounds, int key)
{
    playPreview (context, [sounds, key] (double sampleRate) { return renderPackKey (sounds, key, sampleRate); });
}

void playPackInstrument (UiContext& context, const KeySounds& sounds)
{
    std::vector<int> keys;
    for (int i = 0; i < KeySounds::kNumKeys && static_cast<int> (keys.size()) < kMaximumPreviewKeys; ++i)
    {
        if (sounds.files[static_cast<size_t> (i)].isNotEmpty())
        {
            keys.push_back (KeySounds::kLowestKey + i);
        }
    }
    if (keys.empty())
        return;
    if (keys.size() == 1)
    {
        keys = {keys[0], keys[0] + 4, keys[0] + 7, keys[0] + 12};
    }

    std::vector<PreviewNote> notes;
    for (const int key : keys)
    {
        notes.push_back ({static_cast<double> (notes.size()) * 0.35, 0.35, key});
    }
    notes.back().length = 1.0;
    playPreview (context, [sounds, notes] (double sampleRate)
                 { return renderPreviewNotes (*createInstrument (sounds), notes, notes.back().start + 2.0, sampleRate); });
}
} // namespace syntra
