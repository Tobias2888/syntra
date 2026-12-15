#include "ui/ToggleSweep.h"

namespace syntra
{
namespace
{
    const juce::Identifier kToggle ("sweepToggle");
    constexpr int kStep = 3;
} // namespace

ToggleSweep::ToggleSweep (juce::Component& a, Direction d) : area (a), direction (d) { area.addMouseListener (this, true); }

ToggleSweep::~ToggleSweep() { area.removeMouseListener (this); }

void ToggleSweep::add (juce::Button& button, const juce::String& group, std::function<bool()> isOn, std::function<void()> toggle)
{
    const juce::ReferenceCountedObjectPtr<Toggle> added (new Toggle());
    added->group = group;
    added->isOn = std::move (isOn);
    added->toggle = std::move (toggle);
    button.getProperties().set (kToggle, juce::var (added.get()));
    button.setTriggeredOnMouseDown (true);
}

ToggleSweep::Toggle* ToggleSweep::findToggle (juce::Component* component)
{
    return component != nullptr ? dynamic_cast<Toggle*> (component->getProperties()[kToggle].getObject()) : nullptr;
}

void ToggleSweep::mouseDown (const juce::MouseEvent& event)
{
    group.clear();
    const Toggle* pressed = findToggle (event.originalComponent);
    if (pressed == nullptr || !event.mods.isLeftButtonDown() || event.mods.isCommandDown())
        return;

    group = pressed->group;
    state = pressed->isOn();
    start = area.getLocalArea (event.originalComponent, event.originalComponent->getLocalBounds()).getCentre();
    lastPosition = getPosition (event);
}

void ToggleSweep::mouseDrag (const juce::MouseEvent& event)
{
    if (group.isEmpty())
        return;

    const int position = getPosition (event);
    const int step = position < lastPosition ? -kStep : kStep;
    for (int at = lastPosition; std::abs (position - at) > kStep; at += step)
    {
        setAt (at);
    }
    setAt (position);
    lastPosition = position;
}

void ToggleSweep::mouseUp (const juce::MouseEvent&) { group.clear(); }

int ToggleSweep::getPosition (const juce::MouseEvent& event) const
{
    const juce::Point<int> position = event.getEventRelativeTo (&area).getPosition();
    return direction == Direction::Horizontal ? position.x : position.y;
}

void ToggleSweep::setAt (int position)
{
    juce::Component* component = area.getComponentAt (direction == Direction::Horizontal ? start.withX (position) : start.withY (position));
    const Toggle* toggle = findToggle (component);
    if (toggle == nullptr || !component->isEnabled() || toggle->group != group || toggle->isOn() == state)
        return;

    toggle->toggle();
}
} // namespace syntra
