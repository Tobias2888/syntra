#pragma once

#include <juce_core/juce_core.h>

namespace syntra
{
enum class Language
{
    English,
    German
};

Language getSystemLanguage();
void setLanguage (Language language);
} // namespace syntra
