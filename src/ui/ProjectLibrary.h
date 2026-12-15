#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace syntra
{
class ProjectLibrary
{
public:
    explicit ProjectLibrary (juce::PropertiesFile& file) : properties (file) {}

    juce::StringArray getFavorites() const;
    juce::StringArray getRecents() const;
    bool isFavorite (const juce::String& path) const { return getFavorites().contains (path); }
    void setFavorite (const juce::String& path, bool shouldBeFavorite);
    void remove (const juce::String& path);

private:
    juce::StringArray load (const char* key) const;
    void store (const char* key, const juce::StringArray& paths);

    juce::PropertiesFile& properties;
};
} // namespace syntra
