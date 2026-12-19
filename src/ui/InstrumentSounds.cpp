#include "ui/InstrumentSounds.h"

#include "content/InstrumentDownload.h"
#include "instruments/SampledInstrument.h"
#include "instruments/SoundLibrary.h"
#include "ui/PackAssets.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace syntra
{
namespace
{
    constexpr int kDownloadChosen = 1;
    constexpr int kPreviewBlock = 512;
    constexpr double kPreviewRate = 48000.0;
    const juce::String kValuePrefix ("sound:");

    std::vector<PreviewNote> createPreview (const InstrumentSound& sound)
    {
        if (sound.bank == SoundLibrary::kDrumBank)
            return {{0.0, 0.2, 36}, {0.0, 0.2, 42}, {0.2, 0.2, 42}, {0.4, 0.2, 38}, {0.4, 0.2, 42},
                    {0.6, 0.2, 42}, {0.8, 0.2, 36}, {0.8, 0.2, 42}, {1.0, 0.2, 36}, {1.0, 0.2, 42},
                    {1.2, 0.2, 38}, {1.2, 0.2, 42}, {1.4, 0.2, 46}, {1.6, 0.6, 49}, {1.6, 0.2, 36}};

        const int index = SoundLibrary::findEntry (sound.bank, sound.program);
        const int key = index >= 0 ? SoundLibrary::getEntries()[static_cast<size_t> (index)].previewKey : 60;
        return {{0.0, 0.3, key}, {0.3, 0.3, key + 4}, {0.6, 0.3, key + 7}, {0.9, 1.1, key + 12}};
    }

    void writePreview (const juce::AudioBuffer<float>& audio, const juce::File& file, double sampleRate)
    {
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        if (stream == nullptr)
            return;

        const juce::AudioFormatWriterOptions options =
            juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (2).withBitsPerSample (16);
        const std::unique_ptr<juce::AudioFormatWriter> writer = juce::WavAudioFormat().createWriterFor (stream, options);
        if (writer != nullptr)
        {
            writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        }
    }
} // namespace

juce::String InstrumentSound::toValue() const { return kValuePrefix + juce::String (bank) + ":" + juce::String (program); }

std::optional<InstrumentSound> InstrumentSound::fromValue (const juce::String& value)
{
    const juce::StringArray parts = juce::StringArray::fromTokens (value, ":", {});
    if (!value.startsWith (kValuePrefix) || parts.size() != 3)
        return std::nullopt;

    return InstrumentSound{parts[1].getIntValue(), parts[2].getIntValue()};
}

std::vector<InstrumentAsset> getInstrumentAssets()
{
    std::vector<InstrumentAsset> assets;
    for (const SoundLibrary::Entry& entry : SoundLibrary::getEntries())
    {
        const juce::String name = juce::translate (entry.name);
        const juce::String group = juce::translate (entry.group);
        const Asset asset{Asset::Kind::Instrument, InstrumentSound{entry.bank, entry.program}.toValue(), name};
        assets.push_back ({asset, group, name + "\n" + group + "\n" + entry.name + "\n" + entry.group});
    }
    return assets;
}

void addInstrumentMenus (juce::PopupMenu& menu, const std::function<void (const Asset&)>& choose)
{
    juce::PopupMenu group;
    const std::vector<InstrumentAsset> assets = getInstrumentAssets();
    for (size_t i = 0; i < assets.size(); ++i)
    {
        group.addItem (assets[i].asset.name, [asset = assets[i].asset, choose] { choose (asset); });
        if (i + 1 == assets.size() || assets[i + 1].group != assets[i].group)
        {
            menu.addSubMenu (assets[i].group, std::exchange (group, {}));
        }
    }
    menu.addSeparator();
}

juce::AudioBuffer<float> renderInstrumentPreview (SampledInstrument& instrument, const InstrumentSound& sound, double sampleRate)
{
    instrument.setProgram (sound.bank, sound.program);
    const std::vector<PreviewNote> notes = createPreview (sound);
    double end = 0.0;
    for (const PreviewNote& note : notes)
    {
        end = juce::jmax (end, note.start + note.length);
    }
    return renderPreviewNotes (instrument, notes, end + 1.0, sampleRate);
}

juce::AudioBuffer<float> renderPreviewNotes (SampledInstrument& instrument, const std::vector<PreviewNote>& previewNotes, double seconds,
                                             double sampleRate)
{
    instrument.prepareToPlay (sampleRate, kPreviewBlock);
    juce::MidiBuffer notes;
    for (const PreviewNote& note : previewNotes)
    {
        notes.addEvent (juce::MidiMessage::noteOn (1, note.key, 0.8f), juce::roundToInt (note.start * sampleRate));
        notes.addEvent (juce::MidiMessage::noteOff (1, note.key), juce::roundToInt ((note.start + note.length) * sampleRate) - 1);
    }

    juce::AudioBuffer<float> audio (2, juce::roundToInt (seconds * sampleRate));
    for (int position = 0; position < audio.getNumSamples(); position += kPreviewBlock)
    {
        const int length = juce::jmin (kPreviewBlock, audio.getNumSamples() - position);
        juce::AudioBuffer<float> block (audio.getArrayOfWritePointers(), 2, position, length);
        juce::MidiBuffer midi;
        midi.addEvents (notes, position, length, -position);
        instrument.processBlock (block, midi);
    }
    const int fade = juce::roundToInt (0.3 * sampleRate);
    audio.applyGainRamp (audio.getNumSamples() - fade, fade, 1.0f, 0.0f);
    return audio;
}

void playPreview (UiContext& context, std::function<juce::AudioBuffer<float> (double sampleRate)> render)
{
    juce::AudioIODevice* device = context.engine.getDeviceManager().getCurrentAudioDevice();
    const double sampleRate = device != nullptr ? device->getCurrentSampleRate() : kPreviewRate;
    context.playRendered ([render = std::move (render), sampleRate] (const juce::File& file)
                          { writePreview (render (sampleRate), file, sampleRate); });
}

void playInstrument (UiContext& context, const Asset& asset)
{
    const std::optional<KeySounds> packSounds = findPackInstrument (asset.value);
    if (packSounds.has_value())
    {
        playPackInstrument (context, *packSounds);
        return;
    }

    const std::optional<InstrumentSound> sound = InstrumentSound::fromValue (asset.value);
    if (!sound.has_value())
        return;
    if (!SoundLibrary::getInstance().isInstalled())
    {
        askToDownloadSounds (context);
        return;
    }

    const std::shared_ptr<SampledInstrument> instrument = std::make_shared<SampledInstrument>();
    playPreview (context,
                 [instrument, sound = *sound] (double sampleRate) { return renderInstrumentPreview (*instrument, sound, sampleRate); });
}

juce::String getSoundsStatus()
{
    const InstrumentDownload& download = InstrumentDownload::getInstance();
    switch (download.getState())
    {
    case InstrumentDownload::State::Loading:
        return TRANS ("Downloading sounds") + " (" + juce::String (download.getPercent()) + "%)";
    case InstrumentDownload::State::Unpacking:
        return TRANS ("Unpacking sounds") + "...";
    case InstrumentDownload::State::NoConnection:
        return TRANS ("Download failed, try again");
    case InstrumentDownload::State::Damaged:
        return TRANS ("Download was damaged, try again");
    case InstrumentDownload::State::NotSaved:
        return TRANS ("Not enough space, try again");
    case InstrumentDownload::State::Idle:
    case InstrumentDownload::State::Finished:
        break;
    }
    return TRANS ("Download sounds") + " (" + juce::String (download.getMegabytes()) + " MB)";
}

void downloadSounds() { InstrumentDownload::getInstance().start(); }

void askToDownloadSounds (UiContext& context)
{
    InstrumentDownload& download = InstrumentDownload::getInstance();
    if (SoundLibrary::getInstance().isInstalled() || download.isBusy() || context.showMessage == nullptr)
        return;

    const juce::String message =
        TRANS ("The instruments need their recorded sounds (%1 MB). They are downloaded once, after that everything works offline.")
            .replace ("%1", juce::String (download.getMegabytes()));
    context.showMessage (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle (TRANS ("Download the instruments?"))
            .withMessage (message)
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Download"), kDownloadChosen).withPreferredAction())
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Not now"), 0).withRole (juce::MessageBoxButtonRole::cancel)),
        [] (int result)
        {
            if (result == kDownloadChosen)
            {
                downloadSounds();
            }
        });
}

void reloadInstruments (UiContext& context)
{
    for (const Channel& channel : context.project.getChannels())
    {
        SampledInstrument* instrument = dynamic_cast<SampledInstrument*> (context.engine.getChannelProcessor (channel.getId()));
        if (instrument != nullptr)
        {
            instrument->reload();
        }
    }
}
} // namespace syntra
