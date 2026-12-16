#pragma once

#include "ui/Controls.h"

#include <functional>
#include <memory>
#include <vector>

namespace syntra
{
/** One setting of a note tool: a knob (range), an on/off switch (`isSwitch`) or a choice (`choices`). */
struct NoteToolOption
{
    juce::String name;
    juce::Range<double> range{0.0, 1.0};
    double defaultValue = 0.0;
    std::function<juce::String (double)> format;
    juce::StringArray choices;
    bool isSwitch = false;
};

/** Settings window of a note tool. Shows the result while the settings change; Accept makes it one undo step. */
class NoteToolWindow final : public juce::Component
{
public:
    using Apply = std::function<std::vector<Note> (NoteList list, const std::vector<Note>& notes, const std::vector<double>& values,
                                                   juce::UndoManager* undo)>;

    NoteToolWindow (UiContext& context, const juce::String& title, NoteList list, std::vector<Note> notes,
                    std::vector<NoteToolOption> options, std::vector<double>& values, Apply apply);
    ~NoteToolWindow() override;

    std::function<void()> onClose;
    std::function<void (const std::vector<Note>&)> onAccept;

    void accept();
    void cancel();
    void setValue (size_t index, double value);
    double getValue (size_t index) const { return values[index]; }

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    void restore();
    void preview();

    UiContext& context;
    juce::String title;
    NoteList list;
    std::vector<Note> notes;
    std::vector<NoteToolOption> options;
    std::vector<double>& values;
    Apply apply;
    std::vector<juce::ValueTree> children;
    std::vector<juce::ValueTree> copies;
    std::vector<std::unique_ptr<juce::Component>> controls;
    juce::TextButton cancelButton;
    juce::TextButton acceptButton;
    bool isPreviewing = true;
};
} // namespace syntra
