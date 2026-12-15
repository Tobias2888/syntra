#include "ui/DeletionEffect.h"

namespace syntra
{
namespace
{
    constexpr juce::uint32 kDurationMs = 420;
    constexpr juce::uint32 kGhostColour = 0xffff7f7f;

    float getProgress (juce::uint32 startTime)
    {
        const juce::uint32 elapsed = juce::Time::getMillisecondCounter() - startTime;
        return juce::jmin (1.0f, static_cast<float> (elapsed) / static_cast<float> (kDurationMs));
    }
} // namespace

DeletionEffect::DeletionEffect (juce::Component& component) : target (component) {}

void DeletionEffect::add (std::function<juce::Rectangle<float>()> getBounds)
{
    ghosts.push_back ({std::move (getBounds), juce::Time::getMillisecondCounter()});
    startTimerHz (60);
    target.repaint();
}

void DeletionEffect::paint (juce::Graphics& g) const
{
    for (const Ghost& ghost : ghosts)
    {
        const float progress = getProgress (ghost.startTime);
        const float blink = 0.72f + 0.28f * std::cos (progress * juce::MathConstants<float>::twoPi * 1.5f);
        const float alpha = (1.0f - progress) * blink;
        const juce::Rectangle<float> area = ghost.getBounds().reduced (0.5f);
        const juce::Colour colour (kGhostColour);
        g.setColour (colour.withAlpha (alpha * 0.85f));
        g.fillRoundedRectangle (area, 3.0f);
        g.setColour (colour.brighter (0.6f).withAlpha (alpha));
        g.drawRoundedRectangle (area, 3.0f, 1.2f);
    }
}

void DeletionEffect::timerCallback()
{
    ghosts.erase (std::remove_if (ghosts.begin(), ghosts.end(), [] (const Ghost& ghost) { return getProgress (ghost.startTime) >= 1.0f; }),
                  ghosts.end());
    if (ghosts.empty())
    {
        stopTimer();
    }
    target.repaint();
}
} // namespace syntra
