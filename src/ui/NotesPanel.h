#pragma once

#include "ui/UiContext.h"

namespace syntra
{
class PianoRoll;
class SheetEditor;

class NotesPanel final : public ModelView
{
public:
    explicit NotesPanel (UiContext& context);
    ~NotesPanel() override;

    std::function<void()> onEditorChanged;

    static juce::String getTitle (const Pattern& pattern);

    PianoRoll* getPianoRoll() const { return showsSheet ? nullptr : pianoRoll.get(); }
    SheetEditor* getSheetEditor() const { return showsSheet ? sheet.get() : nullptr; }

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool runCommand (EditCommand command) override;
    bool enterPressed() override;
    bool escapePressed() override;
    void hideKeyCursor() override;
    bool shortcutPressed (const juce::KeyPress& key) override;
    bool handleToolKey (const juce::KeyPress& key) override;

    void resized() override;

private:
    void modelChanged() override;
    bool showsNotes() const override { return false; }
    void showEditor();
    ModelView& getEditor() const;

    std::unique_ptr<PianoRoll> pianoRoll;
    std::unique_ptr<SheetEditor> sheet;
    bool showsSheet = false;
};
} // namespace syntra
