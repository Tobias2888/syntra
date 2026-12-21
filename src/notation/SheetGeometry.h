#pragma once

#include "notation/PdfDocument.h"
#include "notation/WrittenScore.h"

#include <map>

namespace syntra
{
struct SheetPlace
{
    int page = 0;
    juce::Point<float> position;
};

struct SheetSpot
{
    int page = 0;
    int part = 0;
    int staff = 0;
    juce::int64 tick = 0;
    int line = 0;
    float x = 0.0f;
    float y = 0.0f;
    float spacing = 1.0f;
};

struct SheetCursor
{
    int page = 0;
    float x = 0.0f;
    juce::Range<float> y;
};

class SheetGeometry final
{
public:
    void update (const WrittenScore& score, const std::vector<SheetPage>& pages, std::vector<ScoreSymbol> newSymbols);

    const std::vector<ScoreSymbol>& getSymbols() const { return symbols; }
    std::optional<size_t> findSymbol (const SheetPlace& place) const;
    std::vector<size_t> findSymbols (int page, juce::Rectangle<float> area) const;
    std::optional<SheetSpot> findSpot (const SheetPlace& place, juce::int64 step) const;
    std::optional<SheetCursor> findCursor (juce::int64 tick, std::optional<std::pair<int, int>> staff = std::nullopt) const;
    std::optional<juce::Rectangle<float>> getBounds (size_t symbol) const;
    std::optional<int> getPage (size_t symbol) const;
    std::optional<size_t> findElementSymbol (int page, int element) const;
    float getNoteSpacing() const { return spacing; }

    static int getTopDiatonic (const juce::String& clef);
    juce::String getClef (int part, int staff) const;

private:
    struct Placed
    {
        int page = 0;
        juce::Rectangle<float> bounds;
        juce::Rectangle<float> head;
    };

    struct StaffArea
    {
        int page = 0;
        int part = 0;
        int staff = 0;
        SheetStaff lines;
    };

    float getX (const StaffArea& area, juce::int64 tick) const;
    juce::int64 getTick (const StaffArea& area, float x, juce::int64 step) const;

    std::vector<ScoreSymbol> symbols;
    std::map<size_t, Placed> placed;
    std::vector<std::map<int, size_t>> elementSymbols;
    std::vector<StaffArea> areas;
    std::vector<std::map<juce::int64, float>> anchors;
    std::vector<std::vector<juce::String>> clefs;
    juce::int64 measureTicks = kPpq * 4;
    float spacing = 5.0f;
};
} // namespace syntra
