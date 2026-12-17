#include "ui/NoteStage.h"

#include "ui/PianoKeys.h"

namespace syntra
{
namespace
{
    constexpr int kRulerHeight = 22;
    constexpr int kKeyboardWidth = 84;
    constexpr int kFewestKeys = 25;
    constexpr int kKeyMargin = 2;
    constexpr int kMostPasses = 64;
    constexpr float kLightFade = 0.82f;
    constexpr float kDarkest = 0.02f;
    constexpr float kSparkWidth = 46.0f;
    constexpr double kReleaseGap = 40.0;
    constexpr float kLaneHeight = 18.0f;
    constexpr float kMostLaneShare = 0.4f;
    constexpr float kSmallestTrack = 46.0f;
    constexpr float kBlockTitle = 14.0f;
    constexpr float kTrackPadding = 4.0f;
    constexpr int kFewestTrackKeys = 12;
    constexpr float kThickestNote = 12.0f;

    juce::Range<int> widenKeys (juce::Range<int> keys, int fewest)
    {
        const int missing = juce::jmax (0, fewest - keys.getLength());
        const int lowest = juce::jlimit (0, PianoKeys::kNumKeys - fewest, keys.getStart() - missing / 2);
        return {lowest, juce::jlimit (lowest + fewest, PianoKeys::kNumKeys, keys.getEnd() + missing - missing / 2)};
    }

    juce::Range<int> findPlayedKeys (const std::vector<SongNote>& notes, std::optional<int> track = std::nullopt)
    {
        int lowest = 127;
        int highest = 0;
        for (const SongNote& note : notes)
        {
            if (note.isDrum || (track.has_value() && note.track != *track))
                continue;

            for (const PitchPoint& point : note.note.points)
            {
                lowest = juce::jmin (lowest, static_cast<int> (std::floor (point.key)));
                highest = juce::jmax (highest, static_cast<int> (std::ceil (point.key)));
            }
        }

        return lowest > highest ? juce::Range<int>() : juce::Range<int> (lowest, highest + 1);
    }

    juce::Range<int> findKeys (const std::vector<SongNote>& notes)
    {
        const juce::Range<int> played = findPlayedKeys (notes);
        if (played.isEmpty())
            return {48, 48 + kFewestKeys};

        return widenKeys ({played.getStart() - kKeyMargin, played.getEnd() + kKeyMargin}, kFewestKeys);
    }
} // namespace

NoteStage::NoteStage (UiContext& c)
    : context (c)
    , playhead (
          [this]
          {
              advance();
              const float x = static_cast<float> (kKeyboardWidth) + static_cast<float> ((shownTick - grid.scrollTick) * grid.pixelsPerTick);
              const bool isVisible = !meetsPiano && x >= static_cast<float> (kKeyboardWidth) && x <= static_cast<float> (getWidth());
              return isVisible ? std::optional<float> (x) : std::nullopt;
          })
{
    setOpaque (true);
    grid.pixelsPerTick = 0.05;
    addChildComponent (playhead);
}

void NoteStage::refresh()
{
    outdated = true;
    grid.beatTicks = context.getBeatTicks();
    grid.barTicks = context.getBarTicks();
    grid.snapTicks = grid.beatTicks;
    if (!isVisible())
        return;

    outdated = false;
    notes = collectSongNotes (context.project);
    keys = findKeys (notes);
    updateLanes();
    updateTracks();
    updateLights (shownTick);
    repaint();
}

void NoteStage::setShowingPiano (bool shouldShow)
{
    showsPiano = shouldShow;
    setMeetingPiano (meetsPiano && shouldShow);
}

void NoteStage::setMeetingPiano (bool shouldMeet)
{
    showsPiano = showsPiano || shouldMeet;
    meetsPiano = shouldMeet;
    followPausedUntil = 0;
    showTick (shownTick);
}

void NoteStage::advance()
{
    if (!isShowing())
        return;

    const TransportState transport = context.engine.getTransportState();
    const double tick = transport.mode == PlayMode::Song ? smoothTick.update (transport) : shownTick;
    const bool moved = std::abs (tick - shownTick) * grid.pixelsPerTick > 0.01;
    if (outdated)
    {
        refresh();
    }
    if (moved)
    {
        showTick (tick);
        return;
    }
    if (updateLights (tick))
    {
        repaint();
    }
}

void NoteStage::showTick (double tick)
{
    shownTick = tick;
    updateLights (tick);
    if (meetsPiano)
    {
        grid.scrollTick = tick;
        repaint();
        return;
    }

    const float width = static_cast<float> (getNoteArea().getWidth());
    if (context.engine.getTransportState().playing && juce::Time::getMillisecondCounter() >= followPausedUntil)
    {
        const double end = notes.empty() ? 0.0 : static_cast<double> (notes.back().note.span.end + grid.barTicks);
        grid.follow (context.notesFollowMode.value_or (context.followMode), tick, width, end);
    }
    repaint();
}

bool NoteStage::updateLights (double tick)
{
    const TransportState transport = context.engine.getTransportState();
    const bool isPlaying = transport.playing && transport.mode == PlayMode::Song;
    bool changed = false;
    const auto fade = [&changed] (KeyLight& light)
    {
        changed = changed || light.level > 0.0f;
        light.level = light.level * kLightFade < kDarkest ? 0.0f : light.level * kLightFade;
    };
    std::for_each (lights.begin(), lights.end(), fade);
    for (DrumLane& lane : lanes)
    {
        fade (lane.light);
    }
    for (TrackLane& lane : tracks)
    {
        fade (lane.light);
    }
    if (!isPlaying)
        return changed;

    lightTracks (tick);
    for (const SongNote& note : notes)
    {
        const double start = static_cast<double> (note.note.span.start);
        const double end = static_cast<double> (note.note.span.end);
        if (start > tick)
            break;
        if (tick >= end - juce::jmin (kReleaseGap, (end - start) * 0.25))
            continue;

        getLight (note, tick) = {note.colour, 1.0f};
        const std::vector<TrackLane>::iterator lane = findTrack (note.track);
        if (lane != tracks.end())
        {
            lane->light.level = 1.0f;
        }
        changed = true;
    }
    return changed;
}

NoteStage::KeyLight& NoteStage::getLight (const SongNote& note, double tick)
{
    if (note.isDrum)
        return lanes[findLane (note.channelId)].light;

    const int key = juce::jlimit (0, PianoKeys::kNumKeys - 1, juce::roundToInt (note.note.getKeyAt (tick)));
    return lights[static_cast<size_t> (key)];
}

void NoteStage::updateLanes()
{
    lanes.clear();
    for (const Channel& channel : context.project.getChannels())
    {
        const bool isPlayed = std::any_of (notes.begin(), notes.end(), [&channel] (const SongNote& note)
                                           { return note.isDrum && note.channelId == channel.getId(); });
        if (isPlayed)
        {
            lanes.push_back ({channel.getId(), channel.getName(), {}});
        }
    }
}

void NoteStage::updateTracks()
{
    tracks.clear();
    for (const Track& track : context.project.getTracks())
    {
        if (!track.isMuted())
        {
            tracks.push_back ({track.getIndex(), track.getName(), track.getColourValue(), {}, {}, {}, {}});
        }
    }
    for (const Clip& clip : context.project.getClips())
    {
        const std::vector<TrackLane>::iterator lane = findTrack (clip.getTrack());
        const Pattern pattern = clip.getKind() == "pattern" ? context.project.findPattern (clip.getRefId()) : Pattern();
        const AudioFile sound = clip.getKind() == "audio" ? context.project.findAudioFile (clip.getRefId()) : AudioFile();
        if (lane == tracks.end() || clip.isMuted() || (!pattern.isValid() && !sound.isValid()))
            continue;

        const juce::Range<juce::int64> span = juce::Range<juce::int64>::withStartAndLength (clip.getStart(), clip.getLength());
        if (pattern.isValid())
        {
            lane->blocks.push_back ({clip, span, pattern.getName(), pattern.getColourValue(), {}});
        }
        else
        {
            lane->blocks.push_back ({clip, span, sound.getName(), findColour (themeAccent), sound.getPath()});
        }
    }
    std::erase_if (tracks, [] (const TrackLane& lane) { return lane.blocks.empty(); });

    for (TrackLane& lane : tracks)
    {
        const juce::Range<int> played = findPlayedKeys (notes, lane.track);
        for (const DrumLane& drum : lanes)
        {
            const bool isPlayed = std::any_of (notes.begin(), notes.end(), [&lane, &drum] (const SongNote& note)
                                               { return note.track == lane.track && note.channelId == drum.channelId; });
            if (isPlayed)
            {
                lane.drumIds.add (drum.channelId);
            }
        }
        lane.keys = played.isEmpty() ? played : widenKeys (played, kFewestTrackKeys);
    }
    scrollTracks (0.0f);
}

std::vector<NoteStage::TrackLane>::iterator NoteStage::findTrack (int track)
{
    return std::find_if (tracks.begin(), tracks.end(), [track] (const TrackLane& lane) { return lane.track == track; });
}

void NoteStage::lightTracks (double tick)
{
    for (TrackLane& lane : tracks)
    {
        for (const Block& block : lane.blocks)
        {
            if (!block.span.contains (static_cast<juce::int64> (tick)))
                continue;

            lane.light.colour = block.colour;
            lane.light.level = block.soundPath.isNotEmpty() ? 1.0f : lane.light.level;
        }
    }
}

juce::StringArray NoteStage::getTrackNames() const
{
    juce::StringArray names;
    for (const TrackLane& lane : tracks)
    {
        names.add (lane.name);
    }

    return names;
}

float NoteStage::getTrackLight (int track) const
{
    const std::vector<TrackLane>::const_iterator lane =
        std::find_if (tracks.begin(), tracks.end(), [track] (const TrackLane& candidate) { return candidate.track == track; });
    return lane == tracks.end() ? 0.0f : lane->light.level;
}

float NoteStage::getTrackHeight() const
{
    const float count = static_cast<float> (juce::jmax (static_cast<size_t> (1), tracks.size()));
    return juce::jmax (kSmallestTrack, static_cast<float> (getNoteArea().getHeight()) / count);
}

float NoteStage::getTrackY (size_t index) const
{
    return static_cast<float> (kRulerHeight) - trackScroll + static_cast<float> (index) * getTrackHeight();
}

float NoteStage::getLargestTrackScroll() const
{
    return juce::jmax (0.0f, getTrackHeight() * static_cast<float> (tracks.size()) - static_cast<float> (getNoteArea().getHeight()));
}

void NoteStage::scrollTracks (float pixels)
{
    trackScroll = juce::jlimit (0.0f, getLargestTrackScroll(), trackScroll + pixels);
    repaint();
}

juce::StringArray NoteStage::getDrumNames() const
{
    juce::StringArray names;
    for (const DrumLane& lane : lanes)
    {
        names.add (lane.name);
    }

    return names;
}

size_t NoteStage::findLane (const juce::String& channelId) const
{
    const std::vector<DrumLane>::const_iterator lane =
        std::find_if (lanes.begin(), lanes.end(), [&channelId] (const DrumLane& candidate) { return candidate.channelId == channelId; });
    return static_cast<size_t> (lane - lanes.begin());
}

float NoteStage::getLanesHeight() const
{
    return juce::jmin (kLaneHeight * static_cast<float> (lanes.size()), static_cast<float> (getNoteArea().getHeight()) * kMostLaneShare);
}

float NoteStage::getLaneY (size_t lane) const
{
    const float height = getLanesHeight() / static_cast<float> (juce::jmax (static_cast<size_t> (1), lanes.size()));
    return static_cast<float> (getHeight()) - getLanesHeight() + static_cast<float> (lane) * height;
}

juce::Rectangle<int> NoteStage::getNoteArea() const
{
    return getLocalBounds().withTrimmedLeft (kKeyboardWidth).withTrimmedTop (kRulerHeight);
}

juce::Rectangle<int> NoteStage::getRulerArea() const
{
    return getLocalBounds().withTrimmedLeft (kKeyboardWidth).withHeight (kRulerHeight);
}

float NoteStage::getKeyHeight() const { return (static_cast<float> (getNoteArea().getHeight()) - getLanesHeight()) / static_cast<float> (keys.getLength()); }

float NoteStage::keyToY (float key) const
{
    return static_cast<float> (kRulerHeight) + (static_cast<float> (keys.getEnd() - 1) - key) * getKeyHeight();
}

std::vector<NoteStage::Pass> NoteStage::getPasses() const
{
    const double visibleEnd = grid.scrollTick + static_cast<double> (getNoteArea().getWidth()) / grid.pixelsPerTick;
    const TransportState transport = context.engine.getTransportState();
    const juce::Range<juce::int64> playing = context.getPlayingRange (PlayMode::Song);
    const juce::Range<double> loop (static_cast<double> (playing.getStart()), static_cast<double> (playing.getEnd()));
    const bool isLooping = meetsPiano && transport.playing && transport.mode == PlayMode::Song && !loop.isEmpty() && shownTick < loop.getEnd();
    if (!isLooping)
        return {{{0.0, visibleEnd}, 0.0}};

    std::vector<Pass> passes{{{0.0, loop.getEnd()}, 0.0}};
    while (passes.back().range.getEnd() + passes.back().shift < visibleEnd && static_cast<int> (passes.size()) < kMostPasses)
    {
        passes.push_back ({loop, passes.back().shift + loop.getLength()});
    }
    return passes;
}

void NoteStage::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themeCanvas));
    const juce::Rectangle<int> area = getNoteArea();
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);
        if (showsPiano)
        {
            paintRows (g);
            paintLanes (g);
            grid.drawLines (g, area, *this);
            for (const Pass& pass : getPasses())
            {
                paintNotes (g, pass, [this] (const SongNote& note, float key) { return getPianoRow (note, key); });
            }
        }
        else
        {
            paintTracks (g);
        }
        paintSparks (g);
    }
    if (showsPiano ? notes.empty() : tracks.empty())
    {
        drawEmptyHint (g, area, TRANS ("Place patterns in the playlist and all their notes show up here"), findColour (themeTextDim));
    }

    grid.drawRuler (g, getRulerArea(), *this);
    loopBar.paint (g, getRulerArea(), area, *this);
    if (showsPiano)
    {
        paintPiano (g);
    }
    else
    {
        paintTrackNames (g);
    }
    g.setColour (findColour (meetsPiano ? themeAccent : themeOutline));
    g.fillRect (kKeyboardWidth - 1, kRulerHeight, meetsPiano ? 2 : 1, area.getHeight());
    g.setColour (findColour (themePanelHeader));
    g.fillRect (0, 0, kKeyboardWidth, kRulerHeight);
}

void NoteStage::paintPiano (juce::Graphics& g) const
{
    PianoKeys piano;
    piano.area = getLocalBounds().withTrimmedTop (kRulerHeight).withWidth (kKeyboardWidth).toFloat().withTrimmedBottom (getLanesHeight());
    piano.keyHeight = getKeyHeight();
    piano.keyToY = [this] (int key) { return keyToY (static_cast<float> (key)); };
    piano.getPressedColour = [this] (int key)
    {
        const KeyLight& light = lights[static_cast<size_t> (key)];
        const juce::Colour off (PianoKeys::isBlack (key) ? 0xff23282d : 0xffd9dee2);
        return light.level > 0.0f ? std::optional<juce::Colour> (off.interpolatedWith (light.colour.brighter (0.15f), light.level))
                                  : std::nullopt;
    };
    piano.paint (g, keys);
    paintLaneNames (g);
}

juce::Rectangle<float> NoteStage::getBlockBounds (const Block& block, juce::Rectangle<float> row) const
{
    const float left = static_cast<float> (kKeyboardWidth);
    return row.withLeft (left + grid.tickToX (block.span.getStart())).withRight (left + grid.tickToX (block.span.getEnd()));
}

void NoteStage::paintTracks (juce::Graphics& g) const
{
    const juce::Rectangle<float> area = getNoteArea().toFloat();
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const juce::Rectangle<float> row = area.withY (getTrackY (i)).withHeight (getTrackHeight());
        g.setColour (findColour (i % 2 == 0 ? themeCanvasAlt : themeCanvas));
        g.fillRect (row);
        for (const Block& block : tracks[i].blocks)
        {
            paintBlock (g, block, row);
        }
    }
    grid.drawLines (g, getNoteArea(), *this);
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const juce::Rectangle<float> row = area.withY (getTrackY (i)).withHeight (getTrackHeight());
        g.setColour (findColour (themeOutline));
        g.fillRect (row.withTop (row.getBottom() - 1.0f));
        for (const Block& block : tracks[i].blocks)
        {
            paintBlockTitle (g, block, row);
        }
    }

    const double visibleEnd = grid.scrollTick + static_cast<double> (area.getWidth()) / grid.pixelsPerTick;
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area.withY (getTrackY (i)).withHeight (getTrackHeight()).getSmallestIntegerContainer());
        const TrackLane& lane = tracks[i];
        const float y = getTrackY (i);
        paintNotes (g, {{0.0, visibleEnd}, 0.0}, [this, &lane, y] (const SongNote& note, float key) { return getTrackRow (lane, note, key, y); },
                    lane.track);
    }
}

void NoteStage::paintBlock (juce::Graphics& g, const Block& block, juce::Rectangle<float> row) const
{
    const juce::Rectangle<float> bounds = getBlockBounds (block, row).withTrimmedRight (1.0f);
    if (!bounds.intersects (row))
        return;

    g.setColour (findColour (themeBackground).interpolatedWith (block.colour, 0.1f));
    g.fillRect (bounds);
    if (block.soundPath.isEmpty())
        return;

    const double speed = block.clip.getStretchMode() == "none" ? 1.0 : block.clip.getSpeed();
    const double secondsPerTick = 60.0 / (context.project.getBpm() * static_cast<double> (kPpq)) * speed;
    const double from = static_cast<double> (block.clip.getOffset()) * secondsPerTick;
    const double length = static_cast<double> (block.clip.getLength()) * secondsPerTick;
    const juce::Rectangle<int> body = bounds.withTrimmedTop (kBlockTitle).reduced (0.0f, kTrackPadding).toNearestInt();
    g.setColour (block.colour.brighter (0.35f));
    waveforms.paint (g, block.soundPath, body, from, from + length, juce::Decibels::decibelsToGain (block.clip.getGainDb()));
}

void NoteStage::paintBlockTitle (juce::Graphics& g, const Block& block, juce::Rectangle<float> row) const
{
    const juce::Rectangle<float> bounds = getBlockBounds (block, row).withTrimmedRight (1.0f).withHeight (kBlockTitle);
    if (!bounds.intersects (row))
        return;

    g.setColour (block.colour);
    g.fillRect (bounds);
    g.setColour (block.colour.contrasting (0.9f));
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (block.name, bounds.getIntersection (row).reduced (5.0f, 0.0f), juce::Justification::centredLeft);
}

void NoteStage::paintTrackNames (juce::Graphics& g) const
{
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (0, kRulerHeight, kKeyboardWidth, getHeight() - kRulerHeight);
    g.fillAll (findColour (themePanel));
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const TrackLane& lane = tracks[i];
        const juce::Rectangle<float> box (0.0f, getTrackY (i), static_cast<float> (kKeyboardWidth) - 1.0f, getTrackHeight() - 1.0f);
        const juce::Colour lit = lane.light.colour.brighter (0.15f);
        g.setColour (findColour (themePanelHeader).interpolatedWith (lit, lane.light.level));
        g.fillRect (box);
        g.setColour (lane.light.level > 0.5f ? lit.contrasting (0.9f) : findColour (themeText));
        g.setFont (juce::FontOptions (12.0f));
        g.drawFittedText (lane.name, box.reduced (7.0f, 2.0f).toNearestInt(), juce::Justification::centredLeft, 2, 1.0f);
    }
}

NoteStage::NoteRow NoteStage::getTrackRow (const TrackLane& lane, const SongNote& note, float key, float y) const
{
    const float numRows = static_cast<float> (juce::jmax (1, lane.keys.getLength() + lane.drumIds.size()));
    const float height = (getTrackHeight() - kBlockTitle - kTrackPadding * 2.0f) / numRows;
    const float row = note.isDrum ? static_cast<float> (lane.keys.getLength() + lane.drumIds.indexOf (note.channelId))
                                  : static_cast<float> (lane.keys.getEnd() - 1) - key;
    return {y + kBlockTitle + kTrackPadding + (row + 0.5f) * height, juce::jmin (kThickestNote, height)};
}

NoteStage::NoteRow NoteStage::getPianoRow (const SongNote& note, float key) const
{
    if (!note.isDrum)
        return {keyToY (key) + getKeyHeight() * 0.5f, getKeyHeight()};

    const size_t lane = findLane (note.channelId);
    const float height = getLaneY (lane + 1) - getLaneY (lane);
    return {getLaneY (lane) + height * 0.5f, height - 3.5f};
}

void NoteStage::paintRows (juce::Graphics& g) const
{
    const juce::Rectangle<float> area = getNoteArea().toFloat();
    for (int key = keys.getStart(); key < keys.getEnd(); ++key)
    {
        const juce::Rectangle<float> row (area.getX(), keyToY (static_cast<float> (key)), area.getWidth(), getKeyHeight());
        const KeyLight& light = lights[static_cast<size_t> (key)];
        g.setColour (findColour (PianoKeys::isBlack (key) ? themeCanvas : themeCanvasAlt));
        g.fillRect (row);
        paintRowLight (g, light, row);
        if (key % 12 == 0)
        {
            g.setColour (findColour (themeGridStrong).withAlpha (0.7f));
            g.fillRect (row.withTop (row.getBottom() - 1.0f));
        }
    }
}

void NoteStage::paintRowLight (juce::Graphics& g, const KeyLight& light, juce::Rectangle<float> row) const
{
    if (light.level <= 0.0f)
        return;

    g.setGradientFill (juce::ColourGradient::horizontal (light.colour.withAlpha (0.22f * light.level), row.getX(),
                                                         light.colour.withAlpha (0.0f), row.getX() + row.getWidth() * 0.6f));
    g.fillRect (row);
}

void NoteStage::paintLanes (juce::Graphics& g) const
{
    const juce::Rectangle<float> area = getNoteArea().toFloat();
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        const juce::Rectangle<float> row = area.withTop (getLaneY (i)).withBottom (getLaneY (i + 1));
        g.setColour (findColour (i % 2 == 0 ? themePanel : themeCanvasAlt));
        g.fillRect (row);
        paintRowLight (g, lanes[i].light, row);
    }
}

void NoteStage::paintLaneNames (juce::Graphics& g) const
{
    const float width = static_cast<float> (kKeyboardWidth);
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        const juce::Rectangle<float> row (0.0f, getLaneY (i), width, getLaneY (i + 1) - getLaneY (i));
        const KeyLight& light = lanes[i].light;
        g.setColour (findColour (themePanelHeader).interpolatedWith (light.colour, light.level));
        g.fillRect (row.withTrimmedBottom (1.0f));
        g.setColour (light.level > 0.5f ? light.colour.contrasting (0.9f) : findColour (themeText));
        g.setFont (juce::FontOptions (juce::jmin (11.0f, row.getHeight() - 3.0f)));
        g.drawText (lanes[i].name, row.reduced (6.0f, 0.0f), juce::Justification::centredLeft);
    }
    if (!lanes.empty())
    {
        g.setColour (findColour (themeOutline));
        g.fillRect (0.0f, getLaneY (0) - 1.0f, static_cast<float> (getWidth()), 1.0f);
    }
}

void NoteStage::paintNotes (juce::Graphics& g, const Pass& pass, const RowFinder& findRow, std::optional<int> track) const
{
    const double visibleStart = juce::jmax (pass.range.getStart(), grid.scrollTick - pass.shift);
    const double visibleEnd =
        juce::jmin (pass.range.getEnd(), grid.scrollTick - pass.shift + static_cast<double> (getNoteArea().getWidth()) / grid.pixelsPerTick);
    const TransportState transport = context.engine.getTransportState();
    const bool isPlaying = transport.playing && transport.mode == PlayMode::Song && juce::exactlyEqual (pass.shift, 0.0);
    for (const SongNote& note : notes)
    {
        const double start = static_cast<double> (note.note.span.start);
        const double end = static_cast<double> (note.note.span.end);
        if (start >= visibleEnd)
            break;
        if (end <= visibleStart || start < pass.range.getStart() || (track.has_value() && note.track != *track))
            continue;

        paintNote (g, note, pass.shift, isPlaying && shownTick >= start && shownTick < end, findRow);
    }
}

void NoteStage::paintNote (juce::Graphics& g, const SongNote& note, double shift, bool isSounding, const RowFinder& findRow) const
{
    const float left = static_cast<float> (kKeyboardWidth);
    NoteScale scale;
    scale.tickToX = [this, left, shift] (double tick)
    { return left + static_cast<float> ((tick + shift - grid.scrollTick) * grid.pixelsPerTick); };
    scale.keyToY = [&note, &findRow] (float key) { return findRow (note, key).centre; };
    scale.thickness = juce::jmax (2.0f, findRow (note, static_cast<float> (note.note.span.key)).height - 1.5f);

    const juce::Colour fill = note.colour.withMultipliedBrightness (0.6f + note.note.span.velocity * 0.45f);
    const juce::Colour shown = isSounding ? fill.interpolatedWith (juce::Colours::white, 0.45f) : fill;
    juce::Path shape;
    if (note.note.slides())
    {
        shape = createPitchPath (note.note, scale);
    }
    else
    {
        const float x = scale.tickToX (static_cast<double> (note.note.span.start));
        const float width = juce::jmax (3.0f, scale.tickToX (static_cast<double> (note.note.span.end)) - x - 1.0f);
        const float y = scale.keyToY (static_cast<float> (note.note.span.key)) - scale.thickness * 0.5f;
        shape.addRoundedRectangle (x, y, width, scale.thickness, juce::jmin (4.0f, scale.thickness * 0.35f, width * 0.5f));
    }

    if (isSounding)
    {
        g.setColour (note.colour.withAlpha (0.25f));
        g.strokePath (shape, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved));
        g.setColour (note.colour.withAlpha (0.35f));
        g.strokePath (shape, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved));
    }
    g.setColour (shown);
    g.fillPath (shape);
    g.setColour (shown.darker (0.5f));
    g.strokePath (shape, juce::PathStrokeType (0.8f));
}

void NoteStage::paintSparks (juce::Graphics& g) const
{
    if (!meetsPiano)
        return;

    for (int key = keys.getStart(); key < keys.getEnd(); ++key)
    {
        paintSpark (g, lights[static_cast<size_t> (key)], keyToY (static_cast<float> (key)) + getKeyHeight() * 0.5f);
    }
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        paintSpark (g, lanes[i].light, (getLaneY (i) + getLaneY (i + 1)) * 0.5f);
    }
}

void NoteStage::paintSpark (juce::Graphics& g, const KeyLight& light, float y) const
{
    if (light.level <= 0.0f)
        return;

    const float x = static_cast<float> (kKeyboardWidth);
    const float reach = kSparkWidth * (0.5f + 0.5f * light.level);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.75f * light.level), x, y, light.colour.withAlpha (0.0f),
                                             x + reach, y, true));
    g.fillEllipse (juce::Rectangle<float> (reach * 2.0f, reach * 2.0f).withCentre ({x, y}));
}

void NoteStage::resized()
{
    playhead.setBounds (playhead.getX(), kRulerHeight - Playhead::kHeadHeight, Playhead::kWidth,
                        juce::jmax (0, getHeight() - kRulerHeight + Playhead::kHeadHeight));
    scrollTracks (0.0f);
}

void NoteStage::seek (double tick)
{
    const double target = juce::jmax (0.0, tick);
    context.setPlayMode (PlayMode::Song);
    context.engine.setPositionTicks (std::llround (target));
    showTick (target);
}

void NoteStage::scroll (float pixels)
{
    if (meetsPiano)
    {
        seek (shownTick + static_cast<double> (pixels) / grid.pixelsPerTick);
        return;
    }

    followPausedUntil = juce::Time::getMillisecondCounter() + kFollowPauseMs;
    grid.scrollTick = juce::jmax (0.0, grid.scrollTick + static_cast<double> (pixels) / grid.pixelsPerTick);
    repaint();
}

void NoteStage::mouseDown (const juce::MouseEvent& event)
{
    tickAtPress = shownTick;
    mouseDrag (event);
}

void NoteStage::mouseDrag (const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown() || event.getMouseDownX() < kKeyboardWidth)
        return;
    if (!meetsPiano)
    {
        seek (static_cast<double> (grid.xToTick (event.position.x - static_cast<float> (kKeyboardWidth))));
        return;
    }
    if (event.mouseWasDraggedSinceMouseDown())
    {
        seek (tickAtPress - static_cast<double> (event.position.x - event.mouseDownPosition.x) / grid.pixelsPerTick);
    }
}

void NoteStage::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCommandDown())
    {
        const float anchor = meetsPiano ? 0.0f : event.position.x - static_cast<float> (kKeyboardWidth);
        grid.zoom (std::exp (wheel.deltaY * 1.2f), anchor, 0.004, 0.4);
        repaint();
        return;
    }

    const bool scrollsTracks = !showsPiano && (event.mods.isShiftDown() || event.x < kKeyboardWidth);
    if (scrollsTracks)
    {
        scrollTracks (-(juce::approximatelyEqual (wheel.deltaY, 0.0f) ? wheel.deltaX : wheel.deltaY) * 200.0f);
        return;
    }

    const float distance = juce::approximatelyEqual (wheel.deltaX, 0.0f) ? wheel.deltaY : wheel.deltaX;
    scroll (-distance * 400.0f);
}
} // namespace syntra
