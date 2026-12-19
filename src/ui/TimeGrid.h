#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
enum class FollowMode
{
    Centre,
    Page,
    Edge,
    Off,
    Start
};

struct TimeGrid
{
    double pixelsPerTick = 0.05;
    double scrollTick = 0.0;
    juce::int64 beatTicks = 960;
    juce::int64 barTicks = 3840;
    juce::int64 snapTicks = 240;

    float tickToX (juce::int64 tick) const;
    juce::int64 xToTick (float x) const;
    juce::int64 snapDown (juce::int64 tick) const;
    juce::int64 snapNearest (juce::int64 tick) const;
    juce::int64 getNextLine (juce::int64 tick, int direction) const;
    float lengthToWidth (juce::int64 ticks) const;
    bool follow (FollowMode mode, double tick, float width, double endTick, juce::Range<double> loop = {});
    void zoom (double factor, float anchorX, double minimum, double maximum);

    void drawLines (juce::Graphics& g, juce::Rectangle<int> area, const juce::Component& colours) const;
    void drawRuler (juce::Graphics& g, juce::Rectangle<int> area, const juce::Component& colours) const;
};
} // namespace syntra
