#include "ui/Icons.h"

#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr float kIconSize = 24.0f;

    void addLine (juce::Path& path, float x1, float y1, float x2, float y2)
    {
        path.startNewSubPath (x1, y1);
        path.lineTo (x2, y2);
    }

    juce::Path stroked (const juce::Path& source)
    {
        juce::Path result;
        juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (result, source);
        return result;
    }

    juce::Path createChannelRack()
    {
        juce::Path path;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 4; ++column)
            {
                path.addRoundedRectangle (3.0f + static_cast<float> (column) * 4.8f, 5.0f + static_cast<float> (row) * 5.2f, 3.6f, 3.8f,
                                          0.8f);
            }
        }

        return path;
    }

    juce::Path createPianoRoll()
    {
        juce::Path path;
        path.setUsingNonZeroWinding (false);
        path.addRoundedRectangle (3.0f, 5.0f, 18.0f, 14.0f, 1.5f);
        path.addRectangle (7.0f, 5.0f, 3.4f, 8.0f);
        path.addRectangle (13.6f, 5.0f, 3.4f, 8.0f);
        path.addRectangle (8.3f, 13.0f, 0.9f, 6.0f);
        path.addRectangle (14.9f, 13.0f, 0.9f, 6.0f);
        return path;
    }

    juce::Path createPlaylist()
    {
        juce::Path path;
        path.addRoundedRectangle (3.0f, 5.0f, 9.0f, 3.8f, 1.0f);
        path.addRoundedRectangle (8.0f, 10.1f, 13.0f, 3.8f, 1.0f);
        path.addRoundedRectangle (5.0f, 15.2f, 8.0f, 3.8f, 1.0f);
        return path;
    }

    juce::Path createMixer()
    {
        juce::Path path;
        for (int i = 0; i < 3; ++i)
        {
            const float x = 5.0f + static_cast<float> (i) * 7.0f;
            const float cap = i == 1 ? 13.0f : 7.0f;
            path.addRoundedRectangle (x - 0.8f, 4.0f, 1.6f, 16.0f, 0.8f);
            path.addRoundedRectangle (x - 2.6f, cap, 5.2f, 4.0f, 1.0f);
        }

        return path;
    }

    juce::Path createBrowser()
    {
        juce::Path path;
        path.startNewSubPath (3.0f, 6.0f);
        path.lineTo (9.5f, 6.0f);
        path.lineTo (11.5f, 8.5f);
        path.lineTo (21.0f, 8.5f);
        path.lineTo (21.0f, 19.0f);
        path.lineTo (3.0f, 19.0f);
        path.closeSubPath();
        return path;
    }

    juce::Path createMetronome()
    {
        juce::Path path;
        path.startNewSubPath (9.5f, 4.0f);
        path.lineTo (14.5f, 4.0f);
        path.lineTo (18.5f, 20.0f);
        path.lineTo (5.5f, 20.0f);
        path.closeSubPath();
        addLine (path, 12.0f, 16.0f, 18.5f, 6.5f);
        return stroked (path);
    }

    juce::Path createPencil()
    {
        juce::Path path;
        path.startNewSubPath (4.0f, 20.0f);
        path.lineTo (5.2f, 15.2f);
        path.lineTo (16.2f, 4.2f);
        path.lineTo (19.8f, 7.8f);
        path.lineTo (8.8f, 18.8f);
        path.closeSubPath();
        addLine (path, 13.4f, 7.0f, 17.0f, 10.6f);
        return stroked (path);
    }

    juce::Path createBrush()
    {
        juce::Path path;
        path.addQuadrilateral (18.2f, 3.0f, 21.0f, 5.8f, 13.4f, 14.6f, 9.6f, 10.8f);
        path.startNewSubPath (8.2f, 12.2f);
        path.lineTo (12.0f, 16.0f);
        path.cubicTo (12.4f, 20.4f, 7.0f, 21.2f, 2.8f, 20.4f);
        path.cubicTo (5.6f, 18.6f, 4.0f, 13.0f, 8.2f, 12.2f);
        path.closeSubPath();
        return path;
    }

    juce::Path createSelect()
    {
        juce::Path path;
        for (const float edge : {4.0f, 18.2f})
        {
            for (const float along : {4.0f, 10.2f, 16.4f})
            {
                path.addRectangle (along, edge, 3.6f, 1.8f);
                path.addRectangle (edge, along, 1.8f, 3.6f);
            }
        }
        return path;
    }

    juce::Path createSlice()
    {
        juce::Path path;
        path.addRoundedRectangle (2.5f, 8.0f, 7.5f, 8.0f, 1.5f);
        path.addRoundedRectangle (14.0f, 8.0f, 7.5f, 8.0f, 1.5f);
        path.addRectangle (11.1f, 3.0f, 1.8f, 18.0f);
        return path;
    }

    juce::Path createSlip()
    {
        juce::Path path;
        addLine (path, 3.0f, 5.0f, 3.0f, 19.0f);
        addLine (path, 21.0f, 5.0f, 21.0f, 19.0f);
        addLine (path, 6.8f, 12.0f, 17.2f, 12.0f);
        addLine (path, 9.6f, 9.0f, 6.8f, 12.0f);
        path.lineTo (9.6f, 15.0f);
        addLine (path, 14.4f, 9.0f, 17.2f, 12.0f);
        path.lineTo (14.4f, 15.0f);
        return stroked (path);
    }

    juce::Path createMute()
    {
        juce::Path crossed;
        addLine (crossed, 15.5f, 9.0f, 21.0f, 15.0f);
        addLine (crossed, 21.0f, 9.0f, 15.5f, 15.0f);
        juce::Path path = stroked (crossed);
        path.startNewSubPath (3.0f, 9.0f);
        path.lineTo (7.0f, 9.0f);
        path.lineTo (12.5f, 4.5f);
        path.lineTo (12.5f, 19.5f);
        path.lineTo (7.0f, 15.0f);
        path.lineTo (3.0f, 15.0f);
        path.closeSubPath();
        return path;
    }

    juce::Path createWand()
    {
        juce::Path stick;
        addLine (stick, 4.0f, 20.0f, 13.0f, 11.0f);
        juce::Path path = stroked (stick);
        path.addStar ({16.2f, 7.8f}, 4, 2.0f, 6.2f);
        path.addStar ({7.0f, 6.5f}, 4, 1.0f, 3.2f);
        path.addStar ({18.5f, 17.5f}, 4, 1.0f, 3.2f);
        return path;
    }

    juce::Path createToPiano()
    {
        juce::Path path;
        path.setUsingNonZeroWinding (false);
        path.addRoundedRectangle (2.5f, 4.0f, 6.5f, 16.0f, 1.0f);
        path.addRectangle (2.5f, 8.0f, 3.8f, 2.6f);
        path.addRectangle (2.5f, 13.4f, 3.8f, 2.6f);
        path.addTriangle (11.0f, 12.0f, 15.0f, 8.6f, 15.0f, 15.4f);
        path.addRectangle (15.0f, 10.8f, 6.5f, 2.4f);
        return path;
    }
} // namespace

juce::Path createIcon (Icon icon)
{
    juce::Path path;
    switch (icon)
    {
    case Icon::Play:
        path.addTriangle (7.0f, 4.5f, 20.0f, 12.0f, 7.0f, 19.5f);
        return path;
    case Icon::Pause:
        path.addRoundedRectangle (6.5f, 5.5f, 4.0f, 13.0f, 1.0f);
        path.addRoundedRectangle (13.5f, 5.5f, 4.0f, 13.0f, 1.0f);
        return path;
    case Icon::Stop:
        path.addRoundedRectangle (6.0f, 6.0f, 12.0f, 12.0f, 1.5f);
        return path;
    case Icon::Record:
        path.addEllipse (6.0f, 6.0f, 12.0f, 12.0f);
        return path;
    case Icon::Metronome:
        return createMetronome();
    case Icon::ChannelRack:
        return createChannelRack();
    case Icon::PianoRoll:
        return createPianoRoll();
    case Icon::Playlist:
        return createPlaylist();
    case Icon::Mixer:
        return createMixer();
    case Icon::Browser:
        return createBrowser();
    case Icon::Instrument:
        path.addCentredArc (12.0f, 12.5f, 8.0f, 8.0f, 0.0f, -2.4f, 2.4f, true);
        addLine (path, 12.0f, 12.5f, 15.5f, 7.5f);
        return stroked (path);
    case Icon::Plus:
        addLine (path, 12.0f, 5.5f, 12.0f, 18.5f);
        addLine (path, 5.5f, 12.0f, 18.5f, 12.0f);
        return stroked (path);
    case Icon::Close:
        addLine (path, 7.0f, 7.0f, 17.0f, 17.0f);
        addLine (path, 17.0f, 7.0f, 7.0f, 17.0f);
        return stroked (path);
    case Icon::Maximise:
        path.addRoundedRectangle (6.5f, 6.5f, 11.0f, 11.0f, 1.0f);
        return stroked (path);
    case Icon::Restore:
        path.addRoundedRectangle (5.5f, 9.0f, 9.5f, 9.5f, 1.0f);
        addLine (path, 9.0f, 5.5f, 18.5f, 5.5f);
        path.lineTo (18.5f, 15.0f);
        return stroked (path);
    case Icon::Previous:
        addLine (path, 14.5f, 6.0f, 9.0f, 12.0f);
        path.lineTo (14.5f, 18.0f);
        return stroked (path);
    case Icon::Next:
        addLine (path, 9.5f, 6.0f, 15.0f, 12.0f);
        path.lineTo (9.5f, 18.0f);
        return stroked (path);
    case Icon::Expand:
        path.addTriangle (5.0f, 9.0f, 19.0f, 9.0f, 12.0f, 17.0f);
        return path;
    case Icon::Slide:
        path.addTriangle (4.0f, 18.5f, 20.0f, 18.5f, 20.0f, 5.5f);
        return path;
    case Icon::Home:
        addLine (path, 3.5f, 12.0f, 12.0f, 4.5f);
        path.lineTo (20.5f, 12.0f);
        addLine (path, 6.0f, 10.5f, 6.0f, 19.5f);
        path.lineTo (18.0f, 19.5f);
        path.lineTo (18.0f, 10.5f);
        return stroked (path);
    case Icon::Folder:
        addLine (path, 3.5f, 18.5f, 3.5f, 5.5f);
        path.lineTo (9.5f, 5.5f);
        path.lineTo (11.5f, 8.0f);
        path.lineTo (20.5f, 8.0f);
        path.lineTo (20.5f, 18.5f);
        path.closeSubPath();
        return stroked (path);
    case Icon::Star:
        path.addStar ({12.0f, 12.5f}, 5, 4.4f, 10.0f);
        return path;
    case Icon::Note:
        path.addEllipse (5.0f, 15.0f, 6.0f, 4.6f);
        path.addEllipse (14.0f, 13.0f, 6.0f, 4.6f);
        path.addRectangle (9.6f, 5.8f, 1.4f, 11.5f);
        path.addRectangle (18.6f, 3.8f, 1.4f, 11.5f);
        path.addQuadrilateral (9.6f, 5.8f, 20.0f, 3.8f, 20.0f, 7.0f, 9.6f, 9.0f);
        return path;
    case Icon::Microphone:
        path.addCentredArc (12.0f, 11.0f, 6.5f, 6.5f, 0.0f, juce::MathConstants<float>::halfPi, juce::MathConstants<float>::pi * 1.5f,
                            true);
        addLine (path, 12.0f, 17.5f, 12.0f, 21.0f);
        addLine (path, 8.5f, 21.0f, 15.5f, 21.0f);
        path = stroked (path);
        path.addRoundedRectangle (8.5f, 2.0f, 7.0f, 12.5f, 3.5f);
        return path;
    case Icon::Transpose:
        path.addEllipse (2.5f, 15.0f, 7.0f, 5.2f);
        path.addRectangle (8.0f, 4.0f, 1.6f, 13.5f);
        path.addTriangle (14.0f, 9.5f, 22.0f, 9.5f, 18.0f, 4.0f);
        path.addTriangle (14.0f, 14.5f, 22.0f, 14.5f, 18.0f, 20.0f);
        path.addRectangle (17.1f, 9.0f, 1.8f, 6.0f);
        return path;
    case Icon::Pencil:
        return createPencil();
    case Icon::Brush:
        return createBrush();
    case Icon::Select:
        return createSelect();
    case Icon::Slice:
        return createSlice();
    case Icon::Slip:
        return createSlip();
    case Icon::Mute:
        return createMute();
    case Icon::Wand:
        return createWand();
    case Icon::ToPiano:
        return createToPiano();
    case Icon::Menu:
        for (const float y : {5.0f, 12.0f, 19.0f})
        {
            path.addEllipse (10.0f, y - 2.0f, 4.0f, 4.0f);
        }
        return path;
    }

    return path;
}

IconButton::IconButton (Icon i, const juce::String& tooltip) : Button (tooltip), icon (i), path (createIcon (i))
{
    setTooltip (tooltip);
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void IconButton::setIcon (Icon newIcon)
{
    if (std::exchange (icon, newIcon) == newIcon)
        return;

    path = createIcon (icon);
    repaint();
}

void IconButton::setActiveColour (ThemeColour colour) { activeColour = colour; }

void IconButton::setFramed (bool shouldBeFramed) { framed = shouldBeFramed; }

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const juce::Rectangle<float> area = getLocalBounds().toFloat().reduced (0.5f);
    const juce::Colour active = findColour (activeColour);
    if (framed || highlighted)
    {
        const juce::Colour base = findColour (themeControl).brighter (down ? 0.2f : (highlighted ? 0.1f : 0.0f));
        g.setColour (getToggleState() ? active.withAlpha (0.2f).overlaidWith (base.withAlpha (0.3f)) : base);
        g.fillRoundedRectangle (area, 4.0f);
    }

    const float size = juce::jmin (area.getWidth(), area.getHeight()) * (framed ? 0.66f : 0.8f);
    const juce::Rectangle<float> iconArea = juce::Rectangle<float> (size, size).withCentre (area.getCentre());
    g.setColour (getToggleState() ? active : findColour (themeText).withAlpha (isEnabled() ? 0.85f : 0.3f));
    g.fillPath (path, juce::AffineTransform::scale (size / kIconSize).translated (iconArea.getX(), iconArea.getY()));
}
} // namespace syntra
