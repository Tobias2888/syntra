#include "ui/Localisation.h"

#include "SyntraResources.h"

namespace syntra
{
Language getSystemLanguage()
{
    return juce::SystemStats::getDisplayLanguage().startsWithIgnoreCase ("de") ? Language::German : Language::English;
}

void setLanguage (Language language)
{
    if (language == Language::English)
    {
        juce::LocalisedStrings::setCurrentMappings (nullptr);
        return;
    }

    const juce::String text = juce::String::fromUTF8 (syntraResources::de_txt, syntraResources::de_txtSize);
    juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (text, false));
}
} // namespace syntra
