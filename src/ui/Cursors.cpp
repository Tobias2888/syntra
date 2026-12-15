#include "ui/Cursors.h"

#if JUCE_LINUX
    #include <X11/Xcursor/Xcursor.h>
#endif

namespace syntra
{
namespace
{
    constexpr int kDrawnSize = 24;

    juce::MouseCursor drawHand (bool closed)
    {
        juce::Path hand;
        const float fingerTop = closed ? 9.0f : 3.0f;
        const std::array<float, 4> offsets{2.0f, 0.5f, 0.0f, 2.0f};
        for (size_t i = 0; i < offsets.size(); ++i)
        {
            const float top = fingerTop + offsets[i] * (closed ? 0.4f : 1.0f);
            hand.addRoundedRectangle (6.5f + static_cast<float> (i) * 3.5f, top, 3.5f, 17.0f - top, 1.7f);
        }
        hand.addRoundedRectangle (6.5f, 12.0f, 14.0f, 9.5f, 4.0f);

        juce::Path thumb;
        thumb.addRoundedRectangle (-1.8f, -4.5f, 3.6f, 9.0f, 1.8f);
        const float angle = closed ? -0.3f : -0.75f;
        hand.addPath (thumb, juce::AffineTransform::rotation (angle).translated (closed ? 6.8f : 5.4f, 14.5f));

        const juce::Image image (juce::Image::ARGB, kDrawnSize, kDrawnSize, true, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.setColour (juce::Colours::black);
        g.strokePath (hand, juce::PathStrokeType (2.0f));
        g.setColour (juce::Colours::white);
        g.fillPath (hand);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        for (int i = 1; i < 4; ++i)
        {
            g.drawVerticalLine (6 + juce::roundToInt (static_cast<float> (i) * 3.5f), closed ? 11.0f : 6.0f, 14.0f);
        }

        return {image, 12, 12};
    }

#if JUCE_LINUX
    std::optional<juce::MouseCursor> loadThemeCursor (Display* display, std::initializer_list<const char*> names)
    {
        for (const char* name : names)
        {
            XcursorImage* source = XcursorLibraryLoadImage (name, XcursorGetTheme (display), XcursorGetDefaultSize (display));
            if (source == nullptr)
                continue;

            const int width = static_cast<int> (source->width);
            const int height = static_cast<int> (source->height);
            juce::Image image (juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
            {
                juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < height; ++y)
                {
                    for (int x = 0; x < width; ++x)
                    {
                        const XcursorPixel pixel = source->pixels[y * width + x];
                        const juce::PixelARGB premultiplied (static_cast<juce::uint8> (pixel >> 24), static_cast<juce::uint8> (pixel >> 16),
                                                             static_cast<juce::uint8> (pixel >> 8), static_cast<juce::uint8> (pixel));
                        pixels.setPixelColour (x, y, juce::Colour (premultiplied));
                    }
                }
            }

            const juce::MouseCursor cursor (image, static_cast<int> (source->xhot), static_cast<int> (source->yhot));
            XcursorImageDestroy (source);
            return cursor;
        }

        return std::nullopt;
    }
#endif

    class HandCursors final : private juce::DeletedAtShutdown
    {
    public:
        HandCursors() : open (drawHand (false)), closed (drawHand (true))
        {
#if JUCE_LINUX
            Display* display = XOpenDisplay (nullptr);
            if (display == nullptr)
                return;

            open = loadThemeCursor (display, {"grab", "openhand", "hand1"}).value_or (open);
            closed = loadThemeCursor (display, {"grabbing", "closedhand", "fleur"}).value_or (closed);
            XCloseDisplay (display);
#endif
        }

        ~HandCursors() override { clearSingletonInstance(); }

        juce::MouseCursor open;
        juce::MouseCursor closed;

        JUCE_DECLARE_SINGLETON_INLINE (HandCursors, false)
    };
} // namespace

juce::MouseCursor getOpenHandCursor() { return HandCursors::getInstance()->open; }

juce::MouseCursor getClosedHandCursor() { return HandCursors::getInstance()->closed; }
} // namespace syntra
