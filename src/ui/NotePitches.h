#pragma once

#include "model/Model.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace syntra
{
struct NoteSpan
{
    juce::int64 start = 0;
    juce::int64 end = 0;
    int key = 60;
    float velocity = 0.78f;
    bool isSlide = false;
};

struct PitchPoint
{
    double tick = 0.0;
    float key = 60.0f;

    bool operator== (const PitchPoint&) const = default;
};

struct HeardNote
{
    NoteSpan span;
    std::vector<PitchPoint> points;

    bool slides() const { return points.size() > 2; }
    float getKeyAt (double tick) const;
};

struct NoteTrace
{
    std::vector<HeardNote> heard;
    std::vector<NoteSpan> unheardSlides;

    juce::Range<float> getKeyRange() const;
};

struct NoteScale
{
    std::function<float (double)> tickToX;
    std::function<float (float)> keyToY;
    float thickness = 3.0f;
    float shortest = 1.5f;
    float gap = 0.5f;
};

NoteSpan getSpan (const Note& note);
std::vector<NoteSpan> getSpans (const std::vector<Note>& notes);
NoteTrace traceNotes (const std::vector<NoteSpan>& spans);
juce::Path createPitchPath (const HeardNote& note, const NoteScale& scale);
void paintNoteTrace (juce::Graphics& g, const NoteTrace& trace, const NoteScale& scale, juce::Rectangle<float> area, juce::Colour colour);
} // namespace syntra
