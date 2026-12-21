#pragma once

#include "notation/SheetEdit.h"
#include "notation/SheetGeometry.h"
#include "notation/SheetMusic.h"
#include "ui/Controls.h"
#include "ui/PanGesture.h"

#include <set>

namespace syntra
{
struct SheetTools
{
    juce::int64 value = kPpq;
    bool isDotted = false;
    bool isTriplet = false;
    std::optional<int> accidental;
    int voice = 0;

    juce::int64 getLength() const;
    bool canBeDotted() const { return !isTriplet && value >= kPpq / 4; }
    bool canBeTriplet() const { return value >= kPpq / 4 && value <= kPpq * 2; }
    void adopt (juce::int64 length);
};

class SheetCanvas final : public juce::Component, private juce::ScrollBar::Listener, private juce::Timer, private UiContext::NoteListener
{
public:
    explicit SheetCanvas (UiContext& context);
    ~SheetCanvas() override;

    std::function<void()> onStateChanged;

    void refresh();
    const SheetTools& getTools() const { return tools; }
    bool isWriting() const { return cursor.has_value(); }
    bool hasSelection() const { return !selection.empty(); }
    bool showsAccidental (int alter) const;
    const std::vector<Note>& getSelection() const { return selection; }
    const SheetGeometry& getGeometry() const { return geometry; }
    const WrittenScore& getScore() const { return written; }
    std::optional<juce::int64> getCursorTick() const { return cursor.has_value() ? std::optional (cursor->tick) : std::nullopt; }
    juce::Point<float> toScreen (const SheetPlace& place) const;
    juce::Path getSymbol (char32_t character) { return renderer.getSymbol (character); }

    void startWriting();
    void stopWriting();
    void chooseValue (juce::int64 value);
    void toggleDot();
    void toggleTriplet();
    void chooseAccidental (int alter);
    void chooseVoice (int voice);
    void writeRest();
    void writeKey (int key, bool joinsChord);
    void tie();
    void addMeasure();
    void removeMeasure();
    void setKeySignature (int fifths);
    void setClef (const juce::String& clef);
    juce::String getClef() const;
    void zoom (float factor);
    void fitWidth();

    bool runCommand (EditCommand command);
    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods);
    bool escapePressed();
    void noteChanged (const juce::String& channelId, int key, bool isDown) override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

private:
    struct Cursor
    {
        juce::String channelId;
        int staff = 0;
        juce::int64 tick = 0;
    };

    struct RestChoice
    {
        juce::String channelId;
        int staff = 0;
        int voice = 0;
        juce::int64 start = 0;
        juce::int64 ticks = 0;
    };

    struct Page
    {
        SheetPage sheet;
        std::vector<juce::Rectangle<float>> bounds;
    };

    class PlayLine final : public juce::Component
    {
    public:
        PlayLine() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override { g.fillAll (findColour (themeAccent).withAlpha (0.35f)); }
    };

    enum class Drag
    {
        None,
        Pitch,
        Pan,
        Marquee
    };

    void draw();
    int findPart (const juce::String& channelId) const;
    const WrittenPart* getPart (const juce::String& channelId) const;
    std::optional<SheetLane> createLane (const juce::String& channelId, int staff, int voice, juce::UndoManager* undo) const;
    juce::String getChannelId (const Note& note) const;
    bool isGrand (const juce::String& channelId) const;
    int getStoredKey (const juce::String& channelId, int key) const;
    juce::int64 getMeasure() const { return written.score.meter.getMeasure(); }
    std::vector<Note> getSelectedInOnePart() const;

    void writeAt (const juce::String& channelId, int staff, SheetInput input, bool addsToChord);
    void writeAtSpot (const SheetSpot& spot);
    std::optional<SheetInput> getInput (const SheetSpot& spot) const;
    void applyLength();
    void deleteSelection (const juce::String& name);
    void paste (const juce::ValueTree& block, juce::int64 start, const juce::String& name);
    std::optional<juce::int64> getEditTick() const;

    void select (std::vector<Note> notes);
    void selectSymbol (size_t symbol, const juce::ModifierKeys& mods);
    void selectSymbols (const std::vector<size_t>& found);
    void selectThrough (const Note& note);
    void updateSelectedSymbols();
    std::optional<size_t> getFocusedSymbol() const;
    bool stepSelection (int direction, bool extends);
    bool moveCursor (int direction);
    bool movePitch (int direction, const juce::ModifierKeys& mods);
    void moveTo (juce::int64 tick);
    void showMenu (const juce::MouseEvent& event);

    void preview (const juce::String& channelId, int key);
    void stopPreview();
    void changed();

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar* bar, double start) override;
    void showPlayback();
    void updateScrollBars();
    void scrollTo (int page, juce::Rectangle<float> area);
    void scrollBy (juce::Point<float> delta);
    juce::Rectangle<float> getPageArea (int page) const;
    juce::Rectangle<int> getViewArea() const;
    juce::Point<float> getContentSize() const;
    std::optional<SheetPlace> toPlace (juce::Point<float> position) const;
    void setZoom (float newScale, juce::Point<float> anchor);

    juce::Colour getColour (int page, int element) const;
    void paintPage (juce::Graphics& g, int page) const;
    void paintCursor (juce::Graphics& g) const;
    void paintGhost (juce::Graphics& g) const;

    UiContext& context;
    SheetRenderer renderer;
    WrittenScore written;
    SheetGeometry geometry;
    std::vector<Page> pages;
    juce::String error;
    juce::String shownPattern;
    juce::String shownXml;
    juce::Path ghostHead;

    SheetTools tools;
    std::optional<Cursor> cursor;
    std::vector<Note> selection;
    std::optional<RestChoice> rest;
    std::set<size_t> selectedSymbols;
    std::optional<SheetSpot> ghost;
    std::set<int> heldKeys;
    std::optional<juce::int64> chordStart;

    float scale = 1.0f;
    bool fitsWidth = true;
    juce::Point<float> scroll;
    juce::ScrollBar horizontal{false};
    juce::ScrollBar vertical{true};
    PlayLine playLine;
    std::optional<int> followedMeasure;
    Drag drag = Drag::None;
    juce::Point<float> dragStart;
    juce::Rectangle<float> marquee;
    int draggedSteps = 0;
    bool isEditing = false;
    juce::String previewChannel;
    int previewKey = -1;
    juce::uint32 previewUntil = 0;
    bool isPreviewing = false;
    FollowPause followPause{context};
    PanGesture pan{*this, [this] (juce::Point<float> delta) { scrollBy (-delta); }};
};
} // namespace syntra
