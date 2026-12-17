#include "ui/PianoKeys.h"

namespace syntra
{
void PianoKeys::paint (juce::Graphics& g, juce::Range<int> keys) const
{
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (area.toNearestInt());
    const juce::Colour black (0xff23282d);
    const float blackWidth = area.getWidth() * kBlackKeyShare;
    const float blackEdge = area.getX() + blackWidth;
    g.fillAll (juce::Colour (0xffd9dee2));
    for (int key = keys.getStart(); key < keys.getEnd(); ++key)
    {
        const juce::Rectangle<float> row (area.getX(), keyToY (key), area.getWidth(), keyHeight);
        const std::optional<juce::Colour> pressed = getPressedColour (key);
        if (isBlack (key))
        {
            g.setColour (pressed.value_or (black));
            g.fillRect (row.withWidth (blackWidth));
            g.setColour (juce::Colour (0xffa9b2b9));
            g.fillRect (row.withLeft (blackEdge).withHeight (1.0f).withY (row.getCentreY()));
            if (paintMark != nullptr)
            {
                paintMark (key, row.withWidth (blackWidth));
            }
            continue;
        }
        if (pressed.has_value())
        {
            const float above = key + 1 < kNumKeys && isBlack (key + 1) ? keyHeight * 0.5f : 0.0f;
            const float below = key > 0 && isBlack (key - 1) ? keyHeight * 0.5f : 0.0f;
            g.setColour (*pressed);
            g.fillRect (row);
            g.fillRect (row.withLeft (blackEdge).withTop (row.getY() - above).withBottom (row.getBottom() + below));
        }

        const int note = key % 12;
        if (note == 0 || note == 5)
        {
            g.setColour (juce::Colour (0xff9aa4ac));
            g.fillRect (row.withTop (row.getBottom() - 1.0f));
        }
        if (paintMark != nullptr)
        {
            paintMark (key, row.withWidth (blackWidth));
        }
        if (note == 0)
        {
            g.setColour (black);
            g.setFont (juce::FontOptions (juce::jmin (10.5f, juce::jmax (8.0f, keyHeight)), juce::Font::bold));
            g.drawText (getName (key), row.withTrimmedRight (5.0f).expanded (0.0f, 4.0f), juce::Justification::centredRight);
        }
    }
}
} // namespace syntra
