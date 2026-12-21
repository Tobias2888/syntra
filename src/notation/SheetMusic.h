#pragma once

#include "notation/PdfDocument.h"
#include "notation/Score.h"

namespace syntra
{
class SheetRenderer final
{
public:
    SheetRenderer();
    ~SheetRenderer();

    juce::Result render (const Score& score, std::vector<SheetPage>& pages, std::vector<ScoreSymbol>* symbols = nullptr);
    juce::Result renderXml (const juce::String& xml, int numStaves, std::vector<SheetPage>& pages);
    juce::Path getSymbol (char32_t character);

private:
    struct Engraver;

    juce::Result prepare();

    std::unique_ptr<Engraver> engraver;
};

juce::Result renderSheet (Project& project, const SheetOptions& options, std::vector<SheetPage>& pages);
juce::Result exportSheetPdf (Project& project, const SheetOptions& options, const juce::File& file);
} // namespace syntra
