#include "ui/SoundView.h"

#include "ui/Theme.h"

#include <cmath>

namespace syntra
{
namespace
{
    constexpr int kPeakBlock = 256;
    constexpr int kRulerHeight = 22;
    constexpr int kScrollBarSize = 12;
    constexpr float kEdgeReach = 5.0f;
    constexpr double kFewestSamplesPerPixel = 0.05;
    constexpr double kWheelPixels = 300.0;
    constexpr float kCursorStep = 8.0f;
    constexpr double kLabelSpacing = 80.0;

    juce::String formatTime (double seconds, double step)
    {
        const int decimals = step >= 1.0 ? 0 : (step >= 0.1 ? 1 : (step >= 0.01 ? 2 : 3));
        const int minutes = static_cast<int> (seconds / 60.0);
        const juce::String rest (seconds - minutes * 60.0, decimals);
        return minutes == 0 ? rest + " s" : juce::String (minutes) + ":" + (seconds - minutes * 60.0 < 9.9995 ? "0" : "") + rest;
    }

    double chooseStep (double secondsPerPixel)
    {
        static constexpr std::array<double, 18> kSteps{0.001, 0.002, 0.005, 0.01, 0.02, 0.05,  0.1,   0.2,   0.5,
                                                       1.0,   2.0,   5.0,   10.0, 30.0, 60.0,  120.0, 300.0, 600.0};
        const double smallest = secondsPerPixel * kLabelSpacing;
        const std::array<double, 18>::const_iterator step = std::ranges::lower_bound (kSteps, smallest);
        return step != kSteps.end() ? *step : kSteps.back();
    }
} // namespace

SoundView::SoundView (const SoundDocument& d) : document (d)
{
    setOpaque (true);
    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);
    addAndMakeVisible (scrollBar);
    soundChanged();
}

void SoundView::soundChanged()
{
    const SampleRange everything (0, document.getLength());
    selection = {juce::jmin (selection.getStart(), everything.getEnd()), juce::jmin (selection.getEnd(), everything.getEnd())};
    playhead.reset();
    buildPeaks();
    if (showsAll)
    {
        showAll();
    }
    updateScroll();
}

void SoundView::buildPeaks()
{
    const juce::AudioBuffer<float>& audio = document.getAudio();
    peaks.assign (static_cast<size_t> (audio.getNumChannels()), {});
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        for (int start = 0; start < audio.getNumSamples(); start += kPeakBlock)
        {
            const int size = juce::jmin (kPeakBlock, audio.getNumSamples() - start);
            peaks[static_cast<size_t> (channel)].push_back (audio.findMinMax (channel, start, size));
        }
    }
}

void SoundView::setUsedPart (std::optional<SampleRange> part)
{
    usedPart = part;
    repaint();
}

void SoundView::setPlayhead (std::optional<int> sample)
{
    if (playhead == sample)
        return;

    playhead = sample;
    if (sample.has_value() && !showsAll && (getX (*sample) < 0.0f || getX (*sample) > static_cast<float> (getWidth())))
    {
        firstSample = *sample;
        updateScroll();
    }
    repaint();
}

void SoundView::setSelection (SampleRange range)
{
    selection = range.getIntersectionWith ({0, document.getLength()});
    if (selection.isEmpty())
    {
        selection = SampleRange::emptyRange (juce::jlimit (0, document.getLength(), range.getStart()));
    }
    repaint();
    juce::NullCheckedInvocation::invoke (onSelectionChanged);
}

void SoundView::moveCursor (int direction, bool extends)
{
    const int step = juce::jmax (1, juce::roundToInt (samplesPerPixel * static_cast<double> (kCursorStep))) * direction;
    if (extends)
    {
        setSelection ({selection.getStart(), juce::jmax (selection.getStart(), selection.getEnd() + step)});
        return;
    }

    setSelection (SampleRange::emptyRange (juce::jlimit (0, document.getLength(), selection.getStart() + step)));
}

float SoundView::getX (double sample) const { return static_cast<float> ((sample - firstSample) / samplesPerPixel); }

int SoundView::getSample (float x) const
{
    return juce::jlimit (0, document.getLength(), juce::roundToInt (firstSample + static_cast<double> (x) * samplesPerPixel));
}

juce::Rectangle<int> SoundView::getWaveArea() const
{
    return getLocalBounds().withTrimmedTop (kRulerHeight).withTrimmedBottom (kScrollBarSize);
}

void SoundView::updateScroll()
{
    const double visible = getWidth() * samplesPerPixel;
    const double length = juce::jmax (1.0, static_cast<double> (document.getLength()));
    firstSample = juce::jlimit (0.0, juce::jmax (0.0, length - visible), firstSample);
    scrollBar.setRangeLimits (0.0, juce::jmax (length, visible), juce::dontSendNotification);
    scrollBar.setCurrentRange (firstSample, juce::jmax (1.0, visible), juce::dontSendNotification);
    repaint();
}

void SoundView::scrollBarMoved (juce::ScrollBar*, double start)
{
    firstSample = start;
    repaint();
}

void SoundView::setScale (double samples, float x)
{
    const double held = firstSample + static_cast<double> (x) * samplesPerPixel;
    const double widest = juce::jmax (kFewestSamplesPerPixel, static_cast<double> (document.getLength()) / juce::jmax (1, getWidth()));
    samplesPerPixel = juce::jlimit (kFewestSamplesPerPixel, widest, samples);
    showsAll = samplesPerPixel >= widest;
    firstSample = held - static_cast<double> (x) * samplesPerPixel;
    updateScroll();
}

void SoundView::zoom (double factor)
{
    const float middle = getX (selection.getStart() + selection.getLength() * 0.5);
    const float width = static_cast<float> (getWidth());
    setScale (samplesPerPixel / factor, middle >= 0.0f && middle <= width ? middle : width * 0.5f);
}

void SoundView::showAll()
{
    firstSample = 0.0;
    setScale (static_cast<double> (document.getLength()) / juce::jmax (1, getWidth()), 0.0f);
}

void SoundView::showSelection()
{
    if (selection.isEmpty() || getWidth() <= 0)
        return;

    firstSample = selection.getStart();
    setScale (static_cast<double> (selection.getLength()) / getWidth(), 0.0f);
}

void SoundView::resized()
{
    scrollBar.setBounds (getLocalBounds().removeFromBottom (kScrollBarSize));
    if (showsAll)
    {
        showAll();
        return;
    }

    updateScroll();
}

std::optional<int> SoundView::findGrabbedEdge (float x) const
{
    if (selection.isEmpty())
        return std::nullopt;
    if (std::abs (getX (selection.getStart()) - x) <= kEdgeReach)
        return selection.getEnd();
    if (std::abs (getX (selection.getEnd()) - x) <= kEdgeReach)
        return selection.getStart();

    return std::nullopt;
}

void SoundView::mouseMove (const juce::MouseEvent& event)
{
    const bool isOnEdge = findGrabbedEdge (event.position.x).has_value();
    setMouseCursor (isOnEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::IBeamCursor);
}

void SoundView::mouseDown (const juce::MouseEvent& event)
{
    isDragging = event.mods.isLeftButtonDown();
    if (!isDragging)
        return;

    const int sample = getSample (event.position.x);
    const std::optional<int> opposite = findGrabbedEdge (event.position.x);
    if (opposite.has_value())
    {
        anchor = *opposite;
        return;
    }
    if (event.mods.isShiftDown())
    {
        anchor = sample < selection.getStart() ? selection.getEnd() : selection.getStart();
        setSelection (SampleRange::between (anchor, sample));
        return;
    }

    anchor = sample;
    setSelection (SampleRange::emptyRange (sample));
}

void SoundView::mouseDrag (const juce::MouseEvent& event)
{
    if (!isDragging || !event.mouseWasDraggedSinceMouseDown())
        return;

    const float width = static_cast<float> (getWidth());
    const float outside = event.position.x < 0.0f ? event.position.x : juce::jmax (0.0f, event.position.x - width);
    if (outside != 0.0f)
    {
        firstSample += static_cast<double> (outside) * 0.2 * samplesPerPixel;
        updateScroll();
        beginDragAutoRepeat (30);
    }
    setSelection (SampleRange::between (anchor, getSample (juce::jlimit (0.0f, width, event.position.x))));
}

void SoundView::mouseUp (const juce::MouseEvent&)
{
    if (std::exchange (isDragging, false) && selection.isEmpty())
    {
        juce::NullCheckedInvocation::invoke (onCursorPlaced);
    }
}

void SoundView::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (event.mods.isLeftButtonDown())
    {
        isDragging = false;
        setSelection ({0, document.getLength()});
    }
}

void SoundView::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCommandDown())
    {
        setScale (samplesPerPixel * std::exp (-static_cast<double> (wheel.deltaY) * 1.2), event.position.x);
        return;
    }

    const float delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    firstSample -= static_cast<double> (delta) * kWheelPixels * samplesPerPixel;
    updateScroll();
}

juce::Range<float> SoundView::findPeaks (int channel, juce::Range<double> samples) const
{
    const juce::AudioBuffer<float>& audio = document.getAudio();
    const int start = juce::jlimit (0, audio.getNumSamples(), static_cast<int> (samples.getStart()));
    const int end = juce::jlimit (start, audio.getNumSamples(), static_cast<int> (std::ceil (samples.getEnd())) + 1);
    if (start == end)
        return {};
    if (end - start < kPeakBlock * 2)
        return audio.findMinMax (channel, start, end - start);

    const std::vector<juce::Range<float>>& blocks = peaks[static_cast<size_t> (channel)];
    const size_t last = juce::jmin (blocks.size(), static_cast<size_t> (end / kPeakBlock) + 1);
    juce::Range<float> found = blocks[static_cast<size_t> (start / kPeakBlock)];
    for (size_t block = static_cast<size_t> (start / kPeakBlock); block < last; ++block)
    {
        found = found.getUnionWith (blocks[block]);
    }
    return found;
}

void SoundView::paintWave (juce::Graphics& g, juce::Rectangle<int> area, int channel) const
{
    const juce::Rectangle<int> visible = area.getIntersection (g.getClipBounds());
    const float centre = static_cast<float> (area.getCentreY());
    const float height = static_cast<float> (area.getHeight()) * 0.47f;
    g.setColour (findColour (themeGrid));
    g.drawHorizontalLine (area.getCentreY(), static_cast<float> (visible.getX()), static_cast<float> (visible.getRight()));
    juce::RectangleList<float> wave;
    juce::RectangleList<float> unused;
    for (int x = visible.getX(); x < visible.getRight(); ++x)
    {
        const double first = firstSample + x * samplesPerPixel;
        if (first >= document.getLength())
            break;

        const juce::Range<float> range = findPeaks (channel, {first, first + samplesPerPixel});
        const float top = centre - juce::jlimit (-1.0f, 1.0f, range.getEnd()) * height;
        const float bottom = centre - juce::jlimit (-1.0f, 1.0f, range.getStart()) * height;
        const bool isUsed = !usedPart.has_value() || (first >= usedPart->getStart() && first < usedPart->getEnd());
        (isUsed ? wave : unused).addWithoutMerging ({static_cast<float> (x), top, 1.0f, juce::jmax (1.0f, bottom - top)});
    }
    g.setColour (findColour (themeAccent));
    g.fillRectList (wave);
    g.setColour (findColour (themeTextDim).withAlpha (0.45f));
    g.fillRectList (unused);
}

void SoundView::paintRuler (juce::Graphics& g) const
{
    const juce::Rectangle<int> area = getLocalBounds().removeFromTop (kRulerHeight);
    g.setColour (findColour (themePanelHeader));
    g.fillRect (area);
    const double secondsPerPixel = samplesPerPixel / document.getSampleRate();
    const double step = chooseStep (secondsPerPixel);
    const double lastSecond = document.getLength() / document.getSampleRate();
    g.setFont (juce::FontOptions (11.0f));
    for (double index = std::ceil (firstSample / document.getSampleRate() / step); index * step <= lastSecond; ++index)
    {
        const float x = getX (index * step * document.getSampleRate());
        if (x > static_cast<float> (getWidth()))
            break;

        g.setColour (findColour (themeGrid));
        g.fillRect (x, 0.0f, 1.0f, static_cast<float> (getHeight() - kScrollBarSize));
        g.setColour (findColour (themeTextDim));
        g.drawText (formatTime (index * step, step), juce::Rectangle<float> (x + 4.0f, 0.0f, 76.0f, static_cast<float> (kRulerHeight)),
                    juce::Justification::centredLeft);
    }
}

void SoundView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themeCanvas));
    paintRuler (g);
    juce::Rectangle<int> area = getWaveArea();
    const float top = static_cast<float> (area.getY());
    const float height = static_cast<float> (area.getHeight());
    const float start = getX (selection.getStart());
    const float end = getX (selection.getEnd());
    if (!selection.isEmpty())
    {
        g.setColour (findColour (themeAccent).withAlpha (0.22f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (start, top, end, top + height));
    }

    const int numChannels = document.getAudio().getNumChannels();
    const int laneHeight = area.getHeight() / juce::jmax (1, numChannels);
    for (int channel = 0; channel < numChannels; ++channel)
    {
        paintWave (g, area.removeFromTop (laneHeight), channel);
    }

    g.setColour (findColour (themeText));
    g.fillRect (start, top, 1.0f, height);
    g.fillRect (end, top, 1.0f, height);
    if (playhead.has_value())
    {
        g.setColour (findColour (themeWarning));
        g.fillRect (getX (*playhead) - 0.5f, 0.0f, 2.0f, top + height);
    }
}
} // namespace syntra
