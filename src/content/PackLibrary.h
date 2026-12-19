#pragma once

#include "content/SoundPack.h"

#include <juce_events/juce_events.h>

namespace syntra
{
class PackLibrary final : public juce::ChangeBroadcaster
{
public:
    static PackLibrary& getInstance();
    static juce::File getDefaultFolder();

    void setFolder (const juce::File& newFolder);
    const std::vector<SoundPack>& getPacks() const { return packs; }
    const SoundPack* find (const juce::String& id) const;

    juce::String create (const juce::String& name);
    void change (const juce::String& id, const std::function<void (SoundPack&)>& edit);
    void remove (const juce::String& id);
    juce::String addInstrument (const juce::String& id, const juce::String& name);
    int addSounds (const juce::String& id, const juce::Array<juce::File>& files);
    bool setKeySound (const juce::String& id, const juce::String& instrumentId, int key, const juce::File& file);

    juce::Result exportPack (const juce::String& id, const juce::File& target) const;
    static std::optional<SoundPack> readPack (const juce::File& file, juce::String& error);
    juce::Result importPack (const juce::File& file);

private:
    PackLibrary();

    void load();
    bool store (const SoundPack& pack) const;
    SoundPack* findEditable (const juce::String& id);
    juce::String findFreeName (const juce::String& name) const;
    static juce::String copyInto (const SoundPack& pack, const juce::File& file, const juce::String& subfolder);

    juce::File folder = getDefaultFolder();
    std::vector<SoundPack> packs;
};
} // namespace syntra
