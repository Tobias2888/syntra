#include "ui/SheetCanvas.h"

#include "model/SheetGrid.h"
#include "notation/KeySignatures.h"
#include "ui/ChannelActions.h"
#include "ui/NameText.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace syntra
{
namespace
{
    constexpr int kScrollBarSize = 12;
    constexpr float kPageGap = 22.0f;
    constexpr float kSmallestScale = 0.4f;
    constexpr float kLargestScale = 5.0f;
    constexpr float kLargestFit = 2.2f;
    constexpr float kUnitsPerSpace = 250.0f;
    constexpr float kDragDistance = 3.0f;
    constexpr float kWheelStep = 300.0f;
    constexpr float kScrollMargin = 40.0f;
    constexpr int kRefreshHz = 30;
    constexpr juce::uint32 kPreviewMs = 260;
    constexpr float kVelocity = 0.78f;
    constexpr char32_t kNoteHead = 0xE0A4;
    constexpr int kOctave = 12;

    const juce::Colour kPaper (0xffffffff);
    const juce::Colour kInk (0xff000000);
    const juce::Colour kMutedInk (0xffa0a0a0);
    const std::array<juce::Colour, 2> kVoiceColours{juce::Colour (0xff0065bf), juce::Colour (0xff007f00)};

    juce::int64 getEnd (const Note& note) { return note.getStart() + note.getLength(); }

    std::optional<int> findKitKey (int diatonic)
    {
        static constexpr std::array<int, 16> kKitKeys{36, 38, 42, 49, 51, 45, 48, 41, 44, 54, 56, 37, 39, 46, 53, 70};
        for (const int key : kKitKeys)
        {
            const DrumSign sign = getDrumSign (key);
            if (getDiatonic ({sign.step, 0, sign.octave}) == diatonic)
                return key;
        }
        return std::nullopt;
    }

    juce::Range<juce::int64> getSpan (const std::vector<Note>& notes)
    {
        juce::Range<juce::int64> span (notes.front().getStart(), getEnd (notes.front()));
        for (const Note& note : notes)
        {
            span = span.getUnionWith ({note.getStart(), getEnd (note)});
        }
        return span;
    }
} // namespace

juce::int64 SheetTools::getLength() const
{
    if (isTriplet)
        return value * 2 / 3;

    return isDotted ? value * 3 / 2 : value;
}

void SheetTools::adopt (juce::int64 length)
{
    for (juce::int64 each = kPpq * 4; each >= kSheetStep; each /= 2)
    {
        SheetTools candidate;
        candidate.value = each;
        for (const std::pair<bool, bool>& kind : {std::pair (false, false), std::pair (true, false), std::pair (false, true)})
        {
            candidate.isDotted = kind.first;
            candidate.isTriplet = kind.second;
            if (candidate.getLength() != length || (candidate.isTriplet && !candidate.canBeTriplet()))
                continue;

            value = each;
            isDotted = kind.first;
            isTriplet = kind.second;
            return;
        }
    }
}

SheetCanvas::SheetCanvas (UiContext& c) : context (c)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    for (juce::ScrollBar* bar : {&horizontal, &vertical})
    {
        bar->setAutoHide (false);
        bar->addListener (this);
        addAndMakeVisible (*bar);
    }
    addChildComponent (playLine);
    ghostHead = renderer.getSymbol (kNoteHead);
    context.addNoteListener (this);
    startTimerHz (kRefreshHz);
}

SheetCanvas::~SheetCanvas()
{
    stopTimer();
    stopPreview();
    context.removeNoteListener (this);
}

void SheetCanvas::refresh()
{
    const Pattern pattern = context.getSelectedPattern();
    ghost.reset();
    written = pattern.isSheetMusic() ? createWrittenScore (context.project, pattern) : WrittenScore();
    if (shownPattern != pattern.getId())
    {
        shownPattern = pattern.getId();
        cursor.reset();
        scroll = {};
        rest.reset();
    }

    draw();
    std::erase_if (selection, [this] (const Note& note) { return std::ranges::find (written.notes, note) == written.notes.end(); });
    if (cursor.has_value())
    {
        const juce::String selected = context.getSelectedChannel().getId();
        if (cursor->channelId != selected && findPart (selected) >= 0)
        {
            cursor->channelId = selected;
            cursor->staff = 0;
        }
        if (findPart (cursor->channelId) < 0)
        {
            cursor.reset();
        }
    }
    updateSelectedSymbols();
    if (fitsWidth)
    {
        fitWidth();
    }
    updateScrollBars();
    if (cursor.has_value())
    {
        moveTo (cursor->tick);
    }
    changed();
}

void SheetCanvas::draw()
{
    std::vector<ScoreSymbol> symbols;
    const juce::String xml = written.parts.empty() ? juce::String() : createScoreXml (written.score, &symbols)->toString();
    if (std::exchange (shownXml, xml) == xml)
        return;

    std::vector<SheetPage> sheets;
    error = xml.isEmpty() ? juce::String() : renderer.renderXml (xml, written.score.countStaves(), sheets).getErrorMessage();
    geometry.update (written, sheets, std::move (symbols));
    pages.clear();
    for (SheetPage& sheet : sheets)
    {
        std::vector<juce::Rectangle<float>> bounds;
        for (const SheetShape& shape : sheet.shapes)
        {
            bounds.push_back (shape.path.getBounds().expanded (shape.strokeWidth + 0.5f));
        }
        pages.push_back ({std::move (sheet), std::move (bounds)});
    }
}

void SheetCanvas::changed()
{
    repaint();
    juce::NullCheckedInvocation::invoke (onStateChanged);
}

int SheetCanvas::findPart (const juce::String& channelId) const
{
    const std::vector<WrittenPart>::const_iterator part = std::ranges::find (written.parts, channelId, &WrittenPart::channelId);
    return part != written.parts.end() ? static_cast<int> (std::distance (written.parts.begin(), part)) : -1;
}

const WrittenPart* SheetCanvas::getPart (const juce::String& channelId) const
{
    const int index = findPart (channelId);
    return index >= 0 ? &written.parts[static_cast<size_t> (index)] : nullptr;
}

bool SheetCanvas::isGrand (const juce::String& channelId) const
{
    const WrittenPart* part = getPart (channelId);
    return part != nullptr && part->clef == "grand";
}

juce::String SheetCanvas::getChannelId (const Note& note) const { return NoteList (note.getTree().getParent()).getChannelId(); }

std::optional<SheetLane> SheetCanvas::createLane (const juce::String& channelId, int staff, int voice, juce::UndoManager* undo) const
{
    Pattern pattern = context.getSelectedPattern();
    if (!pattern.isValid() || findPart (channelId) < 0)
        return std::nullopt;

    return SheetLane{pattern.getNoteList (channelId, true, undo), staff, voice, isGrand (channelId)};
}

int SheetCanvas::getStoredKey (const juce::String& channelId, int key) const
{
    const WrittenPart* part = getPart (channelId);
    if (part == nullptr || !part->drumKey.has_value())
        return key;

    Pattern pattern = context.getSelectedPattern();
    const std::vector<Note> notes = pattern.getNoteList (channelId, false, nullptr).getNotes();
    return notes.empty() ? kStepKey : notes.front().getKey();
}

std::optional<SheetInput> SheetCanvas::getInput (const SheetSpot& spot) const
{
    const WrittenPart& part = written.parts[static_cast<size_t> (spot.part)];
    const int diatonic = SheetGeometry::getTopDiatonic (geometry.getClef (spot.part, spot.staff)) - spot.line;
    SheetInput input{spot.tick, tools.getLength(), 0, kVelocity};
    if (part.isDrums())
    {
        const std::optional<int> kitKey = part.drumKey.has_value() ? part.drumKey : findKitKey (diatonic);
        input.key = getStoredKey (part.channelId, kitKey.value_or (0));
        return kitKey.has_value() ? std::optional<SheetInput> (input) : std::nullopt;
    }
    if (diatonic < 0)
        return std::nullopt;

    const int fifths = written.score.fifths;
    const int alter = tools.accidental.value_or (getKeyAlter (diatonic, fifths));
    input.key = getNaturalKey (diatonic) + alter;
    if (!juce::isPositiveAndBelow (input.key, 128))
        return std::nullopt;
    if (tools.accidental.has_value() || getDiatonic (spellKey (input.key, fifths)) != diatonic)
    {
        input.accidental = alter;
    }
    return input;
}

void SheetCanvas::writeAt (const juce::String& channelId, int staff, SheetInput input, bool addsToChord)
{
    juce::UndoManager* undo = context.beginEdit (TRANS ("Write note"));
    const std::optional<SheetLane> lane = createLane (channelId, staff, tools.voice, undo);
    if (!lane.has_value())
        return;

    const Note note = writeNote (*lane, input, addsToChord, undo);
    extendToMeasure (context.getSelectedPattern(), getEnd (note), getMeasure(), undo);
    tools.accidental.reset();
    chordStart = note.getStart();
    rest.reset();
    selection = addsToChord ? lane->getChordAt (note.getStart()) : std::vector<Note>{note};
    cursor = Cursor{channelId, staff, getEnd (note)};
    ghost.reset();
    changed();
}

void SheetCanvas::writeAtSpot (const SheetSpot& spot)
{
    const std::optional<SheetInput> input = getInput (spot);
    if (!input.has_value())
        return;

    const juce::String channelId = written.parts[static_cast<size_t> (spot.part)].channelId;
    context.selectChannel (channelId);
    writeAt (channelId, spot.staff, *input, true);
    preview (channelId, input->key);
}

void SheetCanvas::noteChanged (const juce::String& channelId, int key, bool isDown)
{
    if (isPreviewing)
        return;
    if (!isDown)
    {
        heldKeys.erase (key);
        return;
    }

    const bool joins = !heldKeys.empty() && chordStart.has_value();
    heldKeys.insert (key);
    if (!cursor.has_value() || cursor->channelId != channelId || context.recording.isArmed() || !isShowing())
        return;

    writeKey (key, joins);
}

void SheetCanvas::writeKey (int key, bool joinsChord)
{
    if (!cursor.has_value())
        return;

    const Cursor target = *cursor;
    const juce::int64 start = joinsChord ? chordStart.value_or (target.tick) : target.tick;
    writeAt (target.channelId, target.staff, {start, tools.getLength(), getStoredKey (target.channelId, key), kVelocity}, joinsChord);
}

void SheetCanvas::startWriting()
{
    if (written.parts.empty())
        return;

    Cursor start{written.parts.front().channelId};
    if (findPart (context.getSelectedChannel().getId()) >= 0)
    {
        start.channelId = context.getSelectedChannel().getId();
    }
    if (rest.has_value())
    {
        start = {rest->channelId, rest->staff, rest->start};
        tools.voice = rest->voice;
    }
    else if (!selection.empty())
    {
        const Note& first = *std::ranges::min_element (selection, {}, &Note::getStart);
        start = {getChannelId (first), getWrittenStaff (first, isGrand (getChannelId (first))), first.getStart()};
        tools.voice = first.getVoice();
    }
    cursor = start;
    chordStart.reset();
    heldKeys.clear();
    context.selectChannel (start.channelId);
    changed();
}

void SheetCanvas::stopWriting()
{
    cursor.reset();
    ghost.reset();
    chordStart.reset();
    tools.accidental.reset();
    changed();
}

void SheetCanvas::applyLength()
{
    if (cursor.has_value() || selection.empty())
    {
        changed();
        return;
    }

    juce::UndoManager* undo = context.beginEdit (TRANS ("Change note length"));
    std::vector<Note> ordered (selection);
    std::ranges::sort (ordered, {}, &Note::getStart);
    for (const Note& note : ordered)
    {
        if (!note.getTree().getParent().isValid())
            continue;

        const SheetLane lane = getLane (note, isGrand (getChannelId (note)));
        changeLength (lane, note.getStart(), tools.getLength(), undo);
        extendToMeasure (context.getSelectedPattern(), getEnd (note), getMeasure(), undo);
    }
    changed();
}

void SheetCanvas::chooseValue (juce::int64 value)
{
    tools.value = value;
    tools.isDotted = false;
    tools.isTriplet = tools.isTriplet && cursor.has_value() && tools.canBeTriplet();
    applyLength();
}

void SheetCanvas::toggleDot()
{
    if (!tools.canBeDotted())
        return;

    tools.isDotted = !tools.isDotted;
    applyLength();
}

void SheetCanvas::toggleTriplet()
{
    if (!tools.canBeTriplet())
        return;

    tools.isTriplet = !tools.isTriplet;
    tools.isDotted = false;
    applyLength();
}

void SheetCanvas::chooseAccidental (int alter)
{
    if (cursor.has_value() || selection.empty())
    {
        tools.accidental = tools.accidental == alter ? std::nullopt : std::optional<int> (alter);
        changed();
        return;
    }

    std::vector<Note> notes (selection);
    std::erase_if (notes, [this] (const Note& note) { return getPart (getChannelId (note))->isDrums(); });
    if (notes.empty())
        return;

    setAccidental (notes, alter, written.score.fifths, context.beginEdit (TRANS ("Change accidental")));
    preview (getChannelId (notes.front()), notes.front().getKey());
}

bool SheetCanvas::showsAccidental (int alter) const
{
    if (cursor.has_value() || selection.empty())
        return tools.accidental == alter;

    return std::ranges::all_of (selection, [this, alter] (const Note& note) { return hasAccidental (note, alter, written.score.fifths); });
}

void SheetCanvas::chooseVoice (int voice)
{
    tools.voice = voice;
    if (!cursor.has_value() && !selection.empty())
    {
        juce::UndoManager* undo = context.beginEdit (TRANS ("Change voice"));
        std::map<juce::String, std::vector<Note>> parts;
        for (const Note& note : selection)
        {
            parts[getChannelId (note)].push_back (note);
        }
        for (auto& [channelId, notes] : parts)
        {
            moveToVoice (notes, voice, isGrand (channelId), undo);
        }
    }
    changed();
}

void SheetCanvas::writeRest()
{
    if (!cursor.has_value())
    {
        deleteSelection (TRANS ("Replace with rests"));
        return;
    }

    juce::UndoManager* undo = context.beginEdit (TRANS ("Write rest"));
    const std::optional<SheetLane> lane = createLane (cursor->channelId, cursor->staff, tools.voice, undo);
    if (!lane.has_value())
        return;

    const juce::int64 end = cursor->tick + tools.getLength();
    clearSpan (*lane, {cursor->tick, end}, undo);
    extendToMeasure (context.getSelectedPattern(), end, getMeasure(), undo);
    selection.clear();
    chordStart.reset();
    cursor->tick = end;
    changed();
}

void SheetCanvas::tie()
{
    if (selection.empty())
        return;

    if (!cursor.has_value())
    {
        std::map<bool, std::vector<Note>> notes;
        for (const Note& note : selection)
        {
            notes[isGrand (getChannelId (note))].push_back (note);
        }
        juce::UndoManager* undo = context.beginEdit (TRANS ("Tie notes"));
        for (const auto& [grand, each] : notes)
        {
            tieToNext (each, grand, undo);
        }
        return;
    }

    const Note first = selection.front();
    const SheetLane lane = getLane (first, isGrand (cursor->channelId));
    const juce::int64 length = first.getLength() + tools.getLength();
    juce::UndoManager* undo = context.beginEdit (TRANS ("Tie notes"));
    changeLength (lane, first.getStart(), length, undo);
    extendToMeasure (context.getSelectedPattern(), first.getStart() + length, getMeasure(), undo);
    cursor->tick = first.getStart() + length;
    changed();
}

void SheetCanvas::addMeasure()
{
    Pattern pattern = context.getSelectedPattern();
    if (!pattern.isValid())
        return;

    const juce::int64 end = written.score.numMeasures * getMeasure();
    pattern.setLengthTicks (end + getMeasure(), context.beginEdit (TRANS ("Add bar")));
}

void SheetCanvas::removeMeasure()
{
    Pattern pattern = context.getSelectedPattern();
    if (!pattern.isValid() || written.score.numMeasures < 2)
        return;

    juce::UndoManager* undo = context.beginEdit (TRANS ("Remove last bar"));
    const juce::int64 end = (written.score.numMeasures - 1) * getMeasure();
    for (NoteList& list : pattern.getNoteLists())
    {
        for (Note& note : list.getNotes())
        {
            if (note.getStart() >= end)
            {
                list.removeNote (note, undo);
            }
            else if (getEnd (note) > end)
            {
                note.setLength (end - note.getStart(), undo);
            }
        }
    }
    pattern.setLengthTicks (end, undo);
    if (cursor.has_value())
    {
        cursor->tick = juce::jmin (cursor->tick, end);
    }
}

void SheetCanvas::setKeySignature (int fifths)
{
    juce::UndoManager* undo = context.beginEdit (TRANS ("Key signature"));
    for (NoteList& list : context.getSelectedPattern().getNoteLists())
    {
        list.setKeySig (fifths, undo);
    }
}

juce::String SheetCanvas::getClef() const
{
    const WrittenPart* part = getPart (context.getSelectedChannel().getId());
    return part != nullptr ? part->clef : juce::String();
}

void SheetCanvas::setClef (const juce::String& clef)
{
    const juce::String channelId = context.getSelectedChannel().getId();
    if (findPart (channelId) < 0 || getClef() == clef)
        return;

    if (cursor.has_value())
    {
        cursor->staff = 0;
    }
    context.getSelectedPattern().getNoteList (channelId, true, nullptr).setClef (clef, context.beginEdit (TRANS ("Clef")));
}

void SheetCanvas::select (std::vector<Note> notes)
{
    selection = std::move (notes);
    rest.reset();
    updateSelectedSymbols();
    if (!selection.empty())
    {
        tools.adopt (selection.front().getLength());
        tools.voice = selection.front().getVoice();
    }
    changed();
}

void SheetCanvas::updateSelectedSymbols()
{
    selectedSymbols.clear();
    const std::vector<ScoreSymbol>& symbols = geometry.getSymbols();
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        const ScoreSymbol& symbol = symbols[i];
        const bool isChosenNote =
            !symbol.isRest() && std::ranges::find (selection, written.notes[static_cast<size_t> (symbol.note)]) != selection.end();
        const bool isChosenRest = symbol.isRest() && rest.has_value() && findPart (rest->channelId) == symbol.part &&
                                  rest->staff == symbol.staff && rest->voice == symbol.voice && rest->start == symbol.start;
        if (isChosenNote || isChosenRest)
        {
            selectedSymbols.insert (i);
        }
    }
}

std::optional<size_t> SheetCanvas::getFocusedSymbol() const
{
    return selectedSymbols.empty() ? std::nullopt : std::optional<size_t> (*selectedSymbols.begin());
}

void SheetCanvas::selectThrough (const Note& note)
{
    const juce::String channelId = getChannelId (note);
    const bool grand = isGrand (channelId);
    std::vector<Note> all (selection);
    all.push_back (note);
    const juce::Range<juce::int64> span = getSpan (all);
    std::vector<Note> chosen;
    for (const Note& each : written.notes)
    {
        const bool isIncluded = getChannelId (each) == channelId && getWrittenStaff (each, grand) == getWrittenStaff (note, grand) &&
                                each.getStart() >= span.getStart() && each.getStart() < span.getEnd();
        if (isIncluded)
        {
            chosen.push_back (each);
        }
    }
    select (chosen);
}

void SheetCanvas::selectSymbol (size_t index, const juce::ModifierKeys& mods)
{
    const ScoreSymbol& symbol = geometry.getSymbols()[index];
    const juce::String channelId = written.parts[static_cast<size_t> (symbol.part)].channelId;
    context.selectChannel (channelId);
    if (symbol.isRest())
    {
        select ({});
        rest = RestChoice{channelId, symbol.staff, symbol.voice, symbol.start, symbol.ticks};
        tools.voice = symbol.voice;
        updateSelectedSymbols();
        changed();
    }
    else
    {
        const Note note = written.notes[static_cast<size_t> (symbol.note)];
        const std::vector<Note>::iterator known = std::ranges::find (selection, note);
        if (mods.isShiftDown() && !selection.empty())
        {
            selectThrough (note);
        }
        else if (mods.isCommandDown())
        {
            std::vector<Note> notes (selection);
            if (std::erase (notes, note) == 0)
            {
                notes.push_back (note);
            }
            select (notes);
        }
        else if (known == selection.end())
        {
            select ({note});
        }
        preview (channelId, note.getKey());
    }

    const TransportState transport = context.engine.getTransportState();
    if (!transport.playing && transport.mode == PlayMode::Pattern)
    {
        context.engine.setPositionTicks (symbol.start);
    }
}

void SheetCanvas::selectSymbols (const std::vector<size_t>& found)
{
    std::vector<Note> notes;
    for (const size_t index : found)
    {
        const ScoreSymbol& symbol = geometry.getSymbols()[index];
        if (symbol.isRest())
            continue;

        const Note& note = written.notes[static_cast<size_t> (symbol.note)];
        if (std::ranges::find (notes, note) == notes.end())
        {
            notes.push_back (note);
        }
    }
    select (notes);
}

bool SheetCanvas::stepSelection (int direction, bool extends)
{
    const std::vector<ScoreSymbol>& symbols = geometry.getSymbols();
    if (symbols.empty())
        return false;
    if (selectedSymbols.empty())
    {
        selectSymbol (0, {});
        return true;
    }

    const ScoreSymbol& current = symbols[direction > 0 ? *selectedSymbols.rbegin() : *selectedSymbols.begin()];
    std::optional<size_t> nearest;
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        const ScoreSymbol& symbol = symbols[i];
        const bool isSameLane = symbol.part == current.part && symbol.staff == current.staff && symbol.voice == current.voice;
        const juce::int64 distance = (symbol.start - current.start) * direction;
        const bool isSameNote = !symbol.isRest() && symbol.note == current.note;
        if (!isSameLane || distance <= 0 || isSameNote || (extends && symbol.isRest()))
            continue;
        if (!nearest.has_value() || distance < (symbols[*nearest].start - current.start) * direction)
        {
            nearest = i;
        }
    }
    if (!nearest.has_value())
        return true;

    if (!extends)
    {
        selection.clear();
    }
    selectSymbol (*nearest, extends ? juce::ModifierKeys (juce::ModifierKeys::shiftModifier) : juce::ModifierKeys());
    moveTo (symbols[*nearest].start);
    return true;
}

bool SheetCanvas::moveCursor (int direction)
{
    const int part = findPart (cursor->channelId);
    std::set<juce::int64> ticks{0, written.score.numMeasures * getMeasure()};
    for (int measure = 0; measure < written.score.numMeasures; ++measure)
    {
        ticks.insert (measure * getMeasure());
    }
    for (const ScoreSymbol& symbol : geometry.getSymbols())
    {
        if (symbol.part == part && symbol.staff == cursor->staff)
        {
            ticks.insert (symbol.start);
        }
    }

    const std::set<juce::int64>::const_iterator next = ticks.upper_bound (cursor->tick);
    const std::set<juce::int64>::const_iterator here = ticks.lower_bound (cursor->tick);
    if (direction > 0 && next != ticks.end())
    {
        cursor->tick = *next;
    }
    if (direction < 0 && here != ticks.begin())
    {
        cursor->tick = *std::prev (here);
    }
    chordStart.reset();
    selection.clear();
    updateSelectedSymbols();
    moveTo (cursor->tick);
    changed();
    return true;
}

bool SheetCanvas::movePitch (int direction, const juce::ModifierKeys& mods)
{
    std::map<bool, std::vector<Note>> notes;
    for (const Note& note : selection)
    {
        const WrittenPart* part = getPart (getChannelId (note));
        if (part != nullptr && !part->drumKey.has_value())
        {
            notes[part->isDrums()].push_back (note);
        }
    }
    if (notes.empty())
        return !selection.empty();

    juce::UndoManager* undo = context.beginEdit (TRANS ("Transpose notes"));
    for (auto& [isDrums, each] : notes)
    {
        if (mods.isAltDown() && !isDrums)
        {
            moveDiatonic (each, direction, written.score.fifths, undo);
        }
        else
        {
            moveChromatic (each, direction * (mods.isCommandDown() ? kOctave : 1), written.score.fifths, undo);
        }
    }
    const Note& first = notes.begin()->second.front();
    preview (getChannelId (first), first.getKey());
    return true;
}

bool SheetCanvas::arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
{
    if (direction.y != 0)
        return movePitch (-direction.y, mods);
    if (!cursor.has_value() && selectedSymbols.empty())
    {
        const TransportState transport = context.engine.getTransportState();
        if (transport.playing)
        {
            context.skip (direction.x);
            return true;
        }
    }

    return cursor.has_value() ? moveCursor (direction.x) : stepSelection (direction.x, mods.isShiftDown());
}

bool SheetCanvas::escapePressed()
{
    if (cursor.has_value())
    {
        stopWriting();
        return true;
    }
    if (selection.empty() && !rest.has_value())
        return false;

    select ({});
    return true;
}

void SheetCanvas::deleteSelection (const juce::String& name)
{
    if (selection.empty())
        return;

    juce::UndoManager* undo = context.beginEdit (name);
    const Note first = *std::ranges::min_element (selection, {}, &Note::getStart);
    const juce::int64 start = first.getStart();
    for (const Note& note : selection)
    {
        NoteList (note.getTree().getParent()).removeNote (note, undo);
    }
    selection.clear();
    chordStart.reset();
    if (cursor.has_value())
    {
        cursor->tick = start;
    }
    changed();
}

std::vector<Note> SheetCanvas::getSelectedInOnePart() const
{
    std::vector<Note> notes (selection);
    if (!notes.empty())
    {
        const juce::ValueTree list = selection.front().getTree().getParent();
        std::erase_if (notes, [&list] (const Note& note) { return note.getTree().getParent() != list; });
    }
    return notes;
}

std::optional<juce::int64> SheetCanvas::getEditTick() const
{
    if (cursor.has_value())
        return cursor->tick;
    if (rest.has_value())
        return rest->start;
    if (selection.empty())
        return std::nullopt;

    return getSpan (selection).getStart();
}

void SheetCanvas::paste (const juce::ValueTree& block, juce::int64 start, const juce::String& name)
{
    const juce::String channelId = cursor.has_value() ? cursor->channelId : context.getSelectedChannel().getId();
    int staff = cursor.has_value() ? cursor->staff : 0;
    if (!cursor.has_value() && rest.has_value())
    {
        staff = rest->staff;
    }
    if (!cursor.has_value() && !selection.empty())
    {
        staff = getWrittenStaff (selection.front(), isGrand (channelId));
    }

    juce::UndoManager* undo = context.beginEdit (name);
    const std::optional<SheetLane> lane = createLane (channelId, staff, tools.voice, undo);
    if (!lane.has_value())
        return;

    selection = pasteSheetNotes (*lane, block, start, undo);
    rest.reset();
    const juce::int64 end = start + getSheetBlockLength (block);
    extendToMeasure (context.getSelectedPattern(), end, getMeasure(), undo);
    if (cursor.has_value())
    {
        cursor->tick = end;
    }
    changed();
}

bool SheetCanvas::runCommand (EditCommand command)
{
    switch (command)
    {
    case EditCommand::Cut:
    case EditCommand::Copy:
    {
        const std::vector<Note> notes = getSelectedInOnePart();
        if (notes.empty())
            return true;

        context.noteBlock = copySheetNotes (notes, getSpan (notes));
        if (command == EditCommand::Cut)
        {
            select (notes);
            deleteSelection (TRANS ("Cut"));
        }
        return true;
    }
    case EditCommand::Paste:
    {
        const std::optional<juce::int64> tick = getEditTick();
        if (context.noteBlock.isValid() && tick.has_value())
        {
            paste (context.noteBlock, *tick, TRANS ("Paste"));
        }
        return true;
    }
    case EditCommand::Duplicate:
    {
        const std::vector<Note> notes = getSelectedInOnePart();
        if (!notes.empty())
        {
            const juce::Range<juce::int64> span = getSpan (notes);
            paste (copySheetNotes (notes, span), span.getEnd(), TRANS ("Duplicate"));
        }
        return true;
    }
    case EditCommand::SelectAll:
        select (written.notes);
        return true;
    case EditCommand::DeselectAll:
        select ({});
        return true;
    case EditCommand::Delete:
        deleteSelection (TRANS ("Delete notes"));
        return true;
    }
    return false;
}

void SheetCanvas::preview (const juce::String& channelId, int key)
{
    stopPreview();
    if (context.engine.getTransportState().playing)
        return;

    const juce::ScopedValueSetter<bool> guard (isPreviewing, true);
    previewChannel = channelId;
    previewKey = key;
    previewUntil = juce::Time::getMillisecondCounter() + kPreviewMs;
    context.playNote (channelId, key, kVelocity, true);
}

void SheetCanvas::stopPreview()
{
    if (previewKey < 0)
        return;

    const juce::ScopedValueSetter<bool> guard (isPreviewing, true);
    context.playNote (previewChannel, std::exchange (previewKey, -1), 0.0f, false);
}

void SheetCanvas::timerCallback()
{
    if (previewKey >= 0 && juce::Time::getMillisecondCounter() >= previewUntil)
    {
        stopPreview();
    }
    showPlayback();
}

void SheetCanvas::showPlayback()
{
    const TransportState transport = context.engine.getTransportState();
    const Pattern pattern = context.getSelectedPattern();
    const bool isShown = transport.playing && transport.mode == PlayMode::Pattern && pattern.isValid();
    const juce::int64 tick = isShown ? transport.tick % juce::jmax<juce::int64> (1, pattern.getLengthTicks()) : 0;
    const std::optional<SheetCursor> place = isShown ? geometry.findCursor (tick) : std::nullopt;
    playLine.setVisible (place.has_value());
    if (!place.has_value())
    {
        followedMeasure.reset();
        return;
    }

    const juce::Point<float> top = toScreen ({place->page, {place->x, place->y.getStart()}});
    const float width = geometry.getNoteSpacing() * 1.2f * scale;
    playLine.setBounds (juce::Rectangle<float> (top.x, top.y, width, place->y.getLength() * scale).toNearestInt());
    const int measure = static_cast<int> (tick / getMeasure());
    if (context.followMode != FollowMode::Off && !followPause.isActive() && std::exchange (followedMeasure, measure) != measure)
    {
        scrollTo (place->page, {place->x, place->y.getStart(), 1.0f, place->y.getLength()});
    }
}

juce::Rectangle<int> SheetCanvas::getViewArea() const
{
    return getLocalBounds().withTrimmedRight (kScrollBarSize).withTrimmedBottom (kScrollBarSize);
}

juce::Point<float> SheetCanvas::getContentSize() const
{
    if (pages.empty())
        return {};

    const juce::Point<float> size = pages.front().sheet.size * scale;
    const float numPages = static_cast<float> (pages.size());
    return {size.x + 2.0f * kPageGap, numPages * size.y + (numPages + 1.0f) * kPageGap};
}

juce::Rectangle<float> SheetCanvas::getPageArea (int page) const
{
    const juce::Point<float> size = pages[static_cast<size_t> (page)].sheet.size * scale;
    const float free = static_cast<float> (getViewArea().getWidth()) - getContentSize().x;
    const float left = kPageGap + juce::jmax (0.0f, free * 0.5f) - scroll.x;
    return {left, kPageGap + static_cast<float> (page) * (size.y + kPageGap) - scroll.y, size.x, size.y};
}

juce::Point<float> SheetCanvas::toScreen (const SheetPlace& place) const
{
    if (!juce::isPositiveAndBelow (place.page, static_cast<int> (pages.size())))
        return {};

    return getPageArea (place.page).getPosition() + place.position * scale;
}

std::optional<SheetPlace> SheetCanvas::toPlace (juce::Point<float> position) const
{
    for (int page = 0; page < static_cast<int> (pages.size()); ++page)
    {
        const juce::Rectangle<float> area = getPageArea (page);
        if (area.contains (position))
            return SheetPlace{page, (position - area.getPosition()) / scale};
    }
    return std::nullopt;
}

void SheetCanvas::updateScrollBars()
{
    const juce::Rectangle<float> view = getViewArea().toFloat();
    const juce::Point<float> content = getContentSize();
    scroll.x = juce::jlimit (0.0f, juce::jmax (0.0f, content.x - view.getWidth()), scroll.x);
    scroll.y = juce::jlimit (0.0f, juce::jmax (0.0f, content.y - view.getHeight()), scroll.y);
    horizontal.setRangeLimits (0.0, juce::jmax (content.x, view.getWidth(), 1.0f), juce::dontSendNotification);
    horizontal.setCurrentRange (scroll.x, juce::jmax (1.0f, view.getWidth()), juce::dontSendNotification);
    vertical.setRangeLimits (0.0, juce::jmax (content.y, view.getHeight(), 1.0f), juce::dontSendNotification);
    vertical.setCurrentRange (scroll.y, juce::jmax (1.0f, view.getHeight()), juce::dontSendNotification);
}

void SheetCanvas::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    (bar == &horizontal ? scroll.x : scroll.y) = static_cast<float> (start);
    followPause.begin();
    repaint();
}

void SheetCanvas::scrollBy (juce::Point<float> delta)
{
    scroll += delta;
    followPause.begin();
    updateScrollBars();
    repaint();
}

void SheetCanvas::scrollTo (int page, juce::Rectangle<float> area)
{
    if (pages.empty() || getViewArea().isEmpty())
        return;

    const juce::Rectangle<float> view = getViewArea().toFloat().reduced (kScrollMargin * 0.5f);
    const juce::Point<float> top = toScreen ({page, area.getTopLeft()});
    const juce::Point<float> bottom = toScreen ({page, area.getBottomRight()});
    if (top.y < view.getY() || bottom.y > view.getBottom())
    {
        scroll.y += top.y - view.getY() - kScrollMargin;
    }
    if (top.x < view.getX() || bottom.x > view.getRight())
    {
        scroll.x += top.x - view.getX() - kScrollMargin;
    }
    updateScrollBars();
    repaint();
}

void SheetCanvas::moveTo (juce::int64 tick)
{
    const std::optional<SheetCursor> place = geometry.findCursor (tick);
    if (place.has_value())
    {
        scrollTo (place->page, {place->x, place->y.getStart(), geometry.getNoteSpacing() * 2.0f, place->y.getLength()});
    }
}

void SheetCanvas::setZoom (float newScale, juce::Point<float> anchor)
{
    const float previous = std::exchange (scale, juce::jlimit (kSmallestScale, kLargestScale, newScale));
    scroll = (scroll + anchor) * (scale / previous) - anchor;
    updateScrollBars();
    repaint();
}

void SheetCanvas::zoom (float factor)
{
    fitsWidth = false;
    setZoom (scale * factor, getViewArea().toFloat().getCentre());
}

void SheetCanvas::fitWidth()
{
    fitsWidth = true;
    if (pages.empty() || getViewArea().getWidth() <= 0)
        return;

    const float width = static_cast<float> (getViewArea().getWidth()) - 2.0f * kPageGap;
    setZoom (juce::jlimit (kSmallestScale, kLargestFit, width / pages.front().sheet.size.x), {});
}

void SheetCanvas::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    horizontal.setBounds (area.removeFromBottom (kScrollBarSize).withTrimmedRight (kScrollBarSize));
    vertical.setBounds (area.removeFromRight (kScrollBarSize));
    if (fitsWidth)
    {
        fitWidth();
    }
    updateScrollBars();
}

void SheetCanvas::mouseMove (const juce::MouseEvent& event)
{
    const std::optional<SheetPlace> place = cursor.has_value() ? toPlace (event.position) : std::nullopt;
    ghost = place.has_value() ? geometry.findSpot (*place, tools.getLength()) : std::nullopt;
    if (ghost.has_value() && !getInput (*ghost).has_value())
    {
        ghost.reset();
    }
    if (cursor.has_value())
    {
        repaint();
    }
}

void SheetCanvas::mouseExit (const juce::MouseEvent&)
{
    if (std::exchange (ghost, std::nullopt).has_value())
    {
        repaint();
    }
}

void SheetCanvas::mouseDown (const juce::MouseEvent& event)
{
    drag = Drag::None;
    draggedSteps = 0;
    isEditing = false;
    dragStart = event.position;
    if (event.mods.isMiddleButtonDown())
        return;
    if (event.mods.isPopupMenu())
    {
        showMenu (event);
        return;
    }

    const std::optional<SheetPlace> place = toPlace (event.position);
    if (cursor.has_value())
    {
        const std::optional<SheetSpot> spot = place.has_value() ? geometry.findSpot (*place, tools.getLength()) : std::nullopt;
        if (spot.has_value())
        {
            writeAtSpot (*spot);
        }
        return;
    }

    const std::optional<size_t> symbol = place.has_value() ? geometry.findSymbol (*place) : std::nullopt;
    if (symbol.has_value())
    {
        selectSymbol (*symbol, event.mods);
        drag = geometry.getSymbols()[*symbol].isRest() || event.mods.isAnyModifierKeyDown() ? Drag::None : Drag::Pitch;
        return;
    }

    drag = event.mods.isShiftDown() ? Drag::Marquee : Drag::Pan;
    if (!event.mods.isShiftDown() && !event.mods.isCommandDown())
    {
        select ({});
    }
}

void SheetCanvas::mouseDrag (const juce::MouseEvent& event)
{
    if (drag == Drag::None || event.getDistanceFromDragStart() < kDragDistance)
        return;
    if (drag == Drag::Pan)
    {
        scrollBy (dragStart - event.position);
        dragStart = event.position;
        return;
    }
    if (drag == Drag::Marquee)
    {
        marquee = juce::Rectangle<float> (dragStart, event.position);
        repaint();
        return;
    }

    const float half = geometry.getNoteSpacing() * 0.5f * scale;
    const int steps = juce::roundToInt ((dragStart.y - event.position.y) / half);
    std::vector<Note> notes (selection);
    std::erase_if (notes, [this] (const Note& note) { return getPart (getChannelId (note))->isDrums(); });
    if (steps == draggedSteps || notes.empty())
        return;

    juce::UndoManager* undo = isEditing ? context.continueEdit() : context.beginEdit (TRANS ("Transpose notes"));
    isEditing = true;
    if (moveDiatonic (notes, steps - draggedSteps, written.score.fifths, undo))
    {
        draggedSteps = steps;
        preview (getChannelId (notes.front()), notes.front().getKey());
    }
}

void SheetCanvas::mouseUp (const juce::MouseEvent&)
{
    if (drag == Drag::Marquee && !marquee.isEmpty() && !pages.empty())
    {
        std::vector<size_t> found;
        for (int page = 0; page < static_cast<int> (pages.size()); ++page)
        {
            const juce::Rectangle<float> area = (marquee - getPageArea (page).getPosition()) / scale;
            const std::vector<size_t> onPage = geometry.findSymbols (page, area);
            found.insert (found.end(), onPage.begin(), onPage.end());
        }
        selectSymbols (found);
    }
    marquee = {};
    drag = Drag::None;
    repaint();
}

void SheetCanvas::mouseDoubleClick (const juce::MouseEvent& event)
{
    const std::optional<SheetPlace> place = toPlace (event.position);
    if (cursor.has_value() || !place.has_value() || !event.mods.isLeftButtonDown())
        return;

    const std::optional<SheetSpot> spot = geometry.findSpot (*place, tools.getLength());
    const std::optional<size_t> symbol = geometry.findSymbol (*place);
    if (!spot.has_value() || (symbol.has_value() && !geometry.getSymbols()[*symbol].isRest()))
        return;

    const juce::String channelId = written.parts[static_cast<size_t> (spot->part)].channelId;
    context.selectChannel (channelId);
    cursor = Cursor{channelId, spot->staff, spot->tick};
    heldKeys.clear();
    chordStart.reset();
    changed();
}

void SheetCanvas::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCommandDown())
    {
        fitsWidth = false;
        setZoom (scale * std::exp (wheel.deltaY * 1.2f), event.position);
        return;
    }

    const juce::Point<float> delta =
        event.mods.isShiftDown() ? juce::Point<float> (wheel.deltaY, 0.0f) : juce::Point<float> (wheel.deltaX, wheel.deltaY);
    scrollBy (delta * -kWheelStep);
}

void SheetCanvas::showMenu (const juce::MouseEvent& event)
{
    const std::optional<SheetPlace> place = toPlace (event.position);
    const std::optional<size_t> symbol = place.has_value() ? geometry.findSymbol (*place) : std::nullopt;
    if (symbol.has_value() && !selectedSymbols.contains (*symbol))
    {
        selectSymbol (*symbol, {});
    }
    else if (!symbol.has_value() && place.has_value())
    {
        const std::optional<SheetSpot> spot = geometry.findSpot (*place, getMeasure());
        if (spot.has_value())
        {
            context.selectChannel (written.parts[static_cast<size_t> (spot->part)].channelId);
        }
    }

    const juce::Component::SafePointer<SheetCanvas> self (this);
    const auto bind = [self] (std::function<void (SheetCanvas&)> action)
    {
        return [self, action]
        {
            if (self != nullptr)
            {
                action (*self);
            }
        };
    };
    juce::PopupMenu menu;
    if (cursor.has_value())
    {
        menu.addItem (createMenuItem (TRANS ("Stop writing notes"), "Esc").setAction (bind ([] (SheetCanvas& c) { c.stopWriting(); })));
    }
    else
    {
        menu.addItem (createMenuItem (TRANS ("Write notes"), "Enter")
                          .setEnabled (!written.parts.empty())
                          .setAction (bind ([] (SheetCanvas& c) { c.startWriting(); })));
    }
    menu.addSeparator();
    const bool hasNotes = !selection.empty();
    menu.addItem (createMenuItem (TRANS ("Tie to the next note"), "Alt+T")
                      .setEnabled (hasNotes)
                      .setAction (bind ([] (SheetCanvas& c) { c.tie(); })));
    menu.addItem (createMenuItem (TRANS ("Move to the first voice"))
                      .setEnabled (hasNotes)
                      .setAction (bind ([] (SheetCanvas& c) { c.chooseVoice (0); })));
    menu.addItem (createMenuItem (TRANS ("Move to the second voice"))
                      .setEnabled (hasNotes)
                      .setAction (bind ([] (SheetCanvas& c) { c.chooseVoice (1); })));
    menu.addItem (createMenuItem (TRANS ("Delete"), TRANS ("Del"))
                      .setEnabled (hasNotes)
                      .setAction (bind ([] (SheetCanvas& c) { c.runCommand (EditCommand::Delete); })));
    menu.addSeparator();
    menu.addItem (createMenuItem (TRANS ("Add bar")).setAction (bind ([] (SheetCanvas& c) { c.addMeasure(); })));
    menu.addItem (createMenuItem (TRANS ("Remove last bar"))
                      .setEnabled (written.score.numMeasures > 1)
                      .setAction (bind ([] (SheetCanvas& c) { c.removeMeasure(); })));
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

juce::Colour SheetCanvas::getColour (int page, int element) const
{
    const std::optional<size_t> index = element >= 0 ? geometry.findElementSymbol (page, element) : std::nullopt;
    if (!index.has_value())
        return kInk;

    const ScoreSymbol& symbol = geometry.getSymbols()[*index];
    if (selectedSymbols.contains (*index))
        return kVoiceColours[static_cast<size_t> (symbol.voice)];

    return !symbol.isRest() && written.notes[static_cast<size_t> (symbol.note)].isMuted() ? kMutedInk : kInk;
}

void SheetCanvas::paintPage (juce::Graphics& g, int index) const
{
    const juce::Rectangle<float> area = getPageArea (index);
    if (!g.getClipBounds().toFloat().intersects (area.expanded (4.0f)))
        return;

    const Page& page = pages[static_cast<size_t> (index)];
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRect (area.translated (2.0f, 2.0f));
    g.setColour (kPaper);
    g.fillRect (area);
    const juce::AffineTransform transform = juce::AffineTransform::scale (scale).translated (area.getPosition());
    const juce::Rectangle<float> visible = g.getClipBounds().toFloat().transformedBy (transform.inverted());
    for (size_t i = 0; i < page.sheet.shapes.size(); ++i)
    {
        if (!visible.intersects (page.bounds[i]))
            continue;

        const SheetShape& shape = page.sheet.shapes[i];
        g.setColour (getColour (index, shape.element));
        if (shape.strokeWidth <= 0.0f)
        {
            g.fillPath (shape.path, transform);
            continue;
        }

        const juce::PathStrokeType::EndCapStyle ends = shape.hasRoundEnds ? juce::PathStrokeType::rounded : juce::PathStrokeType::butt;
        g.strokePath (shape.path, juce::PathStrokeType (shape.strokeWidth, juce::PathStrokeType::mitered, ends), transform);
    }
}

void SheetCanvas::paintCursor (juce::Graphics& g) const
{
    const std::optional<SheetCursor> place = geometry.findCursor (cursor->tick, std::pair (findPart (cursor->channelId), cursor->staff));
    if (!place.has_value())
        return;

    const juce::Point<float> top = toScreen ({place->page, {place->x - geometry.getNoteSpacing() * 0.3f, place->y.getStart()}});
    const juce::Colour colour = kVoiceColours[static_cast<size_t> (tools.voice)];
    const juce::Rectangle<float> area (top.x, top.y, geometry.getNoteSpacing() * 1.8f * scale, place->y.getLength() * scale);
    g.setColour (colour.withAlpha (0.22f));
    g.fillRect (area);
    g.setColour (colour);
    g.fillRect (area.withWidth (2.0f));
}

void SheetCanvas::paintGhost (juce::Graphics& g) const
{
    const float unit = ghost->spacing * scale;
    const juce::Point<float> position = toScreen ({ghost->page, {ghost->x, ghost->y}});
    g.setColour (kVoiceColours[static_cast<size_t> (tools.voice)].withAlpha (0.55f));
    g.fillPath (ghostHead, juce::AffineTransform::scale (unit / kUnitsPerSpace).translated (position));
    const float top = position.y - static_cast<float> (ghost->line) * unit * 0.5f;
    const int step = ghost->line < 0 ? -2 : 2;
    for (int line = ghost->line < 0 ? -2 : 10; std::abs (line) <= std::abs (ghost->line) && std::abs (ghost->line) > 1; line += step)
    {
        if (ghost->line >= 0 && ghost->line < 10)
            break;

        const float y = top + static_cast<float> (line) * unit * 0.5f;
        g.drawLine (position.x - unit * 0.4f, y, position.x + unit * 1.6f, y, juce::jmax (1.0f, unit * 0.16f));
    }
}

void SheetCanvas::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themeCanvas));
    if (pages.empty())
    {
        const juce::String hint =
            error.isNotEmpty() ? TRANS (error)
                               : TRANS ("Add an instrument from the browser or the channel rack, then write its notes here.");
        drawEmptyHint (g, getViewArea(), hint, findColour (themeTextDim));
        return;
    }

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (getViewArea());
    for (int page = 0; page < static_cast<int> (pages.size()); ++page)
    {
        paintPage (g, page);
    }
    if (cursor.has_value())
    {
        paintCursor (g);
    }
    if (ghost.has_value())
    {
        paintGhost (g);
    }
    if (!marquee.isEmpty())
    {
        g.setColour (findColour (themeAccent).withAlpha (0.2f));
        g.fillRect (marquee);
        g.setColour (findColour (themeAccent));
        g.drawRect (marquee, 1.0f);
    }
}
} // namespace syntra
