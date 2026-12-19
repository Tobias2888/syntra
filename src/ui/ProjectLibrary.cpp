#include "ui/ProjectLibrary.h"

#include "ui/CoverImage.h"
#include "ui/NameText.h"
#include "ui/ObjectActions.h"

#include <algorithm>

namespace syntra
{
namespace
{
    constexpr const char* kRecentKey = "recentProjects";
    constexpr const char* kFavoriteKey = "favoriteProjects";
    constexpr const char* kGroupsKey = "songGroups";
    constexpr const char* kTabKey = "startPageTab";
    constexpr const char* kFoldersListedKey = "projectFoldersListed";
    constexpr int kMaximumFound = 100;
    constexpr int kRecentMenuSize = 10;

    std::vector<SongGroup>::iterator findGroup (std::vector<SongGroup>& groups, const juce::String& id)
    {
        return std::find_if (groups.begin(), groups.end(), [&id] (const SongGroup& group) { return group.id == id; });
    }
} // namespace

ProjectLibrary::ProjectLibrary (juce::PropertiesFile& file) : properties (file) { migrateFavorites(); }

void ProjectLibrary::migrateFavorites()
{
    const juce::StringArray favorites = load (kFavoriteKey);
    if (favorites.isEmpty())
        return;

    const juce::String id = addGroup (TRANS ("Favorites"));
    changeGroup (id, [&favorites] (SongGroup& group) { group.songs = favorites; });
    properties.removeValue (kFavoriteKey);
    properties.saveIfNeeded();
}

juce::StringArray ProjectLibrary::getRecents() const { return load (kRecentKey); }

void ProjectLibrary::addSongsFrom (const juce::StringArray& folders)
{
    if (properties.getBoolValue (kFoldersListedKey))
        return;

    juce::Array<juce::File> found;
    for (const juce::String& folder : folders)
    {
        if (juce::File::isAbsolutePath (folder))
        {
            found.addArray (juce::File (folder).findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, "*.snt"));
        }
    }
    std::sort (found.begin(), found.end(), [] (const juce::File& first, const juce::File& second)
               { return first.getLastModificationTime() > second.getLastModificationTime(); });

    juce::StringArray recents = getRecents();
    for (const juce::File& song : found)
    {
        if (recents.size() < kMaximumFound)
        {
            recents.addIfNotAlreadyThere (song.getFullPathName());
        }
    }
    store (kRecentKey, recents);
    properties.setValue (kFoldersListedKey, true);
}

void ProjectLibrary::removeRecent (const juce::String& path)
{
    juce::StringArray recents = getRecents();
    recents.removeString (path);
    store (kRecentKey, recents);
}

void ProjectLibrary::remove (const juce::String& path)
{
    removeRecent (path);
    std::vector<SongGroup> groups = getGroups();
    for (SongGroup& group : groups)
    {
        group.songs.removeString (path);
    }
    storeGroups (groups);
}

void ProjectLibrary::rename (const juce::String& path, const juce::String& newPath)
{
    const auto replace = [&path, &newPath] (juce::StringArray& paths)
    {
        const int index = paths.indexOf (path);
        if (index >= 0)
        {
            paths.set (index, newPath);
            paths.removeDuplicates (false);
        }
    };

    juce::StringArray recents = getRecents();
    replace (recents);
    store (kRecentKey, recents);

    std::vector<SongGroup> groups = getGroups();
    for (SongGroup& group : groups)
    {
        replace (group.songs);
    }
    storeGroups (groups);
}

int ProjectLibrary::loadTab() const { return properties.getIntValue (kTabKey); }

void ProjectLibrary::storeTab (int tab) { properties.setValue (kTabKey, tab); }

std::vector<SongGroup> ProjectLibrary::getGroups() const
{
    std::vector<SongGroup> groups;
    const std::unique_ptr<juce::XmlElement> xml = properties.getXmlValue (kGroupsKey);
    if (xml == nullptr)
        return groups;

    for (const juce::XmlElement* element : xml->getChildWithTagNameIterator ("GROUP"))
    {
        SongGroup group;
        group.id = element->getStringAttribute ("id");
        group.name = element->getStringAttribute ("name");
        group.colour = juce::Colour::fromString (element->getStringAttribute ("colour")).withAlpha (1.0f);
        group.coverVersion = element->getIntAttribute ("cover");
        for (const juce::XmlElement* song : element->getChildWithTagNameIterator ("SONG"))
        {
            group.songs.addIfNotAlreadyThere (song->getStringAttribute ("path"));
        }
        groups.push_back (std::move (group));
    }

    return groups;
}

juce::String ProjectLibrary::addGroup (const juce::String& name)
{
    std::vector<SongGroup> groups = getGroups();
    SongGroup group;
    group.id = juce::Uuid().toString();
    group.name = name;
    group.colour = juce::Colour (kPatternColours[groups.size() % kPatternColours.size()]);
    groups.push_back (group);
    storeGroups (groups);
    return group.id;
}

void ProjectLibrary::removeGroup (const juce::String& id)
{
    std::vector<SongGroup> groups = getGroups();
    const std::vector<SongGroup>::iterator found = findGroup (groups, id);
    if (found == groups.end())
        return;

    getCoverFile (*found).deleteFile();
    groups.erase (found);
    storeGroups (groups);
}

void ProjectLibrary::renameGroup (const juce::String& id, const juce::String& name)
{
    changeGroup (id, [&name] (SongGroup& group) { group.name = name; });
}

void ProjectLibrary::setGroupColour (const juce::String& id, juce::Colour colour)
{
    changeGroup (id, [colour] (SongGroup& group) { group.colour = colour; });
}

void ProjectLibrary::moveGroup (int from, int to)
{
    std::vector<SongGroup> groups = getGroups();
    const int count = static_cast<int> (groups.size());
    if (from == to || !juce::isPositiveAndBelow (from, count) || !juce::isPositiveAndBelow (to, count))
        return;

    const SongGroup moved = groups[static_cast<size_t> (from)];
    groups.erase (groups.begin() + from);
    groups.insert (groups.begin() + to, moved);
    storeGroups (groups);
}

void ProjectLibrary::setInGroup (const juce::String& id, const juce::String& path, bool shouldContain)
{
    changeGroup (id,
                 [&path, shouldContain] (SongGroup& group)
                 {
                     if (shouldContain)
                     {
                         group.songs.addIfNotAlreadyThere (path);
                     }
                     else
                     {
                         group.songs.removeString (path);
                     }
                 });
}

void ProjectLibrary::moveSong (const juce::String& id, int from, int to)
{
    changeGroup (id,
                 [from, to] (SongGroup& group)
                 {
                     if (juce::isPositiveAndBelow (from, group.songs.size()) && juce::isPositiveAndBelow (to, group.songs.size()))
                     {
                         group.songs.move (from, to);
                     }
                 });
}

bool ProjectLibrary::setGroupCover (const juce::String& id, const juce::File& imageFile)
{
    const juce::MemoryBlock data = createCoverData (imageFile);
    if (data.isEmpty())
        return false;

    bool saved = false;
    changeGroup (id,
                 [this, &data, &saved] (SongGroup& group)
                 {
                     const juce::File old = getCoverFile (group);
                     SongGroup changed = group;
                     ++changed.coverVersion;
                     const juce::File file = getCoverFile (changed);
                     saved = file.getParentDirectory().createDirectory().wasOk() && file.replaceWithData (data.getData(), data.getSize());
                     if (saved)
                     {
                         old.deleteFile();
                         group = changed;
                     }
                 });
    return saved;
}

void ProjectLibrary::removeGroupCover (const juce::String& id)
{
    changeGroup (id,
                 [this] (SongGroup& group)
                 {
                     getCoverFile (group).deleteFile();
                     ++group.coverVersion;
                 });
}

juce::Image ProjectLibrary::loadGroupCover (const SongGroup& group) const
{
    const juce::File file = getCoverFile (group);
    return file.existsAsFile() ? juce::ImageFileFormat::loadFrom (file) : juce::Image();
}

void ProjectLibrary::changeGroup (const juce::String& id, const std::function<void (SongGroup&)>& change)
{
    std::vector<SongGroup> groups = getGroups();
    const std::vector<SongGroup>::iterator found = findGroup (groups, id);
    if (found == groups.end())
        return;

    change (*found);
    storeGroups (groups);
}

void ProjectLibrary::storeGroups (const std::vector<SongGroup>& groups)
{
    juce::XmlElement xml ("GROUPS");
    for (const SongGroup& group : groups)
    {
        juce::XmlElement* element = xml.createNewChildElement ("GROUP");
        element->setAttribute ("id", group.id);
        element->setAttribute ("name", group.name);
        element->setAttribute ("colour", group.colour.toString());
        element->setAttribute ("cover", group.coverVersion);
        for (const juce::String& path : group.songs)
        {
            element->createNewChildElement ("SONG")->setAttribute ("path", path);
        }
    }

    properties.setValue (kGroupsKey, &xml);
    properties.saveIfNeeded();
}

juce::File ProjectLibrary::getCoverFile (const SongGroup& group) const
{
    const juce::String name = juce::File::createLegalFileName (group.id) + "-" + juce::String (group.coverVersion) + ".jpg";
    return properties.getFile().getSiblingFile ("Group covers").getChildFile (name);
}

juce::StringArray ProjectLibrary::load (const char* key) const
{
    juce::StringArray paths;
    paths.addTokens (properties.getValue (key), "\n", {});
    paths.removeEmptyStrings();
    return paths;
}

void ProjectLibrary::store (const char* key, const juce::StringArray& paths)
{
    properties.setValue (key, paths.joinIntoString ("\n"));
    properties.saveIfNeeded();
}

juce::PopupMenu createRecentMenu (const juce::StringArray& recents, const std::function<void (const juce::File&)>& onOpen)
{
    juce::StringArray names;
    for (const juce::String& path : recents)
    {
        names.add (juce::File (path).getFileNameWithoutExtension());
    }

    juce::PopupMenu menu;
    for (int i = 0; i < juce::jmin (kRecentMenuSize, recents.size()); ++i)
    {
        const juce::File file (recents[i]);
        const bool isUnique = std::count (names.begin(), names.end(), names[i]) == 1;
        const juce::String name = isUnique ? names[i] : names[i] + "  (" + file.getParentDirectory().getFileName() + ")";
        menu.addItem (createNameItem (name, [file, onOpen] { juce::NullCheckedInvocation::invoke (onOpen, file); }));
    }

    return menu;
}
} // namespace syntra
