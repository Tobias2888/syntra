#include "ui/OptionsPage.h"

#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kHeadingHeight = 38;
    constexpr int kSwitchIndent = 50;
    constexpr float kSwitchWidth = 36.0f;
    constexpr float kSwitchHeight = 20.0f;
    constexpr int kLabelWidth = 170;
    constexpr int kHintLines = 3;
    constexpr int kHintLineHeight = 16;

    class SwitchButton final : public juce::ToggleButton
    {
    public:
        using ToggleButton::ToggleButton;

        void paintButton (juce::Graphics& g, bool highlighted, bool) override
        {
            const bool on = getToggleState();
            const juce::Rectangle<float> track = getLocalBounds()
                                                     .toFloat()
                                                     .withTrimmedLeft (4.0f)
                                                     .removeFromLeft (kSwitchWidth)
                                                     .withSizeKeepingCentre (kSwitchWidth, kSwitchHeight);
            g.setColour (findColour (on ? themeAccent : themeControl).brighter (highlighted ? 0.1f : 0.0f));
            g.fillRoundedRectangle (track, kSwitchHeight * 0.5f);
            g.setColour (findColour (on ? themeAccent : themeOutline));
            g.drawRoundedRectangle (track, kSwitchHeight * 0.5f, 1.0f);

            const juce::Rectangle<float> end = on ? track.withLeft (track.getRight() - kSwitchHeight) : track.withWidth (kSwitchHeight);
            g.setColour (findColour (on ? themeAccentText : themeTextDim));
            g.fillEllipse (end.reduced (3.5f));
            g.setColour (findColour (themeText));
            g.setFont (juce::FontOptions (15.0f));
            g.drawText (getButtonText(), getLocalBounds().withTrimmedLeft (kSwitchIndent), juce::Justification::centredLeft);
        }
    };
} // namespace

juce::ComboBox& OptionsPage::addChoice (const juce::String& label, const juce::String& hint)
{
    std::unique_ptr<juce::ComboBox> box = std::make_unique<juce::ComboBox> (label);
    juce::ComboBox& reference = *box;
    addRow (label, hint, std::move (box));
    return reference;
}

juce::ToggleButton& OptionsPage::addSwitch (const juce::String& label, const juce::String& hint)
{
    std::unique_ptr<juce::ToggleButton> button = std::make_unique<juce::ToggleButton> (label);
    juce::ToggleButton& reference = *button;
    addRow ({}, hint, std::move (button));
    return reference;
}

juce::ToggleButton& OptionsPage::addMainSwitch (const juce::String& label, const juce::String& hint)
{
    std::unique_ptr<SwitchButton> button = std::make_unique<SwitchButton> (label);
    juce::ToggleButton& reference = *button;
    addRow ({}, hint, std::move (button));
    rows.back().hintX = kSwitchIndent;
    return reference;
}

juce::ToggleButton& OptionsPage::addSubSwitch (const juce::String& label)
{
    juce::ToggleButton& button = addSwitch (label, {});
    rows.back().indent = kSwitchIndent - 4;
    rows.back().gap = 0;
    return button;
}

void OptionsPage::addField (const juce::String& label, const juce::String& hint, std::unique_ptr<juce::Component> field)
{
    addRow (label, hint, std::move (field));
}

void OptionsPage::setHint (const juce::Component& control, const juce::String& hint)
{
    for (Row& row : rows)
    {
        if (row.control.get() == &control)
        {
            row.hint = hint;
        }
    }
    resized();
    repaint();
    juce::NullCheckedInvocation::invoke (onHeightChanged);
}

void OptionsPage::setShown (juce::Component& control, bool isShown)
{
    for (Row& row : rows)
    {
        if (row.control.get() == &control)
        {
            row.isShown = isShown;
        }
    }
    control.setVisible (isShown);
    resized();
    repaint();
    juce::NullCheckedInvocation::invoke (onHeightChanged);
}

void OptionsPage::setHeight (const juce::Component& control, int height)
{
    for (Row& row : rows)
    {
        if (row.control.get() == &control)
        {
            row.height = height;
        }
    }
    resized();
    repaint();
    juce::NullCheckedInvocation::invoke (onHeightChanged);
}

int OptionsPage::getNeededHeight() const
{
    int height = 0;
    for (const Row& row : rows)
    {
        height = row.isShown ? getHintArea (row).getBottom() : height;
    }
    return height;
}

void OptionsPage::paint (juce::Graphics& g)
{
    for (const Row& row : rows)
    {
        if (!row.isShown)
            continue;

        const juce::Rectangle<int> control = row.control->getBounds();
        if (row.heading.isNotEmpty())
        {
            const juce::Rectangle<int> title (0, control.getY() - kHeadingHeight, getWidth(), kHeadingHeight);
            g.setColour (findColour (themeOutline));
            g.fillRect (title.withHeight (1));
            g.setColour (findColour (themeText));
            g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
            g.drawText (row.heading, title.withTrimmedTop (4), juce::Justification::centredLeft);
        }
        g.setFont (juce::FontOptions (14.0f));
        g.setColour (findColour (themeText));
        g.drawText (row.label, 0, control.getY(), kLabelWidth, kRowHeight, juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (findColour (themeTextDim));
        g.drawFittedText (row.hint, getHintArea (row), juce::Justification::topLeft, kHintLines, 1.0f);
    }
}

void OptionsPage::resized()
{
    int y = 0;
    for (const Row& row : rows)
    {
        if (!row.isShown)
            continue;

        const int x = row.label.isEmpty() ? row.indent : kLabelWidth;
        y += row.heading.isEmpty() ? 0 : kHeadingHeight;
        row.control->setBounds (x, y, getWidth() - x, row.height);
        y = getHintArea (row).getBottom() + row.gap;
    }
}

juce::Rectangle<int> OptionsPage::getHintArea (const Row& row) const
{
    const int x = row.label.isEmpty() ? row.hintX : kLabelWidth;
    const int width = getWidth() - x;
    const int textWidth = juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (12.0f), row.hint) * 11 / 10;
    const int height = juce::jmin (kHintLines, textWidth / juce::jmax (1, width) + 1) * kHintLineHeight;
    return {x, row.control->getBottom() + (row.hint.isEmpty() ? 0 : 4), width, row.hint.isEmpty() ? 0 : height};
}

void OptionsPage::addRow (const juce::String& label, const juce::String& hint, std::unique_ptr<juce::Component> control)
{
    if (nextHeading.isNotEmpty() && !rows.empty())
    {
        rows.back().gap = kRowGap;
    }
    addAndMakeVisible (*control);
    rows.push_back ({label, hint, std::move (control), std::exchange (nextHeading, {})});
}
} // namespace syntra
