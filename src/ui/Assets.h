#pragma once

#include "ui/UiContext.h"

#include <optional>

namespace syntra
{
struct Asset
{
    enum class Kind
    {
        Instrument,
        Effect,
        Sound,
        Pattern,
        Channel
    };

    Kind kind;
    juce::String value;
    juce::String name;
    bool sharesChannel = false;

    juce::var toDescription() const;
    static std::optional<Asset> fromDescription (const juce::var& description);

    bool isPlayable() const { return kind == Kind::Instrument || kind == Kind::Sound; }
    bool fitsPattern() const { return isPlayable() || kind == Kind::Channel; }
};

juce::File getSoundsFolder();
juce::String getSoundWildcard();
std::vector<Asset> findSoundFiles (const juce::StringArray& paths);
juce::Array<juce::File> loadUserFolders();
void addUserFolder (const juce::File& folder);
void removeUserFolder (const juce::File& folder);

juce::int64 getSoundLength (UiContext& context, const juce::File& file);
Channel addAssetChannel (UiContext& context, const Asset& asset, juce::UndoManager* undo);
Channel addAssetToPattern (UiContext& context, const Asset& asset, const Pattern& pattern, juce::UndoManager* undo);
Pattern addAssetPattern (UiContext& context, const Asset& asset, juce::UndoManager* undo);
void replaceChannelAsset (UiContext& context, Channel channel, const Asset& asset, juce::UndoManager* undo);
Clip addAssetClip (UiContext& context, const Asset& asset, int track, juce::int64 start, juce::UndoManager* undo);
int addAssetEffect (MixerInsert insert, int slot, const Asset& asset, juce::UndoManager* undo);
bool isHiddenInstrument (const BuiltinInfo& info);
} // namespace syntra
