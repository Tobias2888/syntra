#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace syntra
{
struct SongGroup
{
    juce::String id;
    juce::String name;
    juce::Colour colour;
    int coverVersion = 0;
    juce::StringArray songs;

    bool operator== (const SongGroup& other) const = default;
};

class ProjectLibrary
{
public:
    explicit ProjectLibrary (juce::PropertiesFile& file);

    juce::StringArray getRecents() const;
    void addSongsFrom (const juce::StringArray& folders);
    void removeRecent (const juce::String& path);
    void remove (const juce::String& path);
    void rename (const juce::String& path, const juce::String& newPath);

    int loadTab() const;
    void storeTab (int tab);

    std::vector<SongGroup> getGroups() const;
    juce::String addGroup (const juce::String& name);
    void removeGroup (const juce::String& id);
    void renameGroup (const juce::String& id, const juce::String& name);
    void setGroupColour (const juce::String& id, juce::Colour colour);
    void moveGroup (int from, int to);

    void setInGroup (const juce::String& id, const juce::String& path, bool shouldContain);
    void moveSong (const juce::String& id, int from, int to);

    bool setGroupCover (const juce::String& id, const juce::File& imageFile);
    void removeGroupCover (const juce::String& id);
    juce::Image loadGroupCover (const SongGroup& group) const;

private:
    void migrateFavorites();
    void changeGroup (const juce::String& id, const std::function<void (SongGroup&)>& change);
    void storeGroups (const std::vector<SongGroup>& groups);
    juce::File getCoverFile (const SongGroup& group) const;
    juce::StringArray load (const char* key) const;
    void store (const char* key, const juce::StringArray& paths);

    juce::PropertiesFile& properties;
};

juce::PopupMenu createRecentMenu (const juce::StringArray& recents, const std::function<void (const juce::File&)>& onOpen);
} // namespace syntra
