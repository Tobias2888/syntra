#include "ui/Localisation.h"

#include <catch2/catch_test_macros.hpp>

#include <regex>
#include <set>
#include <string>

using namespace syntra;

namespace
{
std::set<std::string> findTranslatableStrings()
{
    const juce::File sources = juce::File (SYNTRA_SOURCE_DIR).getChildFile ("src");
    const std::regex pattern ("TRANS \\(\"([^\"]+)\"\\)");
    std::set<std::string> found;
    for (const juce::File& file : sources.findChildFiles (juce::File::findFiles, true, "*.cpp;*.h"))
    {
        const std::string text = file.loadFileAsString().toStdString();
        for (std::sregex_iterator match (text.begin(), text.end(), pattern); match != std::sregex_iterator(); ++match)
        {
            found.insert ((*match)[1].str());
        }
    }

    return found;
}
} // namespace

TEST_CASE ("Every translatable string has a German translation", "[ui][i18n]")
{
    const std::set<std::string> strings = findTranslatableStrings();
    REQUIRE_FALSE (strings.empty());

    setLanguage (Language::German);
    for (const std::string& text : strings)
    {
        INFO (text);
        CHECK (juce::translate (juce::String (text), juce::String()).isNotEmpty());
    }

    setLanguage (Language::English);
}

TEST_CASE ("The language can be switched", "[ui][i18n]")
{
    setLanguage (Language::German);
    CHECK (juce::translate ("Save") == "Speichern");
    CHECK (juce::translate ("Channels") == juce::String::fromUTF8 ("Kan\xc3\xa4le"));

    setLanguage (Language::English);
    CHECK (juce::translate ("Save") == "Save");
}
