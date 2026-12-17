#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace syntra
{
class OptionsPage final : public juce::Component
{
public:
    static constexpr int kRowGap = 14;

    juce::ComboBox& addChoice (const juce::String& label, const juce::String& hint);
    juce::ToggleButton& addSwitch (const juce::String& label, const juce::String& hint);
    juce::ToggleButton& addMainSwitch (const juce::String& label, const juce::String& hint);
    juce::ToggleButton& addSubSwitch (const juce::String& label);
    void addHeading (const juce::String& title) { nextHeading = title; }
    void addField (const juce::String& label, const juce::String& hint, std::unique_ptr<juce::Component> field);

    void setHint (const juce::Component& control, const juce::String& hint);
    void setShown (juce::Component& control, bool isShown);
    void setHeight (const juce::Component& control, int height);

    std::function<void()> onHeightChanged;

    int getNeededHeight() const;
    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    static constexpr int kRowHeight = 30;

    struct Row
    {
        juce::String label;
        juce::String hint;
        std::unique_ptr<juce::Component> control;
        juce::String heading;
        int indent = 0;
        int hintX = kRowHeight;
        int gap = kRowGap;
        bool isShown = true;
        int height = kRowHeight;
    };

    juce::Rectangle<int> getHintArea (const Row& row) const;
    void addRow (const juce::String& label, const juce::String& hint, std::unique_ptr<juce::Component> control);

    std::vector<Row> rows;
    juce::String nextHeading;
};
} // namespace syntra
