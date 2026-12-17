#include "ui/TimeSignature.h"

#include "ui/NameText.h"

namespace syntra
{
namespace
{
    struct Signature
    {
        int numerator;
        int denominator;
        const char* hint;
    };

    constexpr std::array<Signature, 9> kSignatures{{{2, 4, "Marches and polkas"},
                                                    {3, 4, "Waltzes: one, two, three"},
                                                    {4, 4, "Most pop, rock and electronic music"},
                                                    {5, 4, "Uneven, like three beats plus two"},
                                                    {6, 4, "Long, calm bars"},
                                                    {6, 8, "Swaying, like many ballads: two groups of three"},
                                                    {7, 8, "Uneven and driving"},
                                                    {9, 8, "Three groups of three"},
                                                    {12, 8, "Slow blues: four groups of three"}}};

    bool hasNotes (const Project& project, const Pattern& pattern)
    {
        for (const Channel& channel : project.getChannels())
        {
            const NoteList notes = Pattern (pattern).getNoteList (channel.getId(), false, nullptr);
            if (notes.isValid() && !notes.getNotes().empty())
                return true;
        }

        return false;
    }

    juce::String format (int numerator, int denominator) { return juce::String (numerator) + "/" + juce::String (denominator); }
} // namespace

void changeTimeSignature (UiContext& context, int numerator, int denominator)
{
    Project& project = context.project;
    if (project.getTimeSigNumerator() == numerator && project.getTimeSigDenominator() == denominator)
        return;

    juce::UndoManager* undo = context.beginEdit (TRANS ("Change time signature"));
    const juce::int64 oldBar = context.getBarTicks();
    project.setTimeSig (numerator, denominator, undo);
    const juce::int64 newBar = context.getBarTicks();
    for (Pattern& pattern : project.getPatterns())
    {
        if (pattern.getLengthTicks() % oldBar == 0 && !hasNotes (project, pattern))
        {
            pattern.setLengthTicks (pattern.getLengthTicks() / oldBar * newBar, undo);
        }
    }
}

juce::PopupMenu createTimeSignatureMenu (UiContext& context)
{
    juce::PopupMenu menu;
    int lastDenominator = kSignatures.front().denominator;
    for (const Signature& signature : kSignatures)
    {
        if (std::exchange (lastDenominator, signature.denominator) != signature.denominator)
        {
            menu.addSeparator();
        }
        juce::PopupMenu::Item item =
            createMenuItem (format (signature.numerator, signature.denominator), {}, juce::translate (signature.hint));
        item.isTicked = context.project.getTimeSigNumerator() == signature.numerator &&
                        context.project.getTimeSigDenominator() == signature.denominator;
        item.action = [&context, signature] { changeTimeSignature (context, signature.numerator, signature.denominator); };
        menu.addItem (item);
    }
    return menu;
}

juce::String formatTimeSignature (const Project& project)
{
    return format (project.getTimeSigNumerator(), project.getTimeSigDenominator());
}

int getStepsPerGroup (const Project& project)
{
    if (project.getTimeSigDenominator() != 8)
        return 4;

    return project.getTimeSigNumerator() % 3 == 0 ? 6 : 2;
}
} // namespace syntra
