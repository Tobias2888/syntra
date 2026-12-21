#include "ui/SheetEditor.h"

namespace syntra
{
SheetEditor::SheetEditor (UiContext& c) : ModelView (c), canvas (c), toolbar (canvas)
{
    canvas.onStateChanged = [this] { toolbar.refresh(); };
    addAndMakeVisible (toolbar);
    addAndMakeVisible (canvas);
    modelChanged();
}

void SheetEditor::modelChanged() { canvas.refresh(); }

bool SheetEditor::arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
{
    return canvas.arrowPressed (direction, mods);
}

bool SheetEditor::runCommand (EditCommand command) { return canvas.runCommand (command); }

bool SheetEditor::enterPressed()
{
    canvas.isWriting() ? canvas.stopWriting() : canvas.startWriting();
    return true;
}

bool SheetEditor::escapePressed() { return canvas.escapePressed(); }

bool SheetEditor::shortcutPressed (const juce::KeyPress& key)
{
    const juce::ModifierKeys mods = key.getModifiers();
    if (!mods.isAltDown() || mods.isCommandDown())
        return false;

    const int code = key.getKeyCode();
    const juce::juce_wchar letter = juce::CharacterFunctions::toUpperCase (static_cast<juce::juce_wchar> (code));
    const int digit = code >= '0' && code <= '9' ? code - '0' : code - juce::KeyPress::numberPad0;
    if (digit >= 2 && digit <= 7)
    {
        canvas.chooseValue ((kPpq / 8) << (digit - 2));
        return true;
    }

    const bool isPlus = code == juce::KeyPress::numberPadAdd || letter == '+';
    const bool isMinus = code == juce::KeyPress::numberPadSubtract || letter == '-';
    const int otherVoice = 1 - canvas.getTools().voice;
    const std::array<std::pair<bool, std::function<void()>>, 8> actions{{{digit == 0, [this] { canvas.writeRest(); }},
                                                                         {digit == 9, [this] { canvas.toggleTriplet(); }},
                                                                         {letter == '.', [this] { canvas.toggleDot(); }},
                                                                         {letter == 'T', [this] { canvas.tie(); }},
                                                                         {letter == 'N', [this] { canvas.chooseAccidental (0); }},
                                                                         {letter == 'V', [this, otherVoice] { canvas.chooseVoice (otherVoice); }},
                                                                         {isPlus, [this] { canvas.chooseAccidental (1); }},
                                                                         {isMinus, [this] { canvas.chooseAccidental (-1); }}}};
    for (const std::pair<bool, std::function<void()>>& action : actions)
    {
        if (action.first)
        {
            action.second();
            return true;
        }
    }
    return false;
}

void SheetEditor::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    toolbar.setBounds (area.removeFromTop (toolbar.getIdealHeight (area.getWidth())));
    canvas.setBounds (area);
}
} // namespace syntra
