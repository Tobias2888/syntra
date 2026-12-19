#pragma once

#include <juce_core/juce_core.h>

#include <memory>
#include <optional>
#include <vector>

namespace syntra::io
{
struct UnsavedSong
{
    juce::File copy;
    juce::File original;
    juce::String name;
};

class Sessions final
{
public:
    explicit Sessions (const juce::File& root = getDefaultRoot(), const juce::String& lockName = getDefaultLockName());
    ~Sessions();

    static juce::File getDefaultRoot();
    static juce::String getDefaultLockName();

    bool isOnlyInstance() const;
    juce::File getFolder() const { return folder; }
    juce::File getSongFolder (int songId) const { return folder.getChildFile ("songs").getChildFile (juce::String (songId)); }

    static void storeSongInfo (const juce::File& copy, const juce::File& original, const juce::String& name);
    std::vector<juce::File> findLeftFolders() const;
    std::vector<UnsavedSong> findUnsavedSongs() const;
    void removeUnsavedSongs() const;

private:
    static constexpr size_t kNumSlots = 16;

    void takeOverClosedSessions();

    juce::File root;
    juce::File folder;
    std::vector<std::unique_ptr<juce::InterProcessLock>> slots;
    std::optional<size_t> ownSlot;
};
} // namespace syntra::io
