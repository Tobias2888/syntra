#include "ui/CoverCard.h"

#include "ui/CoverImage.h"
#include "ui/NameText.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kMenuSize = 28;
    constexpr int kMenuMargin = 7;
    constexpr float kCorner = 8.0f;
    constexpr float kStripHeight = 7.0f;
    constexpr float kMarkSize = 11.0f;
    constexpr float kWheelSize = 44.0f;
    constexpr float kWheelThickness = 4.5f;
    constexpr juce::uint32 kWheelTurnMs = 1100;
    constexpr int kFramesPerSecond = 60;

    juce::Font getTitleFont() { return juce::FontOptions (14.0f, juce::Font::bold); }

    void invokeLater (const std::function<void()>& action)
    {
        if (action != nullptr)
        {
            juce::MessageManager::callAsync (action);
        }
    }

    void fillIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area)
    {
        g.fillPath (createIcon (icon), juce::AffineTransform::scale (area.getWidth() / 24.0f).translated (area.getX(), area.getY()));
    }
} // namespace

CoverCard::CoverCard (const juce::String& newId, const Look& newLook) : id (newId), look (newLook)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setLook (newLook);
}

void CoverCard::setLook (const Look& newLook)
{
    look = newLook;
    if (look.isLoading)
    {
        startTimerHz (kFramesPerSecond);
    }
    else
    {
        stopTimer();
    }
    repaint();
}

juce::StringArray CoverCard::getTitleLines() const
{
    const juce::Font font = getTitleFont();
    juce::StringArray lines;
    juce::String rest = look.title.trim();
    while (lines.size() < kMaxTitleLines - 1)
    {
        const int fitting = juce::jmax (1, countFittingCharacters (font, rest, static_cast<float> (getWidth())));
        if (fitting >= rest.length())
            break;

        const int space = rest.substring (0, fitting + 1).lastIndexOfChar (' ');
        const int end = space > 0 ? space : fitting;
        lines.add (rest.substring (0, end).trimEnd());
        rest = rest.substring (end).trimStart();
    }
    lines.add (rest);

    return lines;
}

juce::String CoverCard::getTooltip()
{
    const juce::String tooltip = SettableTooltipClient::getTooltip();
    if (tooltip.isNotEmpty())
        return createNameTooltip (tooltip);

    const juce::String lastLine = getTitleLines().strings.getLast();
    const bool isCut = countFittingCharacters (getTitleFont(), lastLine, static_cast<float> (getWidth())) < lastLine.length();
    return isCut ? createNameTooltip (look.title) : juce::String();
}

juce::Rectangle<int> CoverCard::getTitleArea() const
{
    return getLocalBounds().withTrimmedTop (kCoverSize + 4).withHeight (kTitleLineHeight * getTitleLines().size());
}

juce::Rectangle<float> CoverCard::getMenuArea() const
{
    return juce::Rectangle<int> (getWidth() - kMenuSize - kMenuMargin, kMenuMargin, kMenuSize, kMenuSize).toFloat();
}

void CoverCard::paint (juce::Graphics& g)
{
    const bool highlighted = isMouseOver();
    const juce::Rectangle<float> cover = getLocalBounds().withHeight (kCoverSize).toFloat().reduced (1.0f);
    g.setOpacity (dragging ? 0.5f : 1.0f);
    if (look.isAddTile)
    {
        g.setColour (findColour (themeControl).withAlpha (highlighted ? 0.9f : 0.5f));
        g.fillRoundedRectangle (cover, kCorner);
        g.setColour (findColour (highlighted ? themeAccent : themeTextDim));
        fillIcon (g, Icon::Plus, cover.withSizeKeepingCentre (54.0f, 54.0f));
    }
    else if (look.colour.has_value())
    {
        drawCover (g, cover, look.cover, *look.colour, kCorner);
    }
    else
    {
        drawCover (g, cover, look.cover, look.title, kCorner);
    }

    if (look.colour.has_value())
    {
        const juce::Graphics::ScopedSaveState state (g);
        juce::Path shape;
        shape.addRoundedRectangle (cover, kCorner);
        g.reduceClipRegion (shape);
        g.setColour (*look.colour);
        g.fillRect (cover.withTop (cover.getBottom() - kStripHeight));
    }
    if (look.isMissing)
    {
        g.setColour (findColour (themeBackground).withAlpha (0.75f));
        g.fillRoundedRectangle (cover, kCorner);
    }
    g.setColour (findColour (highlighted ? themeAccent : themeOutline));
    g.drawRoundedRectangle (cover, kCorner, highlighted ? 2.0f : 1.0f);

    juce::Rectangle<float> mark (cover.getX() + 8.0f, cover.getBottom() - kMarkSize - 8.0f, kMarkSize, kMarkSize);
    for (const juce::Colour colour : look.marks)
    {
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillEllipse (mark.expanded (1.5f));
        g.setColour (colour);
        g.fillEllipse (mark);
        mark.translate (kMarkSize + 5.0f, 0.0f);
    }
    if (look.isLoading)
    {
        paintLoading (g, cover);
    }
    else if (onMenu != nullptr)
    {
        paintMenuButton (g);
    }

    juce::Rectangle<int> text = getLocalBounds().withTrimmedTop (kCoverSize + 4);
    g.setColour (findColour (look.isMissing || look.isAddTile ? themeTextDim : themeText));
    g.setFont (getTitleFont());
    for (const juce::String& line : getTitleLines())
    {
        g.drawText (line, text.removeFromTop (kTitleLineHeight), juce::Justification::centred);
    }
    g.setColour (findColour (look.isMissing ? themeWarning : themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (look.subtitle, text.removeFromTop (kSubtitleHeight), juce::Justification::centred);
}

void CoverCard::paintLoading (juce::Graphics& g, juce::Rectangle<float> cover) const
{
    g.setColour (findColour (themeBackground).withAlpha (0.7f));
    g.fillRoundedRectangle (cover, kCorner);

    const float turn = static_cast<float> (juce::Time::getMillisecondCounter() % kWheelTurnMs) / static_cast<float> (kWheelTurnMs);
    const float start = turn * juce::MathConstants<float>::twoPi;
    const float radius = kWheelSize * 0.5f;
    const juce::PathStrokeType stroke (kWheelThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path ring;
    ring.addCentredArc (cover.getCentreX(), cover.getCentreY(), radius, radius, 0.0f, 0.0f, juce::MathConstants<float>::twoPi, true);
    g.setColour (findColour (themeText).withAlpha (0.2f));
    g.strokePath (ring, stroke);
    juce::Path wheel;
    wheel.addCentredArc (cover.getCentreX(), cover.getCentreY(), radius, radius, 0.0f, start, start + juce::MathConstants<float>::halfPi,
                         true);
    g.setColour (findColour (themeAccent));
    g.strokePath (wheel, stroke);
}

void CoverCard::paintMenuButton (juce::Graphics& g) const
{
    const juce::Rectangle<float> area = getMenuArea();
    const bool isOverButton = isMouseOver() && area.contains (getMouseXYRelative().toFloat());
    g.setColour (juce::Colours::black.withAlpha (isOverButton ? 0.85f : 0.55f));
    g.fillEllipse (area);
    g.setColour (isOverButton ? findColour (themeAccent) : juce::Colours::white);
    fillIcon (g, Icon::Menu, area.reduced (5.0f));
}

void CoverCard::mouseDrag (const juce::MouseEvent& event)
{
    if (onDrag == nullptr || !event.mods.isLeftButtonDown() || !event.mouseWasDraggedSinceMouseDown())
        return;

    dragging = true;
    repaint();
    onDrag (event);
}

void CoverCard::mouseUp (const juce::MouseEvent& event)
{
    if (std::exchange (dragging, false))
    {
        repaint();
        juce::NullCheckedInvocation::invoke (onDrop);
        return;
    }
    if (!getLocalBounds().contains (event.getPosition()) || event.mouseWasDraggedSinceMouseDown())
        return;
    if (event.mods.isPopupMenu())
    {
        invokeLater (onMenu);
        return;
    }
    if (event.mods.isLeftButtonDown())
    {
        invokeLater (onMenu != nullptr && getMenuArea().contains (event.position) ? onMenu : onOpen);
    }
}
} // namespace syntra
