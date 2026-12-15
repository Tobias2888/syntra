#include "ui/AboutView.h"

#include "ui/Icons.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kWidth = 450;
    constexpr int kHeight = 384;
    constexpr int kMargin = 26;
    constexpr int kIconSize = 76;
    constexpr int kButtonHeight = 32;
    const juce::String kRepository ("https://github.com/Tobias2888/syntra");

    juce::String getSystemName()
    {
#if JUCE_LINUX
        juce::StringArray lines;
        juce::File ("/etc/os-release").readLines (lines);
        for (const juce::String& line : lines)
        {
            if (line.startsWith ("PRETTY_NAME="))
                return line.fromFirstOccurrenceOf ("=", false, false).trim().unquoted();
        }
#endif

        return juce::SystemStats::getOperatingSystemName();
    }

    juce::String getArchitecture()
    {
#if JUCE_ARM
        return "arm64";
#else
        return "x64";
#endif
    }

    int getButtonWidth (const juce::TextButton& button)
    {
        return juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (14.0f), button.getButtonText()) + 32;
    }
} // namespace

AboutView::AboutView() : githubButton ("GitHub"), reportButton (TRANS ("Report a problem")), closeButton (TRANS ("Close"))
{
    githubButton.onClick = [] { juce::URL (kRepository).launchInDefaultBrowser(); };
    reportButton.onClick = [] { juce::URL (kRepository + "/issues").launchInDefaultBrowser(); };
    closeButton.onClick = [this]
    {
        juce::DialogWindow* window = findParentComponentOfClass<juce::DialogWindow>();
        if (window != nullptr)
        {
            window->exitModalState (0);
        }
    };
    closeButton.setColour (juce::TextButton::buttonColourId, findColour (themeAccent));
    closeButton.setColour (juce::TextButton::textColourOffId, findColour (themeAccentText));
    for (juce::TextButton* button : {&githubButton, &reportButton, &closeButton})
    {
        addAndMakeVisible (button);
    }
    setSize (kWidth, kHeight);
}

juce::DialogWindow* AboutView::launch (juce::Component& centre)
{
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new AboutView());
    options.dialogTitle = TRANS ("About SYNTRA");
    options.dialogBackgroundColour = centre.findColour (themePanel);
    options.componentToCentreAround = &centre;
    options.useNativeTitleBar = true;
    options.resizable = false;
    return options.launchAsync();
}

juce::String AboutView::getSystemText()
{
    return juce::SystemStats::getJUCEVersion() + juce::String::fromUTF8 (" \xc2\xb7 ") + getSystemName() +
           juce::String::fromUTF8 (" \xc2\xb7 ") + getArchitecture();
}

void AboutView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);

    const juce::Rectangle<float> icon = area.removeFromTop (kIconSize).withSizeKeepingCentre (kIconSize, kIconSize).toFloat();
    const juce::Colour accent = findColour (themeAccent);
    g.setGradientFill ({accent.brighter (0.15f), icon.getTopLeft(), accent.darker (0.5f), icon.getBottomRight(), false});
    g.fillRoundedRectangle (icon, 16.0f);
    const juce::Rectangle<float> symbol = icon.reduced (16.0f);
    g.setColour (findColour (themeAccentText));
    g.fillPath (createIcon (Icon::Note),
                juce::AffineTransform::scale (symbol.getWidth() / 24.0f).translated (symbol.getX(), symbol.getY()));

    area.removeFromTop (10);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("SYNTRA", area.removeFromTop (28), juce::Justification::centred);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (TRANS ("Version") + " " SYNTRA_VERSION, area.removeFromTop (22), juce::Justification::centred);

    area.removeFromTop (10);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (14.0f));
    g.drawFittedText (TRANS ("A free and open music studio that makes it easy to start creating your own songs."), area.removeFromTop (40),
                      juce::Justification::centred, 2, 1.0f);

    area.removeFromTop (12);
    const juce::Rectangle<int> box = area.removeFromTop (52);
    g.setColour (findColour (themeBackground));
    g.fillRoundedRectangle (box.toFloat(), 5.0f);
    g.setColour (findColour (themeOutline));
    g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 5.0f, 1.0f);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    g.drawFittedText ("SYNTRA " SYNTRA_VERSION "\n" + getSystemText(), box.reduced (8, 6), juce::Justification::centred, 2, 1.0f);

    area.removeFromTop (12);
    g.drawText (TRANS ("Released under the AGPL-3.0 license"), area.removeFromTop (18), juce::Justification::centred);
}

void AboutView::resized()
{
    juce::Rectangle<int> row = getLocalBounds().reduced (kMargin).removeFromBottom (kButtonHeight);
    githubButton.setBounds (row.removeFromLeft (getButtonWidth (githubButton)));
    row.removeFromLeft (10);
    reportButton.setBounds (row.removeFromLeft (getButtonWidth (reportButton)));
    closeButton.setBounds (row.removeFromRight (getButtonWidth (closeButton)));
}
} // namespace syntra
