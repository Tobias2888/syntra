#pragma once

#include "engine/BuiltinProcessor.h"
#include "ui/UiContext.h"

namespace syntra
{
void changeProcessorState (UiContext& context, const juce::String& channelId, const juce::String& before, const juce::String& after,
                           juce::UndoManager* undo);
juce::String formatParameter (const juce::RangedAudioParameter& parameter, float normalised);
} // namespace syntra
