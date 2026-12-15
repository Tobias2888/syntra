#include "ui/StretchSettings.h"

namespace syntra
{
namespace
{
    constexpr int kWidth = 330;
    constexpr int kHeight = 206;
    constexpr int kMargin = 12;
    constexpr int kLabelWidth = 84;
    constexpr int kTitleHeight = 46;
    constexpr int kRowHeight = 26;
    constexpr int kCaptionHeight = 34;
    constexpr int kGap = 8;
} // namespace

StretchSettings::StretchSettings (UiContext& c) : context (c)
{
    setUp (sounds, false);
    setUp (patterns, true);
    setSize (kWidth, kHeight);
}

void StretchSettings::setUp (Row& row, bool isPattern)
{
    const std::vector<StretchMode>& modes = getStretchModes (isPattern);
    const juce::String selected = isPattern ? context.stretching.patterns : context.stretching.sounds;
    for (size_t i = 0; i < modes.size(); ++i)
    {
        row.modes.addItem (TRANS (modes[i].name), static_cast<int> (i) + 1);
        if (selected == modes[i].id)
        {
            row.modes.setSelectedItemIndex (static_cast<int> (i), juce::dontSendNotification);
            row.description = TRANS (modes[i].description);
        }
    }

    row.modes.setWantsKeyboardFocus (false);
    row.modes.onChange = [this, &row, &modes, isPattern]
    {
        const StretchMode& mode = modes[static_cast<size_t> (juce::jmax (0, row.modes.getSelectedItemIndex()))];
        (isPattern ? context.stretching.patterns : context.stretching.sounds) = mode.id;
        row.description = TRANS (mode.description);
        juce::NullCheckedInvocation::invoke (context.optionsChanged);
        repaint();
    };
    addAndMakeVisible (row.modes);
}

void StretchSettings::paint (juce::Graphics& g)
{
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin).removeFromTop (kTitleHeight);
    g.drawText (TRANS ("Stretch"), area.removeFromTop (20), juce::Justification::topLeft);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (TRANS ("Used whenever you stretch a clip at its edge."), area, juce::Justification::topLeft);
    paintRow (g, sounds, TRANS ("Sounds"));
    paintRow (g, patterns, TRANS ("Patterns"));
}

void StretchSettings::paintRow (juce::Graphics& g, const Row& row, const juce::String& title) const
{
    const juce::Rectangle<int> box = row.modes.getBounds();
    g.drawText (title, kMargin, box.getY(), kLabelWidth, box.getHeight(), juce::Justification::centredLeft);
    g.drawFittedText (row.description, box.withY (box.getBottom() + 3).withHeight (kCaptionHeight), juce::Justification::topLeft, 2);
}

void StretchSettings::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin).withTrimmedTop (kTitleHeight).withTrimmedLeft (kLabelWidth);
    sounds.modes.setBounds (area.removeFromTop (kRowHeight));
    area.removeFromTop (kCaptionHeight + kGap);
    patterns.modes.setBounds (area.removeFromTop (kRowHeight));
}
} // namespace syntra
