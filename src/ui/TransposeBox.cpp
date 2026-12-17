#include "ui/TransposeBox.h"

#include "ui/Theme.h"

#include <utility>

namespace syntra
{
namespace
{
    constexpr int kWidth = 304;
    constexpr int kHeight = 192;
    constexpr int kMargin = 12;
    constexpr int kTitleHeight = 22;
    constexpr int kLineHeight = 18;
    constexpr int kRowHeight = 28;
    constexpr int kTypeWidth = 132;
    constexpr int kRootWidth = 56;
} // namespace

TransposeBox::TransposeBox (UiContext& c, const std::vector<Note>& notes, bool onlySelection)
    : context (c)
    , channelId (c.getSelectedChannel().getId())
    , channelScale (c.getScale())
    , movesScale (channelScale.isActive() && !onlySelection)
    , subject (onlySelection ? juce::String (notes.size()) + " " + TRANS ("selected notes") : TRANS ("All notes of this pattern"))
    , cancelButton (TRANS ("Cancel"))
    , acceptButton (TRANS ("Transpose"))
{
    for (const Note& note : notes)
    {
        targets.push_back ({note, note.getKey()});
    }

    const KeyGuess guess = guessKey (notes, channelScale);
    source = guess.scale;
    isGuess = !guess.isKnown;
    hasChosenTarget = channelScale.isActive() && channelScale.getRoot() != source.getRoot();
    targetRoot = hasChosenTarget ? channelScale.getRoot() : source.getRoot();

    typeBox.addItemList (Scale::getTypeNames(), 1);
    typeBox.setSelectedItemIndex (source.getType(), juce::dontSendNotification);
    sourceBox.addItemList (Scale::getRootNames(), 1);
    sourceBox.setSelectedItemIndex (source.getRoot(), juce::dontSendNotification);
    for (juce::ComboBox* box : {&typeBox, &sourceBox})
    {
        box->setTooltip (TRANS ("Key the notes are in now"));
        box->onChange = [this] { chooseSource(); };
    }
    targetBox.addItemList (Scale::getRootNames(), 1);
    targetBox.setSelectedItemIndex (targetRoot, juce::dontSendNotification);
    targetBox.setTooltip (TRANS ("New key"));
    targetBox.onChange = [this]
    {
        hasChosenTarget = true;
        targetRoot = targetBox.getSelectedItemIndex();
        apply();
    };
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
    for (juce::Component* child : std::initializer_list<juce::Component*>{&typeBox, &sourceBox, &targetBox, &cancelButton, &acceptButton})
    {
        child->setWantsKeyboardFocus (false);
        addAndMakeVisible (child);
    }

    setWantsKeyboardFocus (true);
    setSize (kWidth, kHeight);
    apply();
}

TransposeBox::~TransposeBox() { cancel(); }

void TransposeBox::chooseSource()
{
    source = Scale (typeBox.getSelectedItemIndex(), sourceBox.getSelectedItemIndex());
    isGuess = false;
    if (!hasChosenTarget)
    {
        targetRoot = source.getRoot();
        targetBox.setSelectedItemIndex (targetRoot, juce::dontSendNotification);
    }
    apply();
}

int TransposeBox::getShift() const { return getKeyShift (source.getRoot(), targetRoot); }

Scale TransposeBox::getNewScale() const { return {source.getType(), targetRoot}; }

void TransposeBox::apply()
{
    const int shift = getShift();
    for (Target& target : targets)
    {
        target.note.setKey (moveKey (target.key, shift), nullptr);
    }
    if (movesScale)
    {
        getNewScale().storeForChannel (context.project.getUiState(), channelId);
    }
    acceptButton.setEnabled (shift != 0);
    repaint();
}

void TransposeBox::restore()
{
    for (Target& target : targets)
    {
        target.note.setKey (target.key, nullptr);
    }
    if (movesScale)
    {
        channelScale.storeForChannel (context.project.getUiState(), channelId);
    }
}

void TransposeBox::accept()
{
    if (getShift() == 0 || !std::exchange (isPreviewing, false))
        return;

    restore();
    juce::UndoManager* undo = context.beginEdit (TRANS ("Transpose notes"));
    for (Target& target : targets)
    {
        target.note.setKey (moveKey (target.key, getShift()), undo);
        setWrittenKey (target.note, getNewScale(), undo);
    }
    if (movesScale)
    {
        rememberKeys (context.project, channelId, channelScale);
        getNewScale().storeForChannel (context.project.getUiState(), channelId, undo);
    }
}

void TransposeBox::cancel()
{
    if (std::exchange (isPreviewing, false))
    {
        restore();
    }
}

bool TransposeBox::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::returnKey)
    {
        if (acceptButton.isEnabled())
        {
            acceptButton.onClick();
        }
        return true;
    }
    return key.getModifiers().isCommandDown() || key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey;
}

juce::String TransposeBox::describeShift() const
{
    const int shift = getShift();
    if (shift == 0)
        return TRANS ("Choose the new key on the right");

    const juce::String count (std::abs (shift));
    if (shift > 0)
        return count + " " + (shift == 1 ? TRANS ("key up") : TRANS ("keys up"));

    return count + " " + (shift == -1 ? TRANS ("key down") : TRANS ("keys down"));
}

void TransposeBox::paint (juce::Graphics& g)
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (TRANS ("Transpose"), area.removeFromTop (kTitleHeight), juce::Justification::topLeft);
    g.drawText (">", sourceBox.getRight(), sourceBox.getY(), targetBox.getX() - sourceBox.getRight(), kRowHeight,
                juce::Justification::centred);

    g.setFont (juce::FontOptions (12.0f));
    g.setColour (findColour (themeTextDim));
    g.drawText (subject, area.removeFromTop (kLineHeight), juce::Justification::topLeft);
    area.setTop (sourceBox.getBottom() + 8);
    g.setColour (findColour (themeText));
    g.drawText (describeShift(), area.removeFromTop (kLineHeight), juce::Justification::centredLeft);
    if (isGuess)
    {
        g.setColour (findColour (themeAccent));
        g.drawFittedText (TRANS ("The left key is a guess. Change it if it is wrong."), area.removeFromTop (kLineHeight * 2),
                          juce::Justification::topLeft, 2, 0.9f);
    }
}

void TransposeBox::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin).withTrimmedTop (kTitleHeight + kLineHeight + 4);
    juce::Rectangle<int> keys = area.removeFromTop (kRowHeight);
    typeBox.setBounds (keys.removeFromLeft (kTypeWidth));
    keys.removeFromLeft (4);
    sourceBox.setBounds (keys.removeFromLeft (kRootWidth));
    targetBox.setBounds (keys.removeFromRight (kRootWidth));
    juce::Rectangle<int> buttons = area.removeFromBottom (26);
    cancelButton.setBounds (buttons.removeFromLeft (120));
    acceptButton.setBounds (buttons.removeFromRight (120));
}
} // namespace syntra
