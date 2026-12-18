#include "ui/ThemeCard.h"

namespace syntra
{
namespace
{
    constexpr float kCorner = 8.0f;
    constexpr int kPreviewSteps = 8;

    void paintPanel (juce::Graphics& g, juce::Rectangle<float> area, float titleHeight, const Theme& theme, ThemeColour fill)
    {
        g.setColour (theme.get (fill));
        g.fillRect (area);
        g.setColour (theme.get (themePanelHeader));
        g.fillRect (area.removeFromTop (titleHeight));
    }
} // namespace

void paintThemePreview (juce::Graphics& g, juce::Rectangle<float> area, const Theme& theme)
{
    const juce::Graphics::ScopedSaveState savedState (g);
    juce::Path outline;
    outline.addRoundedRectangle (area, kCorner);
    g.reduceClipRegion (outline);
    g.setColour (theme.get (themeBackground));
    g.fillRect (area);

    const float unit = area.getHeight() / 100.0f;
    const float gap = juce::jmax (1.0f, unit * 2.0f);
    const float titleHeight = unit * 7.0f;
    juce::Rectangle<float> toolbar = area.removeFromTop (unit * 15.0f);
    g.setColour (theme.get (themePanelHeader));
    g.fillRect (toolbar);
    toolbar.reduce (unit * 5.0f, unit * 4.0f);
    g.setColour (theme.get (themeAccent));
    g.fillRoundedRectangle (toolbar.removeFromLeft (unit * 14.0f), unit * 1.5f);
    toolbar.removeFromLeft (unit * 4.0f);
    g.setColour (theme.get (themeControl));
    g.fillRoundedRectangle (toolbar.removeFromLeft (unit * 26.0f), unit * 1.5f);

    area.removeFromTop (gap);
    juce::Rectangle<float> browser = area.removeFromLeft (area.getWidth() * 0.2f);
    paintPanel (g, browser, titleHeight, theme, themePanel);
    browser = browser.withTrimmedTop (titleHeight).reduced (unit * 4.0f);
    for (int i = 0; i < 5; ++i)
    {
        const juce::Rectangle<float> line = browser.removeFromTop (unit * 4.0f);
        g.setColour (theme.get (i == 1 ? themeText : themeTextDim));
        g.fillRoundedRectangle (line.withWidth (line.getWidth() * (i % 2 == 0 ? 0.85f : 0.6f)), unit);
        browser.removeFromTop (unit * 5.0f);
    }

    area.removeFromLeft (gap);
    juce::Rectangle<float> rack = area.removeFromTop (area.getHeight() * 0.46f);
    paintPanel (g, rack, titleHeight, theme, themePanel);
    rack = rack.withTrimmedTop (titleHeight).reduced (unit * 3.0f);
    const float rowHeight = rack.getHeight() / 3.0f;
    for (int row = 0; row < 3; ++row)
    {
        juce::Rectangle<float> line = rack.removeFromTop (rowHeight).reduced (0.0f, unit);
        const float stepWidth = line.getWidth() / static_cast<float> (kPreviewSteps);
        for (int step = 0; step < kPreviewSteps; ++step)
        {
            const bool isOn = (step + row * 2) % (row == 2 ? 2 : 4) == 0;
            g.setColour (theme.get (isOn ? themeAccent : themeControl));
            g.fillRoundedRectangle (line.removeFromLeft (stepWidth).reduced (unit * 0.8f, 0.0f), unit * 1.2f);
        }
    }

    area.removeFromTop (gap);
    paintPanel (g, area, titleHeight, theme, themeCanvas);
    juce::Rectangle<float> editor = area.withTrimmedTop (titleHeight);
    const float column = editor.getWidth() / 8.0f;
    const float line = editor.getHeight() / 5.0f;
    for (int i = 1; i < 8; ++i)
    {
        g.setColour (theme.get (i % 4 == 0 ? themeGridStrong : themeGrid));
        g.fillRect (editor.getX() + static_cast<float> (i) * column, editor.getY(), 1.0f, editor.getHeight());
    }
    const std::array<std::pair<int, int>, 5> notes{{{0, 3}, {1, 2}, {3, 1}, {4, 2}, {6, 0}}};
    for (const std::pair<int, int>& note : notes)
    {
        g.setColour (theme.get (themeMeter));
        g.fillRoundedRectangle (editor.getX() + static_cast<float> (note.first) * column + 1.0f,
                                editor.getY() + (static_cast<float> (note.second) + 0.75f) * line, column * 1.4f, line * 0.6f, unit);
    }
}

ThemeCard::ThemeCard (const juce::String& title, const Theme& t) : Button (title), theme (t)
{
    setWantsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void ThemeCard::setTheme (const Theme& newTheme)
{
    theme = newTheme;
    repaint();
}

void ThemeCard::setTitle (const juce::String& title)
{
    setName (title);
    repaint();
}

void ThemeCard::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const bool selected = getToggleState();
    juce::Rectangle<int> area = getLocalBounds();
    const juce::Rectangle<int> label = area.removeFromBottom (kLabelHeight);
    const juce::Rectangle<float> frame = area.toFloat().reduced (1.5f);
    paintThemePreview (g, frame.reduced (1.0f), theme);
    g.setColour (
        findColour (selected || highlighted ? themeAccent : themeOutline).withMultipliedAlpha (selected || !highlighted ? 1.0f : 0.6f));
    g.drawRoundedRectangle (frame, kCorner, selected ? 3.0f : 1.5f);
    g.setColour (findColour (selected ? themeText : themeTextDim));
    g.setFont (juce::FontOptions (13.0f, selected ? juce::Font::bold : juce::Font::plain));
    g.drawText (getName(), label, juce::Justification::centred);
}
} // namespace syntra
