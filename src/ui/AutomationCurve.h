#pragma once

#include "ui/AutomationTargets.h"

namespace syntra
{
class AutomationCurve final
{
public:
    struct View
    {
        juce::Rectangle<float> area;
        double pixelsPerTick = 0.01;
        juce::int64 offset = 0;
        juce::int64 origin = 0;
        juce::int64 snapTicks = kPpq;
        float overhang = 0.0f;
        float highest = 1.0f;

        float getX (juce::int64 tick) const
        {
            return area.getX() + static_cast<float> (static_cast<double> (tick - offset) * pixelsPerTick);
        }
        float getY (float value) const { return area.getBottom() - value / highest * area.getHeight(); }
        double getTick (float x) const { return static_cast<double> (offset) + static_cast<double> (x - area.getX()) / pixelsPerTick; }
        float getValue (float y) const
        {
            return highest * juce::jlimit (0.0f, 1.0f, (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight()));
        }
    };

    struct Hit
    {
        enum class Kind
        {
            None,
            Point,
            Bend,
            Line
        };

        Kind kind = Kind::None;
        int index = -1;

        bool operator== (const Hit&) const = default;
        explicit operator bool() const { return kind != Kind::None; }
    };

    explicit AutomationCurve (UiContext& c) : context (c) {}

    static Hit find (const Automation& automation, const View& view, juce::Point<float> position);
    static juce::Point<float> getPointPosition (const Automation& automation, const View& view, int index);
    static std::optional<juce::Point<float>> getBendPosition (const Automation& automation, const View& view, int index);
    static void paint (juce::Graphics& g, const Automation& automation, const View& view, juce::Colour colour, bool showsHandles,
                       const Hit& highlighted, const juce::Component& colours);

    void press (const Automation& automation, const View& view, const Hit& hit, const juce::MouseEvent& event);
    void addPoint (const Automation& automation, const View& view, const juce::MouseEvent& event);
    void drag (const View& view, juce::Point<float> position, const juce::ModifierKeys& mods);
    void release() { current = {}; }
    void showMenu (const Automation& automation, const Hit& hit, juce::Component& owner);

    bool isDragging() const { return static_cast<bool> (current); }
    const Hit& getDragged() const { return current; }
    float getHighest (const Automation& shown) const;
    juce::String getText (const View& view) const;

private:
    UiContext& context;
    Automation automation;
    Hit current;
    juce::Point<float> start;
    juce::Point<float> last;
    double exactTick = 0.0;
    juce::int64 startTick = 0;
    float exactValue = 0.0f;
    float draggedHighest = 1.0f;
};
} // namespace syntra
