#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace syntra
{
enum class Keymap
{
    Modern,
    FlStudio
};

enum class Shortcut
{
    Duplicate,
    Record,
    Metronome,
    QuickQuantize,
    ShowBrowser,
    ShowChannelRack,
    ShowPianoRoll,
    ShowPlaylist,
    ShowMixer,
    ShowInstrument
};

void setKeymap (Keymap keymap);
Keymap getKeymap();

bool isShortcut (const juce::KeyPress& key, Shortcut shortcut);
bool isShortcut (const juce::KeyPress& key, Shortcut shortcut, Keymap keymap);
juce::String getShortcutText (Shortcut shortcut);
juce::String getShortcutText (Shortcut shortcut, Keymap keymap);
juce::String withShortcut (const juce::String& text, Shortcut shortcut);
bool doesSpacePause (Keymap keymap);
} // namespace syntra
