#pragma once

#include "ui/PanGesture.h"
#include "ui/SoundEdits.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
class SoundView final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    explicit SoundView (const SoundDocument& document);

    std::function<void()> onSelectionChanged;
    std::function<void()> onCursorPlaced;

    void soundChanged();
    void setUsedPart (std::optional<SampleRange> part);
    void setPlayhead (std::optional<int> sample);
    void setSelection (SampleRange range);
    SampleRange getSelection() const { return selection; }
    int getCursor() const { return selection.getStart(); }
    void moveCursor (int direction, bool extends);
    void zoom (double factor);
    void showAll();
    void showSelection();

    float getX (double sample) const;
    int getSample (float x) const;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

private:
    juce::Rectangle<int> getWaveArea() const;
    std::optional<int> findGrabbedEdge (float x) const;
    void scrollBarMoved (juce::ScrollBar* bar, double start) override;
    void setScale (double samples, float anchor);
    void updateScroll();
    void buildPeaks();
    juce::Range<float> findPeaks (int channel, juce::Range<double> samples) const;
    void paintWave (juce::Graphics& g, juce::Rectangle<int> area, int channel) const;
    void paintRuler (juce::Graphics& g) const;

    const SoundDocument& document;
    std::vector<std::vector<juce::Range<float>>> peaks;
    SampleRange selection;
    std::optional<SampleRange> usedPart;
    std::optional<int> playhead;
    int anchor = 0;
    bool isDragging = false;
    double samplesPerPixel = 100.0;
    double firstSample = 0.0;
    bool showsAll = true;
    juce::ScrollBar scrollBar{false};
    PanGesture pan{*this, [this] (juce::Point<float> delta)
                   {
                       firstSample -= static_cast<double> (delta.x) * samplesPerPixel;
                       updateScroll();
                   }};
};
} // namespace syntra
