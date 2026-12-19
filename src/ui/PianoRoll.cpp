#include "ui/PianoRoll.h"

#include "ui/ChannelActions.h"
#include "ui/Cursors.h"
#include "ui/DeletionEffect.h"
#include "ui/EdgeScroller.h"
#include "ui/EditThrottle.h"
#include "ui/KeyboardCursor.h"
#include "ui/LoopBar.h"
#include "ui/NameText.h"
#include "ui/NoteEdits.h"
#include "ui/NoteLane.h"
#include "ui/NotePitches.h"
#include "ui/NoteToolWindow.h"
#include "ui/NoteTools.h"
#include "ui/PanGesture.h"
#include "ui/PianoKeys.h"
#include "ui/PopupBox.h"
#include "ui/Shortcuts.h"
#include "ui/SongNotes.h"
#include "ui/TimeGrid.h"
#include "ui/TransposeBox.h"
#include "ui/VelocityLfo.h"

#include <limits>
#include <set>
#include <tuple>

namespace syntra
{
namespace
{
    const juce::Identifier kBlockStart ("blockStart");
    const juce::Identifier kBlockLength ("blockLength");
    constexpr int kKeyPreviewMs = 220;
    constexpr float kEndGrabDistance = 5.0f;
    constexpr float kEndGripWidth = 8.0f;
    constexpr float kPullScrollStep = 24.0f;
    constexpr int kPullRepeatMs = 40;
    constexpr int kToolbarHeight = 36;
    constexpr int kRulerHeight = 22;
    constexpr int kNoteMoveIntervalMs = 16;
    constexpr int kKeyboardWidth = 62;
    constexpr float kBlackKeyWidth = PianoKeys::kBlackKeyShare * static_cast<float> (kKeyboardWidth);
    constexpr int kVelocityHeight = 72;
    constexpr float kDefaultVelocity = 0.78f;
    constexpr float kVelocityHandleReach = 6.0f;
    constexpr int kMinVelocityHeight = 48;
    constexpr int kMinNoteAreaHeight = 60;
    constexpr int kVelocityGrabDistance = 4;
    constexpr int kScrollBarSize = 12;
    constexpr int kNumKeys = 128;
    constexpr float kResizeEdge = 7.0f;
    constexpr float kResizeShare = 0.3f;
    constexpr juce::int64 kShortestNote = 30;
    constexpr juce::int64 kFineNudge = 10;
    constexpr juce::int64 kStrumSpacing = 30;
    constexpr double kKeyReleaseGap = 40.0;
    constexpr int kRoomyHeader = 896;
    constexpr int kNarrowestName = 40;
    constexpr std::array<juce::int64, 9> kSnapValues{kPpq * 4, kPpq, kPpq / 2, kPpq / 4, kPpq / 8, kPpq * 2 / 3, kPpq / 3, kPpq / 6, 1};
    constexpr juce::int64 kShortestChop = kPpq / 16;

    bool isBlackKey (int key) { return juce::MidiMessage::isMidiNoteBlack (key); }

    juce::String getKeyName (int key) { return juce::MidiMessage::getMidiNoteName (key, true, true, 4); }

    juce::StringArray getSnapNames()
    {
        return {TRANS ("Bar"), TRANS ("Beat"), "1/8", "1/16", "1/32", "1/4 T", "1/8 T", "1/16 T", TRANS ("None")};
    }

    juce::String formatPercent (double value) { return juce::String (juce::roundToInt (value * 100.0)) + " %"; }

    constexpr int kColourForNewNotes = 100;
    constexpr int kColourNotes = 200;
    constexpr int kSelectColour = 300;

    juce::String getColourName (int index) { return index == 0 ? TRANS ("Channel colour") : TRANS ("Colour") + " " + juce::String (index); }

    enum ToolItem
    {
        toolQuickQuantize = 1,
        toolQuantize,
        toolLegato,
        toolChop,
        toolFlipTime,
        toolFlipPitch,
        toolRandomize,
        toolLimitToScale,
        toolArpeggiate
    };
} // namespace

class PianoRollCanvas final : public juce::Component,
                              public juce::TooltipClient,
                              private juce::ScrollBar::Listener,
                              private UiContext::NoteListener
{
public:
    explicit PianoRollCanvas (UiContext& c)
        : context (c)
        , horizontal (false)
        , vertical (true)
        , playhead (
              [this]
              {
                  if (isShowing())
                  {
                      followPlayback();
                  }
                  return getPlayheadPosition();
              })
    {
        setOpaque (true);
        grid.pixelsPerTick = 0.044;
        setWantsKeyboardFocus (true);
        for (juce::ScrollBar* bar : {&horizontal, &vertical})
        {
            bar->setAutoHide (false);
            bar->addListener (this);
            addAndMakeVisible (*bar);
        }
        addChildComponent (playhead);
        lfoButton.setWantsKeyboardFocus (false);
        lfoButton.setTooltip (TRANS ("Draws a wave through the velocity of all notes, or only the selected ones"));
        lfoButton.onClick = [this] { showLfo(); };
        addAndMakeVisible (lfoButton);
        context.addNoteListener (this);
    }

    ~PianoRollCanvas() override { context.removeNoteListener (this); }

    void setSnap (juce::int64 ticks)
    {
        grid.snapTicks = ticks;
        repaint();
    }

    void setSlideMode (bool shouldSlide)
    {
        slideMode = shouldSlide;
        repaint();
    }

    std::function<void()> onSliced;

    void setTool (EditTool newTool)
    {
        tool = newTool;
        hideSlicePreview();
        repaint();
    }

    void setMeetingPiano (bool shouldMeet)
    {
        meetsPiano = shouldMeet;
        followPause.end();
        playingKeys.clear();
        repaint();
    }

    void followPlayback()
    {
        followPlayhead();
        updatePlayingKeys();
    }

    const std::set<int>& getPlayingKeys() const { return playingKeys; }

    void showNoteTools (juce::Component& owner)
    {
        const juce::Component::SafePointer<PianoRollCanvas> self (this);
        juce::PopupMenu menu;
        menu.addSectionHeader (selection.size() > 1 ? TRANS ("Selected notes") : TRANS ("All notes"));
        for (const NoteToolInfo& info : getNoteTools())
        {
            const juce::String shortcut = info.letter != 0 ? "Alt+" + juce::String::charToString (info.letter) : juce::String();
            const auto apply = [self, tool = info.tool]
            {
                if (self != nullptr)
                {
                    self->applyNoteTool (tool);
                }
            };
            menu.addItem (createMenuItem (TRANS (info.name), shortcut, TRANS (info.hint)).setEnabled (hasNotes()).setAction (apply));
        }
        menu.addSeparator();
        addToolItem (menu, toolQuantize, TRANS ("Quantize..."), {}, hasNotes());
        addToolItem (menu, toolRandomize, TRANS ("Randomize..."), "Alt+R", hasNotes());
        addToolItem (menu, toolArpeggiate, TRANS ("Arpeggiate..."), {}, hasNotes());
        addToolItem (menu, toolFlipTime, TRANS ("Flip in time"), {}, hasNotes());
        addToolItem (menu, toolFlipPitch, TRANS ("Flip in pitch"), {}, hasNotes());
        addToolItem (menu, toolLimitToScale, TRANS ("Move notes into the scale"), {}, hasNotes() && scale.isActive());
        menu.addSeparator();
        addColourMenus (menu);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (owner));
    }

    bool handleNoteToolKey (const juce::KeyPress& key)
    {
        if (isJoinKey (key))
        {
            if (selection.size() > 1)
            {
                applyNoteTool (NoteTool::Glue);
            }
            return true;
        }
        for (const NoteToolInfo& info : getNoteTools())
        {
            if (info.letter != 0 && isAltLetter (key, info.letter))
            {
                applyNoteTool (info.tool);
                return true;
            }
        }

        return false;
    }

    void showTransposeBox (juce::Component& owner)
    {
        const bool onlySelection = selection.size() > 1;
        const std::vector<Note> notes = onlySelection ? selection : getNotes();
        if (notes.empty())
            return;

        std::unique_ptr<TransposeBox> window = std::make_unique<TransposeBox> (context, notes, onlySelection);
        window->onClose = [this] { transposeBox.dismiss(); };
        transposeBox.show (owner, owner.getLocalBounds(), std::move (window));
    }

    bool hasNotes() const { return !getNotes().empty(); }

    void refresh()
    {
        scale = context.getScale();
        grid.beatTicks = context.getBeatTicks();
        grid.barTicks = context.getBarTicks();
        trace.reset();
        const std::vector<Note> notes = getNotes();
        lfoButton.setEnabled (!notes.empty());
        selection.erase (std::remove_if (selection.begin(), selection.end(), [&notes] (const Note& note)
                                         { return std::find (notes.begin(), notes.end(), note) == notes.end(); }),
                         selection.end());

        const juce::String view = context.getSelectedPattern().getId() + context.getSelectedChannel().getId();
        if (view != shownNotes)
        {
            shownNotes = view;
            pasteTick.reset();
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
        vertical.setBounds (area.removeFromRight (kScrollBarSize).withTrimmedTop (kRulerHeight).withTrimmedBottom (getVelocityHeight()));
        lfoButton.setBounds (6, getVelocityArea().getBottom() - 25, kKeyboardWidth - 14, 20);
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
        loopBar.paint (g, getRulerArea(), getNoteArea(), *this);
        paintPatternEnd (g);
        paintKeyboard (g);
        g.setColour (findColour (themePanelHeader));
        g.fillRect (0, 0, kKeyboardWidth, kRulerHeight);
        drawCursorTip (g, getContentArea(), tipPosition, tipText, *this);
    }

    juce::String getTooltip() override
    {
        if (getLaneLabelArea().contains (getMouseXYRelative()))
            return TRANS ("Which note setting the lane below shows and changes");

        return getRulerArea().contains (getMouseXYRelative()) && drag == Drag::None ? LoopBar::getHint() : juce::String();
    }

    void setLane (NoteLane newLane)
    {
        lane = newLane;
        repaint();
    }

    void showLaneMenu()
    {
        juce::PopupMenu menu;
        const juce::StringArray names = getNoteLaneNames();
        for (int i = 0; i < names.size(); ++i)
        {
            menu.addItem (i + 1, names[i], true, i == static_cast<int> (lane));
        }
        const juce::Component::SafePointer<PianoRollCanvas> self (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (getLaneLabelArea())),
                            [self] (int result)
                            {
                                if (self != nullptr && result > 0)
                                {
                                    self->setLane (static_cast<NoteLane> (result - 1));
                                }
                            });
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hideSlicePreview();
        setEndHovered (false);
    }

    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        if (loopBar.toggleStartPoint (event, getRulerArea()))
        {
            repaint();
            return;
        }
        if (isOverVelocityEdge (event.position))
        {
            setVelocityHeight (kVelocityHeight);
            juce::NullCheckedInvocation::invoke (context.optionsChanged);
            return;
        }
        if (event.x < kKeyboardWidth && getNoteArea().withX (0).contains (event.getPosition()))
        {
            selectKey (getKeyboardKeyAt (event.position));
            return;
        }
        const Note note = findNoteAt (event.position);
        const bool justPlaced =
            std::find (placed.begin(), placed.end(), note) != placed.end() && juce::Time::getMillisecondCounter() - placedAt < 1000;
        const NoteList ghost = findGhostListAt (event.position);
        if (ghost.isValid() && (!note.isValid() || justPlaced))
        {
            juce::UndoManager& undo = context.project.getUndoManager();
            if (justPlaced && undo.getUndoDescription() == TRANS ("Add note"))
            {
                undo.undo();
            }
            drag = Drag::None;
            originals.clear();
            selection.clear();
            context.selectChannel (ghost.getChannelId());
            return;
        }
        if (event.mods.isLeftButtonDown() && note.isValid() && !event.mods.isAnyModifierKeyDown() && !justPlaced)
        {
            showNoteProperties (note);
        }
    }

    void selectKey (int key)
    {
        selection.clear();
        for (const Note& note : getNotes())
        {
            if (note.getKey() == key)
            {
                selection.push_back (note);
            }
        }
        repaint();
    }

    NoteList findGhostListAt (juce::Point<float> position) const
    {
        Pattern pattern = context.getSelectedPattern();
        const Channel channel = context.getSelectedChannel();
        if (!pattern.isValid() || !getNoteArea().toFloat().contains (position))
            return {};

        for (const NoteList& list : pattern.getNoteLists())
        {
            if (list.getChannelId() == channel.getId() || !context.project.findChannel (list.getChannelId()).isValid())
                continue;

            for (const Note& note : list.getNotes())
            {
                if (getNoteBounds (note).contains (position))
                    return list;
            }
        }
        return {};
    }

    void showNoteProperties (const Note& note)
    {
        if (!isSelected (note))
        {
            selection.assign (1, note);
        }
        juce::StringArray colours;
        for (int i = 0; i < kNumNoteColours; ++i)
        {
            colours.add (getColourName (i));
        }
        std::vector<NoteToolOption> options{
            {TRANS ("Key"), {0.0, 127.0}, 60.0, [] (double value) { return getKeyName (juce::roundToInt (value)); }}};
        const juce::StringArray names = getNoteLaneNames();
        for (int i = 0; i < names.size(); ++i)
        {
            const NoteLane noteLane = static_cast<NoteLane> (i);
            options.push_back ({names[i],
                                {0.0, 1.0},
                                getLaneDefault (noteLane),
                                [noteLane] (double value) { return formatLaneValue (noteLane, static_cast<float> (value)); }});
        }
        NoteToolOption colour{TRANS ("Colour")};
        colour.choices = colours;
        options.push_back (colour);

        std::vector<double> initial{static_cast<double> (note.getKey())};
        for (int i = 0; i < names.size(); ++i)
        {
            initial.push_back (static_cast<double> (getLaneValue (note, static_cast<NoteLane> (i))));
        }
        initial.push_back (static_cast<double> (note.getColourIndex()));
        propertySettings = initial;
        showToolWindow (
            TRANS ("Note settings"), std::move (options), propertySettings,
            [initial] (NoteList, const std::vector<Note>& notes, const std::vector<double>& values, juce::UndoManager* undo)
            {
                const auto changed = [&] (size_t i) { return std::abs (values[i] - initial[i]) > 1.0e-6; };
                for (Note target : notes)
                {
                    if (changed (0))
                    {
                        target.setKey (juce::roundToInt (values[0]), undo);
                    }
                    for (size_t i = 1; i <= 4; ++i)
                    {
                        if (changed (i))
                        {
                            setLaneValue (target, static_cast<NoteLane> (i - 1), static_cast<float> (values[i]), undo);
                        }
                    }
                    if (changed (5))
                    {
                        target.setColourIndex (juce::roundToInt (values[5]), undo);
                    }
                }
                return notes;
            },
            getNoteBounds (note).toNearestInt());
    }

    void modifierKeysChanged (const juce::ModifierKeys& mods) override
    {
        if (slice.has_value())
        {
            aimSlice (sliceAim, mods);
        }
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        aimSlice (event.position, event.mods);
        if (isOverVelocityEdge (event.position))
        {
            setEndHovered (false);
            setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
            return;
        }
        if (isOverLoopEdge (event))
        {
            setEndHovered (false);
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            return;
        }
        if (isOverPatternEnd (event.position))
        {
            setEndHovered (true);
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            return;
        }

        if (tool == EditTool::Slice && getNoteArea().contains (event.getPosition()))
        {
            setEndHovered (false);
            setMouseCursor (juce::MouseCursor::IBeamCursor);
            return;
        }

        const Note note = findNoteAt (event.position);
        if (findEdge (note, event.position).has_value())
        {
            setEndHovered (false);
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            return;
        }

        const bool grabbable = note.isValid() || getRulerArea().contains (event.getPosition());
        setEndHovered (false);
        setMouseCursor (grabbable ? getOpenHandCursor() : juce::MouseCursor (juce::MouseCursor::NormalCursor));
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        drag = Drag::None;
        dragStart = event.position;
        if (event.mods.isMiddleButtonDown())
            return;
        if (event.mods.isLeftButtonDown() && isOverVelocityEdge (event.position))
        {
            drag = Drag::VelocityHeight;
            heightBeforeDrag = getVelocityHeight();
            return;
        }

        Pattern pattern = context.getSelectedPattern();
        const Channel channel = context.getSelectedChannel();
        if (!pattern.isValid() || !channel.isValid())
            return;

        if (event.mods.isLeftButtonDown() && getLaneLabelArea().contains (event.getPosition()))
        {
            showLaneMenu();
            return;
        }
        if (event.x < kKeyboardWidth)
        {
            startPreview (getKeyboardKeyAt (event.position), true);
            drag = Drag::Keys;
            return;
        }
        const bool createsLoop = event.mods.isRightButtonDown() || event.mods.isCommandDown();
        if ((createsLoop || isOverLoopEdge (event)) && loopBar.startDrag (event, getRulerArea()))
        {
            drag = Drag::Loop;
            return;
        }
        if (event.mods.isLeftButtonDown() && isOverPatternEnd (event.position))
        {
            context.beginEdit (TRANS ("Change pattern length"));
            drag = Drag::Length;
            beginDragAutoRepeat (kPullRepeatMs);
            mouseDrag (event);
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
            context.beginEdit (lane == NoteLane::Velocity ? TRANS ("Edit velocity") : TRANS ("Edit note settings"));
            if (event.mods.isRightButtonDown())
            {
                drag = Drag::ResetVelocity;
                lastDragPosition = event.position;
                resetVelocities (event.position);
                return;
            }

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
        if (event.mods.isCommandDown() && tool != EditTool::Slice)
        {
            startSelection (findAnyNoteAt (event.position));
            return;
        }

        if (startTool (event))
            return;

        startNoteDrag (pattern, channel, event.position, event.mods);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        scrollAtEdge (event);
        switch (drag)
        {
        case Drag::None:
            return;
        case Drag::Keys:
            playOrCarryKey (event);
            return;
        case Drag::Loop:
            loopBar.drag (event, getRulerArea());
            tipText = loopBar.getText();
            tipPosition = event.position;
            repaint();
            return;
        case Drag::Seek:
            seek (event);
            return;
        case Drag::Length:
            pullLength (event);
            return;
        case Drag::Velocity:
            dragVelocity (event);
            return;
        case Drag::ResetVelocity:
            resetVelocities (event.position);
            return;
        case Drag::VelocityHeight:
            setVelocityHeight (heightBeforeDrag - event.getDistanceFromDragStartY());
            return;
        case Drag::Erase:
            eraseAt (event.position);
            return;
        case Drag::Marquee:
            updateMarquee (keepInView (event.position));
            return;
        case Drag::Slice:
            aimSlice (event.position, event.mods);
            return;
        case Drag::Paint:
            paintNotes (keepInView (event.position));
            return;
        case Drag::Toggle:
            if (event.mouseWasDraggedSinceMouseDown() && findNoteAt (dragStart).isValid())
            {
                Pattern pattern = context.getSelectedPattern();
                startNoteDrag (pattern, context.getSelectedChannel(), dragStart, event.mods);
                mouseDrag (event);
            }
            return;
        case Drag::Move:
        case Drag::Resize:
        case Drag::ResizeStart:
            if (event.mouseWasDraggedSinceMouseDown())
            {
                noteMoves.run ([this, position = keepInView (event.position), snapping = getSnapping (event.mods),
                                together = stretchesTogether (event.mods)]
                               { together ? stretchNotes (position, snapping) : moveNotes (position, snapping); });
            }
            return;
        }
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (clickedInSelection && !event.mouseWasDraggedSinceMouseDown())
        {
            selection.assign (1, grabbed);
        }
        clickedInSelection = false;
        if (drag == Drag::Toggle)
        {
            toggleSelected (findAnyNoteAt (dragStart));
        }
        if (drag == Drag::Loop)
        {
            loopBar.endDrag (event);
        }
        if (drag == Drag::VelocityHeight)
        {
            juce::NullCheckedInvocation::invoke (context.optionsChanged);
        }
        noteMoves.finish();
        finishSlice();
        placeCarriedNote();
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
        const double tickBefore = grid.scrollTick;
        const float scrollBefore = scrollY;
        const bool zooms = event.mods.isCommandDown() || event.mods.isAltDown();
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
        if (!zooms)
        {
            carryDragStart (tickBefore, scrollBefore);
        }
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

        return false;
    }

    bool runCommand (EditCommand command)
    {
        const Pattern pattern = context.getSelectedPattern();
        const std::vector<Note> source = selection.empty() ? getNotes() : selection;
        if (!pattern.isValid() || !context.getSelectedChannel().isValid())
            return false;

        const juce::int64 length =
            selection.empty() ? pattern.getLengthTicks() : findRepeatLength (selection, grid.snapTicks, grid.beatTicks, grid.barTicks);
        switch (command)
        {
        case EditCommand::SelectAll:
            selection = source.size() > selection.size() ? source : getNotes();
            repaint();
            return true;
        case EditCommand::DeselectAll:
            selection.clear();
            repaint();
            return true;
        case EditCommand::Delete:
            deleteSelection();
            return true;
        case EditCommand::Cut:
        case EditCommand::Copy:
            if (source.empty() || (command == EditCommand::Cut && selection.empty()))
                return false;

            context.noteBlock = copyNotesAsBlock (source, length);
            pasteTick = static_cast<juce::int64> (context.noteBlock[kBlockStart]) + (command == EditCommand::Cut ? 0 : length);
            if (command == EditCommand::Cut)
            {
                deleteSelection();
            }
            return true;
        case EditCommand::Duplicate:
        {
            if (source.empty())
                return false;

            const juce::ValueTree block = copyNotesAsBlock (source, length);
            addBlock (block, static_cast<juce::int64> (block[kBlockStart]) + length, TRANS ("Duplicate"));
            return true;
        }
        case EditCommand::Paste:
            if (!context.noteBlock.isValid())
                return false;

            const juce::int64 start = pasteTick.value_or (static_cast<juce::int64> (context.noteBlock[kBlockStart]));
            addBlock (context.noteBlock, start, TRANS ("Paste"));
            pasteTick = start + static_cast<juce::int64> (context.noteBlock[kBlockLength]);
            return true;
        }

        return false;
    }

    void showStart() { showTicks (0, grid.beatTicks); }

    bool skips (juce::Point<int> direction, const juce::ModifierKeys& mods) const
    {
        return direction.x != 0 && !mods.isAnyModifierKeyDown() && selection.empty() && !keyCursor.has_value();
    }

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
    {
        if (skips (direction, mods))
        {
            const juce::int64 tick = context.skip (direction.x);
            showTicks (tick, tick + grid.beatTicks);
            return true;
        }
        if (selection.empty())
        {
            moveKeyCursor (direction, mods.isCommandDown());
            return true;
        }
        if (direction.y != 0)
        {
            transposeSelection (-direction.y * (mods.isCommandDown() ? 12 : 1));
            return true;
        }

        nudgeSelection (getNudge (direction.x, mods), mods.isShiftDown());
        return true;
    }

    juce::int64 getNudge (int direction, const juce::ModifierKeys& mods) const
    {
        const Snapping snapping = getSnapping (mods);
        if (snapping != Snapping::Grid)
            return direction * (snapping == Snapping::Free ? kFineNudge : grid.snapTicks);

        const Note& first = *std::ranges::min_element (selection, {}, &Note::getStart);
        const juce::int64 edge = first.getStart() + (mods.isShiftDown() ? first.getLength() : 0);
        return grid.getNextLine (edge, direction) - edge;
    }

    bool enterPressed()
    {
        Pattern pattern = context.getSelectedPattern();
        const Channel channel = context.getSelectedChannel();
        if (!pattern.isValid() || !channel.isValid())
            return false;
        if (releaseSelection())
            return true;
        if (!keyCursor.has_value())
        {
            placeKeyCursor();
            return true;
        }

        const Note existing = findNoteAtKeyCursor();
        if (existing.isValid())
        {
            selection.assign (1, existing);
            lastLength = existing.getLength();
        }
        else
        {
            context.beginEdit (TRANS ("Add note"));
            addNote (pattern, channel, keyCursor->tick, keyCursor->key);
        }

        startPreview (keyCursor->key);
        const juce::Component::SafePointer<PianoRollCanvas> self (this);
        juce::Timer::callAfterDelay (kKeyPreviewMs,
                                     [self]
                                     {
                                         if (self != nullptr && self->drag == Drag::None)
                                         {
                                             self->stopPreview();
                                         }
                                     });
        repaint();
        return true;
    }

    bool escapePressed()
    {
        if (releaseSelection())
            return true;

        const bool wasVisible = keyCursor.has_value();
        hideKeyCursor();
        return wasVisible;
    }

    void hideKeyCursor()
    {
        keyCursor.reset();
        repaint();
    }

    bool shortcutPressed (const juce::KeyPress& key)
    {
        const juce::ModifierKeys mods = key.getModifiers();
        const juce::juce_wchar letter = juce::CharacterFunctions::toUpperCase (static_cast<juce::juce_wchar> (key.getKeyCode()));
        const bool command = mods.isCommandDown() && !mods.isAltDown() && !mods.isShiftDown();
        const bool alt = mods.isAltDown() && !mods.isCommandDown() && !mods.isShiftDown();
        if (isShortcut (key, Shortcut::QuickQuantize))
            return runTool (toolQuickQuantize);

        const std::array<std::tuple<bool, juce::juce_wchar, int>, 2> keys{{{command, 'U', toolChop}, {alt, 'R', toolRandomize}}};
        for (const auto& [modifier, character, action] : keys)
        {
            if (modifier && letter == character)
                return runTool (action);
        }
        return false;
    }

    void addColourMenus (juce::PopupMenu& menu)
    {
        juce::PopupMenu newColours;
        juce::PopupMenu noteColours;
        juce::PopupMenu selectColours;
        std::set<int> used;
        for (const Note& note : getNotes())
        {
            used.insert (note.getColourIndex());
        }
        const juce::Colour channelColour = context.getSelectedChannel().getColourValue();
        for (int i = 0; i < kNumNoteColours; ++i)
        {
            const juce::Colour colour = getNoteColour (i, channelColour);
            addToolItem (newColours, kColourForNewNotes + i, getColourName (i), {}, true, colour, i == drawColour);
            addToolItem (noteColours, kColourNotes + i, getColourName (i), {}, hasNotes(), colour);
            if (used.count (i) > 0)
            {
                addToolItem (selectColours, kSelectColour + i, getColourName (i), {}, true, colour);
            }
        }
        menu.addSubMenu (TRANS ("Colour of new notes"), newColours);
        menu.addSubMenu (TRANS ("Colour the notes"), noteColours, hasNotes());
        menu.addSubMenu (TRANS ("Select notes by colour"), selectColours, hasNotes());
    }

    void addToolItem (juce::PopupMenu& menu, int action, const juce::String& name, const juce::String& shortcut, bool enabled,
                      juce::Colour colour = {}, bool ticked = false)
    {
        const juce::Component::SafePointer<PianoRollCanvas> self (this);
        const auto run = [self, action]
        {
            if (self != nullptr)
            {
                self->runTool (action);
            }
        };
        juce::PopupMenu::Item item = createMenuItem (name, shortcut).setEnabled (enabled).setTicked (ticked).setAction (run);
        item.colour = colour;
        menu.addItem (std::move (item));
    }

    bool runTool (int action)
    {
        if (juce::isPositiveAndBelow (action - kColourForNewNotes, kNumNoteColours))
        {
            drawColour = action - kColourForNewNotes;
            return true;
        }
        if (getNotes().empty())
            return false;
        if (juce::isPositiveAndBelow (action - kColourNotes, kNumNoteColours))
        {
            applyTool (TRANS ("Colour the notes"),
                       [index = action - kColourNotes] (NoteList, const std::vector<Note>& notes, juce::UndoManager* undo)
                       {
                           for (Note note : notes)
                           {
                               note.setColourIndex (index, undo);
                           }
                           return notes;
                       });
            return true;
        }
        if (juce::isPositiveAndBelow (action - kSelectColour, kNumNoteColours))
        {
            selection.clear();
            for (const Note& note : getNotes())
            {
                if (note.getColourIndex() == action - kSelectColour)
                {
                    selection.push_back (note);
                }
            }
            repaint();
            return true;
        }

        toolButton = toolButton == nullptr ? this : toolButton;
        switch (action)
        {
        case toolQuickQuantize:
            applyTool (TRANS ("Quantize"),
                       [this] (NoteList, const std::vector<Note>& notes, juce::UndoManager* undo)
                       {
                           notetools::quantize (notes, {grid.snapTicks, 1.0, true, false}, undo);
                           return notes;
                       });
            return true;
        case toolQuantize:
            showQuantize();
            return true;
        case toolLegato:
            applyTool (TRANS ("Legato"),
                       [] (NoteList, const std::vector<Note>& notes, juce::UndoManager* undo)
                       {
                           notetools::legato (notes, undo);
                           return notes;
                       });
            return true;
        case toolChop:
            applyTool (TRANS ("Chop"), [this] (NoteList list, const std::vector<Note>& notes, juce::UndoManager* undo)
                       { return notetools::chop (list, notes, juce::jmax (grid.snapTicks, kShortestChop), undo); });
            return true;
        case toolFlipTime:
        case toolFlipPitch:
            applyTool (TRANS ("Flip"),
                       [action] (NoteList, const std::vector<Note>& notes, juce::UndoManager* undo)
                       {
                           (action == toolFlipTime ? notetools::flipTime : notetools::flipPitch) (notes, undo);
                           return notes;
                       });
            return true;
        case toolRandomize:
            showRandomize();
            return true;
        case toolArpeggiate:
            showArpeggiate();
            return true;
        case toolLimitToScale:
            if (!scale.isActive())
                return false;
            applyTool (TRANS ("Move notes into the scale"),
                       [this] (NoteList, const std::vector<Note>& notes, juce::UndoManager* undo)
                       {
                           notetools::limitToScale (notes, scale, undo);
                           return notes;
                       });
            return true;
        default:
            return false;
        }
    }

    void setToolButton (juce::Component& button) { toolButton = &button; }

    void setChord (int newChord) { chord = newChord; }

    NoteToolWindow* getToolWindow() const { return toolWindow.getComponent(); }

private:
    using Tool = std::function<std::vector<Note> (NoteList, const std::vector<Note>&, juce::UndoManager*)>;

    std::vector<Note> getToolNotes() const { return selection.empty() ? getNotes() : selection; }

    void applyTool (const juce::String& name, const Tool& action)
    {
        const std::vector<Note> notes = getToolNotes();
        if (notes.empty())
            return;

        finishTool (action (getNoteList(), notes, context.beginEdit (name)));
    }

    void finishTool (const std::vector<Note>& result)
    {
        if (!selection.empty())
        {
            selection = result;
        }
        Pattern pattern = context.getSelectedPattern();
        extendPattern (pattern, notetools::findEnd (result));
        repaint();
    }

    void showToolWindow (const juce::String& title, std::vector<NoteToolOption> options, std::vector<double>& values,
                         NoteToolWindow::Apply apply, std::optional<juce::Rectangle<int>> place = std::nullopt)
    {
        auto window = std::make_unique<NoteToolWindow> (context, title, getNoteList(), getToolNotes(), std::move (options), values,
                                                        std::move (apply));
        window->onClose = [this] { toolBox.dismiss(); };
        window->onAccept = [this] (const std::vector<Note>& result) { finishTool (result); };
        toolWindow = window.get();
        if (place.has_value())
        {
            toolBox.show (*this, *place, std::move (window));
            return;
        }
        toolBox.show (*toolButton, toolButton->getLocalBounds(), std::move (window));
    }

    void showQuantize()
    {
        const juce::int64 bar = grid.barTicks;
        NoteToolOption gridOption{TRANS ("Grid")};
        gridOption.choices = getSnapNames();
        gridOption.defaultValue = getSnapIndex();
        NoteToolOption strength{TRANS ("Strength"), {0.0, 1.0}, 1.0, formatPercent};
        NoteToolOption starts{TRANS ("Move note starts")};
        starts.isSwitch = true;
        starts.defaultValue = 1.0;
        NoteToolOption ends{TRANS ("Move note ends")};
        ends.isSwitch = true;
        showToolWindow (TRANS ("Quantize"), {gridOption, strength, starts, ends}, quantizeSettings,
                        [bar] (NoteList, const std::vector<Note>& notes, const std::vector<double>& values, juce::UndoManager* undo)
                        {
                            notetools::quantize (notes, {getSnapTicks (values[0], bar), values[1], values[2] > 0.5, values[3] > 0.5}, undo);
                            return notes;
                        });
    }

    double getSnapIndex() const
    {
        const auto snap = std::find (kSnapValues.begin(), kSnapValues.end(), grid.snapTicks);
        return grid.snapTicks == grid.barTicks || snap == kSnapValues.end()
                   ? 0.0
                   : static_cast<double> (std::distance (kSnapValues.begin(), snap));
    }

    static juce::int64 getSnapTicks (double index, juce::int64 bar)
    {
        const size_t i = static_cast<size_t> (juce::jlimit (0, static_cast<int> (kSnapValues.size()) - 1, juce::roundToInt (index)));
        return i == 0 ? bar : kSnapValues[i];
    }

    void showArpeggiate()
    {
        NoteToolOption order{TRANS ("Order")};
        order.choices = {TRANS ("Upwards"), TRANS ("Downwards"), TRANS ("Up and down"), TRANS ("Random")};
        NoteToolOption speed{TRANS ("Speed")};
        speed.choices = getSnapNames();
        speed.defaultValue = getSnapIndex();
        const auto formatOctaves = [] (double value) { return juce::String (juce::roundToInt (value)); };
        const juce::int64 bar = grid.barTicks;
        showToolWindow (
            TRANS ("Arpeggiate"),
            {order, speed, {TRANS ("Length"), {0.1, 1.0}, 0.9, formatPercent}, {TRANS ("Octaves"), {1.0, 4.0}, 1.0, formatOctaves}},
            arpSettings,
            [bar] (NoteList list, const std::vector<Note>& notes, const std::vector<double>& values, juce::UndoManager* undo)
            {
                notetools::ArpOptions options;
                options.order = static_cast<notetools::ArpOptions::Order> (juce::jlimit (0, 3, juce::roundToInt (values[0])));
                options.step = getSnapTicks (values[1], bar);
                options.gate = values[2];
                options.octaves = juce::roundToInt (values[3]);
                return notetools::arpeggiate (list, notes, options, undo);
            });
    }

    void showRandomize()
    {
        const auto formatSteps = [] (double value) { return juce::String (value, 2) + " " + TRANS ("steps"); };
        const auto formatVariation = [] (double value) { return juce::String (juce::roundToInt (value)); };
        showToolWindow (TRANS ("Randomize"),
                        {{TRANS ("Timing"), {0.0, 1.0}, 0.25, formatSteps},
                         {TRANS ("Velocity"), {0.0, 1.0}, 0.2, formatPercent},
                         {TRANS ("Length"), {0.0, 1.0}, 0.0, formatPercent},
                         {TRANS ("Variation"), {1.0, 99.0}, 1.0, formatVariation}},
                        randomSettings,
                        [] (NoteList, const std::vector<Note>& notes, const std::vector<double>& values, juce::UndoManager* undo)
                        {
                            const juce::int64 timing = static_cast<juce::int64> (std::llround (values[0] * kPpq / 4));
                            notetools::randomize (notes, {timing, values[1], values[2], juce::roundToInt (values[3])}, undo);
                            return notes;
                        });
    }

    enum class Drag
    {
        None,
        Keys,
        Seek,
        Loop,
        Length,
        Velocity,
        ResetVelocity,
        VelocityHeight,
        Erase,
        Marquee,
        Slice,
        Paint,
        Toggle,
        Move,
        Resize,
        ResizeStart
    };

    enum class NoteTool
    {
        Quantise,
        Legato,
        Glue,
        Chop,
        Strum,
        Humanise
    };

    struct NoteToolInfo
    {
        NoteTool tool;
        const char* name;
        const char* hint;
        char letter;
    };

    static const std::vector<NoteToolInfo>& getNoteTools()
    {
        static const std::vector<NoteToolInfo> tools{
            {NoteTool::Quantise, "Quantise", "Moves notes onto the grid", 'Q'},
            {NoteTool::Legato, "Legato", "Holds every note until the next one", 'L'},
            {NoteTool::Glue, "Glue", "Joins touching notes of the same key", 'G'},
            {NoteTool::Chop, "Chop", "Cuts notes at every grid line", 'U'},
            {NoteTool::Strum, "Strum", "Plays chords one string after the other, like on a guitar", 0},
            {NoteTool::Humanise, "Humanise", "Varies timing and velocity a little, so it sounds less like a machine", 0}};
        return tools;
    }

    void applyNoteTool (NoteTool noteTool)
    {
        NoteList list = getNoteList();
        const std::vector<Note> notes = selection.size() > 1 ? selection : getNotes();
        if (notes.empty())
            return;

        juce::UndoManager* undo = context.beginEdit (TRANS ("Change notes"));
        switch (noteTool)
        {
        case NoteTool::Quantise:
            quantiseNotes (notes, grid.snapTicks, undo);
            return;
        case NoteTool::Legato:
            joinNotesToNext (notes, undo);
            return;
        case NoteTool::Glue:
            glueNotes (list, notes, undo);
            return;
        case NoteTool::Chop:
            chopNotes (list, notes, grid.snapTicks, undo);
            return;
        case NoteTool::Strum:
            strumNotes (notes, kStrumSpacing, undo);
            return;
        case NoteTool::Humanise:
            humaniseNotes (notes, juce::Random::getSystemRandom(), undo);
            return;
        }
    }

    bool startTool (const juce::MouseEvent& event)
    {
        if (tool == EditTool::Slice)
        {
            aimSlice (event.position, event.mods);
            drag = Drag::Slice;
            repaint();
            return true;
        }
        if (findNoteAt (event.position).isValid())
            return false;
        if (tool == EditTool::Select)
        {
            startSelection ({});
            return true;
        }
        if (tool != EditTool::Paint)
            return false;

        context.beginEdit (TRANS ("Add note"));
        selection.clear();
        drag = Drag::Paint;
        paintNotes (event.position);
        return true;
    }

    void paintNotes (juce::Point<float> position)
    {
        Pattern pattern = context.getSelectedPattern();
        const float right = static_cast<float> (getNoteArea().getRight() - 1);
        const juce::int64 tick = grid.xToTick (juce::jmin (right, position.x) - static_cast<float> (kKeyboardWidth));
        const juce::int64 start = grid.snapDown (tick);
        const int key = yToKey (position.y);
        const std::vector<Note> notes = getNotes();
        const bool isTaken = std::any_of (notes.begin(), notes.end(),
                                          [this, start, key] (const Note& note)
                                          {
                                              return note.getKey() == key && note.isSlide() == slideMode &&
                                                     note.getStart() < start + lastLength && note.getStart() + note.getLength() > start;
                                          });
        if (isTaken)
            return;

        addNote (pattern, context.getSelectedChannel(), start, key);
        startPreview (key);
    }

    bool isOverSliceArea (juce::Point<float> position) const
    {
        return tool == EditTool::Slice && getNoteArea().toFloat().contains (position);
    }

    void aimSlice (juce::Point<float> position, juce::ModifierKeys mods)
    {
        const bool isCutting = drag == Drag::Slice && slice.has_value();
        if (!isCutting && !isOverSliceArea (position))
        {
            hideSlicePreview();
            return;
        }

        const juce::int64 tick = grid.xToTick (position.x - static_cast<float> (kKeyboardWidth));
        const std::optional<SliceLine> previous = slice;
        sliceAim = position;
        slice = SliceLine{getSliceTick (grid, tick, grid.snapTicks, mods), isCutting ? previous->fromY : position.y, position.y};
        if (isCutting)
        {
            tipText = formatExactPosition (slice->tick, grid.barTicks, grid.beatTicks);
            tipPosition = position;
        }
        if (!previous.has_value() || previous->tick != slice->tick || getSlicedRange (*previous) != getSlicedRange (*slice))
        {
            repaint();
        }
    }

    void hideSlicePreview()
    {
        if (drag == Drag::Slice || !slice.has_value())
            return;

        slice.reset();
        repaint();
    }

    juce::Range<float> getSlicedRange (const SliceLine& cut) const
    {
        const juce::Range<float> line = cut.getRange();
        return {keyToY (yToKey (line.getStart())), keyToY (yToKey (line.getEnd())) + keyHeight};
    }

    void finishSlice()
    {
        if (drag != Drag::Slice || !slice.has_value())
            return;

        const juce::int64 tick = slice->tick;
        const juce::Range<float> range = getSlicedRange (*slice).expanded (-1.0f);
        slice.reset();
        std::vector<Note> notes;
        for (const Note& note : getNotes())
        {
            const bool isCut = note.getStart() < tick && note.getStart() + note.getLength() > tick && !note.isSlide();
            if (isCut && juce::Range<float>::withStartAndLength (keyToY (note.getKey()), keyHeight).intersects (range))
            {
                notes.push_back (note);
            }
        }
        if (!notes.empty())
        {
            selection = sliceNotes (getNoteList(), notes, tick, context.beginEdit (TRANS ("Slice")));
            juce::NullCheckedInvocation::invoke (onSliced);
        }
    }

    bool isPlayingPattern() const
    {
        const TransportState transport = context.engine.getTransportState();
        return transport.playing && transport.mode == PlayMode::Pattern && context.getSelectedPattern().isValid();
    }

    void updatePlayingKeys()
    {
        std::set<int> keys;
        if (meetsPiano && isPlayingPattern())
        {
            if (!trace.has_value())
            {
                trace = traceNotes (getSpans (getNotes()));
            }
            const double tick =
                static_cast<double> (context.engine.getTransportState().tick % context.getSelectedPattern().getLengthTicks());
            for (const HeardNote& note : trace->heard)
            {
                const double start = static_cast<double> (note.span.start);
                const double end = static_cast<double> (note.span.end);
                if (tick >= start && tick < end - juce::jmin (kKeyReleaseGap, (end - start) * 0.25))
                {
                    keys.insert (juce::roundToInt (note.getKeyAt (tick)));
                }
            }
        }
        if (keys != playingKeys)
        {
            playingKeys = std::move (keys);
            repaint (0, 0, kKeyboardWidth, getHeight());
        }
    }

    void paintNextRounds (juce::Graphics& g, juce::Colour colour) const
    {
        const juce::Range<juce::int64> loop = context.getPlayingRange (PlayMode::Pattern);
        const juce::Rectangle<int> area = getNoteArea();
        const float width = grid.lengthToWidth (loop.getLength());
        if (!meetsPiano || width < 4.0f || !isPlayingPattern())
            return;

        for (float left = static_cast<float> (area.getX()) + grid.tickToX (loop.getEnd()); left < static_cast<float> (area.getRight());
             left += width)
        {
            const float shift = left - static_cast<float> (area.getX()) - grid.tickToX (loop.getStart());
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (
                juce::Rectangle<float> (left, static_cast<float> (area.getY()), width, static_cast<float> (area.getHeight()))
                    .getSmallestIntegerContainer());
            g.addTransform (juce::AffineTransform::translation (shift, 0.0f));
            for (const Note& note : getNotes())
            {
                if (loop.contains (note.getStart()))
                {
                    paintNote (g, note, colour);
                }
            }
        }
    }

    struct KeyCursor
    {
        juce::int64 tick;
        int key;
    };

    bool releaseSelection()
    {
        if (selection.empty())
            return false;

        keyCursor = KeyCursor{selection.front().getStart(), selection.front().getKey()};
        selection.clear();
        repaint();
        return true;
    }

    void placeKeyCursor()
    {
        const juce::int64 visibleTick = static_cast<juce::int64> (std::ceil (grid.scrollTick));
        const juce::int64 tick = grid.snapDown (visibleTick + grid.snapTicks - 1);
        keyCursor = KeyCursor{tick, yToKey (static_cast<float> (getNoteArea().getCentreY()))};
        showKeyCursor();
    }

    void moveKeyCursor (juce::Point<int> direction, bool far)
    {
        if (!keyCursor.has_value())
        {
            placeKeyCursor();
            return;
        }

        const juce::int64 step = far ? juce::jmax (grid.snapTicks, grid.beatTicks) : grid.snapTicks;
        const juce::int64 aligned = keyCursor->tick / step * step;
        const juce::int64 target = direction.x < 0 && aligned < keyCursor->tick ? aligned : aligned + direction.x * step;
        keyCursor->tick = direction.x == 0 ? keyCursor->tick : juce::jmax (static_cast<juce::int64> (0), target);
        keyCursor->key = juce::jlimit (0, kNumKeys - 1, keyCursor->key - direction.y * (far ? 12 : 1));
        showKeyCursor();
    }

    void showKeyCursor()
    {
        const juce::Rectangle<float> area = getNoteArea().toFloat();
        const float y = keyToY (keyCursor->key);
        scrollY += juce::jmax (0.0f, y + keyHeight - area.getBottom()) - juce::jmax (0.0f, area.getY() - y);
        showTicks (keyCursor->tick, keyCursor->tick + grid.snapTicks);
    }

    Note findNoteAtKeyCursor() const
    {
        Note found;
        for (const Note& note : getNotes())
        {
            const bool covers = note.getStart() <= keyCursor->tick && note.getStart() + note.getLength() > keyCursor->tick;
            if (covers && note.getKey() == keyCursor->key && note.isSlide() == slideMode)
            {
                found = note;
            }
        }

        return found;
    }

    void paintKeyPosition (juce::Graphics& g) const
    {
        if (!keyCursor.has_value() || !selection.empty())
            return;

        const Note note = findNoteAtKeyCursor();
        const juce::Rectangle<float> cell (static_cast<float> (kKeyboardWidth) + grid.tickToX (keyCursor->tick), keyToY (keyCursor->key),
                                           grid.lengthToWidth (grid.snapTicks), keyHeight);
        paintKeyCursor (g, note.isValid() ? getNoteBounds (note) : cell, *this);
    }

    Note addNote (Pattern& pattern, const Channel& channel, juce::int64 start, int key)
    {
        juce::UndoManager* undo = context.continueEdit();
        NoteList list = pattern.getNoteList (channel.getId(), true, undo);
        const std::vector<int> keys =
            chord >= 0 && !slideMode ? notetools::getChordKeys (key, static_cast<notetools::Chord> (chord), scale) : std::vector<int>{key};
        placed.clear();
        placedAt = juce::Time::getMillisecondCounter();
        for (const int chordKey : keys)
        {
            placed.push_back (list.addNote (start, lastLength, chordKey, kDefaultVelocity, undo));
            if (drawColour > 0)
            {
                placed.back().setColourIndex (drawColour, undo);
            }
            if (slideMode)
            {
                placed.back().setSlide (true, undo);
            }
        }
        extendPattern (pattern, start + lastLength);
        return placed.front();
    }

    void playOrCarryKey (const juce::MouseEvent& event)
    {
        const bool wasCarrying = carried.has_value();
        carried.reset();
        if (event.position.x < static_cast<float> (kKeyboardWidth))
        {
            startPreview (getKeyboardKeyAt (event.position), true);
        }
        else if (event.mods.isLeftButtonDown() && previewKey >= 0)
        {
            const float right = static_cast<float> (getNoteArea().getRight() - 1);
            const juce::int64 tick = grid.xToTick (juce::jmin (right, event.position.x) - static_cast<float> (kKeyboardWidth));
            carried = KeyCursor{event.mods.isAltDown() ? tick : grid.snapDown (tick), previewKey};
            tipText = formatExactPosition (carried->tick, grid.barTicks, grid.beatTicks) + "   " + getKeyName (carried->key);
            tipPosition = event.position;
        }
        if (wasCarrying != carried.has_value())
        {
            tipText = carried.has_value() ? tipText : juce::String();
            setMouseCursor (carried.has_value() ? getClosedHandCursor() : juce::MouseCursor (juce::MouseCursor::NormalCursor));
        }
        repaint();
    }

    void placeCarriedNote()
    {
        const std::optional<KeyCursor> target = std::exchange (carried, std::nullopt);
        Pattern pattern = context.getSelectedPattern();
        const Channel channel = context.getSelectedChannel();
        if (!target.has_value() || !pattern.isValid() || !channel.isValid())
            return;

        context.beginEdit (TRANS ("Add note"));
        addNote (pattern, channel, target->tick, target->key);
        selection = placed;
    }

    void paintCarriedNote (juce::Graphics& g, juce::Colour colour) const
    {
        if (!carried.has_value())
            return;

        const juce::Rectangle<float> bounds (static_cast<float> (kKeyboardWidth) + grid.tickToX (carried->tick), keyToY (carried->key),
                                             juce::jmax (3.0f, grid.lengthToWidth (lastLength)), keyHeight);
        g.setColour (colour.withAlpha (0.16f));
        g.fillRect (getNoteArea().toFloat().withY (bounds.getY()).withHeight (keyHeight));
        g.setColour (colour.withAlpha (0.75f));
        g.fillRoundedRectangle (bounds.reduced (0.5f), 3.0f);
        g.setColour (findColour (themeText));
        g.drawRoundedRectangle (bounds.reduced (0.5f), 3.0f, 1.2f);
    }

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
    int getVelocityHeight() const
    {
        const int available = getContentArea().getHeight() - kRulerHeight - kMinNoteAreaHeight;
        return juce::jlimit (kMinVelocityHeight, juce::jmax (kMinVelocityHeight, available), context.velocityHeight);
    }

    void setVelocityHeight (int height)
    {
        context.velocityHeight = height;
        context.velocityHeight = getVelocityHeight();
        resized();
        repaint();
    }

    bool isOverVelocityEdge (juce::Point<float> position) const
    {
        return getContentArea().toFloat().contains (position) &&
               std::abs (position.y - static_cast<float> (getVelocityArea().getY())) <= static_cast<float> (kVelocityGrabDistance);
    }

    void showLfo()
    {
        const std::vector<Note> notes = selection.empty() ? getNotes() : selection;
        if (notes.empty())
            return;

        std::unique_ptr<VelocityLfo> window = std::make_unique<VelocityLfo> (context, notes, lfoSettings, lane);
        window->onClose = [this] { lfoBox.dismiss(); };
        lfoBox.show (lfoButton, lfoButton.getLocalBounds(), std::move (window));
    }

    juce::Rectangle<int> getLaneLabelArea() const { return {6, getVelocityArea().getY() + 5, kKeyboardWidth - 8, 26}; }

    juce::Rectangle<int> getVelocityArea() const
    {
        return getContentArea().withTrimmedLeft (kKeyboardWidth).removeFromBottom (getVelocityHeight());
    }
    juce::Rectangle<int> getNoteArea() const
    {
        return getContentArea().withTrimmedLeft (kKeyboardWidth).withTrimmedTop (kRulerHeight).withTrimmedBottom (getVelocityHeight());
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

    int getKeyboardKeyAt (juce::Point<float> position) const
    {
        const int key = yToKey (position.y);
        if (!isBlackKey (key) || position.x < kBlackKeyWidth)
            return key;

        return position.y < keyToY (key) + keyHeight * 0.5f ? key + 1 : key - 1;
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
        const Note note = findAnyNoteAt (position);
        return slideMode && note.isValid() && !note.isSlide() ? Note() : note;
    }

    Note findAnyNoteAt (juce::Point<float> position) const
    {
        if (!getNoteArea().toFloat().contains (position))
            return {};

        const std::vector<Note> notes = getNotes();
        Note found;
        for (auto note = notes.rbegin(); note != notes.rend(); ++note)
        {
            if (!getNoteBounds (*note).contains (position))
                continue;
            if (note->isSlide())
                return *note;

            found = found.isValid() ? found : *note;
        }

        return found;
    }

    struct Edge
    {
        Note note;
        bool isStart;
    };

    std::optional<Edge> findEdge (const Note& note, juce::Point<float> position) const
    {
        if (!note.isValid())
            return std::nullopt;

        const juce::Rectangle<float> bounds = getNoteBounds (note);
        const float reach = juce::jmin (kResizeEdge, bounds.getWidth() * kResizeShare);
        const bool isStart = position.x < bounds.getX() + reach;
        if (!isStart && position.x <= bounds.getRight() - reach)
            return std::nullopt;
        if (isSelected (note))
            return Edge{note, isStart};

        const float edge = isStart ? bounds.getX() : bounds.getRight();
        for (const Note& selected : selection)
        {
            if (selected.getKey() != note.getKey() || (slideMode && !selected.isSlide()))
                continue;

            const juce::Rectangle<float> other = getNoteBounds (selected);
            if (std::abs (other.getRight() - edge) < 1.0f)
                return Edge{selected, false};
            if (std::abs (other.getX() - edge) < 1.0f)
                return Edge{selected, true};
        }

        return Edge{note, isStart};
    }

    bool isOverLoopEdge (const juce::MouseEvent& event) const
    {
        const bool onPatternHandle = isOverPatternEnd (event.position) && event.position.x >= getPatternEndX();
        return !onPatternHandle && loopBar.isOverEdge (event, getRulerArea());
    }

    float getPatternEndX() const
    {
        return static_cast<float> (kKeyboardWidth) + grid.tickToX (context.getSelectedPattern().getLengthTicks());
    }

    bool isOverPatternEnd (juce::Point<float> position) const
    {
        if (!context.getSelectedPattern().isValid() || std::abs (position.x - getPatternEndX()) > kEndGrabDistance)
            return false;

        return getRulerArea().toFloat().contains (position) ||
               (getNoteArea().toFloat().contains (position) && !findNoteAt (position).isValid());
    }

    void setEndHovered (bool isHovered)
    {
        if (std::exchange (endHovered, isHovered) != isHovered)
        {
            repaint();
        }
    }

    void carryDragStart (double tickBefore, float scrollBefore)
    {
        dragStart.x -= static_cast<float> ((grid.scrollTick - tickBefore) * grid.pixelsPerTick);
        dragStart.y -= scrollY - scrollBefore;
    }

    juce::Point<float> keepInView (juce::Point<float> position) const
    {
        const juce::Rectangle<float> area = getNoteArea().toFloat();
        const float left = grid.scrollTick > 0.0 ? area.getX() : juce::jmin (area.getX(), position.x);
        return {juce::jlimit (left, area.getRight() - 1.0f, position.x), juce::jlimit (area.getY(), area.getBottom() - 1.0f, position.y)};
    }

    void scrollAtEdge (const juce::MouseEvent& event)
    {
        const bool resizes = drag == Drag::Resize || drag == Drag::ResizeStart;
        if (!resizes && drag != Drag::Move && drag != Drag::Marquee && drag != Drag::Paint)
            return;

        juce::Point<float> step;
        if (event.mouseWasDraggedSinceMouseDown())
        {
            step = edgeScroller.getStep (getNoteArea().toFloat(), event.mouseDownPosition, event.position);
        }
        step.y = resizes ? 0.0f : step.y;
        beginDragAutoRepeat (step.isOrigin() ? 0 : EdgeScroller::kRepeatMs);
        if (step.isOrigin())
            return;

        const double tickBefore = grid.scrollTick;
        const float scrollBefore = scrollY;
        const double lastTick = getContentEnd() - static_cast<double> (getNoteArea().getWidth()) / grid.pixelsPerTick;
        const double tick = juce::jmax (0.0, tickBefore + static_cast<double> (step.x) / grid.pixelsPerTick);
        grid.scrollTick = drag == Drag::Marquee ? juce::jmin (tick, juce::jmax (tickBefore, lastTick)) : tick;
        scrollY += step.y;
        updateScrollBars();
        carryDragStart (tickBefore, scrollBefore);
        repaint();
    }

    void pullLength (const juce::MouseEvent& event)
    {
        const juce::Rectangle<float> area = getNoteArea().toFloat();
        const float overshoot = event.position.x - juce::jlimit (area.getX(), area.getRight(), event.position.x);
        if (!juce::approximatelyEqual (overshoot, 0.0f))
        {
            const double step = static_cast<double> (juce::jlimit (-kPullScrollStep, kPullScrollStep, overshoot));
            grid.scrollTick = juce::jmax (0.0, grid.scrollTick + step / grid.pixelsPerTick);
        }

        Pattern pattern = context.getSelectedPattern();
        const juce::int64 snap = event.mods.isAltDown() ? juce::jmin (grid.snapTicks, grid.beatTicks / 4) : grid.beatTicks;
        const float x = juce::jlimit (area.getX(), area.getRight(), event.position.x) - static_cast<float> (kKeyboardWidth);
        const juce::int64 units = (grid.xToTick (x) + snap / 2) / snap;
        const juce::int64 length = juce::jmax (static_cast<juce::int64> (1), units) * snap;
        if (length != pattern.getLengthTicks())
        {
            pattern.setLengthTicks (length, context.continueEdit());
        }

        const juce::int64 bars = length / grid.barTicks;
        const juce::String barText = juce::String (bars) + " " + (bars == 1 ? TRANS ("bar") : TRANS ("bars"));
        tipText = length % grid.barTicks == 0 ? barText : formatLength (length, grid.beatTicks);
        tipPosition = event.position;
        updateScrollBars();
        repaint();
    }

    bool isSelected (const Note& note) const { return std::find (selection.begin(), selection.end(), note) != selection.end(); }

    void startSelection (const Note& note)
    {
        if (note.isValid())
        {
            drag = Drag::Toggle;
            return;
        }

        selection.clear();
        drag = Drag::Marquee;
        repaint();
    }

    void toggleSelected (const Note& note)
    {
        if (!note.isValid())
            return;

        if (isSelected (note))
        {
            selection.erase (std::remove (selection.begin(), selection.end(), note), selection.end());
        }
        else
        {
            selection.push_back (note);
        }
        repaint();
    }

    void startNoteDrag (Pattern& pattern, const Channel& channel, juce::Point<float> position, const juce::ModifierKeys& mods)
    {
        Note note = findNoteAt (position);
        const bool placing = !note.isValid();
        lengthBeforeDrag = pattern.getLengthTicks();
        const std::optional<Edge> edge = findEdge (note, position);
        const bool resizing = placing ? mods.isShiftDown() : edge.has_value();
        drag = resizing ? Drag::Resize : Drag::Move;
        if (edge.has_value())
        {
            note = edge->note;
            drag = edge->isStart ? Drag::ResizeStart : Drag::Resize;
        }
        setMouseCursor (resizing ? juce::MouseCursor (juce::MouseCursor::LeftRightResizeCursor) : getClosedHandCursor());
        const bool copying = !placing && !resizing && mods.isShiftDown();
        context.beginEdit (placing ? TRANS ("Add note")
                                   : (resizing ? TRANS ("Resize notes") : (copying ? TRANS ("Copy notes") : TRANS ("Move notes"))));
        if (!note.isValid())
        {
            const juce::int64 tick = grid.xToTick (position.x - static_cast<float> (kKeyboardWidth));
            const juce::int64 start = mods.isAltDown() ? tick : grid.snapDown (tick);
            note = addNote (pattern, channel, start, yToKey (position.y));
            selection = placed;
        }
        clickedInSelection = !placing && isSelected (note);
        if (!clickedInSelection && !placing)
        {
            selection.assign (1, note);
        }
        if (copying)
        {
            NoteList list = getNoteList();
            for (const Note& selected : selection)
            {
                list.getTree().appendChild (selected.getTree().createCopy(), context.continueEdit());
            }
            clickedInSelection = false;
        }

        lastLength = note.getLength();
        originals.clear();
        for (const Note& selected : selection)
        {
            const juce::int64 length = placing && resizing ? grid.snapTicks : selected.getLength();
            originals.push_back ({selected, selected.getStart(), length, selected.getKey()});
        }
        grabbed = note;
        updateTip (position);
        if (!isSounding (note))
        {
            startPreview (note.getKey());
        }
        repaint();
    }

    void seek (const juce::MouseEvent& event)
    {
        const juce::int64 tick = grid.xToTick (event.position.x - static_cast<float> (kKeyboardWidth));
        const juce::int64 target = event.mods.isAltDown() ? tick : grid.snapNearest (tick);
        context.engine.setPositionTicks (target);
        pasteTick = target;
        tipText = formatExactPosition (target, grid.barTicks, grid.beatTicks);
        tipPosition = event.position;
        repaint();
    }

    void updateTip (juce::Point<float> position)
    {
        const juce::String start = formatExactPosition (grabbed.getStart(), grid.barTicks, grid.beatTicks);
        tipText = start + "   " + (drag != Drag::Move ? formatLength (grabbed.getLength(), grid.beatTicks) : getKeyName (grabbed.getKey()));
        if (!scale.contains (grabbed.getKey()))
        {
            tipText += "   " + TRANS ("not in") + " " + scale.getName();
        }
        tipPosition = position;
        repaint();
    }

    enum class Snapping
    {
        Steps,
        Grid,
        Free
    };

    static Snapping getSnapping (const juce::ModifierKeys& mods)
    {
        if (mods.isAltDown())
            return Snapping::Free;

        return mods.isCommandDown() ? Snapping::Grid : Snapping::Steps;
    }

    juce::int64 getGridDelta (juce::int64 ticks) const
    {
        const auto original = std::ranges::find (originals, grabbed, &Original::note);
        if (original == originals.end())
            return ticks;

        const juce::int64 start = original->start;
        const juce::int64 end = start + original->length;
        if (drag == Drag::Resize)
        {
            const juce::int64 earliest = grid.snapDown (start + kShortestNote + grid.snapTicks - 1);
            return juce::jmax (earliest, grid.snapNearest (juce::jmax (start, end + ticks))) - end;
        }

        const juce::int64 target = grid.snapNearest (juce::jmax (juce::int64 (0), start + ticks));
        if (drag == Drag::Move)
            return target - start;

        return juce::jmin (target, grid.snapDown (juce::jmax (juce::int64 (0), end - kShortestNote))) - start;
    }

    juce::int64 getTickDelta (double ticks, Snapping snapping) const
    {
        const juce::int64 exact = std::llround (ticks);
        if (snapping == Snapping::Free)
            return exact;
        if (snapping == Snapping::Grid)
            return getGridDelta (exact);

        return juce::roundToInt (ticks / static_cast<double> (grid.snapTicks)) * grid.snapTicks;
    }

    bool stretchesTogether (const juce::ModifierKeys& mods) const
    {
        return drag != Drag::Move && originals.size() > 1 && context.stretchesTogether != mods.isShiftDown();
    }

    juce::int64 getStretchTarget (juce::int64 edge, double ticks, Snapping snapping) const
    {
        if (snapping == Snapping::Grid)
            return grid.snapNearest (juce::jmax (static_cast<juce::int64> (0), edge + std::llround (ticks)));

        return edge + getTickDelta (ticks, snapping);
    }

    void stretchNotes (juce::Point<float> position, Snapping snapping)
    {
        const auto pulled = std::ranges::find (originals, grabbed, &Original::note);
        if (pulled == originals.end())
            return;

        juce::int64 first = pulled->start;
        juce::int64 last = pulled->start + pulled->length;
        double smallest = 0.0;
        for (const Original& original : originals)
        {
            first = juce::jmin (first, original.start);
            last = juce::jmax (last, original.start + original.length);
            smallest = juce::jmax (smallest, static_cast<double> (juce::jmin (kShortestNote, original.length)) /
                                                 static_cast<double> (original.length));
        }

        const bool pullsStart = drag == Drag::ResizeStart;
        const juce::int64 anchor = pullsStart ? last : first;
        const juce::int64 edge = pulled->start + (pullsStart ? 0 : pulled->length);
        const juce::int64 target = getStretchTarget (edge, static_cast<double> (position.x - dragStart.x) / grid.pixelsPerTick, snapping);
        const double wanted = static_cast<double> (target - anchor) / static_cast<double> (edge - anchor);
        const double largest =
            pullsStart ? static_cast<double> (last) / static_cast<double> (last - first) : std::numeric_limits<double>::max();
        const double factor = juce::jmin (largest, juce::jmax (smallest, wanted));
        const auto stretch = [anchor, factor] (juce::int64 tick)
        { return juce::jmax (static_cast<juce::int64> (0), anchor + std::llround (static_cast<double> (tick - anchor) * factor)); };

        juce::UndoManager* undo = context.continueEdit();
        for (Original& original : originals)
        {
            const juce::int64 start = stretch (original.start);
            original.note.setStart (start, undo);
            original.note.setLength (juce::jmax (static_cast<juce::int64> (1), stretch (original.start + original.length) - start), undo);
        }
        fitPattern (stretch (last), undo);
        updateTip (position);
    }

    void fitPattern (juce::int64 end, juce::UndoManager* undo)
    {
        Pattern pattern = context.getSelectedPattern();
        const juce::int64 length = end <= lengthBeforeDrag ? lengthBeforeDrag : getExtendedLength (lengthBeforeDrag, end);
        if (length != pattern.getLengthTicks())
        {
            pattern.setLengthTicks (length, undo);
        }
    }

    void moveNotes (juce::Point<float> position, Snapping snapping)
    {
        const juce::int64 shortest = snapping == Snapping::Steps ? grid.snapTicks : kShortestNote;
        juce::int64 tickDelta = getTickDelta (static_cast<double> (position.x - dragStart.x) / grid.pixelsPerTick, snapping);
        int keyDelta = drag == Drag::Move ? yToKey (position.y) - yToKey (dragStart.y) : 0;
        for (const Original& original : originals)
        {
            const juce::int64 shrinkable = original.length - juce::jmin (shortest, original.length);
            tickDelta = juce::jmax (tickDelta, drag == Drag::Resize ? -shrinkable : -original.start);
            if (drag == Drag::ResizeStart)
            {
                tickDelta = juce::jmin (tickDelta, shrinkable);
            }
            keyDelta = juce::jlimit (-original.key, kNumKeys - 1 - original.key, keyDelta);
        }

        juce::UndoManager* undo = context.continueEdit();
        juce::int64 end = 0;
        for (Original& original : originals)
        {
            if (drag == Drag::Resize)
            {
                original.note.setStart (original.start, undo);
                original.note.setLength (original.length + tickDelta, undo);
                lastLength = original.note.getLength();
            }
            else if (drag == Drag::ResizeStart)
            {
                original.note.setStart (original.start + tickDelta, undo);
                original.note.setLength (original.length - tickDelta, undo);
                lastLength = original.note.getLength();
            }
            else
            {
                original.note.setStart (original.start + tickDelta, undo);
                original.note.setKey (original.key + keyDelta, undo);
            }
            end = juce::jmax (end, original.note.getStart() + original.note.getLength());
        }

        fitPattern (end, undo);
        updateTip (position);
        if (drag == Drag::Move && keyDelta != 0 && previewKey >= 0)
        {
            startPreview (yToKey (position.y));
        }
    }

    juce::int64 getExtendedLength (juce::int64 current, juce::int64 end) const
    {
        const juce::int64 unit = current % grid.barTicks == 0 ? grid.barTicks : grid.beatTicks;
        return (end + unit - 1) / unit * unit;
    }

    void extendPattern (Pattern& pattern, juce::int64 end)
    {
        if (end <= pattern.getLengthTicks())
            return;

        pattern.setLengthTicks (getExtendedLength (pattern.getLengthTicks(), end), context.continueEdit());
    }

    void eraseAt (juce::Point<float> position)
    {
        const Note note = findAnyNoteAt (position);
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
                velocityPosition.y = area.getBottom() - getLaneValue (note, lane) * area.getHeight();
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

    void resetVelocities (juce::Point<float> position)
    {
        const juce::Range<float> crossed = juce::Range<float>::between (lastDragPosition.x, position.x).expanded (kVelocityHandleReach);
        lastDragPosition = position;
        for (Note note : getNotes())
        {
            if (crossed.contains (getVelocityHandleX (note)) && canEditVelocity (note))
            {
                changeVelocity (note, getLaneDefault (lane), position);
            }
        }
    }

    float getVelocityHandleX (const Note& note) const { return getNoteBounds (note).getX() + 3.0f; }

    bool isVelocityHandleAt (const Note& note, float x) const { return std::abs (getVelocityHandleX (note) - x) < kVelocityHandleReach; }

    bool canEditVelocity (const Note& note) const { return selection.size() <= 1 || isSelected (note); }

    void changeVelocity (Note note, float value, juce::Point<float> position)
    {
        setLaneValue (note, lane, value, context.continueEdit());
        tipText = getNoteLaneNames()[static_cast<int> (lane)] + " " + formatLaneValue (lane, getLaneValue (note, lane));
        tipPosition = position;
    }

    void editVelocity (juce::Point<float> position)
    {
        const juce::Rectangle<float> area = getVelocityArea().toFloat().reduced (0.0f, 4.0f);
        const float minimum = lane == NoteLane::Velocity ? 0.01f : 0.0f;
        float value = juce::jlimit (minimum, 1.0f, (area.getBottom() - position.y) / area.getHeight());
        if (hasCentre (lane) && std::abs (value - 0.5f) < 0.02f)
        {
            value = 0.5f;
        }
        for (const Note& note : getNotes())
        {
            if (isVelocityHandleAt (note, position.x) && canEditVelocity (note))
            {
                changeVelocity (note, value, position);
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
        const Note underCursor = selection.empty() && keyCursor.has_value() ? findNoteAtKeyCursor() : Note();
        if (underCursor.isValid())
        {
            selection.assign (1, underCursor);
        }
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

    juce::ValueTree copyNotesAsBlock (const std::vector<Note>& notes, juce::int64 length) const
    {
        juce::int64 start = notes.front().getStart();
        for (const Note& note : notes)
        {
            start = juce::jmin (start, note.getStart());
        }

        juce::ValueTree block ("BLOCK", {{kBlockStart, start}, {kBlockLength, length}});
        for (Note note : notes)
        {
            block.appendChild (note.getTree().createCopy(), nullptr);
        }

        return block;
    }

    void addBlock (const juce::ValueTree& block, juce::int64 start, const juce::String& editName)
    {
        Pattern pattern = context.getSelectedPattern();
        juce::UndoManager* undo = context.beginEdit (editName);
        NoteList list = pattern.getNoteList (context.getSelectedChannel().getId(), true, undo);
        const juce::int64 offset = start - static_cast<juce::int64> (block[kBlockStart]);
        juce::int64 end = 0;
        selection.clear();
        for (const juce::ValueTree& child : block)
        {
            Note note (child.createCopy());
            note.setStart (note.getStart() + offset, nullptr);
            list.getTree().appendChild (note.getTree(), undo);
            selection.push_back (note);
            end = juce::jmax (end, note.getStart() + note.getLength());
        }

        extendPattern (pattern, end);
        showTicks (start, end);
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
        showSelectedKeys (semitones > 0);
    }

    void showSelectedKeys (bool prefersHighest)
    {
        if (selection.empty())
            return;

        const auto [lowest, highest] =
            std::minmax_element (selection.begin(), selection.end(), [] (const Note& a, const Note& b) { return a.getKey() < b.getKey(); });
        const juce::Rectangle<float> area = getNoteArea().toFloat();
        const float above = juce::jmax (0.0f, area.getY() - keyToY (highest->getKey()));
        const float below = juce::jmax (0.0f, keyToY (lowest->getKey()) + keyHeight - area.getBottom());
        const float selectedHeight = static_cast<float> (highest->getKey() - lowest->getKey() + 1) * keyHeight;
        if (selectedHeight > area.getHeight())
        {
            scrollY += prefersHighest ? keyToY (highest->getKey()) - area.getY() : keyToY (lowest->getKey()) + keyHeight - area.getBottom();
        }
        else
        {
            scrollY += below - above;
        }
        pauseFollowing();
        updateScrollBars();
        repaint();
    }

    void nudgeSelection (juce::int64 ticks, bool resize)
    {
        const bool fits = std::all_of (selection.begin(), selection.end(), [ticks, resize] (const Note& note)
                                       { return resize ? note.getLength() + ticks >= kShortestNote : note.getStart() + ticks >= 0; });
        if (!fits || ticks == 0)
            return;

        juce::UndoManager* undo = context.beginEdit (resize ? TRANS ("Resize notes") : TRANS ("Move notes"));
        juce::int64 end = 0;
        for (Note& note : selection)
        {
            if (resize)
            {
                note.setLength (note.getLength() + ticks, undo);
            }
            else
            {
                note.setStart (note.getStart() + ticks, undo);
            }
            end = juce::jmax (end, note.getStart() + note.getLength());
        }

        Pattern pattern = context.getSelectedPattern();
        extendPattern (pattern, end);
        showTicks (selection.front().getStart(), end);
    }

    void showTicks (juce::int64 start, juce::int64 end)
    {
        const float width = static_cast<float> (getNoteArea().getWidth());
        pauseFollowing();
        if (grid.tickToX (start) < 0.0f)
        {
            grid.scrollTick = static_cast<double> (start);
        }
        else if (grid.tickToX (end) > width)
        {
            grid.scrollTick =
                juce::jmin (static_cast<double> (start), static_cast<double> (end) - static_cast<double> (width) / grid.pixelsPerTick);
        }
        updateScrollBars();
        repaint();
    }

    void noteChanged (const juce::String&, int, bool) override { repaint (0, 0, kKeyboardWidth, getHeight()); }

    bool isSounding (const Note& note) const
    {
        const TransportState transport = context.engine.getTransportState();
        return transport.playing && transport.mode == PlayMode::Pattern && transport.tick >= note.getStart() &&
               transport.tick < note.getStart() + note.getLength();
    }

    void startPreview (int key, bool isPerforming = false)
    {
        const Channel channel = context.getSelectedChannel();
        if (key == previewKey || !channel.isValid())
            return;

        stopPreview();
        previewKey = key;
        previewChannel = channel.getId();
        if (isPerforming)
        {
            context.performNote (previewChannel, key, 0.8f, true);
        }
        else
        {
            context.playNote (previewChannel, key, 0.8f, true);
        }
    }

    void stopPreview()
    {
        if (previewKey < 0)
            return;

        context.performNote (previewChannel, std::exchange (previewKey, -1), 0.0f, false);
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

    void pauseFollowing() { followPause.begin(); }

    void followPlayhead()
    {
        const TransportState transport = context.engine.getTransportState();
        const Pattern pattern = context.getSelectedPattern();
        if (!transport.playing || transport.mode != PlayMode::Pattern || !pattern.isValid() || drag != Drag::None)
            return;
        if (followPause.isActive())
            return;
        if (meetsPiano)
        {
            TransportState wrapped = transport;
            wrapped.tick = transport.tick % pattern.getLengthTicks();
            grid.scrollTick = smoothTick.update (wrapped);
            updateScrollBars();
            repaint();
            return;
        }

        const double tick = static_cast<double> (transport.tick % pattern.getLengthTicks());
        const juce::Range<juce::int64> loop = context.getPlayingRange (PlayMode::Pattern);
        if (grid.follow (context.followMode, tick, static_cast<float> (getNoteArea().getWidth()), getContentEnd(),
                         {static_cast<double> (loop.getStart()), static_cast<double> (loop.getEnd())}))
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
        const float first = static_cast<float> (kKeyboardWidth) + (meetsPiano && transport.playing ? 8.0f : 0.0f);
        if (x < first || x > static_cast<float> (getNoteArea().getRight()))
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
            if (scale.isActive())
            {
                const juce::Colour accent = findColour (themeAccent);
                g.setColour (scale.isRoot (key)
                                 ? accent.withAlpha (0.2f)
                                 : (scale.contains (key) ? accent.withAlpha (0.07f) : findColour (themeBackground).withAlpha (0.6f)));
                g.fillRect (row);
            }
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
        for (const bool slides : {false, true})
        {
            for (const Note& note : getNotes())
            {
                if (note.isSlide() == slides)
                {
                    paintNote (g, note, channel.getColourValue());
                }
            }
        }
        deletions.paint (g);
        paintKeyPosition (g);
        paintCarriedNote (g, channel.getColourValue());

        const int end = area.getX() + juce::roundToInt (grid.tickToX (pattern.getLengthTicks()));
        g.setColour (findColour (themeBackground).withAlpha (0.55f));
        g.fillRect (area.withLeft (juce::jmax (area.getX(), end)));
        paintNextRounds (g, channel.getColourValue());
        if (slice.has_value())
        {
            paintSliceLine (g, static_cast<float> (area.getX()) + grid.tickToX (slice->tick), getSlicedRange (*slice), *this,
                            drag != Drag::Slice);
        }
        if (!marquee.isEmpty())
        {
            g.setColour (findColour (themeAccent).withAlpha (0.15f));
            g.fillRect (marquee);
            g.setColour (findColour (themeAccent));
            g.drawRect (marquee, 1.0f);
        }
    }

    void paintPatternEnd (juce::Graphics& g) const
    {
        const float x = getPatternEndX();
        const juce::Rectangle<float> ruler = getRulerArea().toFloat();
        if (!context.getSelectedPattern().isValid() || x < ruler.getX() || x > ruler.getRight())
            return;

        const bool active = endHovered || drag == Drag::Length;
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (getContentArea().withTrimmedLeft (kKeyboardWidth).withTrimmedBottom (getVelocityHeight()));
        g.setColour (findColour (active ? themeAccent : themeTextDim));
        g.fillRect (juce::Rectangle<float> (x - 1.0f, ruler.getY(), 2.0f, static_cast<float> (getNoteArea().getBottom()) - ruler.getY()));
        g.fillRoundedRectangle (juce::Rectangle<float> (kEndGripWidth, ruler.getHeight() - 6.0f).withCentre ({x, ruler.getCentreY()}),
                                2.0f);
        g.setColour (findColour (themeBackground));
        g.fillRect (juce::Rectangle<float> (1.0f, ruler.getHeight() - 14.0f).withCentre ({x, ruler.getCentreY()}));
    }

    void paintNote (juce::Graphics& g, const Note& note, juce::Colour channelColour) const
    {
        const juce::Colour colour = getNoteColour (note.getColourIndex(), channelColour);
        const juce::Rectangle<float> bounds = getNoteBounds (note).reduced (0.5f);
        const bool isWrong = !scale.contains (note.getKey());
        const juce::Colour warning = findColour (themeWarning);
        const juce::Colour fill = isWrong ? warning.withMultipliedBrightness (0.3f).withMultipliedSaturation (0.6f)
                                          : colour.withMultipliedBrightness (0.55f + note.getVelocity() * 0.5f);
        const float alpha = note.isSlide() ? 0.45f : (slideMode ? 0.6f : 1.0f);
        g.setGradientFill (juce::ColourGradient::vertical (fill.brighter (0.15f).withMultipliedAlpha (alpha), bounds.getY(),
                                                           fill.darker (0.12f).withMultipliedAlpha (alpha), bounds.getBottom()));
        g.fillRoundedRectangle (bounds, 3.0f);
        const juce::Colour outline = isWrong ? warning : (note.isSlide() ? colour.brighter (0.6f) : fill.darker (0.7f));
        g.setColour (isSelected (note) ? findColour (themeText) : outline);
        g.drawRoundedRectangle (bounds, 3.0f, isSelected (note) || isWrong ? 1.6f : 1.0f);

        juce::Rectangle<float> content = bounds.reduced (3.0f, 2.0f);
        if (note.isSlide())
        {
            const float size = juce::jmin (content.getHeight(), content.getWidth(), 10.0f);
            const juce::Rectangle<float> area = content.removeFromLeft (size).withSizeKeepingCentre (size, size);
            juce::Path triangle;
            triangle.addTriangle (area.getBottomLeft(), area.getBottomRight(), area.getTopRight());
            g.setColour (findColour (themeText));
            g.fillPath (triangle);
        }
        if (content.getWidth() < 20.0f || bounds.getHeight() < 11.0f)
            return;

        g.setColour (isWrong ? warning.brighter (0.5f) : (note.isSlide() ? findColour (themeText) : fill.contrasting (0.85f)));
        g.setFont (juce::FontOptions (juce::jmin (11.0f, bounds.getHeight() - 2.0f)));
        g.drawText (getKeyName (note.getKey()), content.withTrimmedLeft (1.0f), juce::Justification::centredLeft);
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
            const float base = hasCentre (lane) ? bars.getCentreY() : bars.getBottom();
            if (hasCentre (lane))
            {
                g.setColour (findColour (themeGridStrong));
                g.fillRect (bars.withY (base).withHeight (1.0f));
            }
            for (const Note& note : getNotes())
            {
                const float x = getNoteBounds (note).getX() + 2.0f;
                const float top = bars.getBottom() - bars.getHeight() * getLaneValue (note, lane);
                g.setColour (isSelected (note) ? findColour (themeText) : getNoteColour (note.getColourIndex(), colour));
                g.fillRect (x, juce::jmin (top, base), 2.0f, std::abs (base - top));
                g.fillEllipse (x - 2.0f, top - 2.0f, 6.0f, 6.0f);
            }
        }

        g.setColour (findColour (themeGridStrong));
        g.fillRect (0, area.getY(), getWidth(), 1);
        g.setColour (findColour (themePanel));
        g.fillRect (0, area.getY() + 1, kKeyboardWidth, area.getHeight());
        const juce::Rectangle<int> label = getLaneLabelArea();
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText (getNoteLaneNames()[static_cast<int> (lane)], label.withTrimmedRight (10), juce::Justification::topLeft, 2, 0.8f);
        juce::Path arrow;
        const juce::Point<float> tip (static_cast<float> (label.getRight()) - 5.0f, static_cast<float> (label.getY()) + 8.0f);
        arrow.addTriangle (tip.translated (-3.5f, -2.0f), tip.translated (3.5f, -2.0f), tip.translated (0.0f, 2.0f));
        g.fillPath (arrow);
    }

    void paintKeyboard (juce::Graphics& g) const
    {
        const juce::Rectangle<int> area = getNoteArea().withX (0).withWidth (kKeyboardWidth);
        const Channel channel = context.getSelectedChannel();
        const juce::String channelId = channel.isValid() ? channel.getId() : juce::String();
        PianoKeys piano;
        piano.area = area.toFloat();
        piano.keyHeight = keyHeight;
        piano.keyToY = [this] (int key) { return keyToY (key); };
        piano.paintMark = [this, &g] (int key, juce::Rectangle<float> blackArea) { paintScaleMark (g, key, blackArea); };
        piano.getPressedColour = [this, &channelId] (int key)
        {
            const bool isPressed = context.isNoteDown (channelId, key) || playingKeys.count (key) > 0;
            const ThemeColour inScale = scale.contains (key) ? themeMeter : themeWarning;
            return isPressed ? std::optional<juce::Colour> (findColour (scale.isActive() ? inScale : themeAccent)) : std::nullopt;
        };
        piano.paint (g, {yToKey (static_cast<float> (area.getBottom())), yToKey (static_cast<float> (area.getY())) + 1});
        if (meetsPiano)
        {
            g.setColour (findColour (themeAccent));
            g.fillRect (area.withLeft (area.getRight() - 2));
        }
    }

    void paintScaleMark (juce::Graphics& g, int key, juce::Rectangle<float> area) const
    {
        if (!scale.isActive() || !scale.contains (key))
            return;

        const float size = scale.isRoot (key) ? 7.0f : 4.0f;
        g.setColour (findColour (themeAccent).darker (0.1f));
        g.fillEllipse (area.removeFromRight (14.0f).withSizeKeepingCentre (size, size));
    }

    UiContext& context;
    Scale scale;
    bool slideMode = false;
    EditTool tool = EditTool::Draw;
    std::optional<SliceLine> slice;
    juce::Point<float> sliceAim;
    bool meetsPiano = false;
    SmoothTick smoothTick;
    std::set<int> playingKeys;
    std::optional<NoteTrace> trace;
    TimeGrid grid;
    LoopBar loopBar{context, PlayMode::Pattern, grid};
    PanGesture pan{*this, [this] (juce::Point<float> delta)
                   {
                       pauseFollowing();
                       grid.scrollTick = juce::jmax (0.0, grid.scrollTick - static_cast<double> (delta.x) / grid.pixelsPerTick);
                       scrollY -= delta.y;
                       updateScrollBars();
                       repaint();
                   }};
    juce::TextButton lfoButton{"LFO"};
    LfoSettings lfoSettings;
    PopupBox lfoBox;
    PopupBox transposeBox;
    int heightBeforeDrag = 0;
    juce::ScrollBar horizontal;
    juce::ScrollBar vertical;
    Playhead playhead;
    float keyHeight = 15.0f;
    float scrollY = 0.0f;
    bool centred = false;
    juce::String shownNotes;

    Drag drag = Drag::None;
    juce::Point<float> dragStart;
    EdgeScroller edgeScroller;
    juce::Rectangle<float> marquee;
    std::optional<KeyCursor> keyCursor;
    std::vector<Note> selection;
    std::vector<Original> originals;
    juce::int64 lastLength = kPpq;
    juce::int64 lengthBeforeDrag = 0;
    std::optional<juce::int64> pasteTick;
    bool endHovered = false;
    int previewKey = -1;
    std::optional<KeyCursor> carried;
    EditThrottle noteMoves{kNoteMoveIntervalMs};
    Note grabbed;
    bool clickedInSelection = false;
    juce::String tipText;
    juce::Point<float> tipPosition;
    juce::String previewChannel;
    juce::Point<float> velocityPosition;
    juce::Point<float> lastDragPosition;
    FollowPause followPause{context};
    DeletionEffect deletions{*this};
    PopupBox toolBox;
    juce::Component* toolButton = nullptr;
    juce::Component::SafePointer<NoteToolWindow> toolWindow;
    std::vector<double> quantizeSettings;
    std::vector<double> randomSettings;
    std::vector<double> arpSettings;
    int chord = -1;
    int drawColour = 0;
    juce::uint32 placedAt = 0;
    std::vector<Note> placed;
    std::vector<double> propertySettings;
    NoteLane lane = NoteLane::Velocity;
};

PianoRoll::PianoRoll (UiContext& c)
    : ModelView (c)
    , slideButton (Icon::Slide, TRANS ("Slide notes: draw one over a note and the sound glides to its pitch") + " (Alt+S)")
    , transposeButton (Icon::Transpose, TRANS ("Transpose: moves all notes, or only the selected ones, to another key"))
    , tools ({EditTool::Draw, EditTool::Paint, EditTool::Select, EditTool::Slice}, [this] (EditTool tool) { canvas->setTool (tool); })
    , noteToolsButton (Icon::Wand, TRANS ("Tools that change many notes at once, such as quantise or glue"))
    , pianoButton (Icon::ToPiano, TRANS ("The notes move towards the piano and sound when they reach its keys") + " (Alt+N)")
    , canvas (std::make_unique<PianoRollCanvas> (c))
{
    setOpaque (true);
    snapBox.addItemList (getSnapNames(), 1);
    snapBox.setSelectedId (4, juce::dontSendNotification);
    snapBox.setTooltip (TRANS ("Snap to grid"));
    snapBox.onChange = [this]
    {
        const int index = snapBox.getSelectedItemIndex();
        const juce::int64 beat = context.getBeatTicks();
        canvas->setSnap (index == 0 ? context.getBarTicks() : (index == 1 ? beat : kSnapValues[static_cast<size_t> (index)]));
    };
    channelBox.setTooltip (TRANS ("Channel to edit"));
    channelBox.onChange = [this]
    {
        const std::vector<Channel> channels = getListedChannels();
        const int index = channelBox.getSelectedItemIndex();
        if (juce::isPositiveAndBelow (index, static_cast<int> (channels.size())))
        {
            context.selectChannel (channels[static_cast<size_t> (index)].getId());
        }
    };

    scaleBox.addItem (TRANS ("No scale"), 1);
    scaleBox.addItemList (Scale::getTypeNames(), 2);
    scaleBox.setTooltip (TRANS ("Highlights the notes of a scale and marks notes that do not belong to it"));
    rootBox.addItemList (Scale::getRootNames(), 1);
    rootBox.setTooltip (TRANS ("Root note of the scale"));
    const auto changeScale = [this] { context.setScale ({scaleBox.getSelectedId() - 2, rootBox.getSelectedItemIndex()}); };
    scaleBox.onChange = changeScale;
    rootBox.onChange = changeScale;
    chordBox.addItem (TRANS ("No chord"), 1);
    chordBox.addItemList (notetools::getChordNames(), 2);
    chordBox.setSelectedId (1, juce::dontSendNotification);
    chordBox.setTooltip (TRANS ("Chord stamp: a click places the whole chord"));
    chordBox.onChange = [this] { canvas->setChord (chordBox.getSelectedId() - 2); };
    slideButton.onClick = [this] { toggleSlideMode(); };
    addAndMakeVisible (slideButton);
    transposeButton.onClick = [this] { canvas->showTransposeBox (transposeButton); };
    addAndMakeVisible (transposeButton);
    canvas->onSliced = [this]
    {
        if (context.slicesOnce)
        {
            tools.returnToPrevious();
        }
    };
    noteToolsButton.onClick = [this] { canvas->showNoteTools (noteToolsButton); };
    canvas->setToolButton (noteToolsButton);
    addAndMakeVisible (noteToolsButton);
    pianoButton.onClick = [this] { toggleMeetingPiano(); };
    addAndMakeVisible (pianoButton);
    addAndMakeVisible (tools);

    for (juce::ComboBox* box : {&channelBox, &snapBox, &scaleBox, &rootBox, &chordBox})
    {
        box->setWantsKeyboardFocus (false);
        addAndMakeVisible (*box);
    }
    addAndMakeVisible (*canvas);
    modelChanged();
}

PianoRoll::~PianoRoll() = default;

bool PianoRoll::runCommand (EditCommand command) { return canvas->runCommand (command); }

bool PianoRoll::arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) { return canvas->arrowPressed (direction, mods); }

void PianoRoll::showStart() { canvas->showStart(); }

bool PianoRoll::enterPressed() { return canvas->enterPressed(); }

bool PianoRoll::shortcutPressed (const juce::KeyPress& key) { return canvas->shortcutPressed (key); }

bool PianoRoll::runTool (int tool) { return canvas->runTool (tool); }

NoteToolWindow* PianoRoll::getToolWindow() const { return canvas->getToolWindow(); }

void PianoRoll::setLane (NoteLane lane) { canvas->setLane (lane); }

void PianoRoll::setChord (int chord) { chordBox.setSelectedId (chord + 2, juce::sendNotificationSync); }

bool PianoRoll::escapePressed() { return canvas->escapePressed(); }

void PianoRoll::hideKeyCursor() { canvas->hideKeyCursor(); }

void PianoRoll::toggleMeetingPiano()
{
    const bool meets = !pianoButton.getToggleState();
    pianoButton.setToggleState (meets, juce::dontSendNotification);
    canvas->setMeetingPiano (meets);
}

void PianoRoll::followPlayback() { canvas->followPlayback(); }

std::set<int> PianoRoll::getPlayingKeys() const { return canvas->getPlayingKeys(); }

bool PianoRoll::handleToolKey (const juce::KeyPress& key)
{
    if (isAltLetter (key, 'N'))
    {
        toggleMeetingPiano();
        return true;
    }

    return tools.handleShortcut (key) || canvas->handleNoteToolKey (key);
}

void PianoRoll::toggleSlideMode()
{
    const bool slides = !slideButton.getToggleState();
    slideButton.setToggleState (slides, juce::dontSendNotification);
    canvas->setSlideMode (slides);
}

void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    const juce::Rectangle<int> header = getLocalBounds().removeFromTop (kToolbarHeight);
    g.setColour (context.getSelectedChannel().getColourValue());
    g.fillRoundedRectangle (juce::Rectangle<int> (10, 10, 4, 16).toFloat(), 2.0f);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    const juce::Rectangle<int> nameArea = header.withLeft (channelBox.getRight() + 12).withRight (chordBox.getX() - 6);
    if (nameArea.getWidth() >= kNarrowestName)
    {
        g.drawText (context.getSelectedPattern().getName(), nameArea, juce::Justification::centredLeft);
    }
    g.drawText (TRANS ("Snap"), snapBox.getX() - 52, 0, 46, kToolbarHeight, juce::Justification::centredRight);
}

void PianoRoll::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> header = area.removeFromTop (kToolbarHeight).reduced (8, 6);
    const bool isRoomy = header.getWidth() >= kRoomyHeader;
    header.removeFromLeft (12);
    channelBox.setBounds (header.removeFromLeft (isRoomy ? 170 : 120));
    snapBox.setBounds (header.removeFromRight (82));
    header.removeFromRight (isRoomy ? 58 : 44);
    transposeButton.setBounds (header.removeFromRight (24));
    header.removeFromRight (4);
    rootBox.setBounds (header.removeFromRight (56));
    header.removeFromRight (4);
    scaleBox.setBounds (header.removeFromRight (isRoomy ? 124 : 92));
    header.removeFromRight (6);
    slideButton.setBounds (header.removeFromRight (24));
    header.removeFromRight (2);
    noteToolsButton.setBounds (header.removeFromRight (24));
    header.removeFromRight (2);
    pianoButton.setBounds (header.removeFromRight (24));
    header.removeFromRight (8);
    tools.setBounds (header.removeFromRight (tools.getIdealWidth()));
    header.removeFromRight (6);
    chordBox.setBounds (header.removeFromRight (isRoomy ? 120 : 90));
    canvas->setBounds (area);
}

std::vector<Channel> PianoRoll::getListedChannels() const
{
    std::vector<Channel> channels = getPatternChannels (context.project, context.getSelectedPattern());
    const Channel selected = context.getSelectedChannel();
    if (selected.isValid() && std::find (channels.begin(), channels.end(), selected) == channels.end())
    {
        channels.push_back (selected);
    }
    return channels;
}

void PianoRoll::modelChanged()
{
    snapBox.onChange();
    const std::vector<Channel> channels = getListedChannels();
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

    const Scale scale = context.getScale();
    scaleBox.setSelectedId (scale.getType() + 2, juce::dontSendNotification);
    rootBox.setSelectedItemIndex (scale.getRoot(), juce::dontSendNotification);
    rootBox.setEnabled (scale.isActive());
    canvas->refresh();
    transposeButton.setEnabled (canvas->hasNotes());
    noteToolsButton.setEnabled (canvas->hasNotes());
    repaint();
}
} // namespace syntra
