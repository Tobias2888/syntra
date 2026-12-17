#pragma once

#include "ui/Icons.h"
#include "ui/TimeGrid.h"

#include <functional>
#include <memory>
#include <vector>

namespace syntra
{
enum class EditTool
{
    Draw,
    Paint,
    Select,
    Slice,
    Slip,
    Mute
};

struct SliceLine
{
    juce::int64 tick = 0;
    float fromY = 0.0f;
    float toY = 0.0f;

    juce::Range<float> getRange() const { return juce::Range<float>::between (fromY, toY); }
};

juce::int64 getSliceTick (const TimeGrid& grid, juce::int64 tick, juce::int64 step, juce::ModifierKeys mods);
void paintSliceLine (juce::Graphics& g, float x, juce::Range<float> range, const juce::Component& colours, bool isPreview = false);

class ToolStrip final : public juce::Component
{
public:
    static constexpr int kButtonWidth = 26;

    ToolStrip (const std::vector<EditTool>& tools, std::function<void (EditTool)> onChoose);

    int getIdealWidth() const { return static_cast<int> (buttons.size()) * kButtonWidth; }
    void choose (EditTool tool);
    void returnToPrevious() { choose (previous); }
    bool handleShortcut (const juce::KeyPress& key);
    EditTool getTool() const { return current; }

    void resized() override;

private:
    struct Button
    {
        EditTool tool;
        std::unique_ptr<IconButton> button;
    };

    std::vector<Button> buttons;
    std::function<void (EditTool)> onChoose;
    EditTool current = EditTool::Draw;
    EditTool previous = EditTool::Draw;
};

bool isJoinKey (const juce::KeyPress& key);
bool isAltLetter (const juce::KeyPress& key, char letter);
} // namespace syntra
