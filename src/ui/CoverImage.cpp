#include "ui/CoverImage.h"

#include "ui/Icons.h"

namespace syntra
{
namespace
{
    const juce::Identifier kCover ("COVER");
    const juce::Identifier kImage ("image");
    const juce::String kImageMarker ("<COVER image=\"");
    constexpr int kCoverSize = 320;
    constexpr float kJpegQuality = 0.85f;
    constexpr juce::int64 kLargestPreview = 64 * 1024 * 1024;
    constexpr juce::uint32 kCoverBackground = 0xff23282d;

    juce::Image decode (const juce::String& text)
    {
        juce::MemoryOutputStream data;
        if (text.isEmpty() || !juce::Base64::convertFromBase64 (data, text))
            return {};

        return juce::ImageFileFormat::loadFrom (data.getData(), data.getDataSize());
    }

    juce::String readProjectText (const juce::File& file)
    {
        juce::ZipFile zip (file);
        if (zip.getNumEntries() == 0)
            return file.getSize() <= kLargestPreview ? file.loadFileAsString() : juce::String();

        const juce::ZipFile::ZipEntry* entry = zip.getEntry ("project.xml");
        if (entry == nullptr || entry->uncompressedSize > kLargestPreview)
            return {};

        const std::unique_ptr<juce::InputStream> stream (zip.createStreamForEntry (*entry));
        return stream != nullptr ? stream->readEntireStreamAsString() : juce::String();
    }
} // namespace

bool isCover (const juce::ValueTree& node) { return node.hasType (kCover); }

bool hasCover (Project& project) { return project.getUiState().getChildWithName (kCover).isValid(); }

juce::MemoryBlock createCoverData (const juce::File& imageFile)
{
    const juce::Image source = juce::ImageFileFormat::loadFrom (imageFile);
    if (source.isNull())
        return {};

    const int side = juce::jmin (source.getWidth(), source.getHeight());
    const int size = juce::jmin (kCoverSize, side);
    juce::Image cover (juce::Image::RGB, size, size, true, juce::SoftwareImageType());
    {
        juce::Graphics g (cover);
        g.fillAll (juce::Colour (kCoverBackground));
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (source, 0, 0, size, size, (source.getWidth() - side) / 2, (source.getHeight() - side) / 2, side, side);
    }

    juce::MemoryOutputStream data;
    juce::JPEGImageFormat format;
    format.setQuality (kJpegQuality);
    return format.writeImageToStream (cover, data) ? data.getMemoryBlock() : juce::MemoryBlock();
}

bool setCover (Project& project, const juce::File& imageFile, juce::UndoManager* undo)
{
    const juce::MemoryBlock data = createCoverData (imageFile);
    if (data.isEmpty())
        return false;

    project.getUiState()
        .getOrCreateChildWithName (kCover, undo)
        .setProperty (kImage, juce::Base64::toBase64 (data.getData(), data.getSize()), undo);
    return true;
}

void removeCover (Project& project, juce::UndoManager* undo)
{
    juce::ValueTree uiState = project.getUiState();
    uiState.removeChild (uiState.getChildWithName (kCover), undo);
}

juce::Image loadCover (Project& project) { return decode (project.getUiState().getChildWithName (kCover)[kImage].toString()); }

ProjectPreview loadProjectPreview (const juce::File& file, const ProjectPreview& known)
{
    ProjectPreview result;
    result.exists = file.existsAsFile();
    if (!result.exists)
        return result;

    result.modified = file.getLastModificationTime();
    if (known.exists && known.modified == result.modified)
        return known;

    const juce::String text = readProjectText (file);
    const int start = text.indexOf (kImageMarker);
    if (start >= 0)
    {
        const int from = start + kImageMarker.length();
        result.cover = decode (text.substring (from, text.indexOfChar (from, '"')));
    }
    return result;
}

void drawCover (juce::Graphics& g, juce::Rectangle<float> area, const juce::Image& cover, const juce::String& name, float corner)
{
    const float hue = static_cast<float> (static_cast<juce::uint32> (name.hashCode()) % 360u) / 360.0f;
    drawCover (g, area, cover, juce::Colour::fromHSV (hue, 0.5f, 0.55f, 1.0f), corner);
}

void drawCover (juce::Graphics& g, juce::Rectangle<float> area, const juce::Image& cover, juce::Colour colour, float corner)
{
    const juce::Graphics::ScopedSaveState state (g);
    juce::Path shape;
    shape.addRoundedRectangle (area, corner);
    g.reduceClipRegion (shape);
    if (cover.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (cover, area, juce::RectanglePlacement::fillDestination);
        return;
    }

    g.setGradientFill ({colour, area.getTopLeft(), colour.withRotatedHue (0.08f).darker (0.8f), area.getBottomRight(), false});
    g.fillRect (area);
    g.setColour (juce::Colours::white.withAlpha (0.85f));
    const juce::Rectangle<float> iconArea = area.withSizeKeepingCentre (area.getWidth() * 0.5f, area.getHeight() * 0.5f);
    const juce::Path icon = createIcon (Icon::Note);
    g.fillPath (icon, juce::AffineTransform::scale (iconArea.getWidth() / 24.0f).translated (iconArea.getX(), iconArea.getY()));
}
} // namespace syntra
