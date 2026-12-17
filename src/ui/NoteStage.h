#pragma once

#include "ui/Controls.h"
#include "ui/LoopBar.h"
#include "ui/PanGesture.h"
#include "ui/SongNotes.h"
#include "ui/Waveforms.h"

#include <array>

namespace syntra
{
class NoteStage final : public juce::Component
{
public:
    explicit NoteStage (UiContext& context);

    void refresh();
    void setShowingPiano (bool shouldShow);
    bool isShowingPiano() const { return showsPiano; }
    void setMeetingPiano (bool shouldMeet);
    bool isMeetingPiano() const { return meetsPiano; }
    const std::vector<SongNote>& getNotes() const { return notes; }
    juce::Range<int> getKeys() const { return keys; }
    juce::StringArray getDrumNames() const;
    juce::StringArray getTrackNames() const;
    float getTrackLight (int track) const;
    void showTick (double tick);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

private:
    struct KeyLight
    {
        juce::Colour colour;
        float level = 0.0f;
    };

    struct DrumLane
    {
        juce::String channelId;
        juce::String name;
        KeyLight light;
    };

    struct Block
    {
        Clip clip;
        juce::Range<juce::int64> span;
        juce::String name;
        juce::Colour colour;
        juce::String soundPath;
    };

    struct TrackLane
    {
        int track = 0;
        juce::String name;
        juce::Colour colour;
        juce::Range<int> keys;
        juce::StringArray drumIds;
        std::vector<Block> blocks;
        KeyLight light;
    };

    struct NoteRow
    {
        float centre = 0.0f;
        float height = 0.0f;
    };

    struct Pass
    {
        juce::Range<double> range;
        double shift = 0.0;
    };

    void advance();
    bool updateLights (double tick);
    void seek (double tick);
    void scroll (float pixels);
    std::vector<Pass> getPasses() const;
    juce::Rectangle<int> getNoteArea() const;
    juce::Rectangle<int> getRulerArea() const;
    float getKeyHeight() const;
    float getLanesHeight() const;
    float getLaneY (size_t lane) const;
    size_t findLane (const juce::String& channelId) const;
    void updateLanes();
    void updateTracks();
    std::vector<TrackLane>::iterator findTrack (int track);
    void lightTracks (double tick);
    float getTrackHeight() const;
    float getTrackY (size_t index) const;
    float getLargestTrackScroll() const;
    void scrollTracks (float pixels);
    juce::Rectangle<float> getBlockBounds (const Block& block, juce::Rectangle<float> row) const;
    void paintTracks (juce::Graphics& g) const;
    void paintBlock (juce::Graphics& g, const Block& block, juce::Rectangle<float> row) const;
    void paintBlockTitle (juce::Graphics& g, const Block& block, juce::Rectangle<float> row) const;
    void paintTrackNames (juce::Graphics& g) const;
    void paintPiano (juce::Graphics& g) const;
    NoteRow getTrackRow (const TrackLane& lane, const SongNote& note, float key, float y) const;
    NoteRow getPianoRow (const SongNote& note, float key) const;
    KeyLight& getLight (const SongNote& note, double tick);
    float keyToY (float key) const;
    void paintRows (juce::Graphics& g) const;
    using RowFinder = std::function<NoteRow (const SongNote&, float)>;
    void paintNotes (juce::Graphics& g, const Pass& pass, const RowFinder& findRow, std::optional<int> track = std::nullopt) const;
    void paintNote (juce::Graphics& g, const SongNote& note, double shift, bool isSounding, const RowFinder& findRow) const;
    void paintSparks (juce::Graphics& g) const;
    void paintSpark (juce::Graphics& g, const KeyLight& light, float y) const;
    void paintLanes (juce::Graphics& g) const;
    void paintLaneNames (juce::Graphics& g) const;
    void paintRowLight (juce::Graphics& g, const KeyLight& light, juce::Rectangle<float> row) const;

    UiContext& context;
    TimeGrid grid;
    LoopBar loopBar{context, PlayMode::Song, grid};
    std::vector<SongNote> notes;
    juce::Range<int> keys{48, 73};
    bool outdated = true;
    bool showsPiano = false;
    bool meetsPiano = false;
    SmoothTick smoothTick;
    double shownTick = 0.0;
    double tickAtPress = 0.0;
    juce::uint32 followPausedUntil = 0;
    std::array<KeyLight, 128> lights;
    std::vector<DrumLane> lanes;
    std::vector<TrackLane> tracks;
    float trackScroll = 0.0f;
    mutable Waveforms waveforms{[this] { repaint(); }};
    Playhead playhead;
    PanGesture pan{*this, [this] (juce::Point<float> delta) 
                   {
                       scroll (-delta.x);
                       scrollTracks (-delta.y);
                   }};
};
} // namespace syntra
