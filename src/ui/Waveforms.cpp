#include "ui/Waveforms.h"

namespace syntra
{
namespace
{
    constexpr int kSamplesPerPoint = 128;
}

Waveforms::Waveforms (std::function<void()> callback) : onLoaded (std::move (callback)) { formats.registerBasicFormats(); }

Waveforms::~Waveforms()
{
    for (const std::pair<const juce::String, Entry>& entry : entries)
    {
        entry.second.thumbnail->removeChangeListener (this);
    }
}

bool Waveforms::isMissing (const juce::String& path) { return getEntry (path).missing; }

void Waveforms::paint (juce::Graphics& g, const juce::String& path, juce::Rectangle<int> area, double startSeconds, double endSeconds,
                       float zoom)
{
    Entry& entry = getEntry (path);
    if (entry.missing || area.isEmpty())
        return;

    const juce::Rectangle<int> visible = area.getIntersection (g.getClipBounds());
    if (visible.isEmpty())
        return;

    const double secondsPerPixel = (endSeconds - startSeconds) / area.getWidth();
    const double from = startSeconds + (visible.getX() - area.getX()) * secondsPerPixel;
    entry.thumbnail->drawChannel (g, visible, from, from + visible.getWidth() * secondsPerPixel, 0, 0.95f * zoom);
}

Waveforms::Entry& Waveforms::getEntry (const juce::String& path)
{
    const std::map<juce::String, Entry>::iterator found = entries.find (path);
    if (found != entries.end())
        return found->second;

    Entry& entry = entries[path];
    entry.thumbnail = std::make_unique<juce::AudioThumbnail> (kSamplesPerPoint, formats, cache);
    entry.thumbnail->addChangeListener (this);
    const bool exists = juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile();
    entry.missing = !exists || !entry.thumbnail->setSource (new juce::FileInputSource (juce::File (path)));
    return entry;
}

void Waveforms::changeListenerCallback (juce::ChangeBroadcaster*) { juce::NullCheckedInvocation::invoke (onLoaded); }
} // namespace syntra
