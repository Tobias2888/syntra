#include "ui/PlaylistView.h"

#include "ui/Assets.h"
#include "ui/AutomationProperties.h"
#include "ui/ChannelActions.h"
#include "ui/ClipProperties.h"
#include "ui/ClipJoin.h"
#include "ui/ClipTools.h"
#include "ui/Cursors.h"
#include "ui/DeletionEffect.h"
#include "ui/EdgeScroller.h"
#include "ui/EditThrottle.h"
#include "ui/KeyboardCursor.h"
#include "ui/LiveTakes.h"
#include "ui/LoopBar.h"
#include "ui/NameText.h"
#include "ui/NoteThumbnail.h"
#include "ui/ObjectActions.h"
#include "ui/PanGesture.h"
#include "ui/PatternProperties.h"
#include "ui/PopupBox.h"
#include "ui/SongNotes.h"
#include "ui/StretchSettings.h"
#include "ui/TimeGrid.h"
#include "ui/Waveforms.h"

namespace syntra
{
namespace
{
    constexpr float kSilentClipAlpha = 0.4f;
    constexpr int kToolbarHeight = 36;
    constexpr int kPickerWidth = 128;
    constexpr int kPickerRowHeight = 40;
    constexpr int kRulerHeight = 22;
    constexpr float kSoloBadgeWidth = 28.0f;
    constexpr int kTrackHeaderWidth = 112;
    constexpr int kScrollBarSize = 12;
    constexpr float kClipHeaderHeight = 14.0f;
    constexpr float kResizeEdge = 7.0f;
    constexpr float kClipMenuWidth = 14.0f;
    constexpr float kHandleSize = 11.0f;
    constexpr float kGainHandleRadius = 8.0f;
    constexpr float kActiveHandleGrowth = 1.5f;
    constexpr float kHandleOutline = 3.0f;
    constexpr float kResizeGap = 4.0f;
    constexpr float kNarrowestHandleClip = 64.0f;
    constexpr float kMuteWidth = 26.0f;
    constexpr float kDecibelsPerPixel = 0.2f;
    constexpr float kQuietestClip = -48.0f;
    constexpr float kLoudestClip = 12.0f;
    constexpr float kNarrowestMenuClip = 36.0f;
    constexpr juce::int64 kShortestClip = 60;
    constexpr juce::int64 kFineNudge = 10;
    constexpr int kDragRepeatMs = 30;
    constexpr int kDragScrollSpeed = 8;
    constexpr float kTrackLight = 0.2f;
    constexpr float kTrackLightFade = 0.86f;
    constexpr int kViewButtonWidth = 60;
    constexpr int kSnapLabelWidth = 46;
    constexpr int kTempoButtonWidth = 66;
    constexpr int kPianoButtonWidth = 60;
    constexpr int kMeetButtonWidth = 200;
} // namespace

class PatternPicker final : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget
{
public:
    explicit PatternPicker (UiContext& c) : context (c)
    {
        setBufferedToImage (true);
        addChildComponent (nameEditor);
    }

    std::function<void()> onPress;
    std::function<bool (juce::Point<int>)> isOverTimeline;

    void askToDelete()
    {
        const juce::Component::SafePointer<PatternPicker> self (this);
        const juce::String id = context.getSelectedPattern().getId();
        askToDeletePattern (context, id,
                            [self, id]
                            {
                                if (self != nullptr)
                                {
                                    const juce::Rectangle<float> row = self->getRowOf (id).reduced (4, 2).toFloat();
                                    self->deletions.add ([row] { return row; });
                                }
                            });
    }

    juce::Rectangle<int> renameSelected()
    {
        const Pattern selected = context.getSelectedPattern();
        if (!isListed (selected))
            return {};

        int y = 0;
        for (const Pattern& pattern : getListedPatterns (context.project))
        {
            if (pattern == selected)
            {
                break;
            }
            y += kPickerRowHeight;
        }

        const juce::Rectangle<int> row (0, y, getWidth(), kPickerRowHeight);
        if (selected.isValid())
        {
            nameEditor.open (row.reduced (4, 2).withHeight (22), selected.getName(), [this, selected] (const juce::String& name)
                             { Pattern (selected).setName (name, context.beginEdit (TRANS ("Rename pattern"))); });
        }
        return row;
    }

    void refresh()
    {
        const int rowsHeight = static_cast<int> (getListedPatterns (context.project).size()) * kPickerRowHeight;
        setSize (getWidth(), juce::jmax (rowsHeight + kPickerRowHeight / 2, getParentHeight()));
        repaint();
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        const std::optional<Asset> asset = Asset::fromDescription (details.description);
        return asset.has_value() && asset->fitsPattern();
    }

    void itemDragMove (const SourceDetails& details) override
    {
        juce::Viewport* viewport = findParentComponentOfClass<juce::Viewport>();
        if (viewport != nullptr)
        {
            const juce::Point<int> position = viewport->getLocalPoint (this, details.localPosition);
            viewport->autoScroll (position.x, position.y, kPickerRowHeight / 2, kDragScrollSpeed);
        }
        dropRow = getDropRow (details.localPosition.y);
        dropPosition = details.localPosition.toFloat();
        const std::optional<Asset> asset = Asset::fromDescription (details.description);
        const bool isChannel = asset.has_value() && asset->kind == Asset::Kind::Channel;
        const bool isShared = juce::ModifierKeys::currentModifiers.isShiftDown();
        dropText = !isChannel ? juce::String() : (isShared ? TRANS ("Same channel") : TRANS ("Shift: same channel"));
        repaint();
    }

    void itemDragExit (const SourceDetails&) override
    {
        dropRow.reset();
        repaint();
    }

    void itemDropped (const SourceDetails& details) override
    {
        std::optional<Asset> asset = Asset::fromDescription (details.description);
        itemDragExit (details);
        if (asset.has_value())
        {
            asset->sharesChannel = juce::ModifierKeys::currentModifiers.isShiftDown();
            addAssets ({*asset}, getDropRow (details.localPosition.y));
        }
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override { return !findSoundFiles (files).empty(); }
    void fileDragMove (const juce::StringArray&, int x, int y) override { itemDragMove ({juce::var(), this, {x, y}}); }
    void fileDragExit (const juce::StringArray&) override { itemDragExit ({juce::var(), this, {}}); }

    void filesDropped (const juce::StringArray& files, int, int y) override
    {
        fileDragExit (files);
        addAssets (findSoundFiles (files), getDropRow (y));
    }

    void paint (juce::Graphics& g) override
    {
        const Pattern selected = context.getSelectedPattern();
        int y = 0;
        for (const Pattern& pattern : getListedPatterns (context.project))
        {
            const juce::Rectangle<float> area = juce::Rectangle<int> (0, y, getWidth(), kPickerRowHeight).toFloat().reduced (4.0f, 2.0f);
            const bool isSelected = pattern == selected;
            g.setColour (pattern.getColourValue().interpolatedWith (findColour (themePanel), isSelected ? 0.55f : 0.78f));
            g.fillRoundedRectangle (area, 4.0f);
            g.setColour (findColour (isSelected ? themeText : themeTextDim));
            g.setFont (juce::FontOptions (12.0f, isSelected ? juce::Font::bold : juce::Font::plain));
            juce::Rectangle<float> title = area.reduced (8.0f, 2.0f).withHeight (15.0f);
            if (pattern.hasSolo())
            {
                paintSoloBadge (g, title.removeFromRight (kSoloBadgeWidth));
            }
            g.drawText (pattern.getName(), title, juce::Justification::centredLeft);

            const juce::Rectangle<float> notes = area.reduced (8.0f, 3.0f).withTrimmedTop (15.0f);
            drawPatternNotes (g, pattern, notes, static_cast<double> (notes.getWidth()) / static_cast<double> (pattern.getLengthTicks()), 0,
                              pattern.getColourValue().withAlpha (0.9f));
            if (isSelected)
            {
                g.setColour (findColour (themeAccent));
                g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.2f);
            }
            y += kPickerRowHeight;
        }

        if (dropRow.has_value())
        {
            const juce::Rectangle<int> row (0, *dropRow * kPickerRowHeight, getWidth(), kPickerRowHeight);
            const juce::Rectangle<float> area = row.toFloat().reduced (4.0f, 2.0f);
            g.setColour (findColour (themeAccent).withAlpha (0.2f));
            g.fillRoundedRectangle (area, 4.0f);
            g.setColour (findColour (themeAccent));
            g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.5f);
            if (y == row.getY())
            {
                g.setFont (juce::FontOptions (12.0f));
                g.drawText (TRANS ("New pattern"), area, juce::Justification::centred);
            }
            drawCursorTip (g, getLocalBounds(), dropPosition, dropText, *this);
        }
        deletions.paint (g);
        if (insertion.has_value())
        {
            g.setOpacity (0.8f);
            g.drawImageAt (dragImage, 4, dragY);
            const float lineY = static_cast<float> (juce::jlimit (4, juce::jmax (4, getHeight() - 4), *insertion * kPickerRowHeight));
            drawInsertionLine (g, {4.0f, lineY - 1.0f, static_cast<float> (getWidth()) - 8.0f, 2.0f}, findColour (themeAccent));
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isMiddleButtonDown())
            return;

        juce::NullCheckedInvocation::invoke (onPress);
        beginDragAutoRepeat (kDragRepeatMs);
        const std::vector<Pattern> patterns = getListedPatterns (context.project);
        const int index = event.y / kPickerRowHeight;
        if (juce::isPositiveAndBelow (index, static_cast<int> (patterns.size())))
        {
            context.selectPattern (patterns[static_cast<size_t> (index)].getId());
            if (event.mods.isPopupMenu())
            {
                showMenu();
            }
        }
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        const std::vector<Pattern> patterns = getListedPatterns (context.project);
        const int index = event.getMouseDownY() / kPickerRowHeight;
        if (!event.mods.isLeftButtonDown() || !event.mouseWasDraggedSinceMouseDown() ||
            !juce::isPositiveAndBelow (index, static_cast<int> (patterns.size())))
            return;

        const juce::Rectangle<int> row = juce::Rectangle<int> (0, index * kPickerRowHeight, getWidth(), kPickerRowHeight).reduced (4, 2);
        if (dragImage.isNull())
        {
            dragImage = createComponentSnapshot (row).convertedToFormat (juce::Image::ARGB);
        }

        insertion.reset();
        repaint();
        if (isOverTimeline != nullptr && isOverTimeline (event.getScreenPosition()))
        {
            startTimelineDrag (patterns[static_cast<size_t> (index)], row, event);
            return;
        }

        insertion = getInsertion (event.y);
        dragY = juce::jlimit (0, juce::jmax (0, getHeight() - row.getHeight()), event.y - row.getHeight() / 2);
        scrollWhileDragging (event);
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        const std::vector<Pattern> patterns = getListedPatterns (context.project);
        const std::optional<int> target = std::exchange (insertion, std::nullopt);
        dragImage = {};
        repaint();
        if (!target.has_value())
            return;

        const int index = event.getMouseDownY() / kPickerRowHeight;
        moveListedPattern (context.project, patterns[static_cast<size_t> (index)], getMoveOffset (index, *target), context.beginEdit (TRANS ("Move pattern")));
    }

    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        const std::vector<Pattern> patterns = getListedPatterns (context.project);
        const int index = event.y / kPickerRowHeight;
        if (!event.mods.isLeftButtonDown() || !juce::isPositiveAndBelow (index, static_cast<int> (patterns.size())))
            return;

        std::unique_ptr<PatternProperties> window = std::make_unique<PatternProperties> (context, patterns[static_cast<size_t> (index)]);
        window->onClose = [this] { propertiesBox.dismiss(); };
        window->onDelete = [this] { askToDelete(); };
        propertiesBox.show (*this, {0, index * kPickerRowHeight, getWidth(), kPickerRowHeight}, std::move (window));
    }

private:
    void paintSoloBadge (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const juce::Graphics::ScopedSaveState state (g);
        const juce::Colour colour = findColour (themeAccent);
        g.setColour (colour);
        g.fillRoundedRectangle (area.reduced (0.0f, 1.0f), 3.0f);
        g.setColour (colour.contrasting (0.9f));
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText (TRANS ("Solo"), area, juce::Justification::centred);
    }

    int getDropRow (int y) const { return juce::jlimit (0, static_cast<int> (getListedPatterns (context.project).size()), y / kPickerRowHeight); }

    void addAssets (const std::vector<Asset>& assets, int row)
    {
        juce::UndoManager* undo = context.beginEdit (TRANS ("Add channel"));
        const std::vector<Pattern> patterns = getListedPatterns (context.project);
        const bool onPattern = row < static_cast<int> (patterns.size());
        Pattern pattern = onPattern ? patterns[static_cast<size_t> (row)] : Pattern();
        for (const Asset& asset : assets)
        {
            if (pattern.isValid())
            {
                addAssetToPattern (context, asset, pattern, undo);
            }
            else
            {
                pattern = addAssetPattern (context, asset, undo);
            }
        }
    }

    juce::Rectangle<int> getRowOf (const juce::String& id) const
    {
        int y = 0;
        for (const Pattern& pattern : getListedPatterns (context.project))
        {
            if (pattern.getId() == id)
                return {0, y, getWidth(), kPickerRowHeight};

            y += kPickerRowHeight;
        }

        return {};
    }

    void addMenuItem (juce::PopupMenu& menu, const juce::String& text, std::function<void (PatternPicker&, Pattern)> action,
                      bool enabled = true, const juce::String& shortcut = {})
    {
        const juce::Component::SafePointer<PatternPicker> self (this);
        const Pattern pattern = context.getSelectedPattern();
        const auto run = [self, pattern, action = std::move (action)]
        {
            if (self != nullptr)
            {
                action (*self, pattern);
            }
        };
        menu.addItem (createMenuItem (text, shortcut).setEnabled (enabled).setAction (run));
    }

    void showMenu()
    {
        const std::vector<Pattern> patterns = getListedPatterns (context.project);
        const Pattern selected = context.getSelectedPattern();
        juce::PopupMenu menu;
        addMenuItem (menu, TRANS ("Open in the channel rack"), [] (PatternPicker& picker, Pattern)
                     { juce::NullCheckedInvocation::invoke (picker.context.showPanel, PanelId::ChannelRack); });
        const juce::String openNotes = selected.isSheetMusic() ? TRANS ("Open as sheet music") : TRANS ("Open in the piano roll");
        addMenuItem (menu, openNotes, [] (PatternPicker& picker, Pattern)
                     { juce::NullCheckedInvocation::invoke (picker.context.showPanel, PanelId::PianoRoll); });
        addMenuItem (menu, TRANS ("Rename"), [] (PatternPicker& picker, Pattern) { picker.renameSelected(); }, true, "F2");

        const juce::Component::SafePointer<PatternPicker> self (this);
        menu.addSubMenu (TRANS ("Colour"),
                         createColourMenu ({kPatternColours.begin(), kPatternColours.end()},
                                           [self, selected] (juce::Colour colour)
                                           {
                                               if (self != nullptr)
                                               {
                                                   Pattern (selected).setColour (colour, self->context.beginEdit (TRANS ("Change colour")));
                                               }
                                           }));
        menu.addSeparator();
        addMenuItem (menu, TRANS ("Clone pattern"),
                     [] (PatternPicker& picker, Pattern pattern)
                     {
                         UiContext& target = picker.context;
                         const Pattern clone = clonePattern (target.project, pattern, target.beginEdit (TRANS ("Clone pattern")));
                         target.selectPattern (clone.getId());
                     });
        addMenuItem (menu, getConversionName (selected),
                     [] (PatternPicker& picker, Pattern pattern) { askToConvertPattern (picker.context, pattern.getId()); });
        addMenuItem (
            menu, TRANS ("Move up"), [] (PatternPicker& picker, Pattern pattern)
            { moveListedPattern (picker.context.project, pattern, -1, picker.context.beginEdit (TRANS ("Move pattern"))); }, patterns.front() != selected);
        addMenuItem (
            menu, TRANS ("Move down"), [] (PatternPicker& picker, Pattern pattern)
            { moveListedPattern (picker.context.project, pattern, 1, picker.context.beginEdit (TRANS ("Move pattern"))); }, patterns.back() != selected);
        menu.addSeparator();
        addMenuItem (menu, TRANS ("Delete pattern"), [] (PatternPicker& picker, Pattern) { picker.askToDelete(); }, true, TRANS ("Del"));
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void startTimelineDrag (const Pattern& pattern, juce::Rectangle<int> row, const juce::MouseEvent& event)
    {
        juce::DragAndDropContainer* container = juce::DragAndDropContainer::findParentDragContainerFor (this);
        if (container == nullptr || container->isDragAndDropActive())
            return;

        const juce::Point<int> offset = row.getPosition() - event.getMouseDownPosition();
        container->startDragging (Asset{Asset::Kind::Pattern, pattern.getId(), pattern.getName()}.toDescription(), this,
                                  juce::ScaledImage (dragImage), true, &offset, &event.source);
    }

    void scrollWhileDragging (const juce::MouseEvent& event)
    {
        juce::Viewport* viewport = findParentComponentOfClass<juce::Viewport>();
        if (viewport == nullptr)
            return;

        const int y = event.getEventRelativeTo (viewport).y;
        const int scroll = y < 0 ? -kDragScrollSpeed : (y > viewport->getHeight() ? kDragScrollSpeed : 0);
        viewport->setViewPosition (0, viewport->getViewPositionY() + scroll);
    }

    int getInsertion (int y) const
    {
        const int index = juce::roundToInt (static_cast<float> (y) / static_cast<float> (kPickerRowHeight));
        return juce::jlimit (0, static_cast<int> (getListedPatterns (context.project).size()), index);
    }

    UiContext& context;
    NameEditor nameEditor;
    PopupBox propertiesBox;
    std::optional<int> insertion;
    std::optional<int> dropRow;
    juce::Point<float> dropPosition;
    juce::String dropText;
    juce::Image dragImage;
    int dragY = 0;
    DeletionEffect deletions{*this};
};

class PlaylistCanvas final : public juce::Component,
                             public juce::DragAndDropTarget,
                             public juce::FileDragAndDropTarget,
                             public juce::TooltipClient,
                             private juce::ScrollBar::Listener
{
public:
    explicit PlaylistCanvas (UiContext& c)
        : context (c)
        , horizontal (false)
        , vertical (true)
        , playhead (
              [this]
              {
                  followPlayhead();
                  updateLiveTakes();
                  if (isShowing())
                  {
                      lightTracks (context.engine.getTransportState());
                  }
                  return getPlayheadPosition();
              })
    {
        setOpaque (true);
        grid.pixelsPerTick = 0.0125;
        setWantsKeyboardFocus (true);
        grid.snapTicks = kPpq * 4;
        for (juce::ScrollBar* bar : {&horizontal, &vertical})
        {
            bar->setAutoHide (false);
            bar->addListener (this);
            addAndMakeVisible (*bar);
        }
        addChildComponent (playhead);
        addChildComponent (trackName);
    }

    std::function<void()> onPress;

    juce::String getTooltip() override
    {
        return getRulerArea().contains (getMouseXYRelative()) && drag == Drag::None ? LoopBar::getHint() : juce::String();
    }

    bool hasSelection() const { return !selection.empty(); }
    bool renameSelectedTrack()
    {
        const int index = keyCursor.has_value() && keyCursor->tick < 0 && selection.empty() ? keyCursor->track : selectedTrack;
        const Track track = findTrack (index);
        if (!track.isValid())
            return false;

        const juce::Range<float> range = getTrackRange (index);
        const juce::Rectangle<int> area (6, juce::roundToInt (range.getStart() + range.getLength() * 0.5f) - 11, kTrackHeaderWidth - 34,
                                         22);
        trackName.open (area, track.getName(), [this, track] (const juce::String& name)
                        { Track (track).setName (name, context.beginEdit (TRANS ("Rename track"))); });
        return true;
    }

    void deselectTrack()
    {
        if (std::exchange (selectedTrack, -1) >= 0)
        {
            repaint();
        }
    }

    void showAutomation (const juce::String& automationId)
    {
        for (const Clip& clip : context.project.getClips())
        {
            if (isCurve (clip) && clip.getRefId() == automationId)
            {
                selection.assign (1, clip);
                pauseFollowing();
                showClip (clip);
                return;
            }
        }
    }

    void showTempo()
    {
        const juce::String target ("tempo");
        Automation automation = findPlacedAutomation (context.project, target);
        if (!automation.isValid())
        {
            automation = context.project.findAutomation (createAutomationClip (context, target).getRefId());
            refresh();
        }
        showAutomation (automation.getId());
        if (!selection.empty())
        {
            showProperties (selection.front());
        }
    }

    void setStretching (bool shouldStretch) { stretching = shouldStretch; }

    std::function<void()> onSliced;

    void setTool (EditTool newTool)
    {
        tool = newTool;
        hideSlicePreview();
        repaint();
    }

    void lightTracks (const TransportState& transport)
    {
        const bool isPlaying = transport.playing && transport.mode == PlayMode::Song;
        std::set<int> sounding;
        if (isPlaying)
        {
            sounding = findSoundingTracks (transport.tick);
        }
        for (const Track& track : context.project.getTracks())
        {
            const float before = getTrackLight (track.getIndex());
            const float faded = before * kTrackLightFade < 0.02f ? 0.0f : before * kTrackLightFade;
            const float after = sounding.count (track.getIndex()) > 0 ? 1.0f : faded;
            if (juce::exactlyEqual (before, after))
                continue;

            trackLights[track.getIndex()] = after;
            const juce::Range<float> range = getTrackRange (track.getIndex());
            repaint (juce::Rectangle<float> (0.0f, range.getStart(), static_cast<float> (kTrackHeaderWidth), range.getLength())
                         .getSmallestIntegerContainer());
        }
    }

    float getTrackLight (int index) const
    {
        const std::map<int, float>::const_iterator light = trackLights.find (index);
        return light != trackLights.end() ? light->second : 0.0f;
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
        songNotes.reset();
        const std::vector<Clip> clips = context.project.getClips();
        selection.erase (std::remove_if (selection.begin(), selection.end(), [&clips] (const Clip& clip)
                                         { return std::find (clips.begin(), clips.end(), clip) == clips.end(); }),
                         selection.end());
        updateScrollBars();
        repaint();
    }

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds();
        horizontal.setBounds (area.removeFromBottom (kScrollBarSize).withTrimmedLeft (kTrackHeaderWidth).withTrimmedRight (kScrollBarSize));
        vertical.setBounds (area.removeFromRight (kScrollBarSize).withTrimmedTop (kRulerHeight));
        playhead.setBounds (playhead.getX(), kRulerHeight - Playhead::kHeadHeight, Playhead::kWidth,
                            juce::jmax (0, area.getHeight() - kRulerHeight + Playhead::kHeadHeight));
        updateScrollBars();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (themeCanvas));
        const juce::Rectangle<int> area = getClipArea();
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (area);
            paintTrackRows (g);
            grid.drawLines (g, area, *this);
            for (const Clip& clip : context.project.getClips())
            {
                paintClip (g, clip);
            }
            for (const LiveTakes::Take& take : liveTakes.getTakes())
            {
                LiveTakes::paint (g, take, getLiveTakeBounds (take), findColour (themeWarning), findColour (themeText));
            }
            deletions.paint (g);
            paintKeyPosition (g);
            if (slice.has_value())
            {
                const float x = static_cast<float> (kTrackHeaderWidth) + grid.tickToX (slice->tick);
                paintSliceLine (g, x, getSlicedRange (*slice), *this, drag != Drag::Slice);
            }
            if (!marquee.isEmpty())
            {
                g.setColour (findColour (themeAccent).withAlpha (0.15f));
                g.fillRect (marquee);
                g.setColour (findColour (themeAccent));
                g.drawRect (marquee, 1.0f);
            }
        }
        if (context.project.getClips().empty())
        {
            drawEmptyHint (g, area, TRANS ("Click to place the selected pattern"), findColour (themeTextDim));
        }

        paintTrackHeaders (g);
        grid.drawRuler (g, getRulerArea(), *this);
        loopBar.paint (g, getRulerArea(), getClipArea(), *this);
        g.setColour (findColour (themePanelHeader));
        g.fillRect (0, 0, kTrackHeaderWidth, kRulerHeight);
        if (!dropArea.isEmpty())
        {
            g.setColour (findColour (themeAccent).withAlpha (0.3f));
            g.fillRoundedRectangle (dropArea, 3.0f);
            g.setColour (findColour (themeAccent));
            g.drawRoundedRectangle (dropArea, 3.0f, 1.5f);
        }
        drawCursorTip (g, getContentArea(), tipPosition, tipText, *this);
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
        if (loopBar.isOverEdge (event, getRulerArea()))
        {
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            return;
        }

        const Clip clip = findClipAt (event.position);
        if (std::exchange (hovered, clip) != clip)
        {
            repaint();
        }
        if (clip.isValid() && changesClips())
        {
            hoveredPoint = {};
            hoveredHandle.reset();
            setMouseCursor (getToolCursor());
            return;
        }
        const AutomationCurve::Hit point = findCurvePoint (clip, event.position);
        if (std::exchange (hoveredPoint, point) != point)
        {
            repaint();
        }
        if (point)
        {
            setMouseCursor (point.kind == AutomationCurve::Hit::Kind::Bend ? juce::MouseCursor::UpDownResizeCursor
                                                                           : juce::MouseCursor::PointingHandCursor);
            return;
        }
        const std::optional<Drag> handle = findHandle (clip, event.position);
        if (std::exchange (hoveredHandle, handle) != handle)
        {
            repaint();
        }
        if (handle.has_value())
        {
            setMouseCursor (handle == Drag::Gain ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::LeftRightResizeCursor);
            return;
        }
        if (clip.isValid() && getClipMenuArea (clip).contains (event.position))
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            return;
        }
        const bool overEdge = clip.isValid() && (isOverEdge (clip, event.position) || isOverLeftEdge (clip, event.position));
        if (overEdge)
        {
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            return;
        }

        const bool grabbable = clip.isValid() || getRulerArea().contains (event.getPosition());
        setMouseCursor (grabbable ? getOpenHandCursor() : juce::MouseCursor (juce::MouseCursor::NormalCursor));
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hideSlicePreview();
        if (drag == Drag::None && std::exchange (hovered, Clip()).isValid())
        {
            repaint();
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        juce::NullCheckedInvocation::invoke (onPress);
        drag = Drag::None;
        dragStart = event.position;
        deselectTrack();
        dragged = {};
        if (event.mods.isMiddleButtonDown())
            return;
        if (loopBar.startDrag (event, getRulerArea()))
        {
            drag = Drag::Loop;
            return;
        }
        if (getRulerArea().contains (event.getPosition()))
        {
            drag = Drag::Seek;
            setMouseCursor (getClosedHandCursor());
            mouseDrag (event);
            return;
        }

        const int track = getTrackAt (event.position.y);
        if (track < 0 || event.y < kRulerHeight)
            return;
        if (event.x < kTrackHeaderWidth)
        {
            pressTrackHeader (track, event);
            return;
        }
        const Clip pressed = findClipAt (event.position);
        if (startTool (pressed, track, event))
            return;

        const std::optional<Drag> handle = findHandle (pressed, event.position);
        if (handle.has_value())
        {
            pressHandle (pressed, *handle, event);
            return;
        }
        if (pressed.isValid() && !event.mods.isCommandDown() && getClipMenuArea (pressed).contains (event.position))
        {
            showClipMenu (pressed);
            return;
        }
        if (pressCurve (pressed, event))
            return;
        if (event.mods.isRightButtonDown())
        {
            context.beginEdit (TRANS ("Delete clips"));
            drag = Drag::Erase;
            mouseDrag (event);
            return;
        }

        if (event.mods.isCommandDown())
        {
            startSelection (findClipAt (event.position));
            return;
        }

        startClipDrag (track, event);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        const bool scrolls = scrollAtEdge (event);
        const juce::Point<float> pointer = scrolls ? keepInView (event.position) : event.position;
        const juce::int64 tick = grid.xToTick (pointer.x - static_cast<float> (kTrackHeaderWidth));
        const bool free = event.mods.isAltDown();
        if (drag == Drag::Loop)
        {
            loopBar.drag (event, getRulerArea());
            showTip (event.position, loopBar.getText());
            return;
        }
        if (drag == Drag::Seek)
        {
            const juce::int64 target = free ? tick : grid.snapNearest (tick);
            context.setPlayMode (PlayMode::Song);
            context.engine.setPositionTicks (target);
            pasteTick = target;
            showTip (event.position, formatExactPosition (target, grid.barTicks, grid.beatTicks));
            return;
        }
        if (drag == Drag::MuteTracks)
        {
            muteTracksUpTo (event.position.y);
            return;
        }
        if (drag == Drag::Erase)
        {
            const Clip clip = findClipAt (event.position);
            if (clip.isValid())
            {
                deletions.add ([this, clip] { return getClipBounds (clip); });
                context.project.removeClip (clip.getId(), context.continueEdit());
            }
            return;
        }
        if (drag == Drag::Marquee)
        {
            updateMarquee (pointer);
            return;
        }
        if (drag == Drag::Slice)
        {
            aimSlice (event.position, event.mods);
            return;
        }
        if (drag == Drag::MuteClips)
        {
            const Clip clip = findClipAt (event.position);
            if (clip.isValid())
            {
                Clip (clip).setMuted (mutesClips, context.continueEdit());
            }
            return;
        }
        if (drag == Drag::Paint)
        {
            paintClips (pointer);
            return;
        }
        if (drag == Drag::Curve)
        {
            edits.run ([this, position = event.position, mods = event.mods] { dragCurve (position, mods); });
            return;
        }
        if (!dragged.isValid() || !event.mouseWasDraggedSinceMouseDown())
            return;

        edits.run ([this, tick, mods = event.mods, position = pointer] { dragClips (tick, mods, position); });
    }

    void carryDragStart (double tickBefore, float scrollBefore)
    {
        dragStart.x -= static_cast<float> ((grid.scrollTick - tickBefore) * grid.pixelsPerTick);
        dragStart.y -= scrollY - scrollBefore;
    }

    juce::Point<float> keepInView (juce::Point<float> position) const
    {
        const juce::Rectangle<float> area = getClipArea().toFloat();
        const float left = grid.scrollTick > 0.0 ? area.getX() : juce::jmin (area.getX(), position.x);
        return {juce::jlimit (left, area.getRight() - 1.0f, position.x), juce::jlimit (area.getY(), area.getBottom() - 1.0f, position.y)};
    }

    void scrollBy (juce::Point<float> step, bool staysInSong)
    {
        const double tickBefore = grid.scrollTick;
        const float scrollBefore = scrollY;
        const double lastTick = static_cast<double> (getContentEnd()) - static_cast<double> (getClipArea().getWidth()) / grid.pixelsPerTick;
        const double tick = juce::jmax (0.0, tickBefore + static_cast<double> (step.x) / grid.pixelsPerTick);
        grid.scrollTick = staysInSong ? juce::jmin (tick, juce::jmax (tickBefore, lastTick)) : tick;
        scrollY += step.y;
        updateScrollBars();
        carryDragStart (tickBefore, scrollBefore);
        repaint();
    }

    bool scrollAtEdge (const juce::MouseEvent& event)
    {
        const bool onRuler = drag == Drag::Loop || drag == Drag::Seek;
        const bool sideways = onRuler || drag == Drag::Resize || drag == Drag::ResizeLeft;
        if (!sideways && drag != Drag::Move && drag != Drag::Marquee && drag != Drag::Paint)
            return false;

        juce::Point<float> step;
        if (event.mouseWasDraggedSinceMouseDown())
        {
            step = edgeScroller.getStep (getClipArea().toFloat(), event.mouseDownPosition, event.position);
        }
        step.y = sideways ? 0.0f : step.y;
        beginDragAutoRepeat (step.isOrigin() ? 0 : EdgeScroller::kRepeatMs);
        if (!step.isOrigin())
        {
            scrollBy (step, onRuler || drag == Drag::Marquee);
        }
        return true;
    }

    void scrollWhileDropping (juce::Point<float> position)
    {
        const juce::Rectangle<float> area = getClipArea().toFloat();
        const juce::Point<float> step = edgeScroller.getStep (area, area.getCentre(), position);
        dropWasInside = dropWasInside || step.isOrigin();
        if (dropWasInside && !step.isOrigin())
        {
            scrollBy (step, true);
        }
    }

    void dragClips (juce::int64 tick, juce::ModifierKeys mods, juce::Point<float> position)
    {
        if (!dragged.isValid())
            return;

        const bool free = mods.isAltDown();
        juce::UndoManager* undo = context.continueEdit();
        if (drag == Drag::Slip)
        {
            const juce::int64 step = mods.isCommandDown() ? grid.beatTicks : juce::jmin (grid.beatTicks / 4, grid.snapTicks);
            const juce::int64 moved = (std::abs (tick - slipStart) + step / 2) / step * step;
            slipClips (free ? tick - slipStart : (tick < slipStart ? -moved : moved), undo);
            showTip (position, TRANS ("Start") + "   " + formatLength (dragged.getOffset(), grid.beatTicks));
            return;
        }
        if (drag == Drag::FadeIn || drag == Drag::FadeOut || drag == Drag::Gain)
        {
            dragHandle (tick, position, undo);
            return;
        }
        if (drag == Drag::ResizeLeft)
        {
            const juce::int64 start = juce::jmax (static_cast<juce::int64> (0), free ? tick : grid.snapNearest (tick));
            resizeClips (grabbed.start + grabbed.length - start, free ? kShortestClip : grid.snapTicks, undo);
            updateClipTip (position);
            return;
        }
        if (drag == Drag::Resize)
        {
            const juce::int64 end = free ? tick : grid.snapNearest (tick);
            resizeClips (end - dragged.getStart(), free ? kShortestClip : grid.snapTicks, undo);
            updateClipTip (position);
            return;
        }

        const int track = getTrackAt (position.y);
        const juce::int64 start = juce::jmax (static_cast<juce::int64> (0), tick - grabOffset);
        moveClips (free ? start : grid.snapNearest (start), track < 0 ? dragged.getTrack() : track, undo);
        updateClipTip (position);
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        edits.finish();
        if (clickedInSelection && !event.mouseWasDraggedSinceMouseDown())
        {
            selection.assign (1, dragged);
        }
        clickedInSelection = false;
        curve.release();
        finishSlice();
        if (drag == Drag::Loop)
        {
            loopBar.endDrag (event);
        }
        marquee = {};
        originals.clear();
        drag = Drag::None;
        tipText.clear();
        mouseMove (event);
        repaint();
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        const std::optional<Asset> asset = Asset::fromDescription (details.description);
        return asset.has_value() && asset->kind != Asset::Kind::Effect;
    }

    void itemDragMove (const SourceDetails& details) override
    {
        scrollWhileDropping (details.localPosition.toFloat());
        const int track = getTrackAt (static_cast<float> (details.localPosition.y));
        dropArea = {};
        if (track >= 0 && getClipArea().contains (details.localPosition))
        {
            const juce::Range<float> range = getTrackRange (track);
            const juce::int64 start = getDropTick (details);
            dropArea = {static_cast<float> (kTrackHeaderWidth) + grid.tickToX (start), range.getStart(),
                        grid.lengthToWidth (getDropLength (details)), range.getLength()};
            tipText = formatExactPosition (start, grid.barTicks, grid.beatTicks);
            tipPosition = details.localPosition.toFloat();
        }
        repaint();
    }

    void itemDragExit (const SourceDetails&) override
    {
        dropWasInside = false;
        dropArea = {};
        tipText.clear();
        repaint();
    }

    void itemDropped (const SourceDetails& details) override
    {
        std::optional<Asset> asset = Asset::fromDescription (details.description);
        const int track = getTrackAt (static_cast<float> (details.localPosition.y));
        itemDragExit (details);
        if (!asset.has_value() || track < 0 || !getClipArea().contains (details.localPosition))
            return;

        asset->sharesChannel = juce::ModifierKeys::currentModifiers.isShiftDown();
        addAssetClip (context, *asset, track, getDropTick (details), context.beginEdit (TRANS ("Place clip")));
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override { return !findSoundFiles (files).empty(); }
    void fileDragMove (const juce::StringArray& files, int x, int y) override { itemDragMove (describeFile (files, {x, y})); }
    void fileDragExit (const juce::StringArray& files) override { itemDragExit (describeFile (files, {})); }

    void filesDropped (const juce::StringArray& files, int x, int y) override
    {
        const SourceDetails details = describeFile (files, {x, y});
        const int track = getTrackAt (static_cast<float> (y));
        itemDragExit (details);
        if (track < 0 || !getClipArea().contains (x, y))
            return;

        juce::UndoManager* undo = context.beginEdit (TRANS ("Place clip"));
        const int numTracks = static_cast<int> (context.project.getTracks().size());
        const std::vector<Asset> sounds = findSoundFiles (files);
        for (int i = 0; i < static_cast<int> (sounds.size()) && track + i < numTracks; ++i)
        {
            addAssetClip (context, sounds[static_cast<size_t> (i)], track + i, getDropTick (details), undo);
        }
    }

    SourceDetails describeFile (const juce::StringArray& files, juce::Point<int> position)
    {
        const std::vector<Asset> sounds = findSoundFiles (files);
        return {sounds.empty() ? juce::var() : sounds.front().toDescription(), this, position};
    }

    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        if (loopBar.toggleStartPoint (event, getRulerArea()))
        {
            repaint();
            return;
        }
        if (event.x < kTrackHeaderWidth && event.y >= kRulerHeight && !isOverMute (event.position))
        {
            selectedTrack = getTrackAt (event.position.y);
            renameSelectedTrack();
            return;
        }

        const Clip clip = findClipAt (event.position);
        if (clip.isValid() && (getClipMenuArea (clip).contains (event.position) || findHandle (clip, event.position).has_value()))
            return;
        if (!clip.isValid())
            return;
        if (findCurvePoint (clip, event.position))
            return;

        showProperties (clip);
    }

    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        const double tickBefore = grid.scrollTick;
        const float scrollBefore = scrollY;
        if (event.mods.isCommandDown() || event.mods.isShiftDown() || !juce::approximatelyEqual (wheel.deltaX, 0.0f))
        {
            pauseFollowing();
        }
        if (event.mods.isCommandDown())
        {
            grid.zoom (std::exp (wheel.deltaY * 1.2f), event.position.x - static_cast<float> (kTrackHeaderWidth), 0.0005, 0.2);
        }
        else
        {
            const float sideways = event.mods.isShiftDown() ? wheel.deltaY : wheel.deltaX;
            grid.scrollTick = juce::jmax (0.0, grid.scrollTick - static_cast<double> (sideways) * 400.0 / grid.pixelsPerTick);
            scrollY -= event.mods.isShiftDown() ? 0.0f : wheel.deltaY * 200.0f;
        }

        updateScrollBars();
        if (!event.mods.isCommandDown())
        {
            carryDragStart (tickBefore, scrollBefore);
        }
        repaint();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            const bool hasTarget = hasSelection() || keyCursor.has_value();
            deleteSelection();
            return hasTarget;
        }
        if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
        {
            selection = context.project.getClips();
            repaint();
            return true;
        }

        return false;
    }

    bool joinSelection() { return joinAll (selection.size() == 1 ? getJoinable (selection.front()) : selection); }

    bool runCommand (EditCommand command)
    {
        const std::vector<Clip> source = selection.empty() ? context.project.getClips() : selection;
        switch (command)
        {
        case EditCommand::SelectAll:
            selection = context.project.getClips();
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

            context.clipBlock = copyClips (source);
            pasteTick = static_cast<juce::int64> (context.clipBlock[ids::start]);
            if (command == EditCommand::Cut)
            {
                deleteSelection();
                return true;
            }
            pasteTick = *pasteTick + static_cast<juce::int64> (context.clipBlock[ids::length]);
            return true;
        case EditCommand::Duplicate:
        {
            if (source.empty())
                return false;

            const juce::ValueTree block = copyClips (source);
            addClips (block, static_cast<juce::int64> (block[ids::start]) + static_cast<juce::int64> (block[ids::length]),
                      TRANS ("Duplicate"));
            return true;
        }
        case EditCommand::Paste:
            if (!context.clipBlock.isValid())
                return false;

            const juce::int64 start = pasteTick.value_or (static_cast<juce::int64> (context.clipBlock[ids::start]));
            addClips (context.clipBlock, start, TRANS ("Paste"));
            pasteTick = start + static_cast<juce::int64> (context.clipBlock[ids::length]);
            return true;
        }

        return false;
    }

    juce::Rectangle<int> getAreaOf (int track, juce::Range<juce::int64> ticks) const
    {
        const juce::Range<float> rows = getTrackRange (track);
        const float left = static_cast<float> (kTrackHeaderWidth);
        return juce::Rectangle<float>::leftTopRightBottom (left + grid.tickToX (ticks.getStart()), rows.getStart(),
                                                           left + grid.tickToX (ticks.getEnd()), rows.getEnd())
            .toNearestInt()
            .getIntersection (getClipArea());
    }

    void showStart()
    {
        grid.scrollTick = 0.0;
        scrollY = 0.0f;
        updateScrollBars();
        repaint();
    }

    bool isFreeForSkipping() const { return selection.empty() && !keyCursor.has_value(); }

    void skip (int direction)
    {
        const juce::int64 tick = context.skip (direction);
        const juce::Rectangle<float> area = getClipArea().toFloat();
        showArea ({static_cast<float> (kTrackHeaderWidth) + grid.tickToX (tick), area.getY(), grid.lengthToWidth (grid.beatTicks), 0.0f},
                  tick);
    }

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
    {
        pauseFollowing();
        if (selection.empty())
        {
            return moveKeyCursor (direction, mods.isCommandDown());
        }

        const bool resize = mods.isShiftDown() && direction.x != 0;
        const juce::int64 ticks = getNudge (direction.x, mods);
        if (ticks == 0 && direction.y == 0)
            return true;

        juce::UndoManager* undo = context.beginEdit (resize ? TRANS ("Resize clips") : TRANS ("Move clip"));
        dragged = selection.front();
        grabSelection();
        clickedInSelection = false;
        stretchesClips = stretching;
        drag = Drag::None;
        if (resize)
        {
            resizeClips (grabbed.length + ticks, mods.isAltDown() || mods.isCommandDown() ? kShortestClip : grid.snapTicks, undo);
        }
        else
        {
            moveClips (grabbed.start + ticks, grabbed.track + direction.y, undo);
        }
        originals.clear();
        showClip (dragged);
        return true;
    }

    juce::int64 getNudge (int direction, const juce::ModifierKeys& mods) const
    {
        if (direction == 0 || mods.isAltDown() || !mods.isCommandDown())
            return direction * (mods.isAltDown() ? kFineNudge : grid.snapTicks);

        const Clip& first = mods.isShiftDown() ? selection.front() : *std::ranges::min_element (selection, {}, &Clip::getStart);
        const juce::int64 edge = first.getStart() + (mods.isShiftDown() ? first.getLength() : 0);
        return grid.getNextLine (edge, direction) - edge;
    }

    void placeKeyCursor()
    {
        const juce::int64 visibleTick = static_cast<juce::int64> (std::ceil (grid.scrollTick));
        const int track = getTrackAt (static_cast<float> (kRulerHeight) + 1.0f);
        keyCursor = KeyCursor{grid.snapDown (visibleTick + grid.snapTicks - 1), juce::jmax (0, track)};
        showKeyCursor();
    }

    bool enterPressed()
    {
        if (releaseSelection())
            return true;
        if (!keyCursor.has_value())
        {
            placeKeyCursor();
            return true;
        }
        if (keyCursor->tick < 0)
        {
            toggleTrackMute (keyCursor->track, false);
            return true;
        }

        const Clip existing = findClipAtKeyCursor();
        if (existing.isValid())
        {
            selection.assign (1, existing);
            if (existing.getKind() == "pattern")
            {
                context.selectPattern (existing.getRefId());
            }
            repaint();
            return true;
        }

        const Pattern pattern = context.getSelectedPattern();
        if (pattern.isValid())
        {
            context.project.addClip ("pattern", pattern.getId(), keyCursor->track, keyCursor->tick, pattern.getLengthTicks(),
                                     context.beginEdit (TRANS ("Place clip")));
        }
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

private:
    struct KeyCursor
    {
        juce::int64 tick;
        int track;
    };

    bool releaseSelection()
    {
        if (selection.empty())
            return false;

        keyCursor = KeyCursor{selection.front().getStart(), selection.front().getTrack()};
        selection.clear();
        repaint();
        return true;
    }

    bool moveKeyCursor (juce::Point<int> direction, bool far)
    {
        if (!keyCursor.has_value())
        {
            placeKeyCursor();
            return true;
        }
        if (direction.x < 0 && keyCursor->tick < 0)
            return false;

        const juce::int64 step = far ? grid.barTicks * 4 : grid.snapTicks;
        const juce::int64 aligned = keyCursor->tick / step * step;
        if (direction.x < 0)
        {
            keyCursor->tick = keyCursor->tick == 0 ? -1 : (aligned < keyCursor->tick ? aligned : aligned - step);
        }
        if (direction.x > 0)
        {
            keyCursor->tick = keyCursor->tick < 0 ? 0 : aligned + step;
        }

        const int lastTrack = juce::jmax (0, static_cast<int> (context.project.getTracks().size()) - 1);
        keyCursor->track = juce::jlimit (0, lastTrack, keyCursor->track + direction.y);
        showKeyCursor();
        return true;
    }

    void showKeyCursor()
    {
        const juce::int64 tick = juce::jmax (static_cast<juce::int64> (0), keyCursor->tick);
        const juce::Range<float> track = getTrackRange (keyCursor->track);
        showArea ({static_cast<float> (kTrackHeaderWidth) + grid.tickToX (tick), track.getStart(), grid.lengthToWidth (grid.snapTicks),
                   track.getLength()},
                  tick);
    }

    Clip findClipAtKeyCursor() const
    {
        Clip found;
        for (const Clip& clip : context.project.getClips())
        {
            const bool covers = clip.getStart() <= keyCursor->tick && clip.getStart() + clip.getLength() > keyCursor->tick;
            if (covers && clip.getTrack() == keyCursor->track)
            {
                found = clip;
            }
        }

        return found;
    }

    void paintKeyPosition (juce::Graphics& g) const
    {
        if (!keyCursor.has_value() || !selection.empty())
            return;

        const juce::Range<float> track = getTrackRange (keyCursor->track);
        const juce::Graphics::ScopedSaveState savedState (g);
        if (keyCursor->tick < 0)
        {
            g.reduceClipRegion (getContentArea().withTrimmedTop (kRulerHeight));
            paintKeyCursor (
                g,
                juce::Rectangle<float> (0.0f, track.getStart(), static_cast<float> (kTrackHeaderWidth), track.getLength()).reduced (2.0f),
                *this);
            return;
        }

        g.reduceClipRegion (getClipArea());
        const Clip clip = findClipAtKeyCursor();
        const juce::Rectangle<float> cell (static_cast<float> (kTrackHeaderWidth) + grid.tickToX (keyCursor->tick), track.getStart(),
                                           grid.lengthToWidth (grid.snapTicks), track.getLength());
        paintKeyCursor (g, (clip.isValid() ? getClipBounds (clip) : cell).reduced (1.0f), *this);
    }

    struct Original
    {
        Clip clip;
        juce::int64 start;
        juce::int64 length;
        int track;
        juce::int64 offset = 0;
        double speed = 1.0;
        juce::int64 fadeIn = 0;
        juce::int64 fadeOut = 0;
        float gain = 0.0f;
    };

    enum class Drag
    {
        None,
        Seek,
        Loop,
        Erase,
        Marquee,
        Move,
        Resize,
        ResizeLeft,
        FadeIn,
        FadeOut,
        Gain,
        MuteTracks,
        Curve,
        Slice,
        Slip,
        Paint,
        MuteClips
    };

    bool changesClips() const { return tool == EditTool::Slice || tool == EditTool::Slip || tool == EditTool::Mute; }

    juce::MouseCursor getToolCursor() const
    {
        if (tool == EditTool::Slice)
            return juce::MouseCursor::IBeamCursor;

        return tool == EditTool::Slip ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor;
    }

    bool startTool (const Clip& pressed, int track, const juce::MouseEvent& event)
    {
        if (tool == EditTool::Draw || !event.mods.isLeftButtonDown() || (event.mods.isCommandDown() && tool != EditTool::Slice && tool != EditTool::Slip))
            return false;

        const juce::int64 tick = grid.xToTick (event.position.x - static_cast<float> (kTrackHeaderWidth));
        if (tool == EditTool::Slice)
        {
            aimSlice (event.position, event.mods);
            drag = Drag::Slice;
            repaint();
            return true;
        }
        if (!pressed.isValid())
        {
            startToolOnEmptySpot (track, tick, event);
            return true;
        }
        if (tool == EditTool::Mute)
        {
            context.beginEdit (TRANS ("Mute clip"));
            mutesClips = !pressed.isMuted();
            drag = Drag::MuteClips;
            mouseDrag (event);
            return true;
        }
        if (tool == EditTool::Slip)
        {
            context.beginEdit (TRANS ("Slip clip"));
            dragged = pressed;
            grabSelection();
            clickedInSelection = false;
            slipStart = tick;
            drag = Drag::Slip;
            repaint();
            return true;
        }

        return false;
    }

    void startToolOnEmptySpot (int track, juce::int64 tick, const juce::MouseEvent& event)
    {
        if (tool == EditTool::Select)
        {
            startSelection ({});
            return;
        }

        const Pattern pattern = context.getSelectedPattern();
        if (tool != EditTool::Paint || !pattern.isValid())
            return;

        context.beginEdit (TRANS ("Place clip"));
        selection.clear();
        paintStart = event.mods.isAltDown() ? tick : grid.snapDown (tick);
        paintTrack = track;
        lastPaintCell = 0;
        drag = Drag::Paint;
        paintCell (0);
    }

    void paintClips (juce::Point<float> position)
    {
        const juce::int64 length = context.getSelectedPattern().getLengthTicks();
        const juce::int64 tick = grid.xToTick (position.x - static_cast<float> (kTrackHeaderWidth));
        const int cell = static_cast<int> (std::floor (static_cast<double> (tick - paintStart) / static_cast<double> (length)));
        const int track = getTrackAt (position.y);
        if (track >= 0 && std::exchange (paintTrack, track) != track)
        {
            lastPaintCell = cell;
            paintCell (cell);
        }
        while (lastPaintCell != cell)
        {
            lastPaintCell += cell > lastPaintCell ? 1 : -1;
            paintCell (lastPaintCell);
        }
    }

    void paintCell (int cell)
    {
        const Pattern pattern = context.getSelectedPattern();
        const juce::int64 length = pattern.getLengthTicks();
        const juce::int64 start = paintStart + cell * length;
        const std::vector<Clip> clips = context.project.getClips();
        const bool isTaken =
            std::any_of (clips.begin(), clips.end(),
                         [this, start, length] (const Clip& clip)
                         {
                             return clip.getTrack() == paintTrack && clip.getStart() < start + length &&
                                    clip.getStart() + clip.getLength() > start;
                         });
        if (start >= 0 && !isTaken)
        {
            context.project.addClip ("pattern", pattern.getId(), paintTrack, start, length, context.continueEdit());
        }
    }

    void slipClips (juce::int64 ticks, juce::UndoManager* undo)
    {
        for (Original& original : originals)
        {
            original.clip.setOffset (getSlippedOffset (context, original.clip, original.offset - ticks), undo);
        }
    }

    bool isOverSliceArea (juce::Point<float> position) const
    {
        return tool == EditTool::Slice && position.x >= static_cast<float> (kTrackHeaderWidth) && position.y >= static_cast<float> (kRulerHeight) &&
               getTrackAt (position.y) >= 0;
    }

    void aimSlice (juce::Point<float> position, juce::ModifierKeys mods)
    {
        const bool isCutting = drag == Drag::Slice && slice.has_value();
        if (!isCutting && !isOverSliceArea (position))
        {
            hideSlicePreview();
            return;
        }

        const juce::int64 tick = grid.xToTick (position.x - static_cast<float> (kTrackHeaderWidth));
        const std::optional<SliceLine> previous = slice;
        sliceAim = position;
        slice = SliceLine{getSliceTick (grid, tick, juce::jmin (grid.beatTicks, grid.snapTicks), mods), isCutting ? previous->fromY : position.y, position.y};
        if (isCutting)
        {
            showTip (position, formatExactPosition (slice->tick, grid.barTicks, grid.beatTicks));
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
        const juce::Range<float> first = getTrackRange (getTrackAt (line.getStart()));
        const juce::Range<float> last = getTrackRange (getTrackAt (line.getEnd()));
        return {first.isEmpty() ? line.getStart() : first.getStart(), last.isEmpty() ? line.getEnd() : last.getEnd()};
    }

    void finishSlice()
    {
        if (drag != Drag::Slice || !slice.has_value())
            return;

        const juce::int64 tick = slice->tick;
        const juce::Range<float> range = getSlicedRange (*slice).expanded (-1.0f);
        slice.reset();
        std::vector<Clip> clips;
        for (const Clip& clip : context.project.getClips())
        {
            if (getTrackRange (clip.getTrack()).intersects (range) && clip.getStart() < tick && clip.getStart() + clip.getLength() > tick)
            {
                clips.push_back (clip);
            }
        }
        if (!clips.empty())
        {
            selection = sliceClips (context, clips, tick, context.beginEdit (TRANS ("Slice")));
            juce::NullCheckedInvocation::invoke (onSliced);
        }
    }

    std::set<int> findSoundingTracks (juce::int64 tick)
    {
        if (!songNotes.has_value())
        {
            songNotes = collectSongNotes (context.project);
        }

        std::set<int> tracks;
        for (const SongNote& note : *songNotes)
        {
            if (note.note.span.start > tick)
                break;
            if (note.note.span.end > tick)
            {
                tracks.insert (note.track);
            }
        }
        for (const Clip& clip : context.project.getClips())
        {
            const bool covers = clip.getStart() <= tick && clip.getStart() + clip.getLength() > tick;
            if (covers && clip.getKind() == "audio" && !clip.isMuted() && !isTrackMuted (clip.getTrack()))
            {
                tracks.insert (clip.getTrack());
            }
        }
        return tracks;
    }

    juce::Rectangle<int> getContentArea() const
    {
        return getLocalBounds().withTrimmedRight (kScrollBarSize).withTrimmedBottom (kScrollBarSize);
    }
    juce::Rectangle<int> getRulerArea() const { return getContentArea().withHeight (kRulerHeight).withTrimmedLeft (kTrackHeaderWidth); }
    juce::Rectangle<int> getClipArea() const { return getContentArea().withTrimmedTop (kRulerHeight).withTrimmedLeft (kTrackHeaderWidth); }

    juce::Range<float> getTrackRange (int index) const
    {
        float y = static_cast<float> (kRulerHeight) - scrollY;
        for (const Track& track : context.project.getTracks())
        {
            const float height = static_cast<float> (track.getHeight());
            if (track.getIndex() == index)
                return {y, y + height};

            y += height;
        }

        return {};
    }

    int getTrackAt (float y) const
    {
        for (const Track& track : context.project.getTracks())
        {
            if (getTrackRange (track.getIndex()).contains (y))
                return track.getIndex();
        }

        return -1;
    }

    juce::Rectangle<float> getClipBounds (const Clip& clip) const
    {
        const juce::Range<float> track = getTrackRange (clip.getTrack());
        return {static_cast<float> (kTrackHeaderWidth) + grid.tickToX (clip.getStart()), track.getStart(),
                grid.lengthToWidth (clip.getLength()), track.getLength()};
    }

    Clip findClipAt (juce::Point<float> position) const
    {
        if (!getClipArea().toFloat().contains (position))
            return {};

        const std::vector<Clip> clips = context.project.getClips();
        for (auto clip = clips.rbegin(); clip != clips.rend(); ++clip)
        {
            if (getClipBounds (*clip).contains (position))
                return *clip;
        }

        return {};
    }

    bool isOverEdge (const Clip& clip, juce::Point<float> position) const
    {
        const juce::Rectangle<float> bounds = getClipBounds (clip);
        return position.x > bounds.getRight() - juce::jmin (kResizeEdge, bounds.getWidth() * 0.4f);
    }

    bool isOverLeftEdge (const Clip& clip, juce::Point<float> position) const
    {
        const juce::Rectangle<float> bounds = getClipBounds (clip);
        return position.x < bounds.getX() + juce::jmin (kResizeEdge, bounds.getWidth() * 0.2f);
    }

    juce::Rectangle<float> getClipMenuArea (const Clip& clip) const
    {
        const juce::Rectangle<float> bounds = getClipBounds (clip).reduced (0.5f, 1.0f);
        if (bounds.getWidth() < kNarrowestMenuClip)
            return {};

        return bounds.withHeight (kClipHeaderHeight).withWidth (kClipMenuWidth).translated (3.0f, 0.0f);
    }

    static bool isOverMute (juce::Point<float> position)
    {
        return position.x > static_cast<float> (kTrackHeaderWidth) - kMuteWidth && position.x < static_cast<float> (kTrackHeaderWidth);
    }

    Track findTrack (int index) const
    {
        for (const Track& track : context.project.getTracks())
        {
            if (track.getIndex() == index)
                return track;
        }

        return {};
    }

    void pressTrackHeader (int index, const juce::MouseEvent& event)
    {
        if (isOverMute (event.position) && !event.mods.isRightButtonDown())
        {
            toggleTrackMute (index, event.mods.isCommandDown());
            if (!event.mods.isCommandDown())
            {
                drag = Drag::MuteTracks;
                mutesTracks = findTrack (index).isMuted();
                lastMuteY = event.position.y;
            }
            return;
        }

        selection.clear();
        hideKeyCursor();
        selectedTrack = index;
        if (event.mods.isRightButtonDown())
        {
            showTrackMenu (index);
        }
    }

    void muteTracksUpTo (float y)
    {
        const juce::Range<float> passed = juce::Range<float>::between (lastMuteY, y);
        lastMuteY = y;
        for (Track track : context.project.getTracks())
        {
            const juce::Range<float> range = getTrackRange (track.getIndex());
            if (range.getStart() <= passed.getEnd() && range.getEnd() > passed.getStart() && track.isMuted() != mutesTracks)
            {
                track.setMuted (mutesTracks, context.continueEdit());
            }
        }
    }

    void showTrackMenu (int index)
    {
        const juce::Component::SafePointer<PlaylistCanvas> safe (this);
        const auto addItem =
            [safe, index] (juce::PopupMenu& menu, const juce::String& text, bool ticked, std::function<void (PlaylistCanvas&, int)> action,
                           const juce::String& shortcut = {})
        {
            const auto run = [safe, index, action]
            {
                if (safe != nullptr)
                {
                    action (*safe, index);
                }
            };
            menu.addItem (createMenuItem (text, shortcut).setTicked (ticked).setAction (run));
        };

        juce::PopupMenu menu;
        addItem (menu, TRANS ("Rename"), false,
                 [] (PlaylistCanvas& canvas, int track)
                 {
                     canvas.selectedTrack = track;
                     canvas.renameSelectedTrack();
                 },
                 "F2");
        menu.addSubMenu (TRANS ("Colour"), createColourMenu ({kPatternColours.begin(), kPatternColours.end()},
                                                             [safe, index] (juce::Colour colour)
                                                             {
                                                                 Track track = safe != nullptr ? safe->findTrack (index) : Track();
                                                                 if (track.isValid())
                                                                 {
                                                                     track.setColour (colour,
                                                                                      safe->context.beginEdit (TRANS ("Change colour")));
                                                                 }
                                                             }));
        menu.addSeparator();
        addItem (menu, TRANS ("Mute"), isTrackMuted (index),
                 [] (PlaylistCanvas& canvas, int track) { canvas.toggleTrackMute (track, false); });
        addItem (menu, TRANS ("Solo"), false, [] (PlaylistCanvas& canvas, int track) { canvas.toggleTrackMute (track, true); });
        menu.addSeparator();
        addItem (menu, TRANS ("Tempo curve") + "...", false, [] (PlaylistCanvas& canvas, int) { canvas.showTempo(); });
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    juce::Rectangle<float> getHandleArea (const Clip& clip, Drag handle) const
    {
        const juce::Rectangle<float> bounds = getClipBounds (clip).reduced (0.5f, 1.0f);
        if (!canStretch (clip) || bounds.getWidth() < kNarrowestHandleClip)
            return {};

        const float top = bounds.getY() + kClipHeaderHeight + 1.0f;
        const juce::Range<float> inside (bounds.getX() + 1.0f, bounds.getRight() - 1.0f);
        const float fadeIn = juce::jmin (inside.getEnd() - kHandleSize, inside.getStart() + grid.lengthToWidth (clip.getFadeIn()));
        const float fadeOut = juce::jmax (inside.getStart() + kHandleSize, inside.getEnd() - grid.lengthToWidth (clip.getFadeOut()));
        if (handle == Drag::FadeIn)
            return {fadeIn, top, kHandleSize, kHandleSize};
        if (handle == Drag::FadeOut)
            return {fadeOut - kHandleSize, top, kHandleSize, kHandleSize};

        const juce::Rectangle<float> visible = bounds.getIntersection (getClipArea().toFloat());
        return {visible.getCentreX() - kGainHandleRadius, bounds.getBottom() - kGainHandleRadius - 1.0f, kGainHandleRadius * 2.0f,
                kGainHandleRadius};
    }

    std::optional<Drag> findHandle (const Clip& clip, juce::Point<float> position) const
    {
        for (const Drag handle : {Drag::Gain, Drag::FadeOut, Drag::FadeIn})
        {
            const juce::Rectangle<float> area = clip.isValid() ? getHandleArea (clip, handle) : juce::Rectangle<float>();
            const juce::Rectangle<float> reachable =
                area.expanded (3.0f, 2.0f).getIntersection (getClipBounds (clip).reduced (kResizeGap, 0.0f));
            if (!area.isEmpty() && reachable.contains (position))
                return handle;
        }

        return std::nullopt;
    }

    void pressHandle (const Clip& clip, Drag handle, const juce::MouseEvent& event)
    {
        dragged = clip;
        juce::UndoManager* undo = context.beginEdit (handle == Drag::Gain ? TRANS ("Clip volume") : TRANS ("Fade"));
        if (event.mods.isRightButtonDown())
        {
            setHandleValue (handle, 0.0, undo);
            return;
        }

        grabSelection();
        clickedInSelection = false;
        drag = handle;
        lastHandleY = event.position.y;
        handleGain = grabbed.gain;
        grabOffset = grid.xToTick (event.position.x - static_cast<float> (kTrackHeaderWidth));
        showHandleTip (event.position);
    }

    void setHandleValue (Drag handle, double value, juce::UndoManager* undo)
    {
        if (handle == Drag::Gain)
        {
            dragged.setGainDb (static_cast<float> (value), undo);
        }
        else if (handle == Drag::FadeIn)
        {
            dragged.setFadeIn (std::llround (value), undo);
        }
        else
        {
            dragged.setFadeOut (std::llround (value), undo);
        }
    }

    void dragHandle (juce::int64 tick, juce::Point<float> position, juce::UndoManager* undo)
    {
        if (drag == Drag::Gain)
        {
            const juce::ModifierKeys mods = juce::ModifierKeys::currentModifiers;
            handleGain += (lastHandleY - position.y) * kDecibelsPerPixel * (mods.isShiftDown() ? 0.1f : 1.0f);
            handleGain = juce::jlimit (kQuietestClip, kLoudestClip, handleGain);
            lastHandleY = position.y;
            setHandleValue (drag, static_cast<double> (mods.isCommandDown() ? std::round (handleGain) : handleGain), undo);
        }
        else
        {
            const bool isIn = drag == Drag::FadeIn;
            const juce::int64 moved = isIn ? tick - grabOffset : grabOffset - tick;
            const juce::int64 longest =
                juce::jmax (static_cast<juce::int64> (0), grabbed.length - (isIn ? grabbed.fadeOut : grabbed.fadeIn));
            const juce::int64 fade =
                juce::jlimit (static_cast<juce::int64> (0), longest, (isIn ? grabbed.fadeIn : grabbed.fadeOut) + moved);
            setHandleValue (drag, static_cast<double> (fade), undo);
        }
        showHandleTip (position);
    }

    void showHandleTip (juce::Point<float> position)
    {
        const float gain = dragged.getGainDb();
        const juce::String text =
            drag == Drag::Gain ? TRANS ("Volume") + "  " + (gain > 0.04f ? "+" : "") + juce::String (gain, 1) + " dB"
                               : (drag == Drag::FadeIn ? TRANS ("Fade in") + "   " + formatLength (dragged.getFadeIn(), grid.beatTicks)
                                                       : TRANS ("Fade out") + "   " + formatLength (dragged.getFadeOut(), grid.beatTicks));
        showTip (position, text);
    }

    void paintFades (juce::Graphics& g, const Clip& clip, juce::Rectangle<float> body, juce::Colour colour) const
    {
        const float fadeIn = grid.lengthToWidth (clip.getFadeIn());
        const float fadeOut = grid.lengthToWidth (clip.getFadeOut());
        for (const bool isIn : {true, false})
        {
            const float width = isIn ? fadeIn : fadeOut;
            if (width < 1.0f)
                continue;

            const float outside = isIn ? body.getX() : body.getRight();
            const float inside = isIn ? outside + width : outside - width;
            juce::Path shade;
            shade.addTriangle (outside, body.getY(), inside, body.getY(), outside, body.getBottom());
            g.setColour (findColour (themeCanvas).withAlpha (0.6f));
            g.fillPath (shade);
            g.setColour (colour);
            g.drawLine (outside, body.getBottom(), inside, body.getY(), 1.4f);
        }
    }

    juce::Path createHandle (Drag handle, juce::Rectangle<float> area) const
    {
        juce::Path shape;
        if (handle == Drag::Gain)
        {
            shape.addPieSegment (area.withHeight (area.getWidth()), -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi,
                                 0.0f);
            return shape;
        }

        const juce::Point<float> tip = handle == Drag::FadeIn ? area.getBottomLeft() : area.getBottomRight();
        shape.addTriangle (area.getTopLeft(), area.getTopRight(), tip);
        return shape;
    }

    void paintHandles (juce::Graphics& g, const Clip& clip) const
    {
        const bool isDragging = drag == Drag::FadeIn || drag == Drag::FadeOut || drag == Drag::Gain;
        if (isDragging ? clip != dragged : clip != hovered || drag != Drag::None)
            return;

        for (const Drag handle : {Drag::FadeIn, Drag::FadeOut, Drag::Gain})
        {
            const juce::Rectangle<float> area = getHandleArea (clip, handle);
            if (area.isEmpty())
                return;

            const bool isActive = isDragging ? handle == drag : handle == hoveredHandle;
            const juce::Path shape = createHandle (handle, isActive ? area.expanded (kActiveHandleGrowth) : area);
            g.setColour (findColour (themeCanvas));
            g.strokePath (shape, juce::PathStrokeType (kHandleOutline, juce::PathStrokeType::curved));
            g.setColour (findColour (themeText));
            g.fillPath (shape);
        }
    }

    juce::int64 getDropTick (const SourceDetails& details) const
    {
        return grid.snapDown (grid.xToTick (static_cast<float> (details.localPosition.x - kTrackHeaderWidth)));
    }

    juce::int64 getDropLength (const SourceDetails& details) const
    {
        const std::optional<Asset> asset = Asset::fromDescription (details.description);
        const bool isPattern = asset.has_value() && asset->kind == Asset::Kind::Pattern;
        const Pattern pattern = isPattern ? context.project.findPattern (asset->value) : Pattern();
        if (asset.has_value() && asset->kind == Asset::Kind::Sound)
            return getSoundLength (context, juce::File (asset->value));

        return pattern.isValid() ? pattern.getLengthTicks() : grid.barTicks;
    }

    void showTip (juce::Point<float> position, const juce::String& text)
    {
        tipPosition = position;
        tipText = text;
        repaint();
    }

    void updateClipTip (juce::Point<float> position)
    {
        const juce::String start = formatExactPosition (dragged.getStart(), grid.barTicks, grid.beatTicks);
        const juce::String length = "   " + formatLength (dragged.getLength(), grid.beatTicks);
        const juce::String speed = stretchesClips && canStretch (dragged) ? "   " + formatSpeed (dragged.getSpeed()) : juce::String();
        showTip (position, isResizing() ? start + length + speed : start);
    }

    void toggleTrackMute (int index, bool solo)
    {
        if (solo)
        {
            context.toggleTrackSolo (index);
            return;
        }

        for (Track track : context.project.getTracks())
        {
            if (track.getIndex() == index)
            {
                track.setMuted (!track.isMuted(), context.beginEdit (TRANS ("Mute track")));
            }
        }
    }

    void showClip (const Clip& clip) { showArea (getClipBounds (clip), clip.getStart()); }

    void showArea (juce::Rectangle<float> bounds, juce::int64 start)
    {
        const juce::Rectangle<float> area = getClipArea().toFloat();
        if (bounds.getX() < area.getX() || bounds.getWidth() > area.getWidth())
        {
            grid.scrollTick = static_cast<double> (start);
        }
        else if (bounds.getRight() > area.getRight())
        {
            grid.scrollTick += static_cast<double> (bounds.getRight() - area.getRight()) / grid.pixelsPerTick;
        }

        scrollY += juce::jmax (0.0f, bounds.getBottom() - area.getBottom()) - juce::jmax (0.0f, area.getY() - bounds.getY());
        updateScrollBars();
        repaint();
    }

    bool isSelected (const Clip& clip) const { return std::find (selection.begin(), selection.end(), clip) != selection.end(); }

    void startSelection (const Clip& clip)
    {
        repaint();
        if (!clip.isValid())
        {
            selection.clear();
            drag = Drag::Marquee;
            return;
        }
        if (isSelected (clip))
        {
            selection.erase (std::remove (selection.begin(), selection.end(), clip), selection.end());
            return;
        }

        selection.push_back (clip);
    }

    void updateMarquee (juce::Point<float> position)
    {
        marquee = juce::Rectangle<float> (dragStart, position);
        selection.clear();
        for (const Clip& clip : context.project.getClips())
        {
            if (getClipBounds (clip).intersects (marquee))
            {
                selection.push_back (clip);
            }
        }
        repaint();
    }

    void deleteSelection()
    {
        const Clip underCursor = selection.empty() && keyCursor.has_value() ? findClipAtKeyCursor() : Clip();
        if (underCursor.isValid())
        {
            selection.assign (1, underCursor);
        }
        if (selection.empty())
            return;

        juce::UndoManager* undo = context.beginEdit (TRANS ("Delete clips"));
        for (const Clip& clip : std::exchange (selection, {}))
        {
            deletions.add ([this, clip] { return getClipBounds (clip); });
            context.project.removeClip (clip.getId(), undo);
        }
    }

    juce::ValueTree copyClips (const std::vector<Clip>& clips) const
    {
        juce::int64 start = clips.front().getStart();
        juce::int64 end = 0;
        juce::ValueTree block ("BLOCK");
        for (Clip clip : clips)
        {
            start = juce::jmin (start, clip.getStart());
            end = juce::jmax (end, clip.getStart() + clip.getLength());
            block.appendChild (clip.getTree().createCopy(), nullptr);
        }

        block.setProperty (ids::start, start, nullptr);
        block.setProperty (ids::length, end - start, nullptr);
        return block;
    }

    void addClips (const juce::ValueTree& block, juce::int64 start, const juce::String& editName)
    {
        juce::UndoManager* undo = context.beginEdit (editName);
        const juce::int64 offset = start - static_cast<juce::int64> (block[ids::start]);
        selection.clear();
        for (const juce::ValueTree& child : block)
        {
            const Clip source (child);
            Clip clip = context.project.addClip (source.getKind(), source.getRefId(), source.getTrack(), source.getStart() + offset,
                                                 source.getLength(), undo);
            for (int i = 0; i < child.getNumProperties(); ++i)
            {
                const juce::Identifier property = child.getPropertyName (i);
                if (property != ids::id && property != ids::start)
                {
                    clip.getTree().setProperty (property, child[property], undo);
                }
            }
            selection.push_back (clip);
        }

        pauseFollowing();
        if (!selection.empty())
        {
            showClip (selection.back());
        }
    }

    void grabSelection()
    {
        clickedInSelection = isSelected (dragged);
        if (!clickedInSelection)
        {
            selection.assign (1, dragged);
        }

        originals.clear();
        for (const Clip& clip : selection)
        {
            originals.push_back (getOriginal (clip));
        }
        grabbed = getOriginal (dragged);
    }

    void resizeClips (juce::int64 length, juce::int64 shortest, juce::UndoManager* undo)
    {
        const juce::int64 change = juce::jmax (shortest, length) - grabbed.length;
        for (Original& original : originals)
        {
            const juce::int64 target = juce::jmax (juce::jmin (shortest, original.length), original.length + change);
            if (stretchesClips && canStretch (original.clip))
            {
                stretchClip (original, target, undo);
            }
            else
            {
                trimClip (original, target, undo);
            }
        }
    }

    static Original getOriginal (const Clip& clip)
    {
        return {clip,
                clip.getStart(),
                clip.getLength(),
                clip.getTrack(),
                clip.getOffset(),
                clip.getSpeed(),
                clip.getFadeIn(),
                clip.getFadeOut(),
                clip.getGainDb()};
    }

    static bool canStretch (const Clip& clip) { return clip.getKind() != "automation"; }
    static juce::String formatSpeed (double speed) { return juce::String (juce::roundToInt (speed * 100.0)) + " %"; }
    bool isResizing() const { return drag == Drag::Resize || drag == Drag::ResizeLeft; }

    void trimClip (Original& original, juce::int64 length, juce::UndoManager* undo)
    {
        if (drag == Drag::ResizeLeft)
        {
            const juce::int64 added = juce::jmin (length - original.length, original.offset, original.start);
            original.clip.setStart (original.start - added, undo);
            original.clip.setOffset (original.offset - added, undo);
            original.clip.setLength (original.length + added, undo);
            return;
        }

        original.clip.setLength (length, undo);
    }

    void stretchClip (Original& original, juce::int64 length, juce::UndoManager* undo)
    {
        const double limited = juce::jlimit (kMinClipSpeed, kMaxClipSpeed,
                                             original.speed * static_cast<double> (original.length) / static_cast<double> (length));
        const double factor = original.speed / limited;
        const juce::int64 newLength =
            juce::jmax (static_cast<juce::int64> (1), std::llround (static_cast<double> (original.length) * factor));
        const juce::int64 end = original.start + original.length;
        if (drag == Drag::ResizeLeft && newLength > end)
            return;
        const juce::String mode = isPatternClip (original.clip) ? context.stretching.patterns : context.stretching.sounds;
        if (original.clip.getStretchMode() != mode)
        {
            setClipStretchMode (original.clip, mode, undo);
        }

        original.clip.setSpeed (limited, undo);
        original.clip.setLength (newLength, undo);
        original.clip.setOffset (std::llround (static_cast<double> (original.offset) * factor), undo);
        original.clip.setFadeIn (std::llround (static_cast<double> (original.fadeIn) * factor), undo);
        original.clip.setFadeOut (std::llround (static_cast<double> (original.fadeOut) * factor), undo);
        original.clip.setStart (drag == Drag::ResizeLeft ? end - newLength : original.start, undo);
    }

    static bool isCurve (const Clip& clip) { return clip.getKind() == "automation"; }

    juce::Rectangle<float> getClipBody (const Clip& clip) const
    {
        return getClipBounds (clip).reduced (0.5f, 1.0f).withTrimmedTop (kClipHeaderHeight + 2.0f).withTrimmedBottom (3.0f);
    }

    AutomationCurve::View getCurveView (const Clip& clip) const
    {
        AutomationCurve::View view;
        view.area = getClipBody (clip);
        view.pixelsPerTick = grid.pixelsPerTick;
        view.offset = clip.getOffset();
        view.origin = clip.getStart() - clip.getOffset();
        view.snapTicks = juce::jmin (grid.snapTicks, grid.beatTicks);
        view.highest = curve.getHighest (context.project.findAutomation (clip.getRefId()));
        return view;
    }

    AutomationCurve::Hit findCurvePoint (const Clip& clip, juce::Point<float> position) const
    {
        if (!clip.isValid() || !isCurve (clip))
            return {};

        const AutomationCurve::Hit hit =
            AutomationCurve::find (context.project.findAutomation (clip.getRefId()), getCurveView (clip), position);
        return hit.kind == AutomationCurve::Hit::Kind::Line ? AutomationCurve::Hit() : hit;
    }

    bool pressCurve (const Clip& clip, const juce::MouseEvent& event)
    {
        if (!clip.isValid() || !isCurve (clip) || event.mods.isCommandDown() || !getClipBody (clip).contains (event.position))
            return false;

        const Automation automation = context.project.findAutomation (clip.getRefId());
        const AutomationCurve::Hit hit = findCurvePoint (clip, event.position);
        if (!automation.isValid() || (!hit && !event.mods.isRightButtonDown()))
            return false;
        if (hit && event.mods.isPopupMenu())
        {
            curve.showMenu (automation, hit, *this);
            return true;
        }

        dragged = clip;
        drag = Drag::Curve;
        if (hit)
        {
            curve.press (automation, getCurveView (clip), hit, event);
        }
        else
        {
            curve.addPoint (automation, getCurveView (clip), event);
        }
        showTip (event.position, curve.getText (getCurveView (clip)));
        return true;
    }

    void dragCurve (juce::Point<float> position, const juce::ModifierKeys& mods)
    {
        if (!curve.isDragging() || !dragged.isValid())
            return;

        const AutomationCurve::View view = getCurveView (dragged);
        curve.drag (view, position, mods);
        showTip (position, curve.getText (view));
    }

    void showCurveWindow (const Clip& clip)
    {
        std::unique_ptr<AutomationProperties> window = std::make_unique<AutomationProperties> (context, clip);
        window->onClose = [this] { propertiesBox.dismiss(); };
        window->onDelete = [this, clip]
        {
            selection.assign (1, clip);
            deleteSelection();
        };
        const juce::Rectangle<int> shown = getClipBounds (clip).toNearestInt().getIntersection (getClipArea());
        propertiesBox.show (*this, shown, std::move (window));
    }

    void showProperties (const Clip& clip)
    {
        if (isCurve (clip))
        {
            showCurveWindow (clip);
            return;
        }

        std::unique_ptr<ClipProperties> window = std::make_unique<ClipProperties> (context, clip);
        window->onClose = [this] { propertiesBox.dismiss(); };
        const juce::Rectangle<int> shown = getClipBounds (clip).toNearestInt().getIntersection (getClipArea());
        const juce::Rectangle<int> header = shown.withHeight (juce::jmin (shown.getHeight(), juce::roundToInt (kClipHeaderHeight)));
        propertiesBox.show (*this, header, std::move (window));
    }

    std::vector<Clip> getJoinable (const Clip& clip) const
    {
        if (isSelected (clip) && selection.size() > 1)
            return selection;

        const Clip partner = findJoinPartner (context, clip);
        return partner.isValid() ? std::vector<Clip>{clip, partner} : std::vector<Clip>();
    }

    bool joinAll (const std::vector<Clip>& clips)
    {
        if (!canJoinClips (context, clips))
            return false;

        selection = joinClips (context, clips, context.beginEdit (TRANS ("Join")));
        repaint();
        return true;
    }

    void showClipMenu (const Clip& clip)
    {
        const juce::Component::SafePointer<PlaylistCanvas> safe (this);
        const auto addItem = [safe, clip] (juce::PopupMenu& menu, const juce::String& text, bool enabled, bool ticked,
                                           std::function<void (PlaylistCanvas&, Clip)> action)
        {
            menu.addItem (text, enabled, ticked,
                          [safe, clip, action]
                          {
                              if (safe != nullptr && clip.getTree().getParent().isValid())
                              {
                                  action (*safe, clip);
                              }
                          });
        };

        juce::PopupMenu menu;
        if (isCurve (clip))
        {
            addItem (menu, TRANS ("Edit curve") + "...", true, false, [] (PlaylistCanvas& canvas, Clip c) { canvas.showProperties (c); });
            juce::PopupMenu shapes;
            for (const AutomationShapeInfo& info : getAutomationShapes (context.project.findAutomation (clip.getRefId()).getTarget()))
            {
                addItem (shapes, TRANS (info.name), true, false,
                         [shape = info.shape] (PlaylistCanvas& canvas, Clip c)
                         {
                             applyAutomationShape (canvas.context, canvas.context.project.findAutomation (c.getRefId()),
                                                   juce::Range<juce::int64>::withStartAndLength (c.getOffset(), c.getLength()), shape,
                                                   canvas.context.beginEdit (TRANS ("Ready-made curves")));
                         });
            }
            menu.addSubMenu (TRANS ("Ready-made curves"), shapes);
            menu.addSeparator();
        }
        if (canStretch (clip))
        {
            addItem (menu, TRANS ("Clip properties") + "...", true, false,
                     [] (PlaylistCanvas& canvas, Clip c) { canvas.showProperties (c); });
            juce::PopupMenu modes;
            for (const StretchMode& mode : getStretchModes (isPatternClip (clip)))
            {
                addItem (modes, TRANS (mode.name), true, getShownStretchMode (clip) == mode.id,
                         [id = mode.id] (PlaylistCanvas& canvas, Clip c)
                         { setClipStretchMode (c, id, canvas.context.beginEdit (TRANS ("Stretch mode"))); });
            }
            menu.addSubMenu (TRANS ("Stretch mode"), modes);
        }
        if (clip.getKind() == "audio")
        {
            addItem (menu, TRANS ("Edit sound") + "...", true, false,
                     [] (PlaylistCanvas& canvas, Clip c)
                     { juce::NullCheckedInvocation::invoke (canvas.context.editSound, SoundTarget{SoundTarget::Kind::Clip, c.getId()}); });
            juce::PopupMenu tempos;
            addTempoItems (tempos, context, clip, getSoundSeconds (juce::File (context.project.findAudioFile (clip.getRefId()).getPath())));
            menu.addSubMenu (TRANS ("Fit to tempo"), tempos);
        }
        if (canStretch (clip))
        {
            addItem (menu, TRANS ("Original speed"), std::abs (clip.getSpeed() - 1.0) > 1.0e-6, false,
                     [] (PlaylistCanvas& canvas, Clip c) { setClipSpeed (c, 1.0, canvas.context.beginEdit (TRANS ("Original speed"))); });
            menu.addSeparator();
        }
        if (isPatternClip (clip))
        {
            addItem (menu, TRANS ("Open in the channel rack"), true, false,
                     [] (PlaylistCanvas& canvas, Clip c) { canvas.openClipPattern (c, PanelId::ChannelRack); });
            const bool isSheet = context.project.findPattern (clip.getRefId()).isSheetMusic();
            addItem (menu, isSheet ? TRANS ("Open as sheet music") : TRANS ("Open in the piano roll"), true, false,
                     [] (PlaylistCanvas& canvas, Clip c) { canvas.openClipPattern (c, PanelId::PianoRoll); });
        }
        if (clip.getKind() != "audio")
        {
            const std::vector<Clip> clips = isSelected (clip) ? selection : std::vector<Clip>{clip};
            addItem (menu, TRANS ("Make unique"), canMakeUnique (context, clips), false,
                     [clips] (PlaylistCanvas& canvas, Clip) { makeClipsUnique (canvas.context, clips); });
            menu.addSeparator();
        }
        if (isPatternClip (clip) && !isListed (context.project.findPattern (clip.getRefId())))
        {
            addItem (menu, TRANS ("Add to the pattern list"), true, false,
                     [] (PlaylistCanvas& canvas, Clip c)
                     {
                         juce::UndoManager* undo = canvas.context.beginEdit (TRANS ("Add to the pattern list"));
                         setListed (canvas.context.project.findPattern (c.getRefId()), true, undo);
                     });
        }
        const std::vector<Clip> joinable = getJoinable (clip);
        const auto join = [safe, joinable]
        {
            if (safe != nullptr)
            {
                safe->joinAll (joinable);
            }
        };
        menu.addItem (createMenuItem (TRANS ("Join"), "Ctrl+J", TRANS ("Puts the selected clips together into one, or this clip and the one it touches"))
                          .setEnabled (canJoinClips (context, joinable))
                          .setAction (join));
        if (canStretch (clip))
        {
            addItem (menu, TRANS ("Crossfade with the next clip"), findCrossfadePartner (context, clip).isValid(), false,
                     [] (PlaylistCanvas& canvas, Clip c)
                     {
                         const Clip next = findCrossfadePartner (canvas.context, c);
                         if (next.isValid())
                         {
                             crossfadeClips (canvas.context, c, next, canvas.context.beginEdit (TRANS ("Crossfade")));
                         }
                     });
        }
        addItem (menu, TRANS ("Mute"), true, clip.isMuted(),
                 [] (PlaylistCanvas& canvas, Clip c) { c.setMuted (!c.isMuted(), canvas.context.beginEdit (TRANS ("Mute clip"))); });
        addItem (menu, TRANS ("Delete"), true, false,
                 [] (PlaylistCanvas& canvas, Clip c)
                 {
                     canvas.selection.assign (1, c);
                     canvas.deleteSelection();
                 });
        menu.showMenuAsync (
            juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (getClipMenuArea (clip).getSmallestIntegerContainer())));
    }

    void moveClips (juce::int64 start, int track, juce::UndoManager* undo)
    {
        const int lastTrack = static_cast<int> (context.project.getTracks().size()) - 1;
        juce::int64 tickDelta = start - grabbed.start;
        int trackDelta = track - grabbed.track;
        for (const Original& original : originals)
        {
            tickDelta = juce::jmax (tickDelta, -original.start);
        }
        for (const Original& original : originals)
        {
            trackDelta = juce::jlimit (-original.track, juce::jmax (-original.track, lastTrack - original.track), trackDelta);
        }
        for (Original& original : originals)
        {
            original.clip.setStart (original.start + tickDelta, undo);
            original.clip.setTrack (original.track + trackDelta, undo);
        }
    }

    void startClipDrag (int track, const juce::MouseEvent& event)
    {
        const juce::int64 tick = grid.xToTick (event.position.x - static_cast<float> (kTrackHeaderWidth));
        dragged = findClipAt (event.position);
        if (dragged.isValid())
        {
            context.beginEdit (TRANS ("Move clip"));
            const bool overLeft = isOverLeftEdge (dragged, event.position);
            const bool resizing = overLeft || isOverEdge (dragged, event.position);
            drag = resizing ? (overLeft ? Drag::ResizeLeft : Drag::Resize) : Drag::Move;
            stretchesClips = stretching || event.mods.isShiftDown();
            setMouseCursor (resizing ? juce::MouseCursor (juce::MouseCursor::LeftRightResizeCursor) : getClosedHandCursor());
            grabOffset = tick - dragged.getStart();
            grabSelection();
            if (dragged.getKind() == "pattern")
            {
                context.selectPattern (dragged.getRefId());
            }
            repaint();
            return;
        }

        const Pattern pattern = context.getSelectedPattern();
        if (!pattern.isValid())
            return;

        const bool resizing = event.mods.isShiftDown();
        stretchesClips = false;
        const juce::int64 start = event.mods.isAltDown() ? tick : grid.snapDown (tick);
        dragged = context.project.addClip ("pattern", pattern.getId(), track, start, pattern.getLengthTicks(),
                                           context.beginEdit (TRANS ("Place clip")));
        drag = resizing ? Drag::Resize : Drag::Move;
        setMouseCursor (resizing ? juce::MouseCursor (juce::MouseCursor::LeftRightResizeCursor) : getClosedHandCursor());
        grabOffset = tick - start;
        grabSelection();
        updateClipTip (event.position);
    }

    void pauseFollowing() { followPause.begin(); }

    void followPlayhead()
    {
        const TransportState transport = context.engine.getTransportState();
        if (!transport.playing || transport.mode != PlayMode::Song || drag != Drag::None)
            return;
        if (followPause.isActive())
            return;

        const juce::Range<juce::int64> loop = context.getPlayingRange (PlayMode::Song);
        if (grid.follow (context.followMode, static_cast<double> (transport.tick), static_cast<float> (getClipArea().getWidth()),
                         static_cast<double> (getContentEnd()),
                         {static_cast<double> (loop.getStart()), static_cast<double> (loop.getEnd())}))
        {
            updateScrollBars();
            repaint();
        }
    }

    juce::int64 getContentEnd() const
    {
        juce::int64 end = grid.barTicks * 32;
        for (const Clip& clip : context.project.getClips())
        {
            end = juce::jmax (end, clip.getStart() + clip.getLength() + grid.barTicks * 8);
        }

        return end;
    }

    void updateScrollBars()
    {
        const juce::Rectangle<int> area = getClipArea();
        const juce::int64 end = getContentEnd();
        const double visibleTicks = static_cast<double> (juce::jmax (1, area.getWidth())) / grid.pixelsPerTick;
        horizontal.setRangeLimits (0.0, juce::jmax (static_cast<double> (end), grid.scrollTick + visibleTicks), juce::dontSendNotification);
        horizontal.setCurrentRange (grid.scrollTick, visibleTicks, juce::dontSendNotification);

        float total = 0.0f;
        for (const Track& track : context.project.getTracks())
        {
            total += static_cast<float> (track.getHeight());
        }
        const float visible = static_cast<float> (juce::jmax (1, area.getHeight()));
        scrollY = juce::jlimit (0.0f, juce::jmax (0.0f, total - visible), scrollY);
        vertical.setRangeLimits (0.0, juce::jmax (total, visible), juce::dontSendNotification);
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
        const float x = static_cast<float> (kTrackHeaderWidth) + grid.tickToX (transport.tick);
        const juce::Rectangle<float> area = getClipArea().toFloat();
        if (transport.mode != PlayMode::Song || x < area.getX() || x > area.getRight())
            return std::nullopt;

        return x;
    }

    void updateLiveTakes()
    {
        if (liveTakes.update())
        {
            repaint (getClipArea());
        }
    }

    juce::Rectangle<float> getLiveTakeBounds (const LiveTakes::Take& take) const
    {
        const juce::Range<float> track = getTrackRange (take.track);
        return juce::Rectangle<float> (static_cast<float> (kTrackHeaderWidth) + grid.tickToX (liveTakes.getStart()), track.getStart(),
                                       grid.lengthToWidth (liveTakes.getLength()), track.getLength())
            .reduced (0.5f, 1.0f);
    }

    void paintTrackRows (juce::Graphics& g) const
    {
        const juce::Rectangle<int> area = getClipArea();
        for (const Track& track : context.project.getTracks())
        {
            const juce::Range<float> range = getTrackRange (track.getIndex());
            const juce::Rectangle<float> row (static_cast<float> (area.getX()), range.getStart(), static_cast<float> (area.getWidth()),
                                              range.getLength());
            g.setColour (findColour (track.getIndex() % 2 == 0 ? themeCanvasAlt : themeCanvas));
            g.fillRect (row);
            g.setColour (findColour (themeGrid));
            g.fillRect (row.withTop (row.getBottom() - 1.0f));
        }
    }

    void paintTrackHeaders (juce::Graphics& g) const
    {
        const juce::Rectangle<int> area = getContentArea().withTrimmedTop (kRulerHeight).withWidth (kTrackHeaderWidth);
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);
        g.fillAll (findColour (themePanel));
        for (const Track& track : context.project.getTracks())
        {
            const juce::Range<float> range = getTrackRange (track.getIndex());
            const juce::Rectangle<float> row (0.0f, range.getStart(), static_cast<float> (kTrackHeaderWidth), range.getLength());
            g.setColour (findColour (themePanelHeader).withAlpha (track.getIndex() % 2 == 0 ? 0.9f : 0.5f));
            g.fillRect (row.withTrimmedBottom (1.0f));
            const float light = getTrackLight (track.getIndex());
            g.setColour (findColour (themeText).withAlpha (kTrackLight * light));
            g.fillRect (row.withTrimmedBottom (1.0f));
            g.setColour (track.getColourValue());
            g.fillRect (row.withWidth (3.0f).withTrimmedBottom (1.0f));
            if (track.getIndex() == selectedTrack)
            {
                g.setColour (findColour (themeAccent).withAlpha (0.16f));
                g.fillRect (row.withTrimmedBottom (1.0f));
                g.setColour (findColour (themeAccent));
                g.drawRect (row.withTrimmedBottom (1.0f), 1.4f);
            }
            g.setColour (findColour (track.isMuted() ? themeTextDim : themeText));
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (track.getName(), row.reduced (10.0f, 0.0f).withTrimmedRight (14.0f), juce::Justification::centredLeft);

            const juce::Rectangle<float> led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({row.getRight() - 12.0f, row.getCentreY()});
            g.setColour (findColour (track.isMuted() ? themeBackground : themeMeter));
            g.fillEllipse (led);
            g.setColour (findColour (themeOutline));
            g.drawEllipse (led, 1.0f);
        }
    }

    bool isTrackMuted (int index) const
    {
        const std::vector<Track> tracks = context.project.getTracks();
        return std::any_of (tracks.begin(), tracks.end(),
                            [index] (const Track& track) { return track.getIndex() == index && track.isMuted(); });
    }

    static juce::String formatClipGain (const Clip& clip)
    {
        const float gain = clip.getGainDb();
        return !canStretch (clip) || std::abs (gain) < 0.05f
                   ? juce::String()
                   : "  " + juce::String (gain > 0.0f ? "+" : "") + juce::String (gain, 1) + " dB";
    }

    void openClipPattern (const Clip& clip, PanelId panel)
    {
        context.selectPattern (clip.getRefId());
        juce::NullCheckedInvocation::invoke (context.showPanel, panel);
    }

    void paintClip (juce::Graphics& g, const Clip& clip) const
    {
        const juce::Rectangle<float> bounds = getClipBounds (clip).reduced (0.5f, 1.0f);
        if (!bounds.intersects (getClipArea().toFloat()))
            return;

        const Pattern pattern = context.project.findPattern (clip.getRefId());
        const Automation automation = context.project.findAutomation (clip.getRefId());
        const bool isPattern = clip.getKind() == "pattern";
        const AudioFile sound = clip.getKind() == "audio" ? context.project.findAudioFile (clip.getRefId()) : AudioFile();
        const bool silent = clip.isMuted() || isTrackMuted (clip.getTrack());
        const juce::Colour ownColour = isPattern && pattern.isValid() ? pattern.getColourValue() : findColour (themeAccent);
        const juce::Colour colour = silent ? ownColour.withMultipliedSaturation (0.0f) : ownColour;
        const float alpha = silent ? kSilentClipAlpha : 1.0f;

        g.setColour (colour.interpolatedWith (findColour (themeCanvas), 0.68f).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (bounds, 3.0f);
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (bounds.withHeight (kClipHeaderHeight).toNearestInt());
            g.setColour (colour.withMultipliedAlpha (0.85f * alpha));
            g.fillRoundedRectangle (bounds.withHeight (kClipHeaderHeight + 4.0f), 3.0f);
            g.setColour (colour.contrasting (0.9f).withMultipliedAlpha (alpha));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            const bool altered = canStretch (clip) && std::abs (clip.getSpeed() - 1.0) > 0.004;
            const juce::String title =
                getClipTitle (pattern, automation, sound) + (isPattern && pattern.hasSolo() ? "  (" + TRANS ("Solo") + ")" : juce::String()) + (altered ? "  " + formatSpeed (clip.getSpeed()) : "") + formatClipGain (clip);
            const juce::Rectangle<float> menuArea = getClipMenuArea (clip);
            if (!menuArea.isEmpty())
            {
                const juce::Point<float> centre = menuArea.getCentre();
                juce::Path arrow;
                arrow.addTriangle (centre.x - 3.5f, centre.y - 2.0f, centre.x + 3.5f, centre.y - 2.0f, centre.x, centre.y + 2.5f);
                g.fillPath (arrow);
            }
            g.drawText (title, bounds.withHeight (kClipHeaderHeight).withTrimmedLeft (menuArea.getWidth()).reduced (5.0f, 0.0f),
                        juce::Justification::centredLeft);
        }

        const juce::Rectangle<float> body = getClipBody (clip);
        if (isPattern)
        {
            const double speed = clip.getSpeed();
            drawPatternNotes (g, pattern, body, grid.pixelsPerTick / speed, std::llround (static_cast<double> (clip.getOffset()) * speed),
                              colour.brighter (0.35f).withMultipliedAlpha (alpha));
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (body.getSmallestIntegerContainer().getIntersection (getClipArea()));
            paintFades (g, clip, body, colour.brighter (0.6f).withMultipliedAlpha (alpha));
        }
        else if (sound.isValid())
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (body.getSmallestIntegerContainer().getIntersection (getClipArea()));
            const double secondsPerTick =
                60.0 / (context.project.getBpm() * kPpq) * (clip.getStretchMode() == "none" ? 1.0 : clip.getSpeed());
            const double from = static_cast<double> (clip.getOffset()) * secondsPerTick;
            const float zoom = juce::Decibels::decibelsToGain (clip.getGainDb());
            g.setColour (colour.brighter (0.35f).withMultipliedAlpha (alpha));
            waveforms.paint (g, sound.getPath(), body.toNearestInt(), from, from + static_cast<double> (clip.getLength()) * secondsPerTick,
                             zoom);
            paintFades (g, clip, body, colour.brighter (0.6f).withMultipliedAlpha (alpha));
        }
        else if (automation.isValid())
        {
            const bool editing = drag == Drag::Curve && clip == dragged;
            const bool showsPoints = editing || (drag == Drag::None && clip == hovered) || isSelected (clip);
            AutomationCurve::paint (g, automation, getCurveView (clip), colour.withMultipliedAlpha (alpha), showsPoints,
                                    editing ? curve.getDragged() : (clip == hovered ? hoveredPoint : AutomationCurve::Hit()), *this);
        }

        paintHandles (g, clip);

        const bool selected = isSelected (clip);
        g.setColour (selected ? findColour (themeText) : colour.darker (0.5f));
        g.drawRoundedRectangle (bounds, 3.0f, selected ? 1.6f : 1.0f);
    }

    juce::String getClipTitle (const Pattern& pattern, const Automation& automation, const AudioFile& sound) const
    {
        if (pattern.isValid())
            return pattern.getName();
        if (automation.isValid())
            return automation.getName();
        if (!sound.isValid())
            return TRANS ("Audio");

        return waveforms.isMissing (sound.getPath()) ? sound.getName() + "  (" + TRANS ("File not found") + ")" : sound.getName();
    }

    UiContext& context;
    TimeGrid grid;
    LoopBar loopBar{context, PlayMode::Song, grid};
    PanGesture pan{*this, [this] (juce::Point<float> delta)
                   {
                       pauseFollowing();
                       grid.scrollTick = juce::jmax (0.0, grid.scrollTick - static_cast<double> (delta.x) / grid.pixelsPerTick);
                       scrollY -= delta.y;
                       updateScrollBars();
                       repaint();
                   }};
    juce::ScrollBar horizontal;
    juce::ScrollBar vertical;
    Playhead playhead;
    LiveTakes liveTakes{context};
    float scrollY = 0.0f;
    Drag drag = Drag::None;
    EditTool tool = EditTool::Draw;
    std::optional<SliceLine> slice;
    juce::Point<float> sliceAim;
    juce::int64 slipStart = 0;
    juce::int64 paintStart = 0;
    int paintTrack = 0;
    int lastPaintCell = 0;
    bool mutesClips = false;
    std::optional<std::vector<SongNote>> songNotes;
    std::map<int, float> trackLights;
    Clip dragged;
    std::vector<Clip> selection;
    std::optional<juce::int64> pasteTick;
    std::vector<Original> originals;
    EditThrottle edits;
    Original grabbed{};
    juce::Rectangle<float> marquee;
    std::optional<KeyCursor> keyCursor;
    bool clickedInSelection = false;
    bool stretching = false;
    bool stretchesClips = false;
    mutable Waveforms waveforms{[this] { repaint(); }};
    Clip hovered;
    int selectedTrack = -1;
    std::optional<Drag> hoveredHandle;
    AutomationCurve curve{context};
    AutomationCurve::Hit hoveredPoint;
    float lastHandleY = 0.0f;
    float handleGain = 0.0f;
    float lastMuteY = 0.0f;
    bool mutesTracks = false;
    NameEditor trackName;
    PopupBox propertiesBox;
    juce::int64 grabOffset = 0;
    juce::Point<float> dragStart;
    EdgeScroller edgeScroller;
    bool dropWasInside = false;
    juce::String tipText;
    juce::Point<float> tipPosition;
    juce::Rectangle<float> dropArea;
    FollowPause followPause{context};
    DeletionEffect deletions{*this};
};

PlaylistView::PlaylistView (UiContext& c)
    : ModelView (c)
    , picker (std::make_unique<PatternPicker> (c))
    , addPatternButton ("+  " + TRANS ("Pattern"))
    , addSheetButton (Icon::Note, TRANS ("New pattern as sheet music"))
    , stretchArrow (Icon::Expand, TRANS ("Choose how sounds and patterns are stretched"))
    , canvas (std::make_unique<PlaylistCanvas> (c))
    , tools ({EditTool::Draw, EditTool::Paint, EditTool::Select, EditTool::Slice, EditTool::Slip, EditTool::Mute},
             [this] (EditTool tool) { canvas->setTool (tool); })
    , stage (std::make_unique<NoteStage> (c))
{
    setOpaque (true);
    const juce::StringArray snapNames{TRANS ("Bar"), TRANS ("Beat"), "1/16"};
    snapBox.addItemList (snapNames, 1);
    snapBox.setSelectedId (1, juce::dontSendNotification);
    snapBox.setTooltip (TRANS ("Snap to grid"));
    snapBox.setWantsKeyboardFocus (false);
    snapBox.onChange = [this]
    {
        const int id = snapBox.getSelectedId();
        canvas->setSnap (id == 1 ? context.getBarTicks() : (id == 2 ? context.getBeatTicks() : kPpq / 4));
    };

    tempoButton.setButtonText (TRANS ("Tempo"));
    tempoButton.setTooltip (TRANS ("Draws a curve that makes the song slower or faster over time. You hear it when the whole song plays."));
    tempoButton.setWantsKeyboardFocus (false);
    tempoButton.onClick = [this] { showTempo(); };
    stretchButton.setButtonText (TRANS ("Stretch"));
    stretchButton.setTooltip (TRANS ("Dragging the edge of a clip changes its speed instead of cutting it. Holding Shift does the same.") +
                              " (Shift+M)");
    stretchButton.setWantsKeyboardFocus (false);
    stretchButton.onClick = [this] { toggleStretch(); };
    stretchArrow.onClick = [this]
    { stretchBox.show (stretchArrow, stretchArrow.getLocalBounds(), std::make_unique<StretchSettings> (context)); };
    viewButton.setButtonText (TRANS ("Notes"));
    viewButton.setTooltip (TRANS ("Shows every single note of the song on its track, just to watch. Great for videos.") + " (Alt+V)");
    viewButton.setWantsKeyboardFocus (false);
    viewButton.onClick = [this] { setShowingNotes (!isShowingNotes()); };
    meetButton.setButtonText (TRANS ("Notes move to the piano"));
    meetButton.setTooltip (TRANS ("The notes move towards the piano and sound when they reach its keys") + " (Alt+N)");
    meetButton.setWantsKeyboardFocus (false);
    meetButton.onClick = [this] { toggleMeetingPiano(); };
    addChildComponent (meetButton);
    pianoButton.setButtonText (TRANS ("Piano"));
    pianoButton.setTooltip (TRANS ("Shows all notes together beside a piano instead of one row per track") + " (Alt+P)");
    pianoButton.setWantsKeyboardFocus (false);
    pianoButton.onClick = [this] { togglePiano(); };
    addChildComponent (pianoButton);
    addChildComponent (*stage);
    addPatternButton.setWantsKeyboardFocus (false);
    addPatternButton.setTooltip (TRANS ("New pattern for the piano roll"));
    addPatternButton.onClick = [this] { createPattern (context, false); };
    addSheetButton.setWantsKeyboardFocus (false);
    addSheetButton.onClick = [this]
    {
        createPattern (context, true);
        juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll);
    };

    pickerViewport.setViewedComponent (picker.get(), false);
    pickerViewport.setScrollBarsShown (true, false);
    pickerViewport.setWantsKeyboardFocus (false);
    picker->onPress = [this]
    {
        pickerActive = true;
        canvas->deselectTrack();
    };
    picker->isOverTimeline = [this] (juce::Point<int> position) { return canvas->getScreenBounds().contains (position); };
    canvas->onPress = [this] { pickerActive = false; };
    canvas->onSliced = [this]
    {
        if (context.slicesOnce)
        {
            tools.returnToPrevious();
        }
    };
    for (juce::Component* child : std::initializer_list<juce::Component*>{&pickerViewport, &addPatternButton, &addSheetButton, &snapBox,
                                                                           &tempoButton,
                                                                          &stretchButton, &stretchArrow, &tools, &viewButton, canvas.get()})
    {
        addAndMakeVisible (child);
    }
    modelChanged();
}

PlaylistView::~PlaylistView() = default;

void PlaylistView::lightTracks (const TransportState& transport) { canvas->lightTracks (transport); }

float PlaylistView::getTrackLight (int track) const { return canvas->getTrackLight (track); }

juce::Rectangle<int> PlaylistView::getPatternsArea() const
{
    const int rowsHeight = static_cast<int> (getListedPatterns (context.project).size()) * kPickerRowHeight;
    const juce::Rectangle<int> area = pickerViewport.getBounds();
    return area.withHeight (juce::jmin (area.getHeight(), rowsHeight));
}

juce::Rectangle<int> PlaylistView::getPatternArea (const juce::String& patternId) const
{
    const std::vector<Pattern> patterns = getListedPatterns (context.project);
    const std::vector<Pattern>::const_iterator found =
        std::find_if (patterns.begin(), patterns.end(), [&patternId] (const Pattern& pattern) { return pattern.getId() == patternId; });
    if (found == patterns.end())
        return {};

    const int row = static_cast<int> (std::distance (patterns.begin(), found));
    const juce::Rectangle<int> area (0, row * kPickerRowHeight, picker->getWidth(), kPickerRowHeight);
    return getLocalArea (picker.get(), area).getIntersection (pickerViewport.getBounds());
}

juce::Rectangle<int> PlaylistView::getClipArea (int track, juce::Range<juce::int64> ticks) const
{
    return getLocalArea (canvas.get(), canvas->getAreaOf (track, ticks));
}

void PlaylistView::showStart()
{
    tools.choose (EditTool::Draw);
    canvas->showStart();
}

void PlaylistView::renameSelectedPattern()
{
    if (isShowingNotes() || canvas->renameSelectedTrack())
        return;

    const juce::Rectangle<int> row = picker->renameSelected();
    scrollIntoView (pickerViewport, row);
}

void PlaylistView::showAutomation (const juce::String& automationId)
{
    setShowingNotes (false);
    canvas->showAutomation (automationId);
}

void PlaylistView::showTempo()
{
    setShowingNotes (false);
    canvas->showTempo();
}

void PlaylistView::toggleStretch()
{
    const bool stretches = !stretchButton.getToggleState();
    stretchButton.setToggleState (stretches, juce::dontSendNotification);
    canvas->setStretching (stretches);
}

void PlaylistView::setShowingNotes (bool shouldShow)
{
    viewButton.setToggleState (shouldShow, juce::dontSendNotification);
    for (juce::Component* child : std::initializer_list<juce::Component*>{&pickerViewport, &addPatternButton, &addSheetButton, &snapBox,
                                                                           &stretchButton,
                                                                           &stretchArrow, &tools, canvas.get()})
    {
        child->setVisible (!shouldShow);
    }
    pianoButton.setVisible (shouldShow);
    meetButton.setVisible (shouldShow && stage->isShowingPiano());
    stage->setVisible (shouldShow);
    stage->refresh();
    resized();
    repaint();
}

void PlaylistView::togglePiano() { showStage (!stage->isShowingPiano(), false); }

void PlaylistView::toggleMeetingPiano() { showStage (true, !stage->isMeetingPiano()); }

void PlaylistView::showStage (bool showsPiano, bool meetsPiano)
{
    pianoButton.setToggleState (showsPiano, juce::dontSendNotification);
    meetButton.setToggleState (meetsPiano, juce::dontSendNotification);
    stage->setShowingPiano (showsPiano);
    stage->setMeetingPiano (meetsPiano);
    meetButton.setVisible (isShowingNotes() && showsPiano);
    resized();
    repaint();
}

bool PlaylistView::handleToolKey (const juce::KeyPress& key)
{
    if (isAltLetter (key, 'V'))
    {
        setShowingNotes (!isShowingNotes());
        return true;
    }
    if (isShowingNotes() && isAltLetter (key, 'P'))
    {
        togglePiano();
        return true;
    }
    if (isShowingNotes() && isAltLetter (key, 'N'))
    {
        toggleMeetingPiano();
        return true;
    }

    if (!isShowingNotes() && isJoinKey (key))
    {
        canvas->joinSelection();
        return true;
    }

    return !isShowingNotes() && tools.handleShortcut (key);
}

bool PlaylistView::runCommand (EditCommand command)
{
    if (isShowingNotes())
        return false;
    if (command == EditCommand::Delete && pickerActive && isListed (context.getSelectedPattern()) && !canvas->hasSelection())
    {
        picker->askToDelete();
        return true;
    }

    return canvas->runCommand (command);
}

bool PlaylistView::arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods)
{
    const bool isFree = isShowingNotes() || (!pickerKeys && canvas->isFreeForSkipping());
    if (direction.x != 0 && !mods.isAnyModifierKeyDown() && isFree)
    {
        canvas->skip (direction.x);
        return true;
    }
    if (isShowingNotes())
        return true;
    if (pickerActive && direction.y != 0)
    {
        pickerKeys = true;
        repaint();
        return stepPattern (direction.y, mods.isAltDown());
    }
    if (pickerActive && direction.x > 0)
        return enterPressed();

    const bool reachesPicker = !pickerActive && !canvas->arrowPressed (direction, mods);
    if (reachesPicker)
    {
        canvas->hideKeyCursor();
        pickerActive = true;
        pickerKeys = true;
        repaint();
    }
    return true;
}

bool PlaylistView::enterPressed()
{
    if (isShowingNotes())
        return false;

    pickerKeys = false;
    repaint();
    if (std::exchange (pickerActive, false))
    {
        canvas->placeKeyCursor();
        return true;
    }

    return canvas->enterPressed();
}

bool PlaylistView::escapePressed()
{
    if (isShowingNotes())
        return false;
    if (!std::exchange (pickerKeys, false))
        return canvas->escapePressed();

    repaint();
    return true;
}

void PlaylistView::hideKeyCursor()
{
    pickerKeys = false;
    canvas->hideKeyCursor();
    repaint();
}

void PlaylistView::paintOverChildren (juce::Graphics& g)
{
    const std::vector<Pattern> patterns = getListedPatterns (context.project);
    const std::vector<Pattern>::const_iterator selected = std::find (patterns.begin(), patterns.end(), context.getSelectedPattern());
    if (!pickerKeys || isShowingNotes() || selected == patterns.end())
        return;

    const int y = static_cast<int> (selected - patterns.begin()) * kPickerRowHeight;
    const juce::Rectangle<int> row = juce::Rectangle<int> (0, y, picker->getWidth(), kPickerRowHeight).reduced (4, 2);
    g.reduceClipRegion (pickerViewport.getBounds());
    paintKeyCursor (g, getLocalArea (picker.get(), row).toFloat(), *this);
}

bool PlaylistView::showsValue (const juce::ValueTree& tree, const juce::Identifier&) const
{
    return tree.hasType (ids::CLIP) || tree.hasType (ids::POINT);
}

void PlaylistView::valuesChanged()
{
    canvas->refresh();
    stage->refresh();
}

bool PlaylistView::stepPattern (int offset, bool move)
{
    const std::vector<Pattern> patterns = getListedPatterns (context.project);
    const Pattern selected = context.getSelectedPattern();
    for (int i = 0; i < static_cast<int> (patterns.size()); ++i)
    {
        const int target = i + offset;
        if (patterns[static_cast<size_t> (i)] != selected || !juce::isPositiveAndBelow (target, static_cast<int> (patterns.size())))
            continue;
        if (move)
        {
            moveListedPattern (context.project, selected, offset, context.beginEdit (TRANS ("Move pattern")));
        }
        else
        {
            context.selectPattern (patterns[static_cast<size_t> (target)].getId());
        }
        scrollIntoView (pickerViewport, {0, target * kPickerRowHeight, 1, kPickerRowHeight});
        return true;
    }

    return true;
}

void PlaylistView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    g.setColour (findColour (themeTextDim));
    if (isShowingNotes())
    {
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (context.project.getName(), getLocalBounds().withHeight (kToolbarHeight).withTrimmedLeft (12).withRight ((meetButton.isVisible() ? meetButton : pianoButton).getX() - 8),
                    juce::Justification::centredLeft);
        return;
    }

    g.setFont (juce::FontOptions (12.0f));
    const int labelRight = snapBox.getX() - 6;
    if (labelRight - stretchArrow.getRight() >= kSnapLabelWidth - 6)
    {
        g.drawText (TRANS ("Snap"), stretchArrow.getRight(), 0, labelRight - stretchArrow.getRight(), kToolbarHeight,
                    juce::Justification::centredRight);
    }
}

void PlaylistView::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> header = area.removeFromTop (kToolbarHeight);
    stage->setBounds (area);
    juce::Rectangle<int> patternButtons = header.removeFromLeft (kPickerWidth).reduced (4, 6);
    addSheetButton.setBounds (patternButtons.removeFromRight (patternButtons.getHeight()));
    addPatternButton.setBounds (patternButtons.withTrimmedRight (4));
    juce::Rectangle<int> controls = header.reduced (8, 6);
    viewButton.setBounds (controls.removeFromRight (kViewButtonWidth));
    controls.removeFromRight (6);
    juce::Rectangle<int> stageControls = controls;
    pianoButton.setBounds (stageControls.removeFromRight (kPianoButtonWidth));
    stageControls.removeFromRight (6);
    meetButton.setBounds (stageControls.withLeft (juce::jmax (stageControls.getX(), stageControls.getRight() - kMeetButtonWidth)));
    tools.setBounds (controls.removeFromLeft (tools.getIdealWidth()));
    snapBox.setBounds (controls.removeFromRight (66));
    controls.removeFromRight (controls.getWidth() >= kSnapLabelWidth + 95 ? kSnapLabelWidth : 4);
    stretchArrow.setBounds (controls.removeFromRight (20));
    controls.removeFromRight (1);
    stretchButton.setBounds (controls.removeFromRight (74));
    controls.removeFromRight (6);
    tempoButton.setVisible (!isShowingNotes() && controls.getWidth() >= kTempoButtonWidth);
    tempoButton.setBounds (controls.removeFromRight (kTempoButtonWidth));
    pickerViewport.setBounds (area.removeFromLeft (kPickerWidth));
    picker->refresh();
    picker->setSize (pickerViewport.getMaximumVisibleWidth(), picker->getHeight());
    canvas->setBounds (area);
}

void PlaylistView::modelChanged()
{
    snapBox.onChange();
    picker->refresh();
    canvas->refresh();
    stage->refresh();
    repaint();
}
} // namespace syntra
