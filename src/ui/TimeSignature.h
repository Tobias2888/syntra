#pragma once

#include "ui/UiContext.h"

namespace syntra
{
void changeTimeSignature (UiContext& context, int numerator, int denominator);
juce::PopupMenu createTimeSignatureMenu (UiContext& context);
juce::String formatTimeSignature (const Project& project);
int getStepsPerGroup (const Project& project);
} // namespace syntra
