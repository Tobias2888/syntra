#include "ui/SongTabs.h"

#include "ui/CoverImage.h"
#include "ui/Cursors.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kHomeWidth = 38;
    constexpr int kNewWidth = 34;
    constexpr int kWidestTab = 190;
    constexpr int kCloseSize = 16;
    constexpr int kCoverSize = 18;
    constexpr int kNarrowTab = 70;
} // namespace

SongTabs::SongTabs() : homeButton (Icon::Home, TRANS ("Start page")), newButton (Icon::Plus, TRANS ("New song in a new tab") + " (Ctrl+N)")
{
    homeButton.setFramed (false);
    newButton.setFramed (false);
    homeButton.onClick = [this] { juce::NullCheckedInvocation::invoke (onHome); };
    newButton.onClick = [this] { juce::NullCheckedInvocation::invoke (onNew); };
    addAndMakeVisible (homeButton);
    addAndMakeVisible (newButton);
}

void SongTabs::setItems (std::vector<Item> newItems, std::optional<int> activeIndex)
{
    items = std::move (newItems);
    active = activeIndex;
    hovered.reset();
    if (pressed.has_value() && *pressed >= static_cast<int> (items.size()))
    {
        pressed.reset();
        dragging = false;
    }
    homeButton.setToggleState (!active.has_value(), juce::dontSendNotification);
    resized();
    repaint();
}

int SongTabs::getTabWidth() const
{
    const int available = getWidth() - kHomeWidth - kNewWidth;
    return juce::jmin (kWidestTab, available / juce::jmax (1, static_cast<int> (items.size())));
}

juce::Rectangle<int> SongTabs::getTabArea (int index) const
{
    const int width = getTabWidth();
    return {kHomeWidth + index * width, 0, width, getHeight()};
}

juce::Rectangle<int> SongTabs::getCloseArea (int index) const { return placeClose (index, getTabArea (index)); }

juce::Rectangle<int> SongTabs::placeClose (int index, juce::Rectangle<int> area) const
{
    if (area.getWidth() < kNarrowTab && index != active)
        return {};

    return area.removeFromRight (kCloseSize + 8).withSizeKeepingCentre (kCloseSize, kCloseSize);
}

std::optional<int> SongTabs::findTab (juce::Point<int> position) const
{
    for (int i = 0; i < static_cast<int> (items.size()); ++i)
    {
        if (getTabArea (i).contains (position))
            return i;
    }

    return std::nullopt;
}

juce::String SongTabs::getTooltip()
{
    if (!hovered.has_value() || dragging)
        return {};

    const Item& item = items[static_cast<size_t> (*hovered)];
    if (closeHovered)
        return TRANS ("Close song") + " (Ctrl+W)";

    return item.unsaved ? item.name + " (" + TRANS ("not saved") + ")" : item.name;
}

void SongTabs::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themeBackground));
    for (int i = 0; i < static_cast<int> (items.size()); ++i)
    {
        if (!dragging || i != pressed)
        {
            paintTab (g, i, getTabArea (i));
        }
    }
    if (dragging && pressed.has_value())
    {
        paintTab (g, *pressed, getTabArea (*pressed).withX (draggedX));
    }

    g.setColour (findColour (themeOutline));
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
}

void SongTabs::paintTab (juce::Graphics& g, int i, juce::Rectangle<int> area) const
{
    const Item& item = items[static_cast<size_t> (i)];
    const bool isActive = i == active;
    g.setColour (findColour (isActive ? themePanelHeader : themePanel).withAlpha (isActive || i == hovered ? 1.0f : 0.5f));
    g.fillRect (area.reduced (1, 0).withTrimmedTop (3));
    if (isActive)
    {
        g.setColour (findColour (themeAccent));
        g.fillRect (area.reduced (1, 0).withTrimmedTop (3).withHeight (2));
    }

    const juce::Rectangle<int> close = placeClose (i, area);
    if (!close.isEmpty() && (isActive || i == hovered))
    {
        const bool highlighted = i == hovered && closeHovered;
        if (highlighted)
        {
            g.setColour (findColour (themeControl));
            g.fillRoundedRectangle (close.toFloat(), 3.0f);
        }
        g.setColour (findColour (highlighted ? themeText : themeTextDim));
        const juce::Rectangle<float> icon = close.toFloat().reduced (2.0f);
        g.fillPath (createIcon (Icon::Close), juce::AffineTransform::scale (icon.getWidth() / 24.0f).translated (icon.getX(), icon.getY()));
    }

    area = area.withTrimmedLeft (10).withTrimmedTop (3).withRight (close.isEmpty() ? area.getRight() - 4 : close.getX() - 2);
    if (item.cover.isValid() && area.getWidth() > kCoverSize * 2)
    {
        drawCover (g, area.removeFromLeft (kCoverSize).withSizeKeepingCentre (kCoverSize, kCoverSize).toFloat(), item.cover, item.name,
                   3.0f);
        area.removeFromLeft (6);
    }
    g.setColour (findColour (isActive ? themeText : themeTextDim));
    g.setFont (juce::FontOptions (13.0f, isActive ? juce::Font::bold : juce::Font::plain));
    const int starWidth = item.unsaved ? 12 : 0;
    const int textWidth =
        juce::jmin (area.getWidth() - starWidth, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), item.name) + 2);
    g.drawText (item.name, area.withWidth (juce::jmax (0, textWidth)), juce::Justification::centredLeft);
    if (item.unsaved)
    {
        g.setColour (findColour (themeAccent));
        g.drawText ("*", area.withTrimmedLeft (textWidth).withWidth (starWidth), juce::Justification::centred);
    }
}

void SongTabs::resized()
{
    homeButton.setBounds (juce::Rectangle<int> (0, 3, kHomeWidth, getHeight() - 3).reduced (6, 2));
    newButton.setBounds (
        juce::Rectangle<int> (getTabArea (static_cast<int> (items.size())).getX(), 3, kNewWidth, getHeight() - 3).reduced (5));
}

void SongTabs::setHovered (std::optional<int> index, bool overClose)
{
    if (hovered == index && closeHovered == overClose)
        return;

    hovered = index;
    closeHovered = overClose;
    repaint();
}

void SongTabs::mouseMove (const juce::MouseEvent& event)
{
    const std::optional<int> index = findTab (event.getPosition());
    setHovered (index, index.has_value() && getCloseArea (*index).contains (event.getPosition()));
}

void SongTabs::mouseExit (const juce::MouseEvent&) { setHovered (std::nullopt, false); }

void SongTabs::mouseDown (const juce::MouseEvent& event)
{
    pressed = findTab (event.getPosition());
    if (!pressed.has_value())
        return;

    grabOffset = event.x - getTabArea (*pressed).getX();
    closePressed = event.mods.isMiddleButtonDown() || getCloseArea (*pressed).contains (event.getPosition());
    if (!closePressed && event.mods.isLeftButtonDown())
    {
        juce::NullCheckedInvocation::invoke (onSelect, *pressed);
    }
}

void SongTabs::mouseDrag (const juce::MouseEvent& event)
{
    if (!pressed.has_value() || closePressed || !event.mods.isLeftButtonDown() || !event.mouseWasDraggedSinceMouseDown())
        return;

    if (!std::exchange (dragging, true))
    {
        setMouseCursor (getClosedHandCursor());
    }

    const int width = getTabWidth();
    const int last = static_cast<int> (items.size()) - 1;
    draggedX = juce::jlimit (getTabArea (0).getX(), getTabArea (last).getX(), event.x - grabOffset);
    const int target = juce::jlimit (0, last, (draggedX - kHomeWidth + width / 2) / juce::jmax (1, width));
    if (target != *pressed)
    {
        moveTab (*pressed, target);
    }
    repaint();
}

void SongTabs::moveTab (int from, int to)
{
    pressed = to;
    juce::NullCheckedInvocation::invoke (onMove, from, to);
}

void SongTabs::mouseUp (const juce::MouseEvent& event)
{
    if (std::exchange (dragging, false))
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }

    const std::optional<int> index = std::exchange (pressed, std::nullopt);
    if (!index.has_value() || !std::exchange (closePressed, false) || findTab (event.getPosition()) != index)
        return;

    juce::NullCheckedInvocation::invoke (onClose, *index);
}
} // namespace syntra
