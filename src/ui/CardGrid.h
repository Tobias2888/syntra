#pragma once

#include "ui/Controls.h"
#include "ui/CoverCard.h"

#include <memory>
#include <optional>
#include <vector>

namespace syntra
{
class CardGrid final : public juce::Component
{
public:
    static constexpr int kMargin = 28;

    CardGrid();

    std::function<void (int from, int to)> onMove;

    void setCards (std::vector<std::unique_ptr<CoverCard>> newCards, int numMovable);
    const std::vector<std::unique_ptr<CoverCard>>& getCards() const { return cards; }
    CoverCard* findCard (const juce::String& id) const;
    void renameCard (CoverCard& card, std::function<void (const juce::String&)> onRename);
    void finishRenaming() { nameEditor.close(); }
    bool isBusy() const { return dragged.has_value() || nameEditor.isVisible(); }
    void layout (int width);

    void paintOverChildren (juce::Graphics& g) override;

private:
    void dragTo (int index, const juce::MouseEvent& event);
    void drop();
    int findInsertion (juce::Point<int> position) const;

    std::vector<std::unique_ptr<CoverCard>> cards;
    NameEditor nameEditor;
    int movable = 0;
    int columns = 1;
    std::optional<int> dragged;
    std::optional<int> insertion;
};
} // namespace syntra
