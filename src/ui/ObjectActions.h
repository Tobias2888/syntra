#pragma once

#include "ui/UiContext.h"

#include <functional>

namespace syntra
{
juce::PopupMenu createColourMenu (const std::vector<juce::uint32>& colours, const std::function<void (juce::Colour)>& onChoose);
void deleteChannel (UiContext& context, const juce::String& channelId);
void deletePattern (UiContext& context, const juce::String& patternId);
void askToDeleteChannel (UiContext& context, const juce::String& channelId, std::function<void()> beforeDelete = {});
void askToDeletePattern (UiContext& context, const juce::String& patternId, std::function<void()> beforeDelete = {});
} // namespace syntra
