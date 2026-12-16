#include "ui/NoteTools.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace syntra::notetools
{
namespace
{
    juce::int64 roundToGrid (juce::int64 tick, juce::int64 grid) { return (tick + grid / 2) / grid * grid; }

    juce::int64 blend (juce::int64 from, juce::int64 to, double amount)
    {
        return from + static_cast<juce::int64> (std::llround (static_cast<double> (to - from) * amount));
    }

    Note addCopy (NoteList& list, const Note& note, juce::int64 start, juce::int64 length, juce::UndoManager* undo)
    {
        Note piece (note.getTree().createCopy());
        piece.setStart (start, nullptr);
        piece.setLength (length, nullptr);
        list.getTree().appendChild (piece.getTree(), undo);
        return piece;
    }

    /** Notes grouped by their start, each group sorted by key. */
    std::map<juce::int64, std::vector<Note>> groupByStart (const std::vector<Note>& notes)
    {
        std::map<juce::int64, std::vector<Note>> groups;
        for (const Note& note : notes)
        {
            groups[note.getStart()].push_back (note);
        }
        for (auto& [start, group] : groups)
        {
            std::stable_sort (group.begin(), group.end(), [] (const Note& a, const Note& b) { return a.getKey() < b.getKey(); });
        }
        return groups;
    }

    int stepInScale (int key, int steps, const Scale& scale)
    {
        while (steps > 0 && key < 127)
        {
            ++key;
            steps -= scale.contains (key) ? 1 : 0;
        }
        return key;
    }
} // namespace

juce::int64 findEnd (const std::vector<Note>& notes)
{
    juce::int64 end = 0;
    for (const Note& note : notes)
    {
        end = juce::jmax (end, note.getStart() + note.getLength());
    }
    return end;
}

void quantize (const std::vector<Note>& notes, const QuantizeOptions& options, juce::UndoManager* undo)
{
    const juce::int64 grid = juce::jmax (static_cast<juce::int64> (1), options.grid);
    const double strength = juce::jlimit (0.0, 1.0, options.strength);
    for (Note note : notes)
    {
        const juce::int64 start = note.getStart();
        const juce::int64 end = start + note.getLength();
        const juce::int64 newStart = options.starts ? blend (start, roundToGrid (start, grid), strength) : start;
        juce::int64 newEnd = newStart + note.getLength();
        if (options.ends)
        {
            newEnd = blend (end, roundToGrid (end, grid), strength);
            if (newEnd <= newStart)
            {
                newEnd = newStart + blend (end - start, grid, strength);
            }
        }

        note.setStart (newStart, undo);
        note.setLength (juce::jmax (static_cast<juce::int64> (1), newEnd - newStart), undo);
    }
}

void legato (const std::vector<Note>& notes, juce::UndoManager* undo)
{
    std::vector<juce::int64> starts;
    for (const Note& note : notes)
    {
        starts.push_back (note.getStart());
    }
    std::sort (starts.begin(), starts.end());

    for (Note note : notes)
    {
        const auto next = std::upper_bound (starts.begin(), starts.end(), note.getStart());
        if (next != starts.end())
        {
            note.setLength (*next - note.getStart(), undo);
        }
    }
}

std::vector<Note> chop (NoteList list, const std::vector<Note>& notes, juce::int64 step, juce::UndoManager* undo)
{
    step = juce::jmax (static_cast<juce::int64> (1), step);
    std::vector<Note> pieces (notes.begin(), notes.end());
    for (Note note : notes)
    {
        const juce::int64 start = note.getStart();
        const juce::int64 end = start + note.getLength();
        if (note.getLength() <= step)
            continue;

        note.setLength (step, undo);
        for (juce::int64 tick = start + step; tick < end; tick += step)
        {
            pieces.push_back (addCopy (list, note, tick, juce::jmin (step, end - tick), undo));
        }
    }
    return pieces;
}

std::vector<Note> slice (NoteList list, const std::vector<Note>& notes, juce::int64 tick, juce::UndoManager* undo)
{
    std::vector<Note> pieces;
    for (Note note : notes)
    {
        const juce::int64 start = note.getStart();
        const juce::int64 end = start + note.getLength();
        if (tick <= start || tick >= end)
            continue;

        note.setLength (tick - start, undo);
        pieces.push_back (addCopy (list, note, tick, end - tick, undo));
    }
    return pieces;
}

void flipTime (const std::vector<Note>& notes, juce::UndoManager* undo)
{
    if (notes.empty())
        return;

    juce::int64 first = notes.front().getStart();
    for (const Note& note : notes)
    {
        first = juce::jmin (first, note.getStart());
    }
    const juce::int64 last = findEnd (notes);
    for (Note note : notes)
    {
        note.setStart (first + last - note.getStart() - note.getLength(), undo);
    }
}

void flipPitch (const std::vector<Note>& notes, juce::UndoManager* undo)
{
    if (notes.empty())
        return;

    int lowest = 127;
    int highest = 0;
    for (const Note& note : notes)
    {
        lowest = juce::jmin (lowest, note.getKey());
        highest = juce::jmax (highest, note.getKey());
    }
    for (Note note : notes)
    {
        note.setKey (lowest + highest - note.getKey(), undo);
    }
}

void randomize (const std::vector<Note>& notes, const RandomOptions& options, juce::UndoManager* undo)
{
    juce::Random random (options.seed);
    const auto spread = [&random] (double amount) { return (random.nextDouble() * 2.0 - 1.0) * amount; };
    for (Note note : notes)
    {
        const double timing = spread (static_cast<double> (options.timing));
        const double velocity = spread (options.velocity);
        const double length = spread (options.length);
        note.setStart (note.getStart() + static_cast<juce::int64> (std::llround (timing)), undo);
        note.setVelocity (juce::jlimit (0.01f, 1.0f, note.getVelocity() + static_cast<float> (velocity)), undo);
        const double newLength = static_cast<double> (note.getLength()) * (1.0 + length);
        note.setLength (juce::jmax (static_cast<juce::int64> (1), static_cast<juce::int64> (std::llround (newLength))), undo);
    }
}

juce::StringArray getChordNames()
{
    return {TRANS ("Major"),
            TRANS ("Minor"),
            "7",
            "maj7",
            "m7",
            "sus2",
            "sus4",
            TRANS ("Diminished"),
            TRANS ("Augmented"),
            TRANS ("Power chord"),
            TRANS ("Triad in the scale"),
            TRANS ("Seventh chord in the scale")};
}

std::vector<int> getChordKeys (int root, Chord chord, const Scale& scale)
{
    std::vector<int> steps;
    switch (chord)
    {
    case Chord::Major:
        steps = {0, 4, 7};
        break;
    case Chord::Minor:
        steps = {0, 3, 7};
        break;
    case Chord::Seventh:
        steps = {0, 4, 7, 10};
        break;
    case Chord::MajorSeventh:
        steps = {0, 4, 7, 11};
        break;
    case Chord::MinorSeventh:
        steps = {0, 3, 7, 10};
        break;
    case Chord::Sus2:
        steps = {0, 2, 7};
        break;
    case Chord::Sus4:
        steps = {0, 5, 7};
        break;
    case Chord::Diminished:
        steps = {0, 3, 6};
        break;
    case Chord::Augmented:
        steps = {0, 4, 8};
        break;
    case Chord::Power:
        steps = {0, 7, 12};
        break;
    case Chord::ScaleTriad:
    case Chord::ScaleSeventh:
    {
        const Scale used = scale.isActive() ? scale : Scale (0, root % 12);
        const int count = chord == Chord::ScaleTriad ? 3 : 4;
        for (int i = 0; i < count; ++i)
        {
            steps.push_back (stepInScale (root, i * 2, used) - root);
        }
        break;
    }
    }

    std::vector<int> keys;
    for (const int step : steps)
    {
        if (juce::isPositiveAndBelow (root + step, 128))
        {
            keys.push_back (root + step);
        }
    }
    return keys;
}

std::vector<Note> arpeggiate (NoteList list, const std::vector<Note>& notes, const ArpOptions& options, juce::UndoManager* undo)
{
    const juce::int64 step = juce::jmax (static_cast<juce::int64> (1), options.step);
    const juce::int64 length = juce::jmax (static_cast<juce::int64> (1), static_cast<juce::int64> (std::llround (step * options.gate)));
    juce::Random random (options.seed);
    std::vector<Note> result;
    for (const auto& [start, group] : groupByStart (notes))
    {
        std::vector<int> keys;
        for (int octave = 0; octave < juce::jmax (1, options.octaves); ++octave)
        {
            for (const Note& note : group)
            {
                if (note.getKey() + octave * 12 < 128)
                {
                    keys.push_back (note.getKey() + octave * 12);
                }
            }
        }
        std::sort (keys.begin(), keys.end());
        keys.erase (std::unique (keys.begin(), keys.end()), keys.end());

        std::vector<int> run = keys;
        if (options.order == ArpOptions::Order::Down)
        {
            std::reverse (run.begin(), run.end());
        }
        if (options.order == ArpOptions::Order::UpDown && keys.size() > 2)
        {
            run.insert (run.end(), keys.rbegin() + 1, keys.rend() - 1);
        }

        const juce::int64 end = findEnd (group);
        const Note& model = group.front();
        for (juce::int64 tick = start, index = 0; tick < end; tick += step, ++index)
        {
            const int key = options.order == ArpOptions::Order::Random
                                ? keys[static_cast<size_t> (random.nextInt (static_cast<int> (keys.size())))]
                                : run[static_cast<size_t> (index) % run.size()];
            Note note = addCopy (list, model, tick, juce::jmin (length, end - tick), undo);
            note.setKey (key, nullptr);
            result.push_back (note);
        }
        for (const Note& note : group)
        {
            list.removeNote (note, undo);
        }
    }
    return result;
}

int findNearestKeyInScale (int key, const Scale& scale)
{
    for (int distance = 0; distance < 12; ++distance)
    {
        for (const int candidate : {key - distance, key + distance})
        {
            if (juce::isPositiveAndBelow (candidate, 128) && scale.contains (candidate))
                return candidate;
        }
    }
    return key;
}

void limitToScale (const std::vector<Note>& notes, const Scale& scale, juce::UndoManager* undo)
{
    for (Note note : notes)
    {
        const int key = findNearestKeyInScale (note.getKey(), scale);
        if (key != note.getKey())
        {
            note.setKey (key, undo);
        }
    }
}
} // namespace syntra::notetools
