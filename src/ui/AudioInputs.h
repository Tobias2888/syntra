#pragma once

#include "ui/UiContext.h"

namespace syntra
{
struct InputChoice
{
    juce::String value;
    juce::String name;
    bool isPair = false;
};

std::vector<InputChoice> getInputChoices (int numInputs);
int countOpenInputs (juce::AudioDeviceManager& devices);
bool openInputs (juce::AudioDeviceManager& devices);
juce::String describeInput (const juce::String& value);

bool hasArmedInsert (const Project& project);
void toggleInsertArmed (UiContext& context, int insertIndex);
int findMicrophoneInsert (Project& project);
void setRecordsMicrophone (UiContext& context, bool shouldRecord);
void checkMicrophone (UiContext& context);
void showRecordMenu (UiContext& context, juce::Component& owner, juce::Rectangle<int> area);
void showInputMenu (UiContext& context, int insertIndex, juce::Component& owner, juce::Rectangle<int> area);
} // namespace syntra
