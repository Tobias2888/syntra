#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace syntra
{
int countFittingCharacters (const juce::Font& font, const juce::String& text, float width);
juce::String shortenToFit (const juce::Font& font, const juce::String& text, float width);
juce::String createNameTooltip (const juce::String& name);
juce::PopupMenu::Item createMenuItem (const juce::String& name, const juce::String& shortcut = {}, const juce::String& hint = {});
juce::PopupMenu::Item createNameItem (const juce::String& name, std::function<void()> action);
} // namespace syntra
