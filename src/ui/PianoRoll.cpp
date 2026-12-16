#include "ui/PianoRoll.h"

#include "ui/ChannelActions.h"
#include "ui/Cursors.h"
#include "ui/DeletionEffect.h"
#include "ui/EditThrottle.h"
#include "ui/KeyboardCursor.h"
#include "ui/LoopBar.h"
#include "ui/NoteToolWindow.h"
#include "ui/NoteTools.h"
#include "ui/PanGesture.h"
#include "ui/PopupBox.h"
#include "ui/TimeGrid.h"
#include "ui/VelocityLfo.h"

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
    constexpr float kBlackKeyWidth = 0.62f * static_cast<float> (kKeyboardWidth);
    constexpr int kVelocityHeight = 72;
    constexpr int kMinVelocityHeight = 48;
    constexpr int kMinNoteAreaHeight = 60;
    constexpr int kVelocityGrabDistance = 4;
    constexpr int kScrollBarSize = 12;
    constexpr int kNumKeys = 128;
    constexpr float kResizeEdge = 7.0f;
    constexpr juce::int64 kShortestNote = 30;
    constexpr juce::int64 kFineNudge = 10;
    constexpr std::array<juce::int64, 6> kSnapValues{kPpq * 4, kPpq, kPpq / 2, kPpq / 4, kPpq / 8, kPpq / 3};

    bool isBlackKey (int key) { return juce::MidiMessage::isMidiNoteBlack (key); }

    juce::String getKeyName (int key) { return juce::MidiMessage::getMidiNoteName (key, true, true, 4); }

    juce::StringArray getSnapNames() { return {TRANS ("Bar"), TRANS ("Beat"), "1/8", "1/16", "1/32", "1/4 T"}; }

    juce::String formatPercent (double value) { return juce::String (juce::roundToInt (value * 100.0)) + " %"; }

    enum ToolItem
    {
        toolQuickQuantize = 1,
        toolQuantize,
        toolLegato,
        toolChop,
        toolFlipTime,
        toolFlipPitch,
        toolRandomize,
        toolLimitToScale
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
                  followPlayhead();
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

    void refresh()
    {
        scale = context.getScale();
        grid.beatTicks = context.getBeatTicks();
        grid.barTicks = context.getBarTicks();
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
        return getRulerArea().contains (getMouseXYRelative()) && drag == Drag::None ? LoopBar::getHint() : juce::String();
    }

    void mouseExit (const juce::MouseEvent&) override { setEndHovered (false); }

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
        }
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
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

        const Note note = findNoteAt (event.position);
        const bool overEdge = note.isValid() && isOverEdge (note, event.position);
        if (overEdge)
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
            startSelection (findAnyNoteAt (event.position));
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
        case Drag::VelocityHeight:
            setVelocityHeight (heightBeforeDrag - event.getDistanceFromDragStartY());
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
                noteMoves.run ([this, position = event.position, free = event.mods.isAltDown()] { moveNotes (position, free); });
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
        if (drag == Drag::Loop)
        {
            loopBar.endDrag (event);
        }
        if (drag == Drag::VelocityHeight)
        {
            juce::NullCheckedInvocation::invoke (context.optionsChanged);
        }
        noteMoves.finish();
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

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
    {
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

        nudgeSelection (direction.x * (mods.isAltDown() ? kFineNudge : grid.snapTicks), mods.isShiftDown());
        return true;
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
        const std::array<std::tuple<bool, juce::juce_wchar, int>, 5> keys{{{command, 'Q', toolQuickQuantize},
                                                                           {alt, 'Q', toolQuantize},
                                                                           {alt, 'L', toolLegato},
                                                                           {command, 'U', toolChop},
                                                                           {alt, 'R', toolRandomize}}};
        for (const auto& [modifier, character, tool] : keys)
        {
            if (modifier && letter == character)
                return runTool (tool);
        }
        return false;
    }

    void showToolsMenu (juce::Component& button)
    {
        const bool hasNotes = !getNotes().empty();
        juce::PopupMenu menu;
        menu.addSectionHeader (selection.empty() ? TRANS ("All notes") : TRANS ("Selected notes"));
        menu.addItem (toolQuickQuantize, TRANS ("Quantize") + " (Ctrl+Q)", hasNotes);
        menu.addItem (toolQuantize, TRANS ("Quantize...") + " (Alt+Q)", hasNotes);
        menu.addItem (toolLegato, TRANS ("Legato") + " (Alt+L)", hasNotes);
        menu.addItem (toolChop, TRANS ("Chop") + " (Ctrl+U)", hasNotes);
        menu.addItem (toolRandomize, TRANS ("Randomize...") + " (Alt+R)", hasNotes);
        menu.addSeparator();
        menu.addItem (toolFlipTime, TRANS ("Flip in time"), hasNotes);
        menu.addItem (toolFlipPitch, TRANS ("Flip in pitch"), hasNotes);
        menu.addItem (toolLimitToScale, TRANS ("Move notes into the scale"), hasNotes && scale.isActive());
        const juce::Component::SafePointer<PianoRollCanvas> self (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button),
                            [self] (int result)
                            {
                                if (self != nullptr && result != 0)
                                {
                                    self->runTool (result);
                                }
                            });
    }

    bool runTool (int tool)
    {
        if (getNotes().empty())
            return false;

        toolButton = toolButton == nullptr ? this : toolButton;
        switch (tool)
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
                       { return notetools::chop (list, notes, grid.snapTicks, undo); });
            return true;
        case toolFlipTime:
        case toolFlipPitch:
            applyTool (TRANS ("Flip"),
                       [tool] (NoteList, const std::vector<Note>& notes, juce::UndoManager* undo)
                       {
                           (tool == toolFlipTime ? notetools::flipTime : notetools::flipPitch) (notes, undo);
                           return notes;
                       });
            return true;
        case toolRandomize:
            showRandomize();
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

    NoteToolWindow* getToolWindow() const { return toolWindow.getComponent(); }

private:
    using Tool = std::function<std::vector<Note> (NoteList, const std::vector<Note>&, juce::UndoManager*)>;

    std::vector<Note> getToolNotes() const { return selection.empty() ? getNotes() : selection; }

    void applyTool (const juce::String& name, const Tool& tool)
    {
        const std::vector<Note> notes = getToolNotes();
        if (notes.empty())
            return;

        finishTool (tool (getNoteList(), notes, context.beginEdit (name)));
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
                         NoteToolWindow::Apply apply)
    {
        auto window = std::make_unique<NoteToolWindow> (context, title, getNoteList(), getToolNotes(), std::move (options), values,
                                                        std::move (apply));
        window->onClose = [this] { toolBox.dismiss(); };
        window->onAccept = [this] (const std::vector<Note>& result) { finishTool (result); };
        toolWindow = window.get();
        toolBox.show (*toolButton, toolButton->getLocalBounds(), std::move (window));
    }

    void showQuantize()
    {
        const juce::int64 bar = grid.barTicks;
        NoteToolOption gridOption{TRANS ("Grid")};
        gridOption.choices = getSnapNames();
        const auto snap = std::find (kSnapValues.begin(), kSnapValues.end(), grid.snapTicks);
        gridOption.defaultValue = grid.snapTicks == bar ? 0.0 : static_cast<double> (std::distance (kSnapValues.begin(), snap));
        NoteToolOption strength{TRANS ("Strength"), {0.0, 1.0}, 1.0, formatPercent};
        NoteToolOption starts{TRANS ("Move note starts")};
        starts.isSwitch = true;
        starts.defaultValue = 1.0;
        NoteToolOption ends{TRANS ("Move note ends")};
        ends.isSwitch = true;
        showToolWindow (TRANS ("Quantize"), {gridOption, strength, starts, ends}, quantizeSettings,
                        [bar] (NoteList, const std::vector<Note>& notes, const std::vector<double>& values, juce::UndoManager* undo)
                        {
                            const size_t index = static_cast<size_t> (
                                juce::jlimit (0, static_cast<int> (kSnapValues.size()) - 1, juce::roundToInt (values[0])));
                            const juce::int64 step = index == 0 ? bar : kSnapValues[index];
                            notetools::quantize (notes, {step, values[1], values[2] > 0.5, values[3] > 0.5}, undo);
                            return notes;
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
        VelocityHeight,
        Erase,
        Marquee,
        Move,
        Resize
    };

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
        Note note = list.addNote (start, lastLength, key, 0.78f, undo);
        if (slideMode)
        {
            note.setSlide (true, undo);
        }
        extendPattern (pattern, note.getStart() + note.getLength());
        return note;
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
        selection.assign (1, addNote (pattern, channel, target->tick, target->key));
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

        std::unique_ptr<VelocityLfo> window = std::make_unique<VelocityLfo> (context, notes, lfoSettings);
        window->onClose = [this] { lfoBox.dismiss(); };
        lfoBox.show (lfoButton, lfoButton.getLocalBounds(), std::move (window));
    }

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

    bool isOverEdge (const Note& note, juce::Point<float> position) const
    {
        const juce::Rectangle<float> bounds = getNoteBounds (note);
        return position.x > bounds.getRight() - juce::jmin (kResizeEdge, bounds.getWidth() * 0.4f);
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
        repaint();
        if (!note.isValid())
        {
            selection.clear();
            drag = Drag::Marquee;
            return;
        }
        if (isSelected (note))
        {
            selection.erase (std::remove (selection.begin(), selection.end(), note), selection.end());
            return;
        }

        selection.push_back (note);
    }

    void startNoteDrag (Pattern& pattern, const Channel& channel, const juce::MouseEvent& event)
    {
        Note note = findNoteAt (event.position);
        const bool placing = !note.isValid();
        lengthBeforeDrag = pattern.getLengthTicks();
        const bool resizing = placing ? event.mods.isShiftDown() : isOverEdge (note, event.position);
        drag = resizing ? Drag::Resize : Drag::Move;
        setMouseCursor (resizing ? juce::MouseCursor (juce::MouseCursor::LeftRightResizeCursor) : getClosedHandCursor());
        context.beginEdit (note.isValid() ? TRANS ("Move notes") : TRANS ("Add note"));
        if (!note.isValid())
        {
            const juce::int64 tick = grid.xToTick (event.position.x - static_cast<float> (kKeyboardWidth));
            const juce::int64 start = event.mods.isAltDown() ? tick : grid.snapDown (tick);
            note = addNote (pattern, channel, start, yToKey (event.position.y));
        }
        clickedInSelection = isSelected (note);
        if (!clickedInSelection)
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
        tipText =
            start + "   " + (drag == Drag::Resize ? formatLength (grabbed.getLength(), grid.beatTicks) : getKeyName (grabbed.getKey()));
        if (!scale.contains (grabbed.getKey()))
        {
            tipText += "   " + TRANS ("not in") + " " + scale.getName();
        }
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
        const juce::int64 length = end <= lengthBeforeDrag ? lengthBeforeDrag : getExtendedLength (lengthBeforeDrag, end);
        if (length != pattern.getLengthTicks())
        {
            pattern.setLengthTicks (length, undo);
        }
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
    }

    void nudgeSelection (juce::int64 ticks, bool resize)
    {
        const bool fits = std::all_of (selection.begin(), selection.end(), [ticks, resize] (const Note& note)
                                       { return resize ? note.getLength() + ticks >= kShortestNote : note.getStart() + ticks >= 0; });
        if (!fits)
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
            if (scale.isActive())
            {
                const juce::Colour accent = findColour (themeAccent);
                g.setColour (scale.isRoot (key)
                                 ? accent.withAlpha (0.2f)
                                 : (scale.contains (key) ? accent.withAlpha (0.07f) : juce::Colours::black.withAlpha (0.4f)));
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

    void paintNote (juce::Graphics& g, const Note& note, juce::Colour colour) const
    {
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
        g.drawText (TRANS ("Velocity"), 6, area.getY() + 4, kKeyboardWidth - 8, 16, juce::Justification::centredLeft);
    }

    void paintKeyboard (juce::Graphics& g) const
    {
        const juce::Rectangle<int> area = getNoteArea().withX (0).withWidth (kKeyboardWidth);
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);
        const juce::Colour white (0xffd9dee2);
        const juce::Colour black (0xff23282d);
        g.fillAll (white);
        const Channel channel = context.getSelectedChannel();
        const juce::String channelId = channel.isValid() ? channel.getId() : juce::String();
        for (int key = yToKey (static_cast<float> (area.getBottom())); key <= yToKey (static_cast<float> (area.getY())); ++key)
        {
            const juce::Rectangle<float> row (0.0f, keyToY (key), static_cast<float> (kKeyboardWidth), keyHeight);
            const bool isPressed = context.isNoteDown (channelId, key);
            const juce::Colour pressed = findColour (!scale.isActive() ? themeAccent : (scale.contains (key) ? themeMeter : themeWarning));
            if (isBlackKey (key))
            {
                g.setColour (isPressed ? pressed : black);
                g.fillRect (row.withWidth (kBlackKeyWidth));
                g.setColour (juce::Colour (0xffa9b2b9));
                g.fillRect (row.withLeft (kBlackKeyWidth).withHeight (1.0f).withY (row.getCentreY()));
                paintScaleMark (g, key, row.withWidth (kBlackKeyWidth));
                continue;
            }
            if (isPressed)
            {
                const float above = key + 1 < kNumKeys && isBlackKey (key + 1) ? keyHeight * 0.5f : 0.0f;
                const float below = key > 0 && isBlackKey (key - 1) ? keyHeight * 0.5f : 0.0f;
                g.setColour (pressed);
                g.fillRect (row);
                g.fillRect (row.withLeft (kBlackKeyWidth).withTop (row.getY() - above).withBottom (row.getBottom() + below));
            }

            const int note = key % 12;
            if (note == 0 || note == 5)
            {
                g.setColour (juce::Colour (0xff9aa4ac));
                g.fillRect (row.withTop (row.getBottom() - 1.0f));
            }
            paintScaleMark (g, key, row.withWidth (kBlackKeyWidth));
            if (note == 0)
            {
                g.setColour (black);
                g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                g.drawText (getKeyName (key), row.withTrimmedRight (5.0f), juce::Justification::centredRight);
            }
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
    juce::uint32 followPausedUntil = 0;
    DeletionEffect deletions{*this};
    PopupBox toolBox;
    juce::Component* toolButton = nullptr;
    juce::Component::SafePointer<NoteToolWindow> toolWindow;
    std::vector<double> quantizeSettings;
    std::vector<double> randomSettings;
};

PianoRoll::PianoRoll (UiContext& c)
    : ModelView (c)
    , slideButton (Icon::Slide, TRANS ("Slide notes: draw one over a note and the sound glides to its pitch") + " (Alt+S)")
    , canvas (std::make_unique<PianoRollCanvas> (c))
{
    setOpaque (true);
    snapBox.addItemList (getSnapNames(), 1);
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
    slideButton.onClick = [this] { toggleSlideMode(); };
    addAndMakeVisible (slideButton);
    toolsButton.setTooltip (TRANS ("Quantize, legato, chop, flip and more, for the selected notes or all notes"));
    toolsButton.setWantsKeyboardFocus (false);
    toolsButton.onClick = [this] { canvas->showToolsMenu (toolsButton); };
    canvas->setToolButton (toolsButton);
    addAndMakeVisible (toolsButton);

    for (juce::ComboBox* box : {&channelBox, &snapBox, &scaleBox, &rootBox})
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

bool PianoRoll::enterPressed() { return canvas->enterPressed(); }

bool PianoRoll::shortcutPressed (const juce::KeyPress& key) { return canvas->shortcutPressed (key); }

bool PianoRoll::runTool (int tool) { return canvas->runTool (tool); }

NoteToolWindow* PianoRoll::getToolWindow() const { return canvas->getToolWindow(); }

bool PianoRoll::escapePressed() { return canvas->escapePressed(); }

void PianoRoll::hideKeyCursor() { canvas->hideKeyCursor(); }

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
    g.drawText (context.getSelectedPattern().getName(), header.withLeft (channelBox.getRight() + 12).withRight (toolsButton.getX() - 6),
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
    header.removeFromRight (58);
    rootBox.setBounds (header.removeFromRight (56));
    header.removeFromRight (4);
    scaleBox.setBounds (header.removeFromRight (124));
    header.removeFromRight (6);
    slideButton.setBounds (header.removeFromRight (24));
    header.removeFromRight (6);
    toolsButton.setBounds (header.removeFromRight (84));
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
    repaint();
}
} // namespace syntra
