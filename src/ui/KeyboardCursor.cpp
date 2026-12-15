#include "ui/KeyboardCursor.h"

namespace syntra
{
namespace
{
    constexpr int kValueHeight = 22;
    constexpr int kValuePadding = 16;
    constexpr int kSidewaysCost = 8;

    int getGap (juce::Range<int> a, juce::Range<int> b) { return juce::jmax (0, b.getStart() - a.getEnd(), a.getStart() - b.getEnd()); }

    juce::Rectangle<int> getAreaIn (juce::Component& owner, const juce::Component& component)
    {
        return owner.getLocalArea (&component, component.getLocalBounds());
    }
} // namespace

KeyTarget makeKeyTarget (juce::Component& owner, ParameterSlider& slider)
{
    return {&slider,
            getAreaIn (owner, slider),
            {},
            [&slider] (float steps, const juce::ModifierKeys& mods) { slider.stepValue (steps, mods); },
            [&slider] { return slider.getTextFromValue (slider.getValue()); }};
}

KeyTarget makeKeyTarget (juce::Component& owner, juce::Button& button)
{
    return {&button, getAreaIn (owner, button), [&button] { button.triggerClick(); }, {}, {}};
}

KeyTarget makeKeyTarget (juce::Component& owner, juce::ComboBox& box)
{
    return {&box, getAreaIn (owner, box), [&box] { box.showPopup(); }, {}, {}};
}

int findNeighbour (const std::vector<juce::Rectangle<int>>& areas, int current, juce::Point<int> direction)
{
    if (!juce::isPositiveAndBelow (current, static_cast<int> (areas.size())))
        return -1;

    const juce::Rectangle<int> from = areas[static_cast<size_t> (current)];
    int best = -1;
    int bestCost = std::numeric_limits<int>::max();
    for (int i = 0; i < static_cast<int> (areas.size()); ++i)
    {
        const juce::Rectangle<int> area = areas[static_cast<size_t> (i)];
        const juce::Point<int> offset = area.getCentre() - from.getCentre();
        const bool sideways = direction.x != 0;
        const int forward = sideways ? offset.x * direction.x : offset.y * direction.y;
        if (i == current || forward <= 0)
            continue;

        const int gap = sideways ? getGap (from.getVerticalRange(), area.getVerticalRange())
                                 : getGap (from.getHorizontalRange(), area.getHorizontalRange());
        const int drift = std::abs (sideways ? offset.y : offset.x);
        const int cost = forward + gap * kSidewaysCost + drift / 2;
        if ((gap > 0 && gap > forward) || cost >= bestCost)
            continue;

        best = i;
        bestCost = cost;
    }

    return best;
}

void paintKeyCursor (juce::Graphics& g, juce::Rectangle<float> area, const juce::Component& colours, bool adjusting)
{
    const juce::Colour accent = colours.findColour (themeAccent);
    const juce::Rectangle<float> ring = area.expanded (1.0f);
    g.setColour (accent.withAlpha (adjusting ? 0.3f : 0.12f));
    g.fillRoundedRectangle (ring, 4.0f);
    g.setColour (colours.findColour (themeText));
    g.drawRoundedRectangle (ring, 4.0f, adjusting ? 2.5f : 1.5f);
}

void paintKeyValue (juce::Graphics& g, juce::Rectangle<int> target, juce::Rectangle<int> limits, const juce::String& text,
                    const juce::Component& colours)
{
    if (text.isEmpty())
        return;

    const juce::Font font (juce::FontOptions (13.0f, juce::Font::bold));
    const int width = juce::GlyphArrangement::getStringWidthInt (font, text) + kValuePadding;
    const bool fitsAbove = target.getY() - kValueHeight - 4 >= limits.getY();
    const int y = fitsAbove ? target.getY() - kValueHeight - 4 : target.getBottom() + 4;
    const juce::Rectangle<int> area =
        juce::Rectangle<int> (target.getCentreX() - width / 2, y, width, kValueHeight).constrainedWithin (limits);
    g.setColour (colours.findColour (themeControl));
    g.fillRoundedRectangle (area.toFloat(), 4.0f);
    g.setColour (colours.findColour (themeAccent));
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 4.0f, 1.0f);
    g.setColour (colours.findColour (themeText));
    g.setFont (font);
    g.drawText (text, area, juce::Justification::centred);
}

KeyboardCursor::KeyboardCursor (juce::Component& o, std::function<std::vector<KeyTarget>()> targets)
    : owner (o), getTargets (std::move (targets))
{
}

void KeyboardCursor::start (int first) { moveTo (getTargets(), first); }

void KeyboardCursor::hide()
{
    if (!isActive())
        return;

    index = -1;
    adjusting = false;
    owner.repaint();
}

void KeyboardCursor::step (int offset)
{
    const std::vector<KeyTarget> targets = getTargets();
    const int count = static_cast<int> (targets.size());
    if (count == 0)
        return;

    moveTo (targets, isActive() ? (index + offset + count) % count : (offset > 0 ? 0 : count - 1));
}

void KeyboardCursor::moveTo (const std::vector<KeyTarget>& targets, int newIndex)
{
    if (targets.empty())
        return;

    adjusting = false;
    index = juce::jlimit (0, static_cast<int> (targets.size()) - 1, newIndex);
    juce::NullCheckedInvocation::invoke (onMoved, targets[static_cast<size_t> (index)]);
    owner.repaint();
}

bool KeyboardCursor::move (juce::Point<int> direction, const juce::ModifierKeys& mods)
{
    const std::vector<KeyTarget> targets = getTargets();
    if (!juce::isPositiveAndBelow (index, static_cast<int> (targets.size())))
    {
        moveTo (targets, 0);
        return !targets.empty();
    }
    if (adjusting)
    {
        targets[static_cast<size_t> (index)].adjust (static_cast<float> (direction.x - direction.y), mods);
        owner.repaint();
        return true;
    }

    std::vector<juce::Rectangle<int>> areas;
    for (const KeyTarget& target : targets)
    {
        areas.push_back (target.area);
    }
    const int next = findNeighbour (areas, index, direction);
    if (next >= 0)
    {
        moveTo (targets, next);
    }
    return true;
}

bool KeyboardCursor::press()
{
    const std::vector<KeyTarget> targets = getTargets();
    if (!juce::isPositiveAndBelow (index, static_cast<int> (targets.size())))
    {
        moveTo (targets, 0);
        return !targets.empty();
    }

    const KeyTarget& target = targets[static_cast<size_t> (index)];
    if (target.adjust != nullptr)
    {
        adjusting = !adjusting;
        owner.repaint();
        return true;
    }

    juce::NullCheckedInvocation::invoke (target.press);
    return true;
}

bool KeyboardCursor::removeItem()
{
    const std::vector<KeyTarget> targets = getTargets();
    if (!juce::isPositiveAndBelow (index, static_cast<int> (targets.size())) || targets[static_cast<size_t> (index)].remove == nullptr)
        return false;

    targets[static_cast<size_t> (index)].remove();
    return true;
}

bool KeyboardCursor::goBack()
{
    if (!isActive())
        return false;
    if (std::exchange (adjusting, false))
    {
        owner.repaint();
        return true;
    }

    hide();
    return true;
}

void KeyboardCursor::paint (juce::Graphics& g) const
{
    if (!isActive())
        return;

    const std::vector<KeyTarget> targets = getTargets();
    if (!juce::isPositiveAndBelow (index, static_cast<int> (targets.size())))
        return;

    const KeyTarget& target = targets[static_cast<size_t> (index)];
    paintKeyCursor (g, target.area.toFloat(), owner, adjusting);
    if (target.text != nullptr)
    {
        paintKeyValue (g, target.area, owner.getLocalBounds(), target.text(), owner);
    }
}
} // namespace syntra
