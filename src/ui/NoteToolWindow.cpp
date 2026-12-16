#include "ui/NoteToolWindow.h"

#include <utility>

namespace syntra
{
namespace
{
    constexpr int kWidth = 280;
    constexpr int kMargin = 12;
    constexpr int kTitleHeight = 28;
    constexpr int kKnobRow = 44;
    constexpr int kRow = 30;
    constexpr int kKnobSize = 38;
    constexpr int kLabelWidth = 96;

    int getRowHeight (const NoteToolOption& option) { return option.isSwitch || !option.choices.isEmpty() ? kRow : kKnobRow; }
} // namespace

NoteToolWindow::NoteToolWindow (UiContext& c, const juce::String& newTitle, NoteList noteList, std::vector<Note> newNotes,
                                std::vector<NoteToolOption> newOptions, std::vector<double>& settings, Apply newApply)
    : context (c)
    , title (newTitle)
    , list (std::move (noteList))
    , notes (std::move (newNotes))
    , options (std::move (newOptions))
    , values (settings)
    , apply (std::move (newApply))
    , cancelButton (TRANS ("Cancel"))
    , acceptButton (TRANS ("Accept"))
{
    if (values.size() != options.size())
    {
        values.clear();
        for (const NoteToolOption& option : options)
        {
            values.push_back (option.defaultValue);
        }
    }

    for (const juce::ValueTree& child : list.getTree())
    {
        children.push_back (child);
        copies.push_back (child.createCopy());
    }

    for (size_t i = 0; i < options.size(); ++i)
    {
        const NoteToolOption& option = options[i];
        if (option.isSwitch)
        {
            auto button = std::make_unique<juce::ToggleButton> (option.name);
            button->setToggleState (values[i] > 0.5, juce::dontSendNotification);
            button->onClick = [this, i, toggle = button.get()] { setValue (i, toggle->getToggleState() ? 1.0 : 0.0); };
            controls.push_back (std::move (button));
        }
        else if (!option.choices.isEmpty())
        {
            auto box = std::make_unique<juce::ComboBox>();
            box->addItemList (option.choices, 1);
            box->setSelectedItemIndex (juce::roundToInt (values[i]), juce::dontSendNotification);
            box->onChange = [this, i, choice = box.get()] { setValue (i, static_cast<double> (choice->getSelectedItemIndex())); };
            controls.push_back (std::move (box));
        }
        else
        {
            auto knob = std::make_unique<Knob> (c, option.name, option.range, option.defaultValue);
            knob->textFromValueFunction = option.format;
            knob->showValue (values[i]);
            knob->setPopupDisplayEnabled (true, false, nullptr);
            knob->onEdit = [this, i] (float value, juce::UndoManager*) { setValue (i, static_cast<double> (value)); };
            controls.push_back (std::move (knob));
        }
        controls.back()->setWantsKeyboardFocus (false);
        addAndMakeVisible (*controls.back());
    }

    cancelButton.onClick = [this]
    {
        cancel();
        juce::NullCheckedInvocation::invoke (onClose);
    };
    acceptButton.onClick = [this]
    {
        accept();
        juce::NullCheckedInvocation::invoke (onClose);
    };
    for (juce::Button* button : {&cancelButton, &acceptButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    int height = kMargin * 2 + kTitleHeight + 34;
    for (const NoteToolOption& option : options)
    {
        height += getRowHeight (option);
    }
    setWantsKeyboardFocus (true);
    setSize (kWidth, height);
    preview();
}

NoteToolWindow::~NoteToolWindow() { cancel(); }

void NoteToolWindow::setValue (size_t index, double value)
{
    values[index] = value;
    preview();
}

void NoteToolWindow::restore()
{
    juce::ValueTree tree = list.getTree();
    bool same = tree.getNumChildren() == static_cast<int> (children.size());
    for (size_t i = 0; same && i < children.size(); ++i)
    {
        same = tree.getChild (static_cast<int> (i)) == children[i];
    }

    if (!same)
    {
        tree.removeAllChildren (nullptr);
    }
    for (size_t i = 0; i < children.size(); ++i)
    {
        children[i].copyPropertiesFrom (copies[i], nullptr);
        if (!same)
        {
            tree.appendChild (children[i], nullptr);
        }
    }
}

void NoteToolWindow::preview()
{
    if (isPreviewing)
    {
        restore();
        apply (list, notes, values, nullptr);
    }
    repaint();
}

void NoteToolWindow::accept()
{
    if (!std::exchange (isPreviewing, false))
        return;

    restore();
    const std::vector<Note> result = apply (list, notes, values, context.beginEdit (title));
    juce::NullCheckedInvocation::invoke (onAccept, result);
}

void NoteToolWindow::cancel()
{
    if (std::exchange (isPreviewing, false))
    {
        restore();
    }
}

bool NoteToolWindow::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::returnKey)
    {
        acceptButton.onClick();
        return true;
    }
    return key.getModifiers().isCommandDown() || key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey;
}

void NoteToolWindow::paint (juce::Graphics& g)
{
    const juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (title, area.withHeight (kTitleHeight), juce::Justification::topLeft);

    g.setFont (juce::FontOptions (12.0f));
    for (size_t i = 0; i < options.size(); ++i)
    {
        const NoteToolOption& option = options[i];
        if (option.isSwitch)
            continue;

        const juce::Rectangle<int> row = controls[i]->getBounds().withX (kMargin).withWidth (kLabelWidth);
        g.setColour (findColour (themeTextDim));
        g.drawText (option.name, row, juce::Justification::centredLeft);
        if (option.choices.isEmpty() && option.format != nullptr)
        {
            g.setColour (findColour (themeText));
            g.drawText (option.format (values[i]),
                        controls[i]->getBounds().withX (controls[i]->getRight() + 10).withRight (area.getRight()),
                        juce::Justification::centredLeft);
        }
    }
}

void NoteToolWindow::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin).withTrimmedTop (kTitleHeight);
    for (size_t i = 0; i < options.size(); ++i)
    {
        const NoteToolOption& option = options[i];
        juce::Rectangle<int> row = area.removeFromTop (getRowHeight (option));
        if (option.isSwitch)
        {
            controls[i]->setBounds (row.reduced (0, 3));
            continue;
        }

        row.removeFromLeft (kLabelWidth);
        controls[i]->setBounds (option.choices.isEmpty() ? row.removeFromLeft (kKnobSize).withSizeKeepingCentre (kKnobSize, kKnobSize)
                                                         : row.reduced (0, 2));
    }

    juce::Rectangle<int> buttons = area.removeFromBottom (26);
    cancelButton.setBounds (buttons.removeFromLeft (108));
    acceptButton.setBounds (buttons.removeFromRight (108));
}
} // namespace syntra
