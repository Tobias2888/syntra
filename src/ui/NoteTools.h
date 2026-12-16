#pragma once

#include "model/Model.h"
#include "ui/Scale.h"

#include <vector>

namespace syntra::notetools
{
struct QuantizeOptions
{
    juce::int64 grid = kPpq / 4;
    double strength = 1.0;
    bool starts = true;
    bool ends = false;
};

struct RandomOptions
{
    juce::int64 timing = 0;
    double velocity = 0.0;
    double length = 0.0;
    juce::int64 seed = 1;
};

/** Moves note starts (and ends, if asked) towards the grid. With only starts, the length stays the same. */
void quantize (const std::vector<Note>& notes, const QuantizeOptions& options, juce::UndoManager* undo);

/** Makes every note last until the next later note among `notes` starts. The last notes keep their length. */
void legato (const std::vector<Note>& notes, juce::UndoManager* undo);

/** Cuts every note into pieces of `step` ticks, counted from its start. Returns all pieces, the originals first. */
std::vector<Note> chop (NoteList list, const std::vector<Note>& notes, juce::int64 step, juce::UndoManager* undo);

/** Cuts the notes that cover `tick` in two there. Returns the new right halves. */
std::vector<Note> slice (NoteList list, const std::vector<Note>& notes, juce::int64 tick, juce::UndoManager* undo);

/** Mirrors the notes in time inside the span they cover. */
void flipTime (const std::vector<Note>& notes, juce::UndoManager* undo);

/** Mirrors the notes in pitch around the middle of their lowest and highest key. */
void flipPitch (const std::vector<Note>& notes, juce::UndoManager* undo);

/** Moves start, velocity and length by random amounts up to the given limits. */
void randomize (const std::vector<Note>& notes, const RandomOptions& options, juce::UndoManager* undo);

/** Moves every note that is not in the scale to the nearest key that is (the lower one on a tie). */
void limitToScale (const std::vector<Note>& notes, const Scale& scale, juce::UndoManager* undo);

/** Chords for the chord stamp. The last two follow the scale (major when no scale is chosen). */
enum class Chord
{
    Major,
    Minor,
    Seventh,
    MajorSeventh,
    MinorSeventh,
    Sus2,
    Sus4,
    Diminished,
    Augmented,
    Power,
    ScaleTriad,
    ScaleSeventh
};

juce::StringArray getChordNames();
std::vector<int> getChordKeys (int root, Chord chord, const Scale& scale);

struct ArpOptions
{
    enum class Order
    {
        Up,
        Down,
        UpDown,
        Random
    };

    Order order = Order::Up;
    juce::int64 step = kPpq / 4;
    double gate = 0.9;
    int octaves = 1;
    juce::int64 seed = 1;
};

/** Turns notes that start together into a run of `step`-long notes over the same span. Returns the new notes. */
std::vector<Note> arpeggiate (NoteList list, const std::vector<Note>& notes, const ArpOptions& options, juce::UndoManager* undo);

int findNearestKeyInScale (int key, const Scale& scale);
juce::int64 findEnd (const std::vector<Note>& notes);
} // namespace syntra::notetools
