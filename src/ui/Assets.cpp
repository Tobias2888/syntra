#include "ui/Assets.h"

#include "ui/ProcessorEdit.h"

#include "engine/BuiltinProcessor.h"
#include "engine/TestToneInstrument.h"
#include "instruments/SampledInstrument.h"
#include "instruments/Sampler.h"
#include "io/ProjectFile.h"
#include "ui/ChannelActions.h"
#include "ui/ClipActions.h"
#include "ui/InstrumentSounds.h"
#include "ui/PackAssets.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace syntra
{
namespace
{
    constexpr std::array<std::pair<const char*, Asset::Kind>, 5> kKindNames{{{"instrument", Asset::Kind::Instrument},
                                                                             {"effect", Asset::Kind::Effect},
                                                                             {"sound", Asset::Kind::Sound},
                                                                             {"pattern", Asset::Kind::Pattern},
                                                                             {"channel", Asset::Kind::Channel}}};
    constexpr std::array<juce::uint32, 8> kPatternColours{0xffe07a5f, 0xff81b29a, 0xfff2cc8f, 0xffb388eb,
                                                          0xff4ecdc4, 0xffff6b9d, 0xffc7d36f, 0xff5fa8d3};

    juce::File getDataFolder() { return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA"); }

    juce::File getFolderList() { return getDataFolder().getChildFile ("sound-folders.txt"); }

    void saveUserFolders (const juce::Array<juce::File>& folders)
    {
        juce::StringArray lines;
        for (const juce::File& folder : folders)
        {
            lines.add (folder.getFullPathName());
        }

        const bool saved = getDataFolder().createDirectory().wasOk() && getFolderList().replaceWithText (lines.joinIntoString ("\n"));
        jassert (saved);
        juce::ignoreUnused (saved);
    }

    juce::String getProcessorType (const Asset& asset)
    {
        if (InstrumentSound::fromValue (asset.value).has_value() || isPackInstrument (asset.value))
            return makeBuiltinProcessorType (SampledInstrument::kTypeId);

        return asset.kind == Asset::Kind::Sound ? makeBuiltinProcessorType (Sampler::kTypeId) : asset.value;
    }

    juce::String getProcessorState (const Asset& asset)
    {
        const std::optional<InstrumentSound> sound = InstrumentSound::fromValue (asset.value);
        if (sound.has_value())
            return SampledInstrument::createState (sound->bank, sound->program);

        const std::optional<KeySounds> packSounds = findPackInstrument (asset.value);
        if (packSounds.has_value())
            return SampledInstrument::createState (*packSounds);

        return asset.kind == Asset::Kind::Sound ? Sampler::createState (juce::File (asset.value)) : juce::String();
    }

    void offerSounds (UiContext& context, const Asset& asset)
    {
        if (InstrumentSound::fromValue (asset.value).has_value())
        {
            askToDownloadSounds (context);
        }
    }

    bool usesSameChannel (const Project& project, const Asset& asset, const Pattern& target)
    {
        if (asset.sharesChannel || (target.isValid() && isInPattern (target, asset.value)))
            return true;

        const std::vector<Pattern> patterns = project.getPatterns();
        return std::none_of (patterns.begin(), patterns.end(),
                             [&asset] (const Pattern& pattern) { return isInPattern (pattern, asset.value); });
    }

    Channel createAssetChannel (UiContext& context, const Asset& asset, const Pattern& target, juce::UndoManager* undo)
    {
        if (asset.kind == Asset::Kind::Channel)
        {
            const Channel original = context.project.findChannel (asset.value);
            if (!original.isValid() || usesSameChannel (context.project, asset, target))
                return original;

            io::storeProcessorStates (context.project, context.engine);
            return cloneChannel (context.project, original, undo);
        }

        Channel channel = context.project.addChannel (asset.name, getProcessorType (asset), undo);
        channel.setProcessorState (getProcessorState (asset), undo);
        offerSounds (context, asset);
        return channel;
    }

    void copyAssetNotes (UiContext& context, const Asset& asset, const Pattern& target, const Channel& channel, juce::UndoManager* undo)
    {
        const juce::String source = asset.kind == Asset::Kind::Channel ? asset.value : channel.getId();
        copyToPattern (context.getSelectedPattern(), source, target, channel.getId(), undo);
    }

    void openAsset (UiContext& context, const Asset& asset, const Channel& channel)
    {
        context.selectChannel (channel.getId());
        if (asset.kind == Asset::Kind::Instrument)
        {
            juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::Instrument);
            juce::NullCheckedInvocation::invoke (context.openInstrument, channel.getId());
        }
    }
} // namespace

juce::var Asset::toDescription() const
{
    const juce::String kindName = kKindNames[static_cast<size_t> (kind)].first;
    return juce::StringArray{"syntra-asset", kindName, name, value}.joinIntoString ("\n");
}

std::optional<Asset> Asset::fromDescription (const juce::var& description)
{
    const juce::StringArray parts = juce::StringArray::fromLines (description.toString());
    if (parts.size() != 4 || parts[0] != "syntra-asset")
        return std::nullopt;

    for (const std::pair<const char*, Kind>& entry : kKindNames)
    {
        if (parts[1] == entry.first)
            return Asset{entry.second, parts[3], parts[2]};
    }

    return std::nullopt;
}

juce::File getSoundsFolder() { return getDataFolder().getChildFile ("Sounds"); }

juce::String getSoundWildcard()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    return formats.getWildcardForAllFormats();
}

std::vector<Asset> findSoundFiles (const juce::StringArray& paths)
{
    static const juce::String extensions = getSoundWildcard().removeCharacters ("*");
    std::vector<Asset> sounds;
    for (const juce::String& path : paths)
    {
        const juce::File file = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
        if (file.hasFileExtension (extensions))
        {
            sounds.push_back ({Asset::Kind::Sound, path, file.getFileNameWithoutExtension()});
        }
    }
    return sounds;
}

juce::Array<juce::File> loadUserFolders()
{
    juce::Array<juce::File> folders;
    juce::StringArray lines;
    getFolderList().readLines (lines);
    for (const juce::String& line : lines)
    {
        if (juce::File::isAbsolutePath (line) && juce::File (line).isDirectory())
        {
            folders.addIfNotAlreadyThere (juce::File (line));
        }
    }

    return folders;
}

void addUserFolder (const juce::File& folder)
{
    juce::Array<juce::File> folders = loadUserFolders();
    folders.addIfNotAlreadyThere (folder);
    saveUserFolders (folders);
}

void removeUserFolder (const juce::File& folder)
{
    juce::Array<juce::File> folders = loadUserFolders();
    folders.removeAllInstancesOf (folder);
    saveUserFolders (folders);
}

juce::int64 getSoundLength (UiContext& context, const juce::File& file)
{
    const juce::Range<double> range = getImportedRange (getSoundInfo (context, file));
    const juce::int64 ticks = secondsToTicks (range.getLength() / getMatchingSpeed (context, file), context.project.getBpm());
    return ticks > 0 ? ticks : kStepTicks;
}

Channel addAssetChannel (UiContext& context, const Asset& asset, juce::UndoManager* undo)
{
    const Channel channel = addAssetToPattern (context, asset, context.getSelectedPattern(), undo);
    if (channel.isValid())
    {
        openAsset (context, asset, channel);
    }
    return channel;
}

Channel addAssetToPattern (UiContext& context, const Asset& asset, const Pattern& pattern, juce::UndoManager* undo)
{
    const Channel channel = createAssetChannel (context, asset, pattern, undo);
    if (!channel.isValid())
        return channel;

    copyAssetNotes (context, asset, pattern, channel, undo);
    if (pattern == context.getSelectedPattern())
    {
        context.selectChannel (channel.getId());
    }
    return channel;
}

Pattern addAssetPattern (UiContext& context, const Asset& asset, juce::UndoManager* undo)
{
    const Channel channel = createAssetChannel (context, asset, {}, undo);
    if (!channel.isValid())
        return {};

    const size_t count = getListedPatterns (context.project).size();
    Pattern pattern = context.project.addPattern (asset.name, undo);
    pattern.setColour (juce::Colour (kPatternColours[count % kPatternColours.size()]), undo);
    pattern.setLengthTicks (context.getBarTicks(), undo);
    copyAssetNotes (context, asset, pattern, channel, undo);
    context.selectPattern (pattern.getId());
    return pattern;
}

void replaceChannelAsset (UiContext& context, Channel channel, const Asset& asset, juce::UndoManager* undo)
{
    const bool sameType = channel.getProcessorType() == getProcessorType (asset);
    const juce::String state = getProcessorState (asset);
    channel.setName (asset.name, undo);
    context.selectChannel (channel.getId());
    offerSounds (context, asset);
    juce::AudioProcessor* processor = sameType ? context.engine.getChannelProcessor (channel.getId()) : nullptr;
    if (processor != nullptr)
    {
        if (state.isNotEmpty())
        {
            changeProcessorState (context, channel.getId(), encodeProcessorState (*processor), state, undo);
        }
        return;
    }

    channel.setProcessorState (state, undo);
    channel.setProcessorType (getProcessorType (asset), undo);
}

Clip addAssetClip (UiContext& context, const Asset& asset, int track, juce::int64 start, juce::UndoManager* undo)
{
    if (asset.kind == Asset::Kind::Sound)
    {
        const AudioFile file = context.project.addAudioFile (asset.value, undo);
        const juce::File sound (asset.value);
        const juce::Range<double> range = getImportedRange (getSoundInfo (context, sound));
        const double bpm = context.project.getBpm();
        const juce::int64 length = range.isEmpty() ? kStepTicks : juce::jmax ((juce::int64) 1, secondsToTicks (range.getLength(), bpm));
        Clip clip = context.project.addClip ("audio", file.getId(), track, start, length, undo);
        if (range.getStart() > 0.0)
        {
            clip.setOffset (secondsToTicks (range.getStart(), bpm), undo);
        }

        const double speed = getMatchingSpeed (context, sound);
        if (std::abs (speed - 1.0) > 1.0e-6)
        {
            setClipStretchMode (clip, context.stretching.sounds == "resample" ? juce::String ("stretch") : context.stretching.sounds, undo);
            setClipSpeed (clip, speed, undo);
        }
        return clip;
    }

    Pattern pattern = asset.kind == Asset::Kind::Pattern ? context.project.findPattern (asset.value) : Pattern();
    if (asset.kind == Asset::Kind::Instrument || asset.kind == Asset::Kind::Channel)
    {
        pattern = addAssetPattern (context, asset, undo);
        openAsset (context, asset, context.getSelectedChannel());
    }
    if (!pattern.isValid())
        return {};

    if (asset.kind == Asset::Kind::Pattern)
    {
        context.selectPattern (pattern.getId());
    }
    return context.project.addClip ("pattern", pattern.getId(), track, start, pattern.getLengthTicks(), undo);
}

int addAssetEffect (MixerInsert insert, int slot, const Asset& asset, juce::UndoManager* undo)
{
    if (!insert.isValid() || asset.kind != Asset::Kind::Effect)
        return -1;

    for (int i = 0; i < MixerInsert::kNumSlots && slot < 0; ++i)
    {
        slot = insert.getSlot (i).isValid() ? slot : i;
    }
    if (slot < 0)
        return -1;

    insert.setSlotProcessor (slot, asset.value, undo);
    return slot;
}

bool isHiddenInstrument (const BuiltinInfo& info)
{
    return info.typeId == TestToneInstrument::kTypeId || info.typeId == SampledInstrument::kTypeId;
}
} // namespace syntra
