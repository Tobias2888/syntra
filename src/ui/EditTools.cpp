#include "ui/EditTools.h"

#include "ui/Theme.h"

namespace syntra
{
namespace
{
    Icon getIcon (EditTool tool)
    {
        switch (tool)
        {
        case EditTool::Draw:
            return Icon::Pencil;
        case EditTool::Paint:
            return Icon::Brush;
        case EditTool::Select:
            return Icon::Select;
        case EditTool::Slice:
            return Icon::Slice;
        case EditTool::Slip:
            return Icon::Slip;
        case EditTool::Mute:
            return Icon::Mute;
        }

        return Icon::Pencil;
    }

    char getLetter (EditTool tool)
    {
        switch (tool)
        {
        case EditTool::Draw:
            return 'P';
        case EditTool::Paint:
            return 'B';
        case EditTool::Select:
            return 'E';
        case EditTool::Slice:
            return 'C';
        case EditTool::Slip:
            return 'S';
        case EditTool::Mute:
            return 'T';
        }

        return 'P';
    }

    juce::String getHint (EditTool tool)
    {
        switch (tool)
        {
        case EditTool::Draw:
            return TRANS ("Draw: click to place, drag to move");
        case EditTool::Paint:
            return TRANS ("Paint: drag to place many in a row");
        case EditTool::Select:
            return TRANS ("Select: drag a frame around what you want to select");
        case EditTool::Slice:
            return TRANS ("Slice: the line shows where the cut lands. Click to cut, or hold to move the line and drag up or down to cut several. Ctrl snaps to bars, Alt ignores the grid.");
        case EditTool::Slip:
            return TRANS ("Slip: moves what is inside a clip, while the clip itself stays where it is. Ctrl moves by whole beats, Alt ignores the grid.");
        case EditTool::Mute:
            return TRANS ("Mute: click a clip to silence it, or drag across several");
        }

        return {};
    }

    bool isDigit (const juce::KeyPress& key, int digit)
    {
        const juce::ModifierKeys mods = key.getModifiers();
        if (mods.isAltDown() || mods.isCommandDown() || mods.isCtrlDown())
            return false;

        return key.getTextCharacter() == '0' + digit || (!mods.isShiftDown() && key.getKeyCode() == '0' + digit);
    }
} // namespace

bool isJoinKey (const juce::KeyPress& key)
{
    const juce::ModifierKeys mods = key.getModifiers();
    const bool isLetter = key.getKeyCode() == 'J' || key.getKeyCode() == 'j';
    return isLetter && mods.isCommandDown() && !mods.isAltDown() && !mods.isShiftDown();
}

bool isAltLetter (const juce::KeyPress& key, char letter)
{
    const juce::ModifierKeys mods = key.getModifiers();
    const juce::juce_wchar pressed = juce::CharacterFunctions::toUpperCase (static_cast<juce::juce_wchar> (key.getKeyCode()));
    return mods.isAltDown() && !mods.isCommandDown() && !mods.isShiftDown() && pressed == static_cast<juce::juce_wchar> (letter);
}

juce::int64 getSliceTick (const TimeGrid& grid, juce::int64 tick, juce::int64 step, juce::ModifierKeys mods)
{
    if (mods.isAltDown())
        return tick;

    const juce::int64 spacing = mods.isCommandDown() ? grid.barTicks : step;
    return (tick + spacing / 2) / spacing * spacing;
}

void paintSliceLine (juce::Graphics& g, float x, juce::Range<float> range, const juce::Component& colours, bool isPreview)
{
    g.setColour (colours.findColour (themeWarning).withMultipliedAlpha (isPreview ? 0.6f : 1.0f));
    g.fillRect (x - 1.0f, range.getStart(), 2.0f, range.getLength());
    for (const float y : {range.getStart(), range.getEnd()})
    {
        g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f);
    }
}

ToolStrip::ToolStrip (const std::vector<EditTool>& tools, std::function<void (EditTool)> choiceChanged) : onChoose (std::move (choiceChanged))
{
    for (const EditTool tool : tools)
    {
        const juce::String hint = getHint (tool) + " (" + juce::String (static_cast<int> (buttons.size()) + 1) + ")";
        std::unique_ptr<IconButton> button = std::make_unique<IconButton> (getIcon (tool), hint);
        button->onClick = [this, tool] { choose (tool); };
        button->setToggleState (tool == current, juce::dontSendNotification);
        addAndMakeVisible (*button);
        buttons.push_back ({tool, std::move (button)});
    }
}

void ToolStrip::choose (EditTool tool)
{
    previous = tool != current ? current : previous;
    current = tool;
    for (const Button& entry : buttons)
    {
        entry.button->setToggleState (entry.tool == tool, juce::dontSendNotification);
    }
    juce::NullCheckedInvocation::invoke (onChoose, tool);
    juce::Desktop::getInstance().getMainMouseSource().triggerFakeMove();
}

bool ToolStrip::handleShortcut (const juce::KeyPress& key)
{
    int digit = 0;
    for (const Button& entry : buttons)
    {
        ++digit;
        if (isDigit (key, digit) || isAltLetter (key, getLetter (entry.tool)))
        {
            choose (entry.tool);
            return true;
        }
    }

    return false;
}

void ToolStrip::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    for (const Button& entry : buttons)
    {
        entry.button->setBounds (area.removeFromLeft (kButtonWidth).withTrimmedRight (2));
    }
}
} // namespace syntra
