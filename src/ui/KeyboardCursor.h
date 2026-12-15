#pragma once

#include "ui/Controls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace syntra
{
struct KeyTarget
{
    juce::Component* component = nullptr;
    juce::Rectangle<int> area;
    std::function<void()> press;
    std::function<void (float, const juce::ModifierKeys&)> adjust;
    std::function<juce::String()> text;
    std::function<void()> remove = {};
};

KeyTarget makeKeyTarget (juce::Component& owner, ParameterSlider& slider);
KeyTarget makeKeyTarget (juce::Component& owner, juce::Button& button);
KeyTarget makeKeyTarget (juce::Component& owner, juce::ComboBox& box);

int findNeighbour (const std::vector<juce::Rectangle<int>>& areas, int current, juce::Point<int> direction);
void paintKeyCursor (juce::Graphics& g, juce::Rectangle<float> area, const juce::Component& colours, bool adjusting = false);
void paintKeyValue (juce::Graphics& g, juce::Rectangle<int> target, juce::Rectangle<int> limits, const juce::String& text,
                    const juce::Component& colours);

class KeyboardCursor final
{
public:
    KeyboardCursor (juce::Component& owner, std::function<std::vector<KeyTarget>()> targets);

    std::function<void (const KeyTarget&)> onMoved;

    bool isActive() const { return index >= 0; }
    void start (int first);
    void hide();
    void step (int offset);
    bool move (juce::Point<int> direction, const juce::ModifierKeys& mods);
    bool press();
    bool removeItem();
    bool goBack();
    void paint (juce::Graphics& g) const;

private:
    void moveTo (const std::vector<KeyTarget>& targets, int newIndex);

    juce::Component& owner;
    std::function<std::vector<KeyTarget>()> getTargets;
    int index = -1;
    bool adjusting = false;
};
} // namespace syntra
