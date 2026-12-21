#include "notation/SheetMusic.h"

#include "SyntraNotationFonts.h"
#include "SyntraResources.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include "devicecontext.h"
#include "glyph.h"
#include "object.h"
#include "resources.h"
#include "staff.h"
#include "toolkit.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <map>
#include <memory>

namespace syntra
{
namespace
{
    constexpr int kPageWidth = 2100;
    constexpr int kPageHeight = 2970;
    constexpr float kPointsPerUnit = 72.0f / 254.0f;
    constexpr int kFullSizeStaves = 7;
    constexpr int kSmallestScale = 30;
    constexpr float kTextScale = 0.82f;
    constexpr float kLineTolerance = 0.2f;

    juce::String toString (const std::string& text) { return juce::String::fromUTF8 (text.c_str(), static_cast<int> (text.size())); }

    class SheetContext final : public vrv::DeviceContext
    {
    public:
        SheetContext (SheetPage& target, int& measureCounter)
            : page (target)
            , shapes (target.shapes)
            , measure (measureCounter)
            , regular (juce::Typeface::createSystemTypefaceFor (syntraResources::InterRegular_ttf, syntraResources::InterRegular_ttfSize))
            , bold (juce::Typeface::createSystemTypefaceFor (syntraResources::InterSemiBold_ttf, syntraResources::InterSemiBold_ttfSize))
        {
        }

        void SetBackground (int, int) override {}
        void SetBackgroundImage (void*, double) override {}
        void SetBackgroundMode (int) override {}
        void SetTextForeground (int) override {}
        void SetTextBackground (int) override {}
        void SetLogicalOrigin (int x, int y) override { origin = {static_cast<float> (-x), static_cast<float> (-y)}; }
        vrv::Point GetLogicalOrigin() override { return {juce::roundToInt (-origin.x), juce::roundToInt (-origin.y)}; }

        void DrawQuadBezierPath (vrv::Point points[3]) override
        {
            juce::Path path;
            path.startNewSubPath (toPoint (points[0]));
            path.quadraticTo (toPoint (points[1]), toPoint (points[2]));
            stroke (path, true);
        }

        void DrawCubicBezierPath (vrv::Point points[4]) override
        {
            juce::Path path;
            path.startNewSubPath (toPoint (points[0]));
            path.cubicTo (toPoint (points[1]), toPoint (points[2]), toPoint (points[3]));
            stroke (path, true);
        }

        void DrawCubicBezierPathFilled (vrv::Point upper[4], vrv::Point lower[4]) override
        {
            juce::Path path;
            path.startNewSubPath (toPoint (upper[0]));
            path.cubicTo (toPoint (upper[1]), toPoint (upper[2]), toPoint (upper[3]));
            path.cubicTo (toPoint (lower[2]), toPoint (lower[1]), toPoint (lower[0]));
            path.closeSubPath();
            fill (path);
            stroke (path, true);
        }

        void DrawBentParallelogramFilled (vrv::Point side[4], int height) override
        {
            const juce::Point<float> offset (0.0f, static_cast<float> (height));
            juce::Path path;
            path.startNewSubPath (toPoint (side[0]));
            path.cubicTo (toPoint (side[1]), toPoint (side[2]), toPoint (side[3]));
            path.lineTo (toPoint (side[3]) + offset);
            path.cubicTo (toPoint (side[2]) + offset, toPoint (side[1]) + offset, toPoint (side[0]) + offset);
            path.closeSubPath();
            fill (path);
            stroke (path, true);
        }

        void DrawCircle (int x, int y, int radius) override { DrawEllipse (x - radius, y - radius, 2 * radius, 2 * radius); }

        void DrawEllipse (int x, int y, int width, int height) override
        {
            juce::Path path;
            path.addEllipse (juce::Rectangle<int> (x, y, width, height).toFloat());
            draw (path);
        }

        void DrawEllipticArc (int x, int y, int width, int height, double start, double end) override
        {
            const auto toAngle = [] (double degrees) { return juce::degreesToRadians (static_cast<float> (90.0 - degrees)); };
            juce::Path path;
            path.addArc (static_cast<float> (x), static_cast<float> (y), static_cast<float> (width), static_cast<float> (height),
                         toAngle (start), toAngle (end), true);
            stroke (path, false);
        }

        void DrawLine (int x1, int y1, int x2, int y2) override
        {
            juce::Path path;
            path.startNewSubPath (toPoint ({x1, y1}));
            path.lineTo (toPoint ({x2, y2}));
            stroke (path, hasRoundCaps());
            if (!graphics.empty() && graphics.back().isStaff && y1 == y2)
            {
                addStaffLine ({x1, y1}, {x2, y2});
            }
        }

        void DrawPolyline (int count, vrv::Point points[], bool isClosed) override
        {
            stroke (createPolygon (count, points, isClosed), hasRoundCaps());
        }
        void DrawPolygon (int count, vrv::Point points[]) override { draw (createPolygon (count, points, true)); }
        void DrawRectangle (int x, int y, int width, int height) override { DrawRoundedRectangle (x, y, width, height, 0); }

        void DrawRoundedRectangle (int x, int y, int width, int height, int radius) override
        {
            const juce::Rectangle<int> area (juce::Point<int> (x, y), juce::Point<int> (x + width, y + height));
            juce::Path path;
            path.addRoundedRectangle (area.toFloat(), static_cast<float> (radius));
            draw (path);
        }

        void DrawMusicText (const std::u32string& text, int x, int y, bool) override
        {
            const vrv::FontInfo& font = *m_fontStack.top();
            for (const char32_t character : text)
            {
                const vrv::Glyph* glyph = GetResources()->GetGlyph (character);
                if (glyph == nullptr)
                    continue;

                const float scale =
                    static_cast<float> (font.GetPointSize()) * DEFINITION_FACTOR / static_cast<float> (glyph->GetUnitsPerEm());
                const juce::AffineTransform position = juce::AffineTransform::scale (scale * font.GetWidthToHeightRatio(), scale)
                                                           .translated (static_cast<float> (x), static_cast<float> (y));
                fill (getGlyphPath (*glyph), position);
                x += getAdvance (*glyph) * font.GetPointSize() / glyph->GetUnitsPerEm();
            }
        }

        void StartText (int x, int y, vrv::data_HORIZONTALALIGNMENT alignment) override
        {
            finishLine();
            textPosition = {static_cast<float> (x), static_cast<float> (y)};
            textAlignment = alignment;
        }

        void EndText() override { finishLine(); }

        void MoveTextTo (int x, int y, vrv::data_HORIZONTALALIGNMENT alignment) override
        {
            finishLine();
            textPosition = {static_cast<float> (x), static_cast<float> (y)};
            textAlignment = alignment != vrv::HORIZONTALALIGNMENT_NONE ? alignment : textAlignment;
        }

        void MoveTextVerticallyTo (int y) override { textPosition.y = static_cast<float> (y); }

        void DrawText (const std::string& text, const std::u32string& characters, int x, int y, int width, int) override
        {
            if (x != VRV_UNSET && y != VRV_UNSET && x != 0 && y != 0 && (width == 0 || width == VRV_UNSET))
            {
                finishLine();
                textPosition = {static_cast<float> (x), static_cast<float> (y)};
            }

            const vrv::FontInfo& font = *m_fontStack.top();
            if (font.GetSmuflFont() != vrv::SMUFL_NONE)
            {
                addMusicSymbols (characters, font);
                return;
            }

            const bool isBold = boldDepth > 0 || font.GetWeight() == vrv::FONTWEIGHT_bold;
            const bool isItalic = italicDepth > 0 || font.GetStyle() == vrv::FONTSTYLE_italic;
            const juce::Font shown = juce::Font (juce::FontOptions (isBold ? bold : regular))
                                         .withPointHeight (static_cast<float> (font.GetPointSize()) * kTextScale);
            juce::GlyphArrangement glyphs;
            glyphs.addLineOfText (shown, toString (text), 0.0f, 0.0f);
            juce::Path path;
            glyphs.createPath (path);
            if (isItalic)
            {
                path.applyTransform (juce::AffineTransform::shear (-0.2f, 0.0f));
            }
            addToLine (path, juce::GlyphArrangement::getStringWidth (shown, toString (text)));
        }

        void DrawRotatedText (const std::string&, int, int, double) override {}
        void DrawSpline (int, vrv::Point[]) override {}
        void DrawGraphicUri (int, int, int, int, const std::string&) override {}
        void DrawSvgShape (int, int, int, int, double, pugi::xml_node) override {}
        void DrawBackgroundImage (int, int) override {}

        void StartGraphic (vrv::Object* object, const std::string&, const std::string&, vrv::GraphicID, bool) override
        {
            if (isOneOf (object, {vrv::MEASURE}))
            {
                ++measure;
            }
            if (isOneOf (object, {vrv::STAFF}))
            {
                page.staves.push_back ({measure, vrv_cast<vrv::Staff*> (object)->GetN() - 1, {}, 0.0f, {}});
            }
            int element = graphics.empty() ? -1 : graphics.back().element;
            if (isOneOf (object, {vrv::NOTE, vrv::REST, vrv::MREST}))
            {
                element = static_cast<int> (page.elements.size());
                page.elements.push_back ({toString (object->GetID()), {}, {}});
            }
            pushGraphic (object, element);
            boldDepth += graphics.back().isBold ? 1 : 0;
            italicDepth += graphics.back().isItalic ? 1 : 0;
        }

        void EndGraphic (vrv::Object*, vrv::View*) override
        {
            if (graphics.empty())
                return;

            transform = graphics.back().transform;
            boldDepth -= graphics.back().isBold ? 1 : 0;
            italicDepth -= graphics.back().isItalic ? 1 : 0;
            graphics.pop_back();
        }

        void StartCustomGraphic (const std::string& name, std::string, std::string) override
        {
            pushGraphic (nullptr, graphics.empty() ? -1 : graphics.back().element);
            graphics.back().isHead = name == "notehead";
        }

        void EndCustomGraphic() override { EndGraphic (nullptr, nullptr); }

        void ResumeGraphic (vrv::Object* object, std::string) override
        {
            pushGraphic (object, -1);
            boldDepth += graphics.back().isBold ? 1 : 0;
            italicDepth += graphics.back().isItalic ? 1 : 0;
        }
        void EndResumedGraphic (vrv::Object* object, vrv::View* view) override { EndGraphic (object, view); }

        void RotateGraphic (const vrv::Point& centre, double angle) override
        {
            transform = juce::AffineTransform::rotation (juce::degreesToRadians (static_cast<float> (angle)), static_cast<float> (centre.x),
                                                         static_cast<float> (centre.y))
                            .followedBy (transform);
        }

        void StartPage() override {}
        void EndPage() override {}

    private:
        struct Graphic
        {
            juce::AffineTransform transform;
            bool isBold;
            bool isItalic;
            int element = -1;
            bool isStaff = false;
            bool isSignature = false;
            bool isHead = false;
        };

        void pushGraphic (const vrv::Object* object, int element)
        {
            const bool isSignature = isOneOf (object, {vrv::CLEF, vrv::KEYSIG, vrv::METERSIG});
            graphics.push_back ({transform, isOneOf (object, {vrv::TEMPO, vrv::REH, vrv::ENDING}),
                                 isOneOf (object, {vrv::MNUM, vrv::DIR, vrv::DYNAM}), element, isOneOf (object, {vrv::STAFF}),
                                 isSignature || (!graphics.empty() && graphics.back().isSignature)});
        }

        void addStaffLine (const vrv::Point& from, const vrv::Point& to)
        {
            const juce::Point<float> start = toPoint (from).transformedBy (getTransform());
            const juce::Point<float> end = toPoint (to).transformedBy (getTransform());
            SheetStaff& staff = page.staves.back();
            staff.x = {start.x, end.x};
            staff.contentLeft = juce::jmax (staff.contentLeft, start.x);
            if (staff.lines.empty() || start.y > staff.lines.back() + kLineTolerance)
            {
                staff.lines.push_back (start.y);
            }
        }

        void addShape (SheetShape shape)
        {
            if (graphics.empty())
            {
                shapes.push_back (std::move (shape));
                return;
            }

            const Graphic& graphic = graphics.back();
            const juce::Rectangle<float> bounds = shape.path.getBounds().expanded (shape.strokeWidth * 0.5f);
            shape.element = graphic.element;
            shapes.push_back (std::move (shape));
            if (graphic.element >= 0)
            {
                SheetElement& element = page.elements[static_cast<size_t> (graphic.element)];
                element.bounds = element.bounds.isEmpty() ? bounds : element.bounds.getUnion (bounds);
                if (graphic.isHead || element.head.isEmpty())
                {
                    element.head = bounds;
                }
            }
            if (graphic.isSignature && !page.staves.empty())
            {
                SheetStaff& staff = page.staves.back();
                const bool isAtStart = staff.x.isEmpty() || bounds.getX() < staff.x.getStart() + staff.x.getLength() * 0.5f;
                staff.contentLeft = isAtStart ? juce::jmax (staff.contentLeft, bounds.getRight()) : staff.contentLeft;
            }
        }

        static bool isOneOf (const vrv::Object* object, std::initializer_list<vrv::ClassId> classes)
        {
            return object != nullptr && std::ranges::find (classes, object->GetClassId()) != classes.end();
        }

        static juce::Point<float> toPoint (const vrv::Point& point) { return {static_cast<float> (point.x), static_cast<float> (point.y)}; }

        static juce::Path createPolygon (int count, vrv::Point points[], bool isClosed)
        {
            juce::Path path;
            for (int i = 0; i < count; ++i)
            {
                if (i == 0)
                {
                    path.startNewSubPath (toPoint (points[i]));
                }
                else
                {
                    path.lineTo (toPoint (points[i]));
                }
            }
            if (isClosed)
            {
                path.closeSubPath();
            }
            return path;
        }

        static int getAdvance (const vrv::Glyph& glyph)
        {
            if (glyph.GetHorizAdvX() > 0)
                return glyph.GetHorizAdvX();

            int x = 0;
            int y = 0;
            int width = 0;
            int height = 0;
            glyph.GetBoundingBox (x, y, width, height);
            return width;
        }

    public:
        static juce::Path createGlyphPath (const vrv::Glyph& glyph)
        {
            juce::Path path;
            const std::unique_ptr<juce::XmlElement> xml = juce::parseXML (toString (glyph.GetXML()));
            if (xml == nullptr)
                return path;

            for (const juce::XmlElement* element : xml->getChildWithTagNameIterator ("path"))
            {
                path.addPath (juce::Drawable::parseSVGPath (element->getStringAttribute ("d")), juce::AffineTransform::verticalFlip (0.0f));
            }
            return path;
        }

    private:
        const juce::Path& getGlyphPath (const vrv::Glyph& glyph)
        {
            const std::map<const vrv::Glyph*, juce::Path>::const_iterator known = glyphPaths.find (&glyph);
            if (known != glyphPaths.end())
                return known->second;

            return glyphPaths[&glyph] = createGlyphPath (glyph);
        }

        juce::AffineTransform getTransform() const
        {
            const float scale = kPageWidth * kPointsPerUnit / static_cast<float> (getLayoutWidth());
            return transform.translated (origin).scaled (scale);
        }

        double getLayoutWidth() const { return GetWidth() * GetViewBoxFactor(); }

        bool hasRoundCaps() const { return m_penStack.top().GetLineCap() == vrv::LINECAP_ROUND; }

        void fill (const juce::Path& path, const juce::AffineTransform& position = {})
        {
            juce::Path placed (path);
            placed.applyTransform (position.followedBy (getTransform()));
            if (!placed.isEmpty())
            {
                addShape ({std::move (placed)});
            }
        }

        void stroke (juce::Path path, bool isRound)
        {
            const vrv::Pen& pen = m_penStack.top();
            if (pen.GetWidth() <= 0 || pen.GetOpacity() == 0.0f)
                return;

            const float width = static_cast<float> (pen.GetWidth());
            if (pen.GetDashLength() > 0)
            {
                const float dash = static_cast<float> (pen.GetDashLength());
                const std::array<float, 2> dashes{dash, pen.GetGapLength() > 0 ? static_cast<float> (pen.GetGapLength()) : dash};
                juce::Path dashed;
                juce::PathStrokeType (width).createDashedStroke (dashed, path, dashes.data(), 2);
                fill (dashed);
                return;
            }

            const juce::AffineTransform position = getTransform();
            path.applyTransform (position);
            addShape ({std::move (path), width * std::sqrt (std::abs (position.getDeterminant())), isRound});
        }

        void draw (const juce::Path& path)
        {
            if (m_brushStack.top().GetOpacity() != 0.0f)
            {
                fill (path);
            }
            stroke (path, false);
        }

        void addMusicSymbols (const std::u32string& characters, const vrv::FontInfo& font)
        {
            for (const char32_t character : characters)
            {
                const vrv::Glyph* glyph = GetResources()->GetGlyph (character);
                if (glyph == nullptr)
                    continue;

                const float scale = static_cast<float> (font.GetPointSize()) / static_cast<float> (glyph->GetUnitsPerEm());
                juce::Path path (getGlyphPath (*glyph));
                path.applyTransform (juce::AffineTransform::scale (scale * DEFINITION_FACTOR));
                addToLine (path, static_cast<float> (getAdvance (*glyph)) * scale);
            }
        }

        void addToLine (const juce::Path& path, float width)
        {
            line.addPath (path, juce::AffineTransform::translation (lineWidth, textPosition.y));
            lineWidth += width;
        }

        void finishLine()
        {
            const float shift = textAlignment == vrv::HORIZONTALALIGNMENT_right    ? lineWidth
                                : textAlignment == vrv::HORIZONTALALIGNMENT_center ? lineWidth * 0.5f
                                                                                   : 0.0f;
            fill (line, juce::AffineTransform::translation (textPosition.x - shift, 0.0f));
            line.clear();
            lineWidth = 0.0f;
        }

        SheetPage& page;
        std::vector<SheetShape>& shapes;
        int& measure;
        juce::Typeface::Ptr regular;
        juce::Typeface::Ptr bold;
        std::map<const vrv::Glyph*, juce::Path> glyphPaths;
        std::vector<Graphic> graphics;
        juce::AffineTransform transform;
        juce::Point<float> origin;
        juce::Path line;
        float lineWidth = 0.0f;
        juce::Point<float> textPosition;
        vrv::data_HORIZONTALALIGNMENT textAlignment = vrv::HORIZONTALALIGNMENT_left;
        int boldDepth = 0;
        int italicDepth = 0;
    };

    class SheetToolkit final : public vrv::Toolkit
    {
    public:
        SheetToolkit() : Toolkit (false) {}

        const vrv::Resources& getResources() const { return m_doc.GetResources(); }
    };

    juce::File getFontFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            .getChildFile ("SYNTRA/Notation")
            .getChildFile (juce::String (syntraNotationFonts::NotationFonts_zipSize));
    }

    bool installFonts (const juce::File& folder)
    {
        if (folder.isDirectory())
            return true;

        juce::MemoryInputStream data (syntraNotationFonts::NotationFonts_zip,
                                      static_cast<size_t> (syntraNotationFonts::NotationFonts_zipSize), false);
        juce::ZipFile archive (data);
        const juce::File unpacked = folder.getSiblingFile (juce::Uuid().toString());
        const bool isComplete = archive.getNumEntries() > 0 && archive.uncompressTo (unpacked).wasOk();
        const bool isInstalled = isComplete && unpacked.moveFileTo (folder);
        if (!isInstalled)
        {
            unpacked.deleteRecursively();
        }
        return folder.isDirectory();
    }

    juce::String createSettings (int numStaves)
    {
        const int scale = juce::jlimit (kSmallestScale, 100, 100 * kFullSizeStaves / juce::jmax (1, numStaves));
        juce::DynamicObject::Ptr settings = new juce::DynamicObject();
        settings->setProperty ("pageWidth", kPageWidth);
        settings->setProperty ("pageHeight", kPageHeight);
        settings->setProperty ("pageMarginLeft", 150);
        settings->setProperty ("pageMarginRight", 150);
        settings->setProperty ("pageMarginTop", 150);
        settings->setProperty ("pageMarginBottom", 150);
        settings->setProperty ("scale", scale);
        settings->setProperty ("scaleToPageSize", true);
        settings->setProperty ("breaks", "auto");
        settings->setProperty ("header", "auto");
        settings->setProperty ("footer", "none");
        return juce::JSON::toString (juce::var (settings.get()));
    }
} // namespace

struct SheetRenderer::Engraver
{
    SheetToolkit toolkit;
    juce::Result state = juce::Result::ok();
};

SheetRenderer::SheetRenderer() = default;

SheetRenderer::~SheetRenderer() = default;

juce::Result SheetRenderer::prepare()
{
    if (engraver != nullptr)
        return engraver->state;

    vrv::EnableLog (vrv::LOG_OFF);
    engraver = std::make_unique<Engraver>();
    const juce::File fonts = getFontFolder();
    if (!installFonts (fonts))
    {
        engraver->state = juce::Result::fail ("The music font could not be unpacked to " + fonts.getFullPathName());
    }
    else if (!engraver->toolkit.SetResourcePath (fonts.getFullPathName().toStdString()))
    {
        engraver->state = juce::Result::fail ("The sheet music could not be drawn");
    }
    return engraver->state;
}

juce::Path SheetRenderer::getSymbol (char32_t character)
{
    const vrv::Glyph* glyph = prepare().wasOk() ? engraver->toolkit.getResources().GetGlyph (character) : nullptr;
    return glyph != nullptr ? SheetContext::createGlyphPath (*glyph) : juce::Path();
}

juce::Result SheetRenderer::render (const Score& score, std::vector<SheetPage>& pages, std::vector<ScoreSymbol>* symbols)
{
    if (symbols != nullptr)
    {
        symbols->clear();
    }
    return renderXml (createScoreXml (score, symbols)->toString(), score.countStaves(), pages);
}

juce::Result SheetRenderer::renderXml (const juce::String& xml, int numStaves, std::vector<SheetPage>& pages)
{
    const juce::Result ready = prepare();
    if (ready.failed())
        return ready;

    SheetToolkit& toolkit = engraver->toolkit;
    if (!toolkit.SetOptions (createSettings (numStaves).toStdString()) || !toolkit.LoadData (xml.toStdString()))
        return juce::Result::fail ("The sheet music could not be drawn");

    pages.clear();
    int measure = -1;
    for (int number = 1; number <= toolkit.GetPageCount(); ++number)
    {
        SheetPage page;
        page.size = juce::Point<float> (kPageWidth, kPageHeight) * kPointsPerUnit;
        SheetContext context (page, measure);
        context.SetResources (&toolkit.getResources());
        if (!toolkit.RenderToDeviceContext (number, &context))
            return juce::Result::fail ("The sheet music could not be drawn");

        pages.push_back (std::move (page));
    }
    return pages.empty() ? juce::Result::fail ("There are no notes to export") : juce::Result::ok();
}

juce::Result renderSheet (Project& project, const SheetOptions& options, std::vector<SheetPage>& pages)
{
    Score score;
    const juce::Result created = createScore (project, options, score);
    return created.failed() ? created : SheetRenderer().render (score, pages);
}

juce::Result exportSheetPdf (Project& project, const SheetOptions& options, const juce::File& file)
{
    std::vector<SheetPage> pages;
    const juce::Result rendered = renderSheet (project, options, pages);
    if (rendered.failed())
        return rendered;

    const juce::MemoryBlock pdf = createPdf (pages, options.title);
    if (!file.getParentDirectory().createDirectory() || !file.replaceWithData (pdf.getData(), pdf.getSize()))
        return juce::Result::fail ("Could not write " + file.getFullPathName());

    return juce::Result::ok();
}
} // namespace syntra
