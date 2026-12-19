#include "ui/KeyCaps.h"

#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr float kPadding = 8.0f;
    constexpr float kGap = 4.0f;
    constexpr float kCorner = 5.0f;
    constexpr float kEdge = 2.5f;

    juce::Font getKeyFont() { return juce::FontOptions (12.5f, juce::Font::bold); }

    juce::StringArray splitKeys (const juce::String& keys)
    {
        juce::StringArray parts = juce::StringArray::fromTokens (keys, "+", "");
        for (juce::String& part : parts)
        {
            part = part == "Ctrl" ? TRANS ("Ctrl") : part;
        }

        return parts;
    }

    float getCapWidth (const juce::String& key)
    {
        return juce::jmax (kKeyCapHeight, juce::GlyphArrangement::getStringWidth (getKeyFont(), key) + kPadding * 2.0f);
    }
} // namespace

float getKeyCapsWidth (const juce::String& keys)
{
    float width = -kGap;
    for (const juce::String& key : splitKeys (keys))
    {
        width += getCapWidth (key) + kGap;
    }

    return juce::jmax (0.0f, width);
}

void paintKeyCaps (juce::Graphics& g, juce::Point<float> leftCentre, const juce::String& keys, const juce::Component& colours)
{
    float x = leftCentre.x;
    g.setFont (getKeyFont());
    for (const juce::String& key : splitKeys (keys))
    {
        const juce::Rectangle<float> cap (x, leftCentre.y - kKeyCapHeight * 0.5f, getCapWidth (key), kKeyCapHeight);
        const juce::Rectangle<float> face = cap.withTrimmedBottom (kEdge);
        g.setColour (colours.findColour (themeOutline));
        g.fillRoundedRectangle (cap, kCorner);
        g.setColour (colours.findColour (themeControl));
        g.fillRoundedRectangle (face.reduced (1.0f), kCorner - 1.0f);
        g.setColour (colours.findColour (themeText));
        g.drawText (key, face, juce::Justification::centred);
        x = cap.getRight() + kGap;
    }
}
} // namespace syntra
