#pragma once

#include "ui/UiContext.h"

#include <array>
#include <functional>

namespace syntra
{
inline constexpr std::array<juce::uint32, 8> kPatternColours{0xff5fa8d3, 0xffe07a5f, 0xff81b29a, 0xfff2cc8f,
                                                             0xffb388eb, 0xff4ecdc4, 0xffff6b9d, 0xffc7d36f};

juce::PopupMenu createColourMenu (const std::vector<juce::uint32>& colours, const std::function<void (juce::Colour)>& onChoose);
void deleteChannel (UiContext& context, const juce::String& channelId);
void deletePattern (UiContext& context, const juce::String& patternId);
void makeChannelUnique (UiContext& context, const juce::String& channelId);
void askToDeleteChannel (UiContext& context, const juce::String& channelId, std::function<void()> beforeDelete = {});
void removeChannelFromPattern (UiContext& context, const juce::String& channelId);
void askToRemoveChannel (UiContext& context, const juce::String& channelId, std::function<void()> beforeRemove = {});
void askToDeletePattern (UiContext& context, const juce::String& patternId, std::function<void()> beforeDelete = {});
Pattern createPattern (UiContext& context, bool isSheetMusic);
juce::String getConversionName (const Pattern& pattern);
void convertPattern (UiContext& context, const juce::String& patternId);
void askToConvertPattern (UiContext& context, const juce::String& patternId);
} // namespace syntra
