#include "ui/Shortcuts.h"

namespace syntra
{
namespace
{
    struct Keys
    {
        int code = 0;
        bool command = false;
        bool alt = false;
        const char* name = "";
    };

    Keymap currentKeymap = Keymap::Modern;

    Keys getModernKeys (Shortcut shortcut)
    {
        switch (shortcut)
        {
        case Shortcut::Duplicate:
            return {'D', true, false, "D"};
        case Shortcut::Record:
            return {'R', true, false, "R"};
        case Shortcut::Metronome:
            return {'M', true, false, "M"};
        case Shortcut::QuickQuantize:
            return {'Q', true, false, "Q"};
        case Shortcut::ShowBrowser:
            return {'1', true, false, "1"};
        case Shortcut::ShowChannelRack:
            return {'2', true, false, "2"};
        case Shortcut::ShowPianoRoll:
            return {'3', true, false, "3"};
        case Shortcut::ShowPlaylist:
            return {'4', true, false, "4"};
        case Shortcut::ShowMixer:
            return {'5', true, false, "5"};
        case Shortcut::ShowInstrument:
            return {'6', true, false, "6"};
        }

        return {};
    }

    Keys getFlStudioKeys (Shortcut shortcut)
    {
        switch (shortcut)
        {
        case Shortcut::Duplicate:
            return {'B', true, false, "B"};
        case Shortcut::Record:
            return {'R', true, false, "R"};
        case Shortcut::Metronome:
            return {'M', true, false, "M"};
        case Shortcut::QuickQuantize:
            return {'Q', true, false, "Q"};
        case Shortcut::ShowBrowser:
            return {juce::KeyPress::F8Key, false, true, "F8"};
        case Shortcut::ShowChannelRack:
            return {juce::KeyPress::F6Key, false, false, "F6"};
        case Shortcut::ShowPianoRoll:
            return {juce::KeyPress::F7Key, false, false, "F7"};
        case Shortcut::ShowPlaylist:
            return {juce::KeyPress::F5Key, false, false, "F5"};
        case Shortcut::ShowMixer:
            return {juce::KeyPress::F9Key, false, false, "F9"};
        case Shortcut::ShowInstrument:
            return {juce::KeyPress::F8Key, false, false, "F8"};
        }

        return {};
    }

    Keys getKeys (Shortcut shortcut, Keymap keymap)
    {
        return keymap == Keymap::Modern ? getModernKeys (shortcut) : getFlStudioKeys (shortcut);
    }

    int toUpperCase (int code) { return code >= 'a' && code <= 'z' ? code - 'a' + 'A' : code; }
} // namespace

void setKeymap (Keymap keymap) { currentKeymap = keymap; }

Keymap getKeymap() { return currentKeymap; }

bool isShortcut (const juce::KeyPress& key, Shortcut shortcut) { return isShortcut (key, shortcut, currentKeymap); }

bool isShortcut (const juce::KeyPress& key, Shortcut shortcut, Keymap keymap)
{
    const Keys keys = getKeys (shortcut, keymap);
    const juce::ModifierKeys mods = key.getModifiers();
    return keys.code != 0 && toUpperCase (key.getKeyCode()) == keys.code && mods.isCommandDown() == keys.command &&
           mods.isAltDown() == keys.alt && !mods.isShiftDown();
}

juce::String getShortcutText (Shortcut shortcut) { return getShortcutText (shortcut, currentKeymap); }

juce::String getShortcutText (Shortcut shortcut, Keymap keymap)
{
    const Keys keys = getKeys (shortcut, keymap);
    return juce::String (keys.command ? "Ctrl+" : "") + (keys.alt ? "Alt+" : "") + keys.name;
}

juce::String withShortcut (const juce::String& text, Shortcut shortcut) { return text + " (" + getShortcutText (shortcut) + ")"; }

bool doesSpacePause (Keymap keymap) { return keymap == Keymap::Modern; }
} // namespace syntra
