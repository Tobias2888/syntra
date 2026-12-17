#include "notation/PdfDocument.h"

namespace syntra
{
namespace
{
    constexpr int kFirstPageObject = 4;
    constexpr int kObjectsPerPage = 2;

    juce::String formatNumber (float value)
    {
        const juce::String text = juce::String (value, 3);
        return text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    }

    juce::String formatPoint (float x, float y, float pageHeight) { return formatNumber (x) + " " + formatNumber (pageHeight - y) + " "; }

    void writePath (juce::OutputStream& out, const juce::Path& path, float pageHeight)
    {
        juce::Point<float> current;
        juce::Path::Iterator element (path);
        while (element.next())
        {
            switch (element.elementType)
            {
            case juce::Path::Iterator::startNewSubPath:
                out << formatPoint (element.x1, element.y1, pageHeight) << "m\n";
                current = {element.x1, element.y1};
                break;
            case juce::Path::Iterator::lineTo:
                out << formatPoint (element.x1, element.y1, pageHeight) << "l\n";
                current = {element.x1, element.y1};
                break;
            case juce::Path::Iterator::quadraticTo:
            {
                const juce::Point<float> control (element.x1, element.y1);
                const juce::Point<float> end (element.x2, element.y2);
                const juce::Point<float> first = current + (control - current) * (2.0f / 3.0f);
                const juce::Point<float> second = end + (control - end) * (2.0f / 3.0f);
                out << formatPoint (first.x, first.y, pageHeight) << formatPoint (second.x, second.y, pageHeight)
                    << formatPoint (end.x, end.y, pageHeight) << "c\n";
                current = end;
                break;
            }
            case juce::Path::Iterator::cubicTo:
                out << formatPoint (element.x1, element.y1, pageHeight) << formatPoint (element.x2, element.y2, pageHeight)
                    << formatPoint (element.x3, element.y3, pageHeight) << "c\n";
                current = {element.x3, element.y3};
                break;
            case juce::Path::Iterator::closePath:
                out << "h\n";
                break;
            }
        }
    }

    juce::MemoryBlock compress (const juce::MemoryBlock& data)
    {
        juce::MemoryOutputStream compressed;
        {
            juce::GZIPCompressorOutputStream zlib (compressed, 9);
            zlib.write (data.getData(), data.getSize());
        }
        return compressed.getMemoryBlock();
    }

    juce::MemoryBlock createContent (const SheetPage& page)
    {
        juce::MemoryOutputStream out;
        for (const SheetShape& shape : page.shapes)
        {
            if (shape.strokeWidth > 0.0f)
            {
                const int ends = shape.hasRoundEnds ? 1 : 0;
                out << formatNumber (shape.strokeWidth) << " w " << ends << " J " << ends << " j\n";
            }
            writePath (out, shape.path, page.size.y);
            out << (shape.strokeWidth > 0.0f ? "S\n" : "f\n");
        }
        return compress (out.getMemoryBlock());
    }

    juce::String encodeText (const juce::String& text)
    {
        juce::String hex ("<FEFF");
        const juce::CharPointer_UTF16 characters = text.toUTF16();
        for (const juce::CharPointer_UTF16::CharType* unit = characters.getAddress(); *unit != 0; ++unit)
        {
            hex << juce::String::toHexString (static_cast<juce::uint16> (*unit)).paddedLeft ('0', 4).toUpperCase();
        }
        return hex + ">";
    }

    class PdfWriter
    {
    public:
        PdfWriter() { out << "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n"; }

        void addObject (const juce::String& content)
        {
            startObject();
            out << content << "\nendobj\n";
        }

        void addStream (const juce::MemoryBlock& data)
        {
            startObject();
            out << "<< /Length " << static_cast<juce::int64> (data.getSize()) << " /Filter /FlateDecode >>\nstream\n";
            out.write (data.getData(), data.getSize());
            out << "\nendstream\nendobj\n";
        }

        juce::MemoryBlock finish()
        {
            const juce::int64 table = out.getPosition();
            const int count = static_cast<int> (offsets.size()) + 1;
            out << "xref\n0 " << count << "\n0000000000 65535 f \n";
            for (const juce::int64 offset : offsets)
            {
                out << juce::String (offset).paddedLeft ('0', 10) << " 00000 n \n";
            }
            out << "trailer\n<< /Size " << count << " /Root 1 0 R /Info 3 0 R >>\nstartxref\n" << table << "\n%%EOF\n";
            return out.getMemoryBlock();
        }

    private:
        void startObject()
        {
            offsets.push_back (out.getPosition());
            out << static_cast<int> (offsets.size()) << " 0 obj\n";
        }

        juce::MemoryOutputStream out;
        std::vector<juce::int64> offsets;
    };
} // namespace

void SheetPage::paint (juce::Graphics& g, const juce::AffineTransform& transform) const
{
    for (const SheetShape& shape : shapes)
    {
        if (shape.strokeWidth <= 0.0f)
        {
            g.fillPath (shape.path, transform);
            continue;
        }

        const juce::PathStrokeType::EndCapStyle ends = shape.hasRoundEnds ? juce::PathStrokeType::rounded : juce::PathStrokeType::butt;
        g.strokePath (shape.path, {shape.strokeWidth, juce::PathStrokeType::mitered, ends}, transform);
    }
}

juce::MemoryBlock createPdf (const std::vector<SheetPage>& pages, const juce::String& title)
{
    PdfWriter writer;
    writer.addObject ("<< /Type /Catalog /Pages 2 0 R >>");
    juce::String kids;
    for (size_t i = 0; i < pages.size(); ++i)
    {
        kids << kFirstPageObject + static_cast<int> (i) * kObjectsPerPage << " 0 R ";
    }
    writer.addObject ("<< /Type /Pages /Count " + juce::String (pages.size()) + " /Kids [" + kids.trim() + "] >>");
    writer.addObject ("<< /Title " + encodeText (title) + " /Producer " + encodeText ("SYNTRA") + " >>");

    for (size_t i = 0; i < pages.size(); ++i)
    {
        const int content = kFirstPageObject + static_cast<int> (i) * kObjectsPerPage + 1;
        writer.addObject ("<< /Type /Page /Parent 2 0 R /Resources << >> /MediaBox [0 0 " + formatNumber (pages[i].size.x) + " " +
                          formatNumber (pages[i].size.y) + "] /Contents " + juce::String (content) + " 0 R >>");
        writer.addStream (createContent (pages[i]));
    }
    return writer.finish();
}
} // namespace syntra
