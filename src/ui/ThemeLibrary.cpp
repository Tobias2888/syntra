#include "ui/ThemeLibrary.h"

#include "io/AppSettings.h"
#include "ui/SyntraLookAndFeel.h"

#include <algorithm>

namespace syntra
{
ThemeLibrary::ThemeLibrary (const juce::File& newFolder) : folder (newFolder) { load(); }

juce::File ThemeLibrary::getDefaultFolder()
{
    return AppSettings::defaultOptions().getDefaultFile().getParentDirectory().getChildFile ("Themes");
}

void ThemeLibrary::load()
{
    const Theme dark = Theme::createDark();
    const Theme light = Theme::createLight();
    entries = {{kDarkId, dark, true}, {kLightId, light, true}};

    juce::Array<juce::File> files = folder.findChildFiles (juce::File::findFiles, false, "*.json");
    files.sort();
    for (const juce::File& file : files)
    {
        const juce::String id = file.getFileNameWithoutExtension();
        const juce::String json = file.loadFileAsString();
        std::optional<Theme> theme = Theme::fromJson (json, dark);
        if (!theme.has_value() || id == kDarkId || id == kLightId)
            continue;
        if (theme->isLight())
        {
            theme = Theme::fromJson (json, light);
        }

        entries.push_back ({id, *theme, false});
    }
}

const ThemeLibrary::Entry& ThemeLibrary::find (const juce::String& id) const
{
    const std::vector<Entry>::const_iterator found =
        std::find_if (entries.begin(), entries.end(), [&id] (const Entry& entry) { return entry.id == id; });
    return found != entries.end() ? *found : entries.front();
}

juce::String ThemeLibrary::findFreeName (const juce::String& name) const
{
    const auto isTaken = [this] (const juce::String& candidate)
    {
        return std::any_of (entries.begin(), entries.end(),
                            [&candidate] (const Entry& entry) { return entry.theme.getName() == candidate; });
    };
    juce::String candidate = name;
    for (int number = 2; isTaken (candidate); ++number)
    {
        candidate = name + " " + juce::String (number);
    }

    return candidate;
}

juce::String ThemeLibrary::add (Theme theme)
{
    const juce::String id = juce::String::toHexString (juce::Time::currentTimeMillis()) + "-" + juce::Uuid().toString().substring (0, 8);
    theme.setName (findFreeName (theme.getName()));
    entries.push_back ({id, theme, false});
    store (id, theme);
    return id;
}

void ThemeLibrary::update (const juce::String& id, const Theme& theme)
{
    for (Entry& entry : entries)
    {
        if (entry.id == id && !entry.isBuiltIn)
        {
            entry.theme = theme;
        }
    }
}

bool ThemeLibrary::store (const juce::String& id, const Theme& theme)
{
    update (id, theme);
    const Entry& entry = find (id);
    return entry.id == id && !entry.isBuiltIn && folder.createDirectory().wasOk() && getFile (id).replaceWithText (theme.toJson());
}

void ThemeLibrary::remove (const juce::String& id)
{
    const std::vector<Entry>::const_iterator found =
        std::find_if (entries.begin(), entries.end(), [&id] (const Entry& entry) { return entry.id == id && !entry.isBuiltIn; });
    if (found == entries.end())
        return;

    getFile (id).deleteFile();
    entries.erase (found);
}

void showTheme (const Theme& theme)
{
    SyntraLookAndFeel* lookAndFeel = dynamic_cast<SyntraLookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel());
    if (lookAndFeel == nullptr)
        return;

    lookAndFeel->applyTheme (theme);
    juce::Desktop& desktop = juce::Desktop::getInstance();
    for (int i = desktop.getNumComponents(); --i >= 0;)
    {
        juce::Component* component = desktop.getComponent (i);
        if (component != nullptr)
        {
            component->sendLookAndFeelChange();
        }
    }
}
} // namespace syntra
