#include "ui/PianoRoll.h"

#include "ui/Cursors.h"
#include "ui/DeletionEffect.h"
#include "ui/TimeGrid.h"

namespace syntra
{
namespace
{
    constexpr int kToolbarHeight = 36;
    constexpr int kRulerHeight = 22;
    constexpr int kKeyboardWidth = 62;
    constexpr int kVelocityHeight = 72;
    constexpr int kScrollBarSize = 12;
    constexpr int kNumKeys = 128;
    constexpr float kResizeEdge = 7.0f;
    constexpr juce::int64 kShortestNote = 30;
    constexpr std::array<juce::int64, 6> kSnapValues{kPpq * 4, kPpq, kPpq / 2, kPpq / 4, kPpq / 8, kPpq / 3};

    bool isBlackKey (int key) { return juce::MidiMessage::isMidiNoteBlack (key); }

    juce::String getKeyName (int key) { return juce::MidiMessage::getMidiNoteName (key, true, true, 4); }
} // namespace

class PianoRollCanvas final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    explicit PianoRollCanvas (UiContext& c)
        : context (c)
        , horizontal (false)
        , vertical (true)
        , playhead (
              [this]
              {
                  followPlayhead();
                  return getPlayheadPosition();
              })
    {
        grid.pixelsPerTick = 0.044;
        setWantsKeyboardFocus (true);
        for (juce::ScrollBar* bar : {&horizontal, &vertical})
        {
            bar->setAutoHide (false);
            bar->addListener (this);
            addAndMakeVisible (*bar);
        }
        addChildComponent (playhead);
    }

    void setSnap (juce::int64 ticks)
    {
        grid.snapTicks = ticks;
        repaint();
    }

    void refresh()
    {
        grid.beatTicks = context.getBeatTicks();
        grid.barTicks = context.getBarTicks();

        const juce::String view = context.getSelectedPattern().getId() + context.getSelectedChannel().getId();
        if (view != shownNotes)
        {
            shownNotes = view;
            selection.clear();
            centreOnNotes();
        }

        updateScrollBars();
        repaint();
    }

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds();
        horizontal.setBounds (area.removeFromBottom (kScrollBarSize).withTrimmedLeft (kKeyboardWidth).withTrimmedRight (kScrollBarSize));
        vertical.setBounds (area.removeFromRight (kScrollBarSize).withTrimmedTop (kRulerHeight).withTrimmedBottom (kVelocityHeight));
        playhead.setBounds (playhead.getX(), kRulerHeight - Playhead::kHeadHeight, Playhead::kWidth,
                            juce::jmax (0, area.getHeight() - kRulerHeight + Playhead::kHeadHeight));
        if (!centred && getHeight() > 0)
        {
            centreOnNotes();
        }

        updateScrollBars();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (themeCanvas));
        paintKeyRows (g);
        paintNoteArea (g);
        paintVelocities (g);
        grid.drawRuler (g, getRulerArea(), *this);
        paintKeyboard (g);
        g.setColour (findColour (themePanelHeader));
        g.fillRect (0, 0, kKeyboardWidth, kRulerHeight);
        drawCursorTip (g, getContentArea(), tipPosition, tipText, *this);
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const Note note = findNoteAt (event.position);
        const bool overEdge = note.isValid() && isOverEdge (note, event.position);
        if (overEdge)
        {
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            return;
        }

        const bool grabbable = note.isValid() || getRulerArea().contains (event.getPosition());
        setMouseCursor (grabbable ? getOpenHandCursor() : juce::MouseCursor (juce::MouseCursor::NormalCursor));
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        drag = Drag::None;
        dragStart = event.position;
        Pattern pattern = context.getSelectedPattern();
        const Channel channel = context.getSelectedChannel();
        if (!pattern.isValid() || !channel.isValid())
            return;

        if (event.x < kKeyboardWidth)
        {
            startPreview (yToKey (event.position.y));
            drag = Drag::Keys;
            return;
        }
        if (getRulerArea().contains (event.getPosition()))
        {
            drag = Drag::Seek;
            setMouseCursor (getClosedHandCursor());
            mouseDrag (event);
            return;
        }
        if (getVelocityArea().contains (event.getPosition()))
        {
            context.beginEdit (TRANS ("Edit velocity"));
            drag = Drag::Velocity;
            startVelocityEdit (event);
            return;
        }
        if (!getNoteArea().contains (event.getPosition()))
            return;

        if (event.mods.isRightButtonDown())
        {
            context.beginEdit (TRANS ("Delete notes"));
            drag = Drag::Erase;
            mouseDrag (event);
            return;
        }
        if (event.mods.isCommandDown())
        {
            drag = Drag::Marquee;
            return;
        }

        startNoteDrag (pattern, channel, event);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        switch (drag)
        {
        case Drag::None:
            return;
        case Drag::Keys:
            startPreview (yToKey (event.position.y));
            return;
        case Drag::Seek:
            seek (event);
            return;
        case Drag::Velocity:
            dragVelocity (event);
            return;
        case Drag::Erase:
            eraseAt (event.position);
            return;
        case Drag::Marquee:
            updateMarquee (event.position);
            return;
        case Drag::Move:
        case Drag::Resize:
            if (event.mouseWasDraggedSinceMouseDown())
            {
                moveNotes (event.position, event.mods.isAltDown());
            }
            return;
        }
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        tipText.clear();
        stopPreview();
        drag = Drag::None;
        marquee = {};
        originals.clear();
        mouseMove (event);
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        if (event.mods.isCommandDown())
        {
            pauseFollowing();
            grid.zoom (std::exp (wheel.deltaY * 1.2f), event.position.x - static_cast<float> (kKeyboardWidth), 0.004, 0.6);
        }
        else if (event.mods.isAltDown())
        {
            zoomKeys (std::exp (wheel.deltaY), event.position.y);
        }
        else if (event.mods.isShiftDown())
        {
            pauseFollowing();
            grid.scrollTick = juce::jmax (0.0, grid.scrollTick - static_cast<double> (wheel.deltaY) * 400.0 / grid.pixelsPerTick);
        }
        else
        {
            if (!juce::approximatelyEqual (wheel.deltaX, 0.0f))
            {
                pauseFollowing();
            }
            grid.scrollTick = juce::jmax (0.0, grid.scrollTick - static_cast<double> (wheel.deltaX) * 400.0 / grid.pixelsPerTick);
            scrollY -= wheel.deltaY * 300.0f;
        }

        updateScrollBars();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            deleteSelection();
            return true;
        }
        if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
        {
            selection.clear();
            for (const Note& note : getNotes())
            {
                selection.push_back (note);
            }
            repaint();
            return true;
        }

        const juce::ModifierKeys mods = key.getModifiers();
        const int direction = key.isKeyCode (juce::KeyPress::upKey) ? 1 : (key.isKeyCode (juce::KeyPress::downKey) ? -1 : 0);
        if (direction == 0 || selection.empty())
            return false;

        transposeSelection (direction * (mods.isCommandDown() ? 12 : 1));
        return true;
    }

private:
    enum class Drag
    {
        None,
        Keys,
        Seek,
        Velocity,
        Erase,
        Marquee,
        Move,
        Resize
    };

    struct Original
    {
        Note note;
        juce::int64 start;
        juce::int64 length;
        int key;
    };

    juce::Rectangle<int> getContentArea() const
    {
        return getLocalBounds().withTrimmedRight (kScrollBarSize).withTrimmedBottom (kScrollBarSize);
    }
    juce::Rectangle<int> getRulerArea() const { return getContentArea().withHeight (kRulerHeight).withTrimmedLeft (kKeyboardWidth); }
    juce::Rectangle<int> getVelocityArea() const
    {
        return getContentArea().withTrimmedLeft (kKeyboardWidth).removeFromBottom (kVelocityHeight);
    }
    juce::Rectangle<int> getNoteArea() const
    {
        return getContentArea().withTrimmedLeft (kKeyboardWidth).withTrimmedTop (kRulerHeight).withTrimmedBottom (kVelocityHeight);
    }

    float keyToY (int key) const
    {
        return static_cast<float> (kRulerHeight) + static_cast<float> (kNumKeys - 1 - key) * keyHeight - scrollY;
    }
    int yToKey (float y) const
    {
        const float row = (y - static_cast<float> (kRulerHeight) + scrollY) / keyHeight;
        return juce::jlimit (0, kNumKeys - 1, kNumKeys - 1 - static_cast<int> (std::floor (row)));
    }

    juce::Rectangle<float> getNoteBounds (const Note& note) const
    {
        return {static_cast<float> (kKeyboardWidth) + grid.tickToX (note.getStart()), keyToY (note.getKey()),
                juce::jmax (3.0f, grid.lengthToWidth (note.getLength())), keyHeight};
    }

    NoteList getNoteList() const
    {
        Pattern pattern = context.getSelectedPattern();
        const Channel channel = context.getSelectedChannel();
        return pattern.isValid() && channel.isValid() ? pattern.getNoteList (channel.getId(), false, nullptr) : NoteList();
    }

    std::vector<Note> getNotes() const
    {
        const NoteList list = getNoteList();
        return list.isValid() ? list.getNotes() : std::vector<Note>();
    }

    Note findNoteAt (juce::Point<float> position) const
    {
        if (!getNoteArea().toFloat().contains (position))
            return {};

        const std::vector<Note> notes = getNotes();
        for (auto note = notes.rbegin(); note != notes.rend(); ++note)
        {
            if (getNoteBounds (*note).contains (position))
                return *note;
        }

        return {};
    }

    bool isOverEdge (const Note& note, juce::Point<float> position) const
    {
        const juce::Rectangle<float> bounds = getNoteBounds (note);
        return position.x > bounds.getRight() - juce::jmin (kResizeEdge, bounds.getWidth() * 0.4f);
    }

    bool isSelected (const Note& note) const { return std::find (selection.begin(), selection.end(), note) != selection.end(); }

    void startNoteDrag (Pattern& pattern, const Channel& channel, const juce::MouseEvent& event)
    {
        Note note = findNoteAt (event.position);
        const bool placing = !note.isValid();
        const bool resizing = placing ? event.mods.isShiftDown() : isOverEdge (note, event.position);
        drag = resizing ? Drag::Resize : Drag::Move;
        setMouseCursor (resizing ? juce::MouseCursor (juce::MouseCursor::LeftRightResizeCursor) : getClosedHandCursor());
        context.beginEdit (note.isValid() ? TRANS ("Move notes") : TRANS ("Add note"));
        if (!note.isValid())
        {
            const juce::int64 tick = grid.xToTick (event.position.x - static_cast<float> (kKeyboardWidth));
            const juce::int64 start = event.mods.isAltDown() ? tick : grid.snapDown (tick);
            juce::UndoManager* undo = context.continueEdit();
            NoteList list = pattern.getNoteList (channel.getId(), true, undo);
            note = list.addNote (start, lastLength, yToKey (event.position.y), 0.78f, undo);
            extendPattern (pattern, note.getStart() + note.getLength());
        }
        if (!isSelected (note))
        {
            selection.assign (1, note);
        }

        lastLength = note.getLength();
        originals.clear();
        for (const Note& selected : selection)
        {
            const juce::int64 length = placing && resizing ? grid.snapTicks : selected.getLength();
            originals.push_back ({selected, selected.getStart(), length, selected.getKey()});
        }
        grabbed = note;
        updateTip (event.position);
        startPreview (note.getKey());
        repaint();
    }

    void seek (const juce::MouseEvent& event)
    {
        const juce::int64 tick = grid.xToTick (event.position.x - static_cast<float> (kKeyboardWidth));
        const juce::int64 target = event.mods.isAltDown() ? tick : grid.snapNearest (tick);
        context.engine.setPositionTicks (target);
        tipText = formatExactPosition (target, grid.barTicks, grid.beatTicks);
        tipPosition = event.position;
        repaint();
    }

    void updateTip (juce::Point<float> position)
    {
        const juce::String start = formatExactPosition (grabbed.getStart(), grid.barTicks, grid.beatTicks);
        tipText =
            start + "   " + (drag == Drag::Resize ? formatLength (grabbed.getLength(), grid.beatTicks) : getKeyName (grabbed.getKey()));
        tipPosition = position;
        repaint();
    }

    void moveNotes (juce::Point<float> position, bool free)
    {
        const double ticks = static_cast<double> (position.x - dragStart.x) / grid.pixelsPerTick;
        const juce::int64 steps = juce::roundToInt (ticks / static_cast<double> (grid.snapTicks));
        const juce::int64 shortest = free ? kShortestNote : grid.snapTicks;
        juce::int64 tickDelta = free ? static_cast<juce::int64> (std::llround (ticks)) : steps * grid.snapTicks;
        int keyDelta = drag == Drag::Move ? yToKey (position.y) - yToKey (dragStart.y) : 0;
        for (const Original& original : originals)
        {
            tickDelta =
                juce::jmax (tickDelta, drag == Drag::Move ? -original.start : juce::jmin (shortest, original.length) - original.length);
            keyDelta = juce::jlimit (-original.key, kNumKeys - 1 - original.key, keyDelta);
        }

        juce::UndoManager* undo = context.continueEdit();
        juce::int64 end = 0;
        for (Original& original : originals)
        {
            if (drag == Drag::Resize)
            {
                original.note.setLength (original.length + tickDelta, undo);
                lastLength = original.note.getLength();
            }
            else
            {
                original.note.setStart (original.start + tickDelta, undo);
                original.note.setKey (original.key + keyDelta, undo);
            }
            end = juce::jmax (end, original.note.getStart() + original.note.getLength());
        }

        Pattern pattern = context.getSelectedPattern();
        extendPattern (pattern, end);
        updateTip (position);
        if (drag == Drag::Move && keyDelta != 0 && previewKey >= 0)
        {
            startPreview (yToKey (position.y));
        }
    }

    void extendPattern (Pattern& pattern, juce::int64 end)
    {
        if (end <= pattern.getLengthTicks())
            return;

        pattern.setLengthTicks ((end + grid.barTicks - 1) / grid.barTicks * grid.barTicks, context.continueEdit());
    }

    void eraseAt (juce::Point<float> position)
    {
        const Note note = findNoteAt (position);
        if (note.isValid())
        {
            selection.erase (std::remove (selection.begin(), selection.end(), note), selection.end());
            showDeletion (note);
            getNoteList().removeNote (note, context.continueEdit());
        }
    }

    void showDeletion (const Note& note)
    {
        deletions.add ([this, note] { return getNoteBounds (note); });
    }

    void startVelocityEdit (const juce::MouseEvent& event)
    {
        velocityPosition = event.position;
        lastDragPosition = event.position;
        if (!event.mods.isShiftDown())
        {
            editVelocity (velocityPosition);
            return;
        }

        const juce::Rectangle<float> area = getVelocityArea().toFloat().reduced (0.0f, 4.0f);
        for (const Note& note : getNotes())
        {
            if (isVelocityHandleAt (note, event.position.x))
            {
                velocityPosition.y = area.getBottom() - note.getVelocity() * area.getHeight();
            }
        }
    }

    void dragVelocity (const juce::MouseEvent& event)
    {
        const juce::Point<float> delta = getScaledDrag (event, lastDragPosition);
        if (event.mods.isShiftDown())
        {
            velocityPosition.y += delta.y;
        }
        else
        {
            velocityPosition = event.position;
        }
        editVelocity (velocityPosition);
    }

    bool isVelocityHandleAt (const Note& note, float x) const { return std::abs (getNoteBounds (note).getX() + 3.0f - x) < 6.0f; }

    void editVelocity (juce::Point<float> position)
    {
        const juce::Rectangle<float> area = getVelocityArea().toFloat().reduced (0.0f, 4.0f);
        const float velocity = juce::jlimit (0.01f, 1.0f, (area.getBottom() - position.y) / area.getHeight());
        const bool onlySelection = selection.size() > 1;
        for (Note note : getNotes())
        {
            if (isVelocityHandleAt (note, position.x) && (!onlySelection || isSelected (note)))
            {
                note.setVelocity (velocity, context.continueEdit());
                tipText = TRANS ("Velocity") + " " + juce::String (velocity * 100.0f, 1) + "%";
                tipPosition = position;
            }
        }
    }

    void updateMarquee (juce::Point<float> position)
    {
        marquee = juce::Rectangle<float> (dragStart, position);
        selection.clear();
        for (const Note& note : getNotes())
        {
            if (getNoteBounds (note).intersects (marquee))
            {
                selection.push_back (note);
            }
        }
        repaint();
    }

    void deleteSelection()
    {
        NoteList list = getNoteList();
        if (selection.empty() || !list.isValid())
            return;

        juce::UndoManager* undo = context.beginEdit (TRANS ("Delete notes"));
        for (const Note& note : selection)
        {
            showDeletion (note);
            list.removeNote (note, undo);
        }
        selection.clear();
    }

    void transposeSelection (int semitones)
    {
        const bool fits = std::all_of (selection.begin(), selection.end(), [semitones] (const Note& note)
                                       { return juce::isPositiveAndBelow (note.getKey() + semitones, kNumKeys); });
        if (!fits)
            return;

        juce::UndoManager* undo = context.beginEdit (TRANS ("Transpose notes"));
        for (Note& note : selection)
        {
            note.setKey (note.getKey() + semitones, undo);
        }
    }

    void startPreview (int key)
    {
        const Channel channel = context.getSelectedChannel();
        if (key == previewKey || !channel.isValid())
            return;

        stopPreview();
        previewKey = key;
        previewChannel = channel.getId();
        context.engine.previewNote (previewChannel, key, 0.8f, true);
        repaint (0, 0, kKeyboardWidth, getHeight());
    }

    void stopPreview()
    {
        if (previewKey < 0)
            return;

        context.engine.previewNote (previewChannel, previewKey, 0.0f, false);
        previewKey = -1;
        repaint (0, 0, kKeyboardWidth, getHeight());
    }

    void zoomKeys (float factor, float anchorY)
    {
        const float row = (anchorY - static_cast<float> (kRulerHeight) + scrollY) / keyHeight;
        keyHeight = juce::jlimit (8.0f, 32.0f, keyHeight * factor);
        scrollY = row * keyHeight - anchorY + static_cast<float> (kRulerHeight);
    }

    void centreOnNotes()
    {
        const int height = getNoteArea().getHeight();
        if (height <= 0)
            return;

        int lowest = 127;
        int highest = 0;
        for (const Note& note : getNotes())
        {
            lowest = juce::jmin (lowest, note.getKey());
            highest = juce::jmax (highest, note.getKey());
        }

        const float middle = lowest > highest ? 60.0f : static_cast<float> (lowest + highest) * 0.5f;
        scrollY = (static_cast<float> (kNumKeys) - middle - 0.5f) * keyHeight - static_cast<float> (height) * 0.5f;
        centred = true;
    }

    void pauseFollowing() { followPausedUntil = juce::Time::getMillisecondCounter() + kFollowPauseMs; }

    void followPlayhead()
    {
        const TransportState transport = context.engine.getTransportState();
        const Pattern pattern = context.getSelectedPattern();
        if (!transport.playing || transport.mode != PlayMode::Pattern || !pattern.isValid() || drag != Drag::None)
            return;
        if (juce::Time::getMillisecondCounter() < followPausedUntil)
            return;

        const double tick = static_cast<double> (transport.tick % pattern.getLengthTicks());
        if (grid.follow (context.followMode, tick, static_cast<float> (getNoteArea().getWidth()), getContentEnd()))
        {
            updateScrollBars();
            repaint();
        }
    }

    double getContentEnd() const
    {
        const Pattern pattern = context.getSelectedPattern();
        return static_cast<double> (pattern.isValid() ? pattern.getLengthTicks() : grid.barTicks * 4) * 1.25;
    }

    void updateScrollBars()
    {
        const juce::Rectangle<int> area = getNoteArea();
        const double visibleTicks = static_cast<double> (juce::jmax (1, area.getWidth())) / grid.pixelsPerTick;
        horizontal.setRangeLimits (0.0, juce::jmax (getContentEnd(), grid.scrollTick + visibleTicks), juce::dontSendNotification);
        horizontal.setCurrentRange (grid.scrollTick, visibleTicks, juce::dontSendNotification);

        const float total = static_cast<float> (kNumKeys) * keyHeight;
        const float visible = static_cast<float> (juce::jmax (1, area.getHeight()));
        scrollY = juce::jlimit (0.0f, juce::jmax (0.0f, total - visible), scrollY);
        vertical.setRangeLimits (0.0, total, juce::dontSendNotification);
        vertical.setCurrentRange (scrollY, visible, juce::dontSendNotification);
    }

    void scrollBarMoved (juce::ScrollBar* bar, double start) override
    {
        if (bar == &horizontal)
        {
            pauseFollowing();
            grid.scrollTick = start;
        }
        else
        {
            scrollY = static_cast<float> (start);
        }
        repaint();
    }

    std::optional<float> getPlayheadPosition() const
    {
        const TransportState transport = context.engine.getTransportState();
        const Pattern pattern = context.getSelectedPattern();
        if (transport.mode != PlayMode::Pattern || !pattern.isValid())
            return std::nullopt;

        const float x = static_cast<float> (kKeyboardWidth) + grid.tickToX (transport.tick % pattern.getLengthTicks());
        if (x < static_cast<float> (kKeyboardWidth) || x > static_cast<float> (getNoteArea().getRight()))
            return std::nullopt;

        return x;
    }

    void paintKeyRows (juce::Graphics& g) const
    {
        const juce::Rectangle<int> area = getNoteArea();
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);
        for (int key = yToKey (static_cast<float> (area.getBottom())); key <= yToKey (static_cast<float> (area.getY())); ++key)
        {
            const juce::Rectangle<float> row (static_cast<float> (area.getX()), keyToY (key), static_cast<float> (area.getWidth()),
                                              keyHeight);
            g.setColour (findColour (isBlackKey (key) ? themeCanvas : themeCanvasAlt));
            g.fillRect (row);
            g.setColour (findColour (key % 12 == 0 ? themeGridStrong : themeGrid).withAlpha (key % 12 == 0 ? 0.9f : 0.5f));
            g.fillRect (row.withTop (row.getBottom() - 1.0f));
        }
    }

    void paintNoteArea (juce::Graphics& g) const
    {
        const juce::Rectangle<int> area = getNoteArea();
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);
        grid.drawLines (g, area, *this);

        const Pattern pattern = context.getSelectedPattern();
        const Channel channel = context.getSelectedChannel();
        if (!pattern.isValid() || !channel.isValid())
        {
            drawEmptyHint (g, area, TRANS ("Add a channel to write notes"), findColour (themeTextDim));
            return;
        }

        for (const NoteList& list : pattern.getNoteLists())
        {
            if (list.getChannelId() == channel.getId())
                continue;

            g.setColour (context.project.findChannel (list.getChannelId()).getColourValue().withAlpha (0.16f));
            for (const Note& note : list.getNotes())
            {
                g.fillRoundedRectangle (getNoteBounds (note).reduced (0.5f), 2.0f);
            }
        }
        for (const Note& note : getNotes())
        {
            paintNote (g, note, channel.getColourValue());
        }
        deletions.paint (g);

        const int end = area.getX() + juce::roundToInt (grid.tickToX (pattern.getLengthTicks()));
        g.setColour (findColour (themeBackground).withAlpha (0.55f));
        g.fillRect (area.withLeft (juce::jmax (area.getX(), end)));
        if (!marquee.isEmpty())
        {
            g.setColour (findColour (themeAccent).withAlpha (0.15f));
            g.fillRect (marquee);
            g.setColour (findColour (themeAccent));
            g.drawRect (marquee, 1.0f);
        }
    }

    void paintNote (juce::Graphics& g, const Note& note, juce::Colour colour) const
    {
        const juce::Rectangle<float> bounds = getNoteBounds (note).reduced (0.5f);
        const juce::Colour fill = colour.withMultipliedBrightness (0.55f + note.getVelocity() * 0.5f);
        g.setGradientFill (juce::ColourGradient::vertical (fill.brighter (0.15f), bounds.getY(), fill.darker (0.12f), bounds.getBottom()));
        g.fillRoundedRectangle (bounds, 3.0f);
        g.setColour (isSelected (note) ? findColour (themeText) : fill.darker (0.7f));
        g.drawRoundedRectangle (bounds, 3.0f, isSelected (note) ? 1.6f : 1.0f);
        if (bounds.getWidth() < 26.0f || bounds.getHeight() < 11.0f)
            return;

        g.setColour (fill.contrasting (0.85f));
        g.setFont (juce::FontOptions (juce::jmin (11.0f, bounds.getHeight() - 2.0f)));
        g.drawText (getKeyName (note.getKey()), bounds.reduced (4.0f, 0.0f), juce::Justification::centredLeft);
    }

    void paintVelocities (juce::Graphics& g) const
    {
        const juce::Rectangle<int> area = getVelocityArea();
        g.setColour (findColour (themeCanvas));
        g.fillRect (area);
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (area);
            grid.drawLines (g, area, *this);

            const juce::Colour colour = context.getSelectedChannel().getColourValue();
            const juce::Rectangle<float> bars = area.toFloat().reduced (0.0f, 4.0f);
            for (const Note& note : getNotes())
            {
                const float x = getNoteBounds (note).getX() + 2.0f;
                const float top = bars.getBottom() - bars.getHeight() * note.getVelocity();
                g.setColour (isSelected (note) ? findColour (themeText) : colour);
                g.fillRect (x, top, 2.0f, bars.getBottom() - top);
                g.fillEllipse (x - 2.0f, top - 2.0f, 6.0f, 6.0f);
            }
        }

        g.setColour (findColour (themeGridStrong));
        g.fillRect (0, area.getY(), getWidth(), 1);
        g.setColour (findColour (themePanel));
        g.fillRect (0, area.getY() + 1, kKeyboardWidth, area.getHeight());
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (TRANS ("Velocity"), 6, area.getY(), kKeyboardWidth - 8, area.getHeight(), juce::Justification::centredLeft);
    }

    void paintKeyboard (juce::Graphics& g) const
    {
        const juce::Rectangle<int> area = getNoteArea().withX (0).withWidth (kKeyboardWidth);
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);
        const juce::Colour white (0xffd9dee2);
        const juce::Colour black (0xff23282d);
        g.fillAll (white);
        for (int key = yToKey (static_cast<float> (area.getBottom())); key <= yToKey (static_cast<float> (area.getY())); ++key)
        {
            const juce::Rectangle<float> row (0.0f, keyToY (key), static_cast<float> (kKeyboardWidth), keyHeight);
            const bool isPressed = key == previewKey;
            if (isBlackKey (key))
            {
                g.setColour (isPressed ? findColour (themeAccent) : black);
                g.fillRect (row.withWidth (row.getWidth() * 0.62f));
                g.setColour (juce::Colour (0xffa9b2b9));
                g.fillRect (row.withLeft (row.getWidth() * 0.62f).withHeight (1.0f).withY (row.getCentreY()));
                continue;
            }
            if (isPressed)
            {
                g.setColour (findColour (themeAccent));
                g.fillRect (row);
            }

            const int note = key % 12;
            if (note == 0 || note == 5)
            {
                g.setColour (juce::Colour (0xff9aa4ac));
                g.fillRect (row.withTop (row.getBottom() - 1.0f));
            }
            if (note == 0)
            {
                g.setColour (black);
                g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                g.drawText (getKeyName (key), row.withTrimmedRight (5.0f), juce::Justification::centredRight);
            }
        }
    }

    UiContext& context;
    TimeGrid grid;
    juce::ScrollBar horizontal;
    juce::ScrollBar vertical;
    Playhead playhead;
    float keyHeight = 15.0f;
    float scrollY = 0.0f;
    bool centred = false;
    juce::String shownNotes;

    Drag drag = Drag::None;
    juce::Point<float> dragStart;
    juce::Rectangle<float> marquee;
    std::vector<Note> selection;
    std::vector<Original> originals;
    juce::int64 lastLength = kPpq;
    int previewKey = -1;
    Note grabbed;
    juce::String tipText;
    juce::Point<float> tipPosition;
    juce::String previewChannel;
    juce::Point<float> velocityPosition;
    juce::Point<float> lastDragPosition;
    juce::uint32 followPausedUntil = 0;
    DeletionEffect deletions{*this};
};

PianoRoll::PianoRoll (UiContext& c) : ModelView (c), canvas (std::make_unique<PianoRollCanvas> (c))
{
    const juce::StringArray snapNames{TRANS ("Bar"), TRANS ("Beat"), "1/8", "1/16", "1/32", "1/4 T"};
    snapBox.addItemList (snapNames, 1);
    snapBox.setSelectedId (4, juce::dontSendNotification);
    snapBox.setTooltip (TRANS ("Snap to grid"));
    snapBox.onChange = [this]
    {
        const int index = snapBox.getSelectedItemIndex();
        canvas->setSnap (index == 0 ? context.getBarTicks() : kSnapValues[static_cast<size_t> (index)]);
    };
    channelBox.setTooltip (TRANS ("Channel to edit"));
    channelBox.onChange = [this]
    {
        const std::vector<Channel> channels = context.project.getChannels();
        const int index = channelBox.getSelectedItemIndex();
        if (juce::isPositiveAndBelow (index, static_cast<int> (channels.size())))
        {
            context.selectChannel (channels[static_cast<size_t> (index)].getId());
        }
    };

    for (juce::ComboBox* box : {&channelBox, &snapBox})
    {
        box->setWantsKeyboardFocus (false);
        addAndMakeVisible (*box);
    }
    addAndMakeVisible (*canvas);
    modelChanged();
}

PianoRoll::~PianoRoll() = default;

void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    const juce::Rectangle<int> header = getLocalBounds().removeFromTop (kToolbarHeight);
    g.setColour (context.getSelectedChannel().getColourValue());
    g.fillRoundedRectangle (juce::Rectangle<int> (10, 10, 4, 16).toFloat(), 2.0f);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (context.getSelectedPattern().getName(), header.withLeft (channelBox.getRight() + 12).withRight (snapBox.getX() - 52),
                juce::Justification::centredLeft);
    g.drawText (TRANS ("Snap"), snapBox.getX() - 52, 0, 46, kToolbarHeight, juce::Justification::centredRight);
}

void PianoRoll::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> header = area.removeFromTop (kToolbarHeight).reduced (8, 6);
    header.removeFromLeft (12);
    channelBox.setBounds (header.removeFromLeft (170));
    snapBox.setBounds (header.removeFromRight (82));
    canvas->setBounds (area);
}

void PianoRoll::modelChanged()
{
    const std::vector<Channel> channels = context.project.getChannels();
    const Channel selected = context.getSelectedChannel();
    channelBox.clear (juce::dontSendNotification);
    int id = 1;
    for (const Channel& channel : channels)
    {
        channelBox.addItem (channel.getName().isEmpty() ? juce::String ("-") : channel.getName(), id);
        if (channel == selected)
        {
            channelBox.setSelectedId (id, juce::dontSendNotification);
        }
        ++id;
    }

    canvas->refresh();
    repaint();
}
} // namespace syntra
