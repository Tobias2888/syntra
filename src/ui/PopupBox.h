#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
class PopupBox
{
public:
    void show (juce::Component& owner, juce::Rectangle<int> area, std::unique_ptr<juce::Component> newContent)
    {
        juce::Component* parent = &owner;
        while (parent->getParentComponent() != nullptr && dynamic_cast<juce::TopLevelWindow*> (parent->getParentComponent()) == nullptr)
        {
            parent = parent->getParentComponent();
        }

        box.reset();
        content = std::move (newContent);
        box = std::make_unique<juce::CallOutBox> (*content, parent->getLocalArea (&owner, area), parent);
        box->setDismissalMouseClicksAreAlwaysConsumed (true);
        juce::Component::SafePointer<juce::CallOutBox> shown (box.get());
        box->enterModalState (true, juce::ModalCallbackFunction::create (
                                        [this, shown] (int)
                                        {
                                            if (shown == nullptr)
                                                return;

                                            box.reset();
                                            content.reset();
                                        }));
        if (content->getWantsKeyboardFocus())
        {
            content->grabKeyboardFocus();
        }
    }

    void dismiss()
    {
        if (box != nullptr)
        {
            box->dismiss();
        }
    }

private:
    std::unique_ptr<juce::Component> content;
    std::unique_ptr<juce::CallOutBox> box;
};
} // namespace syntra
