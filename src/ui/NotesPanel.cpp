#include "ui/NotesPanel.h"

#include "ui/PianoRoll.h"
#include "ui/SheetEditor.h"

namespace syntra
{
NotesPanel::NotesPanel (UiContext& c) : ModelView (c) { showEditor(); }

NotesPanel::~NotesPanel() = default;

juce::String NotesPanel::getTitle (const Pattern& pattern) { return pattern.isSheetMusic() ? TRANS ("Sheet music") : TRANS ("Piano roll"); }

ModelView& NotesPanel::getEditor() const
{
    if (showsSheet)
        return *sheet;

    return *pianoRoll;
}

void NotesPanel::showEditor()
{
    showsSheet = context.getSelectedPattern().isSheetMusic();
    if (showsSheet && sheet == nullptr)
    {
        sheet = std::make_unique<SheetEditor> (context);
        addChildComponent (*sheet);
    }
    if (!showsSheet && pianoRoll == nullptr)
    {
        pianoRoll = std::make_unique<PianoRoll> (context);
        addChildComponent (*pianoRoll);
    }
    for (ModelView* editor : std::initializer_list<ModelView*>{pianoRoll.get(), sheet.get()})
    {
        if (editor != nullptr)
        {
            editor->setVisible (editor == &getEditor());
        }
    }
    resized();
}

void NotesPanel::modelChanged()
{
    if (context.getSelectedPattern().isSheetMusic() == showsSheet)
        return;

    showEditor();
    juce::NullCheckedInvocation::invoke (onEditorChanged);
}

void NotesPanel::resized() { getEditor().setBounds (getLocalBounds()); }

bool NotesPanel::arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
{
    return getEditor().arrowPressed (direction, mods);
}

bool NotesPanel::runCommand (EditCommand command) { return getEditor().runCommand (command); }

bool NotesPanel::enterPressed() { return getEditor().enterPressed(); }

bool NotesPanel::escapePressed() { return getEditor().escapePressed(); }

void NotesPanel::hideKeyCursor() { getEditor().hideKeyCursor(); }

bool NotesPanel::shortcutPressed (const juce::KeyPress& key) { return getEditor().shortcutPressed (key); }

bool NotesPanel::handleToolKey (const juce::KeyPress& key) { return getEditor().handleToolKey (key); }
} // namespace syntra
