#include "ui/ClickAway.h"

namespace syntra
{
ClickAway::ClickAway() { juce::Desktop::getInstance().addGlobalMouseListener (this); }

ClickAway::~ClickAway() { juce::Desktop::getInstance().removeGlobalMouseListener (this); }

bool ClickAway::endsTyping (const juce::Component& focused, const juce::Component& clicked, const juce::Component* modal)
{
    if (dynamic_cast<const juce::TextEditor*> (&focused) == nullptr)
        return false;
    if (&focused == &clicked || focused.isParentOf (&clicked))
        return false;

    return modal == nullptr || modal == &focused || modal->isParentOf (&focused);
}

juce::Component* ClickAway::findNextFocus (const juce::Component& editor, const juce::Component& clicked)
{
    if (editor.getTopLevelComponent() != clicked.getTopLevelComponent())
        return nullptr;

    juce::Component* next = editor.getParentComponent();
    while (next != nullptr && !next->getWantsKeyboardFocus())
    {
        next = next->getParentComponent();
    }

    return next;
}

void ClickAway::mouseDown (const juce::MouseEvent& event)
{
    const juce::Component* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused == nullptr || event.eventComponent == nullptr)
        return;
    if (!endsTyping (*focused, *event.eventComponent, juce::Component::getCurrentlyModalComponent()))
        return;

    juce::Component* next = findNextFocus (*focused, *event.eventComponent);
    if (next == nullptr)
    {
        juce::Component::unfocusAllComponents();
        return;
    }

    next->grabKeyboardFocus();
}
} // namespace syntra
