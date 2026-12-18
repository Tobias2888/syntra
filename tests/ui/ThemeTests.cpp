#include "ui/DemoProject.h"
#include "ui/MainComponent.h"
#include "ui/SettingsView.h"
#include "ui/Shortcuts.h"
#include "ui/SyntraLookAndFeel.h"
#include "ui/ThemeLibrary.h"
#include "ui/ThemeSettings.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
struct LookAndFeelScope
{
    LookAndFeelScope() { juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel); }
    ~LookAndFeelScope() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

    SyntraLookAndFeel lookAndFeel;
};

struct KeymapScope
{
    explicit KeymapScope (Keymap keymap) { setKeymap (keymap); }
    ~KeymapScope() { setKeymap (before); }

    Keymap before = getKeymap();
};

struct ThemeFolder
{
    ThemeFolder()
        : folder (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-themes-" + juce::Uuid().toString()))
    {
    }
    ~ThemeFolder() { folder.deleteRecursively(); }

    juce::File folder;
};

float getContrast (juce::Colour first, juce::Colour second)
{
    const auto getLuminance = [] (juce::Colour colour)
    {
        const auto linear = [] (float value) { return value <= 0.03928f ? value / 12.92f : std::pow ((value + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * linear (colour.getFloatRed()) + 0.7152f * linear (colour.getFloatGreen()) +
               0.0722f * linear (colour.getFloatBlue());
    };
    const float a = getLuminance (first);
    const float b = getLuminance (second);
    return (juce::jmax (a, b) + 0.05f) / (juce::jmin (a, b) + 0.05f);
}

size_t countNotes (Pattern pattern, const Channel& channel)
{
    const NoteList list = pattern.getNoteList (channel.getId(), false, nullptr);
    return list.isValid() ? list.getNotes().size() : 0;
}
} // namespace

TEST_CASE ("The built-in themes are readable", "[ui][theme]")
{
    CHECK_FALSE (Theme::createDark().isLight());
    CHECK (Theme::createLight().isLight());
    for (const Theme& theme : {Theme::createDark(), Theme::createLight()})
    {
        INFO (theme.getName());
        for (const ThemeColour background : {themeBackground, themePanel, themePanelHeader, themeCanvas, themeControl})
        {
            CHECK (getContrast (theme.get (themeText), theme.get (background)) > 7.0f);
        }
        CHECK (getContrast (theme.get (themeTextDim), theme.get (themePanel)) > 4.0f);
        CHECK (getContrast (theme.get (themeAccentText), theme.get (themeAccent)) > 3.0f);
    }
}

TEST_CASE ("Own themes are stored, changed and deleted", "[ui][theme]")
{
    const ThemeFolder themes;
    juce::String first;
    {
        ThemeLibrary library (themes.folder);
        REQUIRE (library.getEntries().size() == 2);
        Theme theme = Theme::createLight();
        theme.setName ("Sunset");
        theme.set (themeAccent, juce::Colours::hotpink);
        first = library.add (theme);
        const juce::String second = library.add (theme);
        CHECK (first != second);
        CHECK (library.find (first).theme.getName() != library.find (second).theme.getName());
        CHECK_FALSE (library.store (ThemeLibrary::kDarkId, theme));
        library.remove (second);
    }

    ThemeLibrary loaded (themes.folder);
    REQUIRE (loaded.getEntries().size() == 3);
    CHECK (loaded.find (first).theme.getName() == "Sunset");
    CHECK (loaded.find (first).theme.get (themeAccent) == juce::Colours::hotpink);
    CHECK (loaded.find ("missing").id == ThemeLibrary::kDarkId);
    loaded.remove (ThemeLibrary::kDarkId);
    loaded.remove (first);
    CHECK (loaded.getEntries().size() == 2);
    CHECK (ThemeLibrary (themes.folder).getEntries().size() == 2);
}

TEST_CASE ("Changing a colour of a built-in theme makes an own copy", "[ui][theme][settings]")
{
    LookAndFeelScope scope;
    const ThemeFolder themes;
    {
        ThemeSettings settings (ThemeLibrary::kDarkId, ThemeLibrary (themes.folder));
        juce::String reported;
        settings.onChanged = [&reported] (const juce::String& id) { reported = id; };
        settings.setSize (600, settings.getNeededHeight());
        settings.changeColour (themeAccent, juce::Colours::cyan);
        CHECK (settings.getThemeId() != ThemeLibrary::kDarkId);
        CHECK (reported == settings.getThemeId());
        CHECK (scope.lookAndFeel.findColour (themeAccent) == juce::Colours::cyan);
        CHECK (settings.getLibrary().find (ThemeLibrary::kDarkId).theme == Theme::createDark());

        settings.changeColour (themePanel, juce::Colours::navy);
        CHECK (settings.getLibrary().getEntries().size() == 3);
        settings.renameTheme ("Ocean");
    }

    const ThemeLibrary saved (themes.folder);
    REQUIRE (saved.getEntries().size() == 3);
    const juce::String own = saved.getEntries().back().id;
    CHECK (saved.getEntries().back().theme.getName() == "Ocean");
    CHECK (saved.getEntries().back().theme.get (themePanel) == juce::Colours::navy);

    ThemeSettings settings (own, saved);
    settings.deleteTheme();
    CHECK (settings.getThemeId() == ThemeLibrary::kDarkId);
    CHECK (scope.lookAndFeel.findColour (themePanel) == Theme::createDark().get (themePanel));
    settings.choose (ThemeLibrary::kLightId);
    CHECK (scope.lookAndFeel.findColour (themePanel) == Theme::createLight().get (themePanel));
}

TEST_CASE ("No keymap takes a single letter or number away from the piano", "[ui][keymap]")
{
    for (const Keymap keymap : {Keymap::Modern, Keymap::FlStudio})
    {
        for (int id = 0; id <= static_cast<int> (Shortcut::ShowInstrument); ++id)
        {
            const Shortcut shortcut = static_cast<Shortcut> (id);
            INFO (getShortcutText (shortcut, keymap));
            CHECK (getShortcutText (shortcut, keymap).isNotEmpty());
            for (juce::juce_wchar key = '0'; key <= 'Z'; ++key)
            {
                CHECK_FALSE (isShortcut (juce::KeyPress (static_cast<int> (key)), shortcut, keymap));
            }
            for (int other = 0; other < id; ++other)
            {
                CHECK (getShortcutText (shortcut, keymap) != getShortcutText (static_cast<Shortcut> (other), keymap));
            }
        }
    }
}

TEST_CASE ("The keymap decides which keys duplicate and show panels", "[ui][keymap]")
{
    LookAndFeelScope scope;
    const KeymapScope keymapScope (Keymap::Modern);
    const std::unique_ptr<Project> project = createDemoProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    MainComponent main (*project, *engine);
    main.setSize (1600, 900);
    const Pattern lead = project->getPatterns().back();
    const Channel channel = project->getChannels().back();
    UiContext& context = main.getContext();
    context.selectPattern (lead.getId());
    for (const Channel& candidate : project->getChannels())
    {
        if (countNotes (lead, candidate) > 0)
        {
            context.selectChannel (candidate.getId());
        }
    }
    const Channel melody = context.getSelectedChannel();
    const size_t before = countNotes (lead, melody);
    REQUIRE (before > 0);

    const juce::KeyPress controlB ('b', juce::ModifierKeys::commandModifier, 0);
    const juce::KeyPress controlD ('d', juce::ModifierKeys::commandModifier, 0);
    for (const Keymap keymap : {Keymap::Modern, Keymap::FlStudio})
    {
        Preferences preferences;
        preferences.keymap = keymap;
        main.setPreferences (preferences);
        CHECK (getKeymap() == keymap);
        main.getWorkspace().showPanel (PanelId::PianoRoll);
        main.keyPressed (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0));
        main.keyPressed (keymap == Keymap::Modern ? controlB : controlD);
        CHECK (countNotes (lead, melody) == before);
        main.keyPressed (keymap == Keymap::Modern ? controlD : controlB);
        CHECK (countNotes (lead, melody) == before * 2);
        CHECK (project->getUndoManager().undo());
    }
}

TEST_CASE ("Theme, keymap and first start are remembered", "[ui][settings]")
{
    const juce::TemporaryFile temporary (".settings");
    juce::PropertiesFile file (temporary.getFile(), juce::PropertiesFile::Options());
    const Preferences fresh = Preferences::load (file);
    CHECK_FALSE (fresh.isSetUp);
    CHECK (fresh.defaultVolume == -4);
    CHECK (fresh.theme == ThemeLibrary::kDarkId);

    Preferences changed;
    changed.theme = ThemeLibrary::kLightId;
    changed.keymap = changed.keymap == Keymap::Modern ? Keymap::FlStudio : Keymap::Modern;
    changed.isSetUp = true;
    changed.defaultVolume = -10;
    changed.store (file);
    const Preferences loaded = Preferences::load (file);
    CHECK (loaded.theme == changed.theme);
    CHECK (loaded.keymap == changed.keymap);
    CHECK (loaded.isSetUp);
    CHECK (loaded.defaultVolume == -10);
}
