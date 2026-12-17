#include "ui/CardGrid.h"

#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kGap = 22;
    constexpr int kColumnWidth = CoverCard::kCoverSize + kGap;
    constexpr int kRowHeight = CoverCard::kHeight + 12;
    constexpr int kTop = 10;
} // namespace

CardGrid::CardGrid()
{
    nameEditor.setJustification (juce::Justification::centredLeft);
    addChildComponent (nameEditor);
}

void CardGrid::setCards (std::vector<std::unique_ptr<CoverCard>> newCards, int numMovable)
{
    dragged.reset();
    insertion.reset();
    cards = std::move (newCards);
    movable = numMovable;
    for (int i = 0; i < static_cast<int> (cards.size()); ++i)
    {
        CoverCard& card = *cards[static_cast<size_t> (i)];
        if (i < movable)
        {
            card.onDrag = [this, i] (const juce::MouseEvent& event) { dragTo (i, event); };
            card.onDrop = [this] { drop(); };
        }
        addAndMakeVisible (card);
    }
}

CoverCard* CardGrid::findCard (const juce::String& id) const
{
    for (const std::unique_ptr<CoverCard>& card : cards)
    {
        if (card->getId() == id)
            return card.get();
    }

    return nullptr;
}

void CardGrid::renameCard (CoverCard& card, std::function<void (const juce::String&)> onRename)
{
    nameEditor.open (getLocalArea (&card, card.getTitleArea()).expanded (0, 2), card.getLook().title, std::move (onRename));
}

void CardGrid::layout (int width)
{
    columns = juce::jmax (1, (width - kMargin * 2 + kGap) / kColumnWidth);
    const int count = static_cast<int> (cards.size());
    for (int i = 0; i < count; ++i)
    {
        cards[static_cast<size_t> (i)]->setBounds (kMargin + i % columns * kColumnWidth, kTop + i / columns * kRowHeight,
                                                   CoverCard::kCoverSize, CoverCard::kHeight);
    }
    setSize (juce::jmax (1, width), kTop + (count + columns - 1) / columns * kRowHeight);
}

int CardGrid::findInsertion (juce::Point<int> position) const
{
    const int row = juce::jlimit (0, (movable - 1) / columns, (position.y - kTop) / kRowHeight);
    const int column = juce::jlimit (0, columns, (position.x - kMargin + kGap / 2 + kColumnWidth / 2) / kColumnWidth);
    return juce::jmin (movable, row * columns + column);
}

void CardGrid::dragTo (int index, const juce::MouseEvent& event)
{
    const juce::MouseEvent local = event.getEventRelativeTo (this);
    juce::Viewport* viewport = findParentComponentOfClass<juce::Viewport>();
    if (viewport != nullptr)
    {
        const juce::Point<int> position = event.getEventRelativeTo (viewport).getPosition();
        viewport->autoScroll (position.x, position.y, 40, 12);
    }

    const int target = findInsertion (local.getPosition());
    dragged = index;
    insertion = target == index || target == index + 1 ? std::nullopt : std::optional<int> (target);
    repaint();
}

void CardGrid::drop()
{
    const std::optional<int> from = std::exchange (dragged, std::nullopt);
    const std::optional<int> target = std::exchange (insertion, std::nullopt);
    repaint();
    if (!from.has_value() || !target.has_value())
        return;

    juce::NullCheckedInvocation::invoke (onMove, *from, *target > *from ? *target - 1 : *target);
}

void CardGrid::paintOverChildren (juce::Graphics& g)
{
    if (!insertion.has_value())
        return;

    const bool isRowEnd = *insertion == movable;
    const juce::Rectangle<int> card = cards[static_cast<size_t> (isRowEnd ? *insertion - 1 : *insertion)]->getBounds();
    const int x = isRowEnd ? card.getRight() + kGap / 2 : card.getX() - kGap / 2;
    const juce::Rectangle<float> line = juce::Rectangle<int> (x - 1, card.getY(), 3, CoverCard::kCoverSize).toFloat();
    g.setColour (findColour (themeAccent));
    g.fillRoundedRectangle (line, 1.5f);
}
} // namespace syntra
