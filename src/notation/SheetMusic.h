#pragma once

#include "notation/PdfDocument.h"
#include "notation/Score.h"

namespace syntra
{
juce::Result renderSheet (Project& project, const SheetOptions& options, std::vector<SheetPage>& pages);
juce::Result exportSheetPdf (Project& project, const SheetOptions& options, const juce::File& file);
} // namespace syntra
