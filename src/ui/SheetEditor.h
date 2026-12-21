#pragma once

#include "ui/SheetToolbar.h"

namespace syntra
{
class SheetEditor final : public ModelView
{
public:
    explicit SheetEditor (UiContext& context);

    SheetCanvas& getCanvas() { return canvas; }

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool runCommand (EditCommand command) override;
    bool enterPressed() override;
    bool escapePressed() override;
    bool shortcutPressed (const juce::KeyPress& key) override;

    void resized() override;

private:
    void modelChanged() override;
    void valuesChanged() override { modelChanged(); }
    bool showsValue (const juce::ValueTree&, const juce::Identifier& property) const override { return property == ids::bpm; }

    SheetCanvas canvas;
    SheetToolbar toolbar;
};
} // namespace syntra
