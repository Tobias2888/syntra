#include "ui/PanGesture.h"

#include "ui/Cursors.h"

namespace syntra
{
PanGesture::PanGesture (juce::Component& t, std::function<void (juce::Point<float>)> callback) : target (t), onPan (std::move (callback))
{
    target.addMouseListener (this, true);
}

PanGesture::~PanGesture() { target.removeMouseListener (this); }

void PanGesture::mouseDown (const juce::MouseEvent& event)
{
    if (!event.mods.isMiddleButtonDown() || grabbed != nullptr)
        return;

    const juce::Point<float> position = event.getEventRelativeTo (&target).position;
    if (getArea != nullptr && !getArea().toFloat().contains (position))
        return;

    grabbed = event.eventComponent;
    previousCursor = grabbed->getMouseCursor();
    grabbed->setMouseCursor (getClosedHandCursor());
    last = position.roundToInt().toFloat();
}

void PanGesture::mouseDrag (const juce::MouseEvent& event)
{
    if (grabbed == nullptr)
        return;

    const juce::Point<float> position = event.getEventRelativeTo (&target).position.roundToInt().toFloat();
    onPan (position - std::exchange (last, position));
}

void PanGesture::mouseUp (const juce::MouseEvent&)
{
    if (grabbed == nullptr)
        return;

    grabbed->setMouseCursor (previousCursor);
    grabbed = nullptr;
}
} // namespace syntra
