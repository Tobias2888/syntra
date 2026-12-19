#pragma once

#include "ui/Assets.h"
#include "ui/BeatShow.h"
#include "ui/Controls.h"
#include "ui/EdgeScroller.h"
#include "ui/Icons.h"
#include "ui/KeyboardCursor.h"
#include "ui/LoopBar.h"
#include "ui/PanGesture.h"
#include "ui/ToggleSweep.h"

#include <set>

namespace syntra
{
class ChannelRow;
class DeletionEffect;

class ChannelRack final : public ModelView,
                          public juce::DragAndDropTarget,
                          public juce::FileDragAndDropTarget,
                          public juce::TooltipClient,
                          private juce::ScrollBar::Listener,
                          private juce::Timer
{
public:
    static constexpr float kStepWidth = 18.0f;

    explicit ChannelRack (UiContext& context);
    ~ChannelRack() override;

    void renameSelectedChannel();
    float getStepWidth() const { return stepWidth; }
    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool runCommand (EditCommand command) override;
    bool enterPressed() override;
    bool escapePressed() override;
    void hideKeyCursor() override;

    void startBeatShow();
    void finishBeatShow();
    void updateBeatShow();
    bool isShowingBeats() const { return beatShow != nullptr; }
    juce::Rectangle<int> getStepsArea() const;
    void scrollWhilePulling();
    void scrollTimelineAtEdge (const juce::MouseEvent& event);
    juce::Rectangle<int> getControlsArea() const;
    juce::Rectangle<int> getLightArea (int row) const;

    juce::String getTooltip() override;
    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    bool isInterestedInDragSource (const SourceDetails& details) override;
    void itemDragMove (const SourceDetails& details) override;
    void itemDragExit (const SourceDetails& details) override;
    void itemDropped (const SourceDetails& details) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragMove (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    enum class TimelineDrag
    {
        None,
        Seek,
        Loop
    };

    class LengthHandle;

    struct Drop
    {
        int index;
        bool replace;
    };

    struct Keys
    {
        int column = -1;
        bool visible = false;
        bool adjusting = false;
        bool onAddButton = false;
        std::optional<std::pair<int, int>> anchor;
    };

    struct Reorder
    {
        juce::Image image;
        int y;
    };

    struct Cells
    {
        int row;
        int step;
        int numRows;
        int numSteps;

        bool operator== (const Cells& other) const
        {
            return row == other.row && step == other.step && numRows == other.numRows && numSteps == other.numSteps;
        }
    };

    using Cell = std::pair<int, int>;

    struct Pull
    {
        float x;
        bool free;
        float startX;
    };

    juce::Rectangle<int> getPatternNameArea() const;
    std::optional<BeatShow::Beat> readBeat() const;
    void endBeatShow();
    void showBeats();
    void restoreBeat();
    void playBeatChange (const BeatShow::Change& change);
    double getPlayedSteps();
    void dropAsset (const Asset& asset, Drop target, juce::UndoManager* undo);
    void modelChanged() override;
    void valuesChanged() override;
    void automationMoved() override;
    bool showsValue (const juce::ValueTree& tree, const juce::Identifier& property) const override;
    void scrollBarMoved (juce::ScrollBar* bar, double start) override;
    void timerCallback() override;
    void showAddMenu();
    void addSongChannels (juce::PopupMenu& menu, const std::function<void (const Asset&)>& choose) const;
    void rebuildRows (const std::vector<Channel>& channels);
    void setStepScroll (float newScroll);
    void scrollSteps (float pixels);
    void stretchSteps (float factor, float anchorX);
    void pullLength();
    float getVisibleStepWidth() const;
    juce::String getLengthText() const;
    juce::Rectangle<int> getLengthArea() const;
    juce::Rectangle<int> getSwingLabelArea() const;
    int getRepeatSteps (const Cells& area) const;
    Drop findDrop (const SourceDetails& details) const;
    int getInsertionIndex (int y) const;
    void reorderChannel (ChannelRow& row, const juce::MouseEvent& event, bool finished);
    bool carryChannel (ChannelRow& row, const juce::MouseEvent& event);
    void stepChannel (int offset, bool move);
    void paintTimeline (juce::Graphics& g) const;
    juce::Rectangle<int> getRulerArea() const;
    float getContentWidth() const;
    std::optional<float> getPlayheadPosition() const;
    void selectCells (const juce::MouseEvent& event, bool started);
    void setSelection (std::set<Cell> cells);
    void paintSelection (juce::Graphics& g) const;
    static std::set<Cell> getCellsIn (const Cells& area);
    Cells getSelectedArea() const;
    bool isSparse() const;
    void showCells (const Cells& cells);
    int getSelectedRow() const;
    void pasteAt (int row, int step, const juce::ValueTree& block, const juce::String& editName);
    void clearSelection (const juce::String& editName);
    juce::ValueTree copyCells (const Cells& area, const std::set<Cell>& cells) const;
    juce::StringArray getChannelIds (int firstRow, int numRows) const;
    ChannelRow* getSelectedChannelRow() const;
    void moveKeyCursor (juce::Point<int> direction, const juce::ModifierKeys& mods);
    void paintKeys (juce::Graphics& g);
    juce::Rectangle<float> getCellBounds (const Cells& cells) const;

    struct SavedNotes
    {
        NoteList list;
        std::vector<Note> notes;
    };

    std::unique_ptr<BeatShow> beatShow;
    std::vector<SavedNotes> savedBeat;
    double beatShowStart = 0.0;
    double playedSteps = 0.0;
    juce::Viewport viewport;
    juce::Component rowContainer;
    std::vector<std::unique_ptr<ChannelRow>> rows;
    juce::TextButton addButton;
    Knob swingKnob;
    NameEditor patternName;
    juce::ScrollBar stepScrollBar;
    std::unique_ptr<LengthHandle> lengthHandle;
    std::unique_ptr<DeletionEffect> deletions;
    juce::String shownPattern;
    TimeGrid grid;
    LoopBar loopBar{context, PlayMode::Pattern, grid};
    TimelineDrag timelineDrag = TimelineDrag::None;
    EdgeScroller timelineScroller;
    juce::String timelineTip;
    juce::Point<float> timelineTipPosition;
    Playhead playhead{[this] { return getPlayheadPosition(); }, false};
    float stepScroll = 0.0f;
    float pullStart = 0.0f;
    float stepWidth = kStepWidth;
    float scrollRemainder = 0.0f;
    FollowPause followPause{context};
    std::optional<Drop> drop;
    std::optional<Pull> pull;
    std::optional<Reorder> reorder;
    bool carrying = false;
    std::set<Cell> selection;
    std::set<Cell> selectionBeforeDrag;
    std::set<Cell> lastSelection;
    std::optional<Cells> lastBlock;
    juce::Point<int> selectionAnchor;
    Keys keys;
    std::unique_ptr<PanGesture> pan;
    ToggleSweep sweep{rowContainer, ToggleSweep::Direction::Vertical};
};
} // namespace syntra
