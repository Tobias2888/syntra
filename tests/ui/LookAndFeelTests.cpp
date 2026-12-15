#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
juce::Image render (juce::Component& component)
{
    return component.createComponentSnapshot (component.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
}

bool containsColour (const juce::Image& image, juce::Colour colour)
{
    for (int y = 0; y < image.getHeight(); ++y)
    {
        for (int x = 0; x < image.getWidth(); ++x)
        {
            if (image.getPixelAt (x, y) == colour)
                return true;
        }
    }

    return false;
}
} // namespace

TEST_CASE ("The built-in dark theme loads", "[ui][theme]")
{
    const Theme theme = Theme::createDark();
    CHECK (theme.getName() == "SYNTRA Dark");
    CHECK (theme.get (themeBackground) == juce::Colour (0xff131619));
    CHECK (theme.get (themeWarning) == juce::Colour (0xffe5484d));
}

TEST_CASE ("Broken themes are rejected", "[ui][theme]")
{
    CHECK_FALSE (Theme::fromJson ("not json").has_value());
    CHECK_FALSE (Theme::fromJson ("{}").has_value());
    CHECK_FALSE (Theme::fromJson (R"({"name": "Incomplete", "colours": {"background": "ff000000"}})").has_value());

    const juce::File file = juce::File (SYNTRA_SOURCE_DIR).getChildFile ("resources/themes/dark.json");
    const juce::String valid = file.loadFileAsString();
    CHECK (Theme::fromJson (valid).has_value());
    CHECK_FALSE (Theme::fromJson (valid.replace ("ff131619", "zz1b1f23")).has_value());
}

TEST_CASE ("The look and feel uses theme colours and the bundled font", "[ui][theme]")
{
    SyntraLookAndFeel lookAndFeel;
    const Theme theme = Theme::createDark();
    CHECK (lookAndFeel.findColour (themeAccent) == theme.get (themeAccent));
    CHECK (lookAndFeel.findColour (juce::ResizableWindow::backgroundColourId) == theme.get (themeBackground));

    const juce::Typeface::Ptr regular = lookAndFeel.getTypefaceForFont (juce::FontOptions (14.0f));
    const juce::Typeface::Ptr bold = lookAndFeel.getTypefaceForFont (juce::FontOptions (14.0f, juce::Font::bold));
    REQUIRE (regular != nullptr);
    REQUIRE (bold != nullptr);
    CHECK (regular->getName().startsWith ("Inter"));
    CHECK (bold != regular);
}

TEST_CASE ("Rotary sliders draw their value in the accent colour", "[ui][theme]")
{
    SyntraLookAndFeel lookAndFeel;
    const juce::Colour accent = lookAndFeel.findColour (themeAccent);
    juce::Slider slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
    slider.setLookAndFeel (&lookAndFeel);
    slider.setSize (64, 64);
    slider.setRange (-1.0, 1.0);

    slider.setValue (0.8, juce::dontSendNotification);
    CHECK (containsColour (render (slider), accent));

    slider.setSize (1, 1);
    CHECK_NOTHROW (render (slider));
    slider.setLookAndFeel (nullptr);
}
