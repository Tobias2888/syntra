#include "ui/ProjectLibrary.h"

namespace syntra
{
namespace
{
    constexpr const char* kRecentKey = "recentProjects";
    constexpr const char* kFavoriteKey = "favoriteProjects";
} // namespace

juce::StringArray ProjectLibrary::getFavorites() const { return load (kFavoriteKey); }

juce::StringArray ProjectLibrary::getRecents() const
{
    juce::StringArray recents = load (kRecentKey);
    for (const juce::String& favorite : getFavorites())
    {
        recents.removeString (favorite);
    }
    return recents;
}

void ProjectLibrary::setFavorite (const juce::String& path, bool shouldBeFavorite)
{
    juce::StringArray favorites = getFavorites();
    if (favorites.contains (path) == shouldBeFavorite)
        return;

    if (shouldBeFavorite)
    {
        favorites.add (path);
        store (kFavoriteKey, favorites);
        return;
    }

    favorites.removeString (path);
    store (kFavoriteKey, favorites);
    juce::StringArray recents = load (kRecentKey);
    if (!recents.contains (path))
    {
        recents.insert (0, path);
        store (kRecentKey, recents);
    }
}

void ProjectLibrary::remove (const juce::String& path)
{
    for (const char* key : {kRecentKey, kFavoriteKey})
    {
        juce::StringArray paths = load (key);
        paths.removeString (path);
        store (key, paths);
    }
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
} // namespace syntra
