#include "notation/SheetConversion.h"

#include "model/SheetGrid.h"
#include "notation/KeySignatures.h"
#include "notation/WrittenScore.h"
#include "ui/Scale.h"

#include <algorithm>
#include <map>

namespace syntra
{
namespace
{
    constexpr int kLowHand = 53;
    constexpr int kHighHand = 67;
    constexpr int kBassClefPitch = 57;
    constexpr int kHandPercent = 10;
    constexpr juce::int64 kSimilarLength = kPpq / 4;

    juce::int64 getEnd (const Note& note) { return note.getStart() + note.getLength(); }

    void removeExpression (NoteList list, juce::UndoManager* undo, SheetConversion& report)
    {
        for (Note& note : list.getNotes())
        {
            ++report.numNotes;
            if (note.isSlide())
            {
                note.setSlide (false, undo);
                ++report.numSlides;
            }
            if (note.getFinePitch() != 0.0f)
            {
                note.setFinePitch (0.0f, undo);
                ++report.numDetuned;
            }
            note.setVoice (0, undo);
            note.setAccidental (std::nullopt, undo);
            note.getTree().removeProperty (ids::staff, undo);
        }
    }

    juce::String chooseClefFor (const NoteList& list, const Channel& channel)
    {
        const std::vector<Note> notes = list.getNotes();
        const juce::String clef = getWrittenClef (list, channel);
        if (clef == "percussion" || clef == "grand" || notes.empty())
            return clef;

        const std::ptrdiff_t numLow = std::ranges::count_if (notes, [] (const Note& note) { return note.getKey() < kLowHand; });
        const std::ptrdiff_t numHigh = std::ranges::count_if (notes, [] (const Note& note) { return note.getKey() > kHighHand; });
        if (juce::jmin (numLow, numHigh) * 100 >= std::ssize (notes) * kHandPercent)
            return "grand";

        int sum = 0;
        for (const Note& note : notes)
        {
            sum += note.getKey();
        }
        return sum < kBassClefPitch * static_cast<int> (notes.size()) ? "bass" : clef == "bass" ? "treble" : clef;
    }

    struct Group
    {
        juce::int64 start = 0;
        juce::int64 end = 0;
        std::vector<Note> notes;

        double getPitch() const
        {
            int sum = 0;
            for (const Note& note : notes)
            {
                sum += note.getKey();
            }
            return static_cast<double> (sum) / static_cast<double> (notes.size());
        }
    };

    std::vector<Group> createGroups (const std::vector<Note>& notes)
    {
        std::map<juce::int64, std::vector<Note>> starts;
        for (const Note& note : notes)
        {
            starts[note.getStart()].push_back (note);
        }

        std::vector<Group> groups;
        for (auto& [start, chord] : starts)
        {
            std::ranges::sort (chord, std::ranges::greater(), &Note::getLength);
            for (const Note& note : chord)
            {
                const bool joins = !groups.empty() && groups.back().start == start && groups.back().end - getEnd (note) <= kSimilarLength;
                if (!joins)
                {
                    groups.push_back ({start, getEnd (note), {}});
                }
                groups.back().notes.push_back (note);
            }
        }
        return groups;
    }

    void fillGaps (std::vector<Group>& groups, bool isDrums)
    {
        for (Group& group : groups)
        {
            const std::vector<Group>::const_iterator next =
                std::ranges::find_if (groups, [&group] (const Group& other) { return other.start > group.start; });
            const juce::int64 beatEnd = (group.start / kPpq + 1) * kPpq;
            const juce::int64 limit = next != groups.end() ? juce::jmin (next->start, isDrums ? beatEnd : next->start) : beatEnd;
            const juce::int64 gap = limit - group.end;
            if (isDrums || (gap > 0 && gap <= (group.end - group.start) / 2))
            {
                group.end = limit;
            }
        }
    }

    void chooseVoices (std::vector<Group>& groups, bool isDrums, juce::UndoManager* undo)
    {
        for (Group& group : groups)
        {
            const bool isBelow = !isDrums && std::ranges::any_of (groups, [&group] (const Group& other)
                                                                  { return other.start < group.end && group.start < other.end &&
                                                                           other.getPitch() > group.getPitch(); });
            for (Note& note : group.notes)
            {
                note.setLength (group.end - group.start, undo);
                note.setVoice (isBelow ? 1 : 0, undo);
            }
        }
    }

    void arrange (NoteList list, const juce::String& clef, juce::UndoManager* undo)
    {
        const bool isGrand = clef == "grand";
        for (int staff = 0; staff < (isGrand ? 2 : 1); ++staff)
        {
            std::vector<Note> notes = list.getNotes();
            std::erase_if (notes, [staff, isGrand] (const Note& note) { return getWrittenStaff (note, isGrand) != staff; });
            std::vector<Group> groups = createGroups (notes);
            fillGaps (groups, clef == "percussion");
            chooseVoices (groups, clef == "percussion", undo);
            for (Note& note : notes)
            {
                if (isGrand)
                {
                    note.setStaff (staff, undo);
                }
            }
        }
    }

    int chooseKeySignature (Project& project, const Pattern& pattern)
    {
        std::vector<int> keys;
        std::vector<int> suggestions;
        for (const NoteList& list : pattern.getNoteLists())
        {
            const Channel channel = project.findChannel (list.getChannelId());
            if (!channel.isValid() || getWrittenClef (list, channel) == "percussion")
                continue;

            for (const Note& note : list.getNotes())
            {
                keys.push_back (note.getKey());
            }
            const Scale scale = Scale::loadForChannel (project.getUiState(), channel.getId());
            if (list.getKeySig() != 0)
            {
                suggestions.push_back (list.getKeySig());
            }
            if (scale.isActive())
            {
                suggestions.push_back (getKeySignature (scale));
            }
        }
        return keys.empty() ? getKeySignature (pattern) : findKeySignature (keys, suggestions);
    }
} // namespace

SheetConversion convertToSheet (Project& project, Pattern pattern, juce::UndoManager* undo)
{
    SheetConversion counts;
    for (NoteList& list : pattern.getNoteLists())
    {
        const Channel channel = project.findChannel (list.getChannelId());
        if (!channel.isValid())
            continue;

        const juce::String clef = chooseClefFor (list, channel);
        removeExpression (list, undo, counts);
        counts.numMoved += fitToSheet (list, undo);
        arrange (list, clef, undo);
        list.setClef (clef, undo);
    }

    const int fifths = chooseKeySignature (project, pattern);
    for (NoteList& list : pattern.getNoteLists())
    {
        list.setKeySig (fifths, undo);
    }
    pattern.setSheetMusic (true, undo);
    return counts;
}

SheetConversion previewSheetConversion (const Project& project, const Pattern& pattern)
{
    Project copy (project.getStateCopy());
    return convertToSheet (copy, copy.findPattern (pattern.getId()), nullptr);
}

void convertToPianoRoll (Pattern pattern, juce::UndoManager* undo) { pattern.setSheetMusic (false, undo); }
} // namespace syntra
