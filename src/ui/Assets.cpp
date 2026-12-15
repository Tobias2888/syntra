#include "ui/Assets.h"

#include "ui/ProcessorEdit.h"

#include "engine/BuiltinProcessor.h"
#include "instruments/Sampler.h"
#include "ui/ChannelActions.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace syntra
{
namespace
{
    constexpr std::array<std::pair<const char*, Asset::Kind>, 4> kKindNames{{{"instrument", Asset::Kind::Instrument},
                                                                             {"effect", Asset::Kind::Effect},
                                                                             {"sound", Asset::Kind::Sound},
                                                                             {"pattern", Asset::Kind::Pattern}}};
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
        return asset.kind == Asset::Kind::Sound ? makeBuiltinProcessorType (Sampler::kTypeId) : asset.value;
    }

    juce::String getProcessorState (const Asset& asset, bool oneShot = true)
    {
        return asset.kind == Asset::Kind::Sound ? Sampler::createState (juce::File (asset.value), oneShot) : juce::String();
    }

    juce::int64 getSoundLength (const UiContext& context, const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0)
            return kStepTicks;

        const double seconds = static_cast<double> (reader->lengthInSamples) / reader->sampleRate;
        return juce::jmax (static_cast<juce::int64> (1),
                           static_cast<juce::int64> (std::llround (seconds * context.project.getBpm() / 60.0 * kPpq)));
    }

    Channel findSoundChannel (const UiContext& context, const Asset& asset)
    {
        const juce::String type = getProcessorType (asset);
        const juce::String state = getProcessorState (asset, false);
        for (const Channel& channel : context.project.getChannels())
        {
            if (channel.getProcessorType() == type && channel.getProcessorState() == state)
                return channel;
        }

        return {};
    }

    Pattern findSoundPattern (const UiContext& context, const Asset& asset, const Channel& channel)
    {
        for (const Pattern& pattern : context.project.getPatterns())
        {
            const std::vector<NoteList> lists = pattern.getNoteLists();
            if (pattern.getName() == asset.name && lists.size() == 1 && lists.front().getChannelId() == channel.getId() &&
                lists.front().getNotes().size() == 1)
                return pattern;
        }

        return {};
    }

    Pattern createAssetPattern (UiContext& context, const Asset& asset, const Channel& channel, juce::UndoManager* undo)
    {
        const size_t count = context.project.getPatterns().size();
        Pattern pattern = context.project.addPattern (asset.name, undo);
        pattern.setColour (juce::Colour (kPatternColours[count % kPatternColours.size()]), undo);
        NoteList list = pattern.getNoteList (channel.getId(), true, undo);
        if (asset.kind != Asset::Kind::Sound)
        {
            pattern.setLengthTicks (context.getBarTicks(), undo);
            return pattern;
        }

        const juce::int64 length = getSoundLength (context, juce::File (asset.value));
        const juce::int64 bar = context.getBarTicks();
        list.addNote (0, length, kStepKey, kStepVelocity, undo);
        pattern.setLengthTicks ((length + bar - 1) / bar * bar, undo);
        return pattern;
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

Channel addAssetChannel (UiContext& context, const Asset& asset, juce::UndoManager* undo)
{
    Channel channel = context.project.addChannel (asset.name, getProcessorType (asset), undo);
    channel.setProcessorState (getProcessorState (asset), undo);
    context.selectChannel (channel.getId());
    if (asset.kind == Asset::Kind::Instrument)
    {
        juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::Instrument);
    }
    return channel;
}

void replaceChannelAsset (UiContext& context, Channel channel, const Asset& asset, juce::UndoManager* undo)
{
    const bool sameType = channel.getProcessorType() == getProcessorType (asset);
    const juce::String state = getProcessorState (asset);
    channel.setName (asset.name, undo);
    context.selectChannel (channel.getId());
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
    Pattern pattern = asset.kind == Asset::Kind::Pattern ? context.project.findPattern (asset.value) : Pattern();
    if (asset.isPlayable())
    {
        Channel channel = asset.kind == Asset::Kind::Sound ? findSoundChannel (context, asset) : Channel();
        if (!channel.isValid())
        {
            channel = addAssetChannel (context, asset, undo);
            channel.setProcessorState (getProcessorState (asset, false), undo);
        }

        pattern = findSoundPattern (context, asset, channel);
        if (!pattern.isValid())
        {
            pattern = createAssetPattern (context, asset, channel, undo);
        }
    }
    if (!pattern.isValid())
        return {};

    if (asset.kind == Asset::Kind::Pattern)
    {
        context.selectPattern (pattern.getId());
    }
    return context.project.addClip ("pattern", pattern.getId(), track, start, pattern.getLengthTicks(), undo);
}

bool addAssetEffect (MixerInsert insert, int slot, const Asset& asset, juce::UndoManager* undo)
{
    if (!insert.isValid() || asset.kind != Asset::Kind::Effect)
        return false;

    for (int i = 0; i < MixerInsert::kNumSlots && slot < 0; ++i)
    {
        slot = insert.getSlot (i).isValid() ? slot : i;
    }
    if (slot < 0)
        return false;

    insert.setSlotProcessor (slot, asset.value, undo);
    return true;
}
} // namespace syntra
