#pragma once

#include "ui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace syntra
{
class ThemeLibrary
{
public:
    static constexpr const char* kDarkId = "dark";
    static constexpr const char* kLightId = "light";

    struct Entry
    {
        juce::String id;
        Theme theme;
        bool isBuiltIn = false;
    };

    explicit ThemeLibrary (const juce::File& folder = getDefaultFolder());

    static juce::File getDefaultFolder();

    const std::vector<Entry>& getEntries() const { return entries; }
    const Entry& find (const juce::String& id) const;
    juce::String add (Theme theme);
    void update (const juce::String& id, const Theme& theme);
    bool store (const juce::String& id, const Theme& theme);
    void remove (const juce::String& id);

private:
    void load();
    juce::String findFreeName (const juce::String& name) const;
    juce::File getFile (const juce::String& id) const { return folder.getChildFile (id + ".json"); }

    juce::File folder;
    std::vector<Entry> entries;
};

void showTheme (const Theme& theme);
} // namespace syntra
