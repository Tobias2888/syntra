#pragma once
// CONTRACT FILE: typed wrappers around the project ValueTree (docs/PLAN.md §5.1).
// All setters take the UndoManager to use (nullptr = not undoable). The UI calls
// undo.beginNewTransaction ("...") once per user gesture before calling setters.

#include "model/Ids.h"

#include <juce_graphics/juce_graphics.h>

#include <optional>
#include <vector>

namespace syntra
{
inline constexpr int kPpq = 960;

/** Fader law used for every volume/level value (0..1). 0.8 = 0 dB, 1.0 = about +3.9 dB, 0 = silence. */
inline float faderToGain (float fader) noexcept
{
    const float x = juce::jlimit (0.0f, 1.0f, fader) / 0.8f;
    return x * x;
}

inline float gainToFader (float gain) noexcept { return juce::jlimit (0.0f, 1.0f, std::sqrt (juce::jmax (0.0f, gain)) * 0.8f); }

juce::String createId();
juce::String colourToString (juce::Colour);
juce::Colour colourFromString (const juce::String&, juce::Colour fallback = juce::Colours::grey);

/** Base class of all wrappers. Wrappers are cheap handles (a ValueTree is reference counted). */
class TreeWrapper
{
public:
    TreeWrapper() = default;
    explicit TreeWrapper (juce::ValueTree t) : tree (std::move (t)) {}

    bool isValid() const noexcept { return tree.isValid(); }
    const juce::ValueTree& getTree() const noexcept { return tree; }
    juce::ValueTree& getTree() noexcept { return tree; }

    bool operator== (const TreeWrapper& other) const noexcept { return tree == other.tree; }

protected:
    int getInt (const juce::Identifier& p, int def = 0) const { return tree.hasProperty (p) ? (int) tree[p] : def; }
    juce::int64 getInt64 (const juce::Identifier& p, juce::int64 def = 0) const
    {
        return tree.hasProperty (p) ? (juce::int64) tree[p] : def;
    }
    float getFloat (const juce::Identifier& p, float def = 0.0f) const { return tree.hasProperty (p) ? (float) tree[p] : def; }
    double getDouble (const juce::Identifier& p, double def = 0.0) const { return tree.hasProperty (p) ? (double) tree[p] : def; }
    bool getBool (const juce::Identifier& p, bool def = false) const { return tree.hasProperty (p) ? (bool) tree[p] : def; }
    juce::String getString (const juce::Identifier& p, const juce::String& def = {}) const { return tree.getProperty (p, def).toString(); }
    juce::Colour getColour (juce::Colour def = juce::Colours::grey) const { return colourFromString (getString (ids::colour), def); }

    void set (const juce::Identifier& p, const juce::var& v, juce::UndoManager* um) { tree.setProperty (p, v, um); }

    juce::ValueTree tree;
};

// ---------------------------------------------------------------------------------------------
class Note : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    static juce::ValueTree create (juce::int64 start, juce::int64 length, int key, float velocity = 0.78f);

    juce::int64 getStart() const { return getInt64 (ids::start); }
    juce::int64 getLength() const { return getInt64 (ids::length, kPpq / 4); }
    int getKey() const { return getInt (ids::key, 60); }
    float getVelocity() const { return getFloat (ids::velocity, 0.78f); }
    float getPan() const { return getFloat (ids::pan); }
    float getFinePitch() const { return getFloat (ids::finePitch); }
    float getRelease() const { return getFloat (ids::release, 0.5f); }
    bool isSlide() const { return getBool (ids::slide); }
    int getColourIndex() const { return getInt (ids::colour); }
    /** Muted notes stay in the pattern but are not played or exported as sound/MIDI. */
    bool isMuted() const { return getBool (ids::muted); }
    int getVoice() const { return juce::jlimit (0, 1, getInt (ids::voice)); }
    std::optional<int> getStaff() const { return tree.hasProperty (ids::staff) ? std::optional<int> (getInt (ids::staff)) : std::nullopt; }
    std::optional<int> getAccidental() const
    {
        return tree.hasProperty (ids::accidental) ? std::optional<int> (getInt (ids::accidental)) : std::nullopt;
    }

    void setStart (juce::int64 v, juce::UndoManager* um) { set (ids::start, juce::jmax ((juce::int64) 0, v), um); }
    void setLength (juce::int64 v, juce::UndoManager* um) { set (ids::length, juce::jmax ((juce::int64) 1, v), um); }
    void setKey (int v, juce::UndoManager* um) { set (ids::key, juce::jlimit (0, 127, v), um); }
    void setVelocity (float v, juce::UndoManager* um) { set (ids::velocity, juce::jlimit (0.0f, 1.0f, v), um); }
    void setPan (float v, juce::UndoManager* um) { set (ids::pan, juce::jlimit (-1.0f, 1.0f, v), um); }
    void setFinePitch (float v, juce::UndoManager* um) { set (ids::finePitch, juce::jlimit (-100.0f, 100.0f, v), um); }
    void setRelease (float v, juce::UndoManager* um) { set (ids::release, juce::jlimit (0.0f, 1.0f, v), um); }
    void setSlide (bool v, juce::UndoManager* um) { set (ids::slide, v, um); }
    void setColourIndex (int v, juce::UndoManager* um) { set (ids::colour, juce::jlimit (0, 15, v), um); }
    void setMuted (bool v, juce::UndoManager* um) { set (ids::muted, v, um); }
    void setVoice (int v, juce::UndoManager* um) { set (ids::voice, juce::jlimit (0, 1, v), um); }
    void setStaff (int v, juce::UndoManager* um) { set (ids::staff, juce::jlimit (0, 1, v), um); }
    void setAccidental (std::optional<int> v, juce::UndoManager* um)
    {
        if (v.has_value())
        {
            set (ids::accidental, juce::jlimit (-2, 2, *v), um);
            return;
        }
        tree.removeProperty (ids::accidental, um);
    }
};

class NoteList : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;

    juce::String getChannelId() const { return getString (ids::channelId); }
    int getKeySig() const { return getInt (ids::keySig); }
    juce::String getClef() const { return getString (ids::clef, "treble"); }
    bool isSolo() const { return getBool (ids::solo); }
    void setSolo (bool v, juce::UndoManager* um);
    void setKeySig (int v, juce::UndoManager* um) { set (ids::keySig, juce::jlimit (-7, 7, v), um); }
    void setClef (const juce::String& v, juce::UndoManager* um) { set (ids::clef, v, um); }

    std::vector<Note> getNotes() const;
    Note addNote (juce::int64 start, juce::int64 length, int key, float velocity, juce::UndoManager* um);
    void removeNote (const Note& n, juce::UndoManager* um);
    void clear (juce::UndoManager* um);
};

class Pattern : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;

    juce::String getId() const { return getString (ids::id); }
    juce::String getName() const { return getString (ids::name); }
    juce::Colour getColourValue() const { return getColour (juce::Colour (0xff6b8fbf)); }
    juce::int64 getLengthTicks() const { return getInt64 (ids::lengthTicks, 4 * 4 * kPpq); }
    /** Patterns are written either in the piano roll or as sheet music. Use convertToSheet/convertToPianoRoll to change it. */
    bool isSheetMusic() const { return getString (ids::editor) == "sheet"; }

    void setSheetMusic (bool v, juce::UndoManager* um) { set (ids::editor, v ? "sheet" : "piano_roll", um); }
    void setName (const juce::String& v, juce::UndoManager* um) { set (ids::name, v, um); }
    void setColour (juce::Colour v, juce::UndoManager* um) { set (ids::colour, colourToString (v), um); }
    void setLengthTicks (juce::int64 v, juce::UndoManager* um) { set (ids::lengthTicks, juce::jmax ((juce::int64) 1, v), um); }

    std::vector<NoteList> getNoteLists() const;
    /** Returns the note list for a channel; creates it when `create` is true. Invalid if missing. */
    NoteList getNoteList (const juce::String& channelId, bool create, juce::UndoManager* um);
    bool hasSolo() const;
    bool isHeard (const NoteList& list, bool isChannelMuted) const { return hasSolo() ? list.isSolo() : !isChannelMuted; }
};

class MidiEffect : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;

    juce::String getProcessorType() const { return getString (ids::type); }
    juce::String getProcessorState() const { return getString (ids::state); }
    void setProcessorState (const juce::String& v, juce::UndoManager* um) { set (ids::state, v, um); }
};

class Channel : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;

    juce::String getId() const { return getString (ids::id); }
    juce::String getName() const { return getString (ids::name); }
    juce::Colour getColourValue() const { return getColour (juce::Colour (0xff8a9ba8)); }
    juce::String getProcessorType() const { return getString (ids::processorType); }
    juce::String getProcessorState() const { return getString (ids::processorState); }
    int getMixerInsert() const { return getInt (ids::mixerInsert); }
    float getVolume() const { return getFloat (ids::volume, 0.8f); }
    float getPan() const { return getFloat (ids::pan); }
    float getPitch() const { return getFloat (ids::pitch); }
    bool isMuted() const { return getBool (ids::mute); }
    bool isSolo() const { return getBool (ids::solo); }

    void setName (const juce::String& v, juce::UndoManager* um) { set (ids::name, v, um); }
    void setColour (juce::Colour v, juce::UndoManager* um) { set (ids::colour, colourToString (v), um); }
    void setProcessorType (const juce::String& v, juce::UndoManager* um) { set (ids::processorType, v, um); }
    void setProcessorState (const juce::String& v, juce::UndoManager* um) { set (ids::processorState, v, um); }
    void setMixerInsert (int v, juce::UndoManager* um) { set (ids::mixerInsert, juce::jmax (0, v), um); }
    void setVolume (float v, juce::UndoManager* um) { set (ids::volume, juce::jlimit (0.0f, 1.0f, v), um); }
    void setPan (float v, juce::UndoManager* um) { set (ids::pan, juce::jlimit (-1.0f, 1.0f, v), um); }
    void setPitch (float v, juce::UndoManager* um) { set (ids::pitch, juce::jlimit (-48.0f, 48.0f, v), um); }
    void setMuted (bool v, juce::UndoManager* um) { set (ids::mute, v, um); }
    void setSolo (bool v, juce::UndoManager* um) { set (ids::solo, v, um); }

    std::vector<MidiEffect> getMidiEffects() const;
    MidiEffect addMidiEffect (const juce::String& processorType, juce::UndoManager* um);
    void removeMidiEffect (int index, juce::UndoManager* um);
};

class Track : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    int getIndex() const { return getInt (ids::index); }
    juce::String getName() const { return getString (ids::name); }
    juce::Colour getColourValue() const { return getColour (juce::Colour (0xff3a4148)); }
    int getHeight() const { return getInt (ids::height, 48); }
    bool isMuted() const { return getBool (ids::mute); }
    void setName (const juce::String& v, juce::UndoManager* um) { set (ids::name, v, um); }
    void setColour (juce::Colour v, juce::UndoManager* um) { set (ids::colour, colourToString (v), um); }
    void setHeight (int v, juce::UndoManager* um) { set (ids::height, juce::jlimit (16, 400, v), um); }
    void setMuted (bool v, juce::UndoManager* um) { set (ids::mute, v, um); }
};

inline constexpr double kMinClipSpeed = 0.1, kMaxClipSpeed = 10.0;

class Clip : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    juce::String getId() const { return getString (ids::id); }
    juce::String getKind() const { return getString (ids::kind, "pattern"); }
    int getTrack() const { return getInt (ids::track); }
    juce::int64 getStart() const { return getInt64 (ids::start); }
    juce::int64 getLength() const { return getInt64 (ids::length, 4 * kPpq); }
    juce::int64 getOffset() const { return getInt64 (ids::offset); }
    juce::String getRefId() const { return getString (ids::refId); }
    bool isMuted() const { return getBool (ids::muted); }
    float getGainDb() const { return getFloat (ids::gainDb); }
    float getPitchSemis() const { return getFloat (ids::pitchSemis); }
    juce::String getStretchMode() const { return getString (ids::stretchMode, "none"); }
    double getSpeed() const { return juce::jlimit (kMinClipSpeed, kMaxClipSpeed, getDouble (ids::speed, 1.0)); }
    int getMixerInsert() const { return getInt (ids::mixerInsert); }

    void setTrack (int v, juce::UndoManager* um) { set (ids::track, juce::jmax (0, v), um); }
    void setStart (juce::int64 v, juce::UndoManager* um) { set (ids::start, juce::jmax ((juce::int64) 0, v), um); }
    void setLength (juce::int64 v, juce::UndoManager* um) { set (ids::length, juce::jmax ((juce::int64) 1, v), um); }
    void setOffset (juce::int64 v, juce::UndoManager* um) { set (ids::offset, juce::jmax ((juce::int64) 0, v), um); }
    void setMuted (bool v, juce::UndoManager* um) { set (ids::muted, v, um); }
    void setGainDb (float v, juce::UndoManager* um) { set (ids::gainDb, v, um); }
    void setPitchSemis (float v, juce::UndoManager* um) { set (ids::pitchSemis, v, um); }
    void setStretchMode (const juce::String& v, juce::UndoManager* um) { set (ids::stretchMode, v, um); }
    juce::int64 getFadeIn() const { return getInt64 (ids::fadeIn); }
    juce::int64 getFadeOut() const { return getInt64 (ids::fadeOut); }
    void setFadeIn (juce::int64 v, juce::UndoManager* um) { set (ids::fadeIn, juce::jmax ((juce::int64) 0, v), um); }
    void setFadeOut (juce::int64 v, juce::UndoManager* um) { set (ids::fadeOut, juce::jmax ((juce::int64) 0, v), um); }
    void setSpeed (double v, juce::UndoManager* um) { set (ids::speed, juce::jlimit (kMinClipSpeed, kMaxClipSpeed, v), um); }
    void setMixerInsert (int v, juce::UndoManager* um) { set (ids::mixerInsert, juce::jmax (0, v), um); }
};

class AudioFile : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    juce::String getId() const { return getString (ids::id); }
    juce::String getPath() const { return getString (ids::path); }
    juce::String getName() const { return juce::File (getPath()).getFileNameWithoutExtension(); }
    double getOriginalBpm() const { return getDouble (ids::originalBpm); }
    void setPath (const juce::String& v, juce::UndoManager* um) { set (ids::path, v, um); }
    void setOriginalBpm (double v, juce::UndoManager* um) { set (ids::originalBpm, juce::jmax (0.0, v), um); }
};

class AutomationPoint : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    juce::int64 getTick() const { return getInt64 (ids::tick); }
    float getValue() const { return getFloat (ids::value); }
    float getTension() const { return getFloat (ids::tension); }
    juce::String getShape() const { return getString (ids::shape, "linear"); }
    void setTick (juce::int64 v, juce::UndoManager* um) { set (ids::tick, juce::jmax ((juce::int64) 0, v), um); }
    void setValue (float v, juce::UndoManager* um) { set (ids::value, juce::jlimit (0.0f, 1.0f, v), um); }
    void setTension (float v, juce::UndoManager* um) { set (ids::tension, juce::jlimit (-1.0f, 1.0f, v), um); }
    void setShape (const juce::String& v, juce::UndoManager* um) { set (ids::shape, v, um); }
};

class Automation : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    juce::String getId() const { return getString (ids::id); }
    juce::String getTarget() const { return getString (ids::target); }
    juce::String getName() const { return getString (ids::name); }
    void setTarget (const juce::String& v, juce::UndoManager* um) { set (ids::target, v, um); }
    void setName (const juce::String& v, juce::UndoManager* um) { set (ids::name, v, um); }
    std::vector<AutomationPoint> getPoints() const;
    /** Inserts keeping points sorted by tick. */
    AutomationPoint addPoint (juce::int64 tick, float value, juce::UndoManager* um);
    void removePoint (const AutomationPoint&, juce::UndoManager* um);
};

/** A MIDI controller (CC) mapped to a target (§5.1 target grammar), created by MIDI learn or by hand.
    The controller's 0..127 range is mapped to min..max of the target's normalized 0..1 range. */
class ControllerMapping : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    juce::String getId() const { return getString (ids::id); }
    juce::String getDeviceName() const { return getString (ids::deviceName); } // empty = any device
    int getMidiChannel() const { return getInt (ids::midiChannel); }           // 1..16, 0 = any channel
    int getCc() const { return getInt (ids::cc); }                             // 0..127
    juce::String getTarget() const { return getString (ids::target); }
    float getMin() const { return getFloat (ids::min, 0.0f); }
    float getMax() const { return getFloat (ids::max, 1.0f); }
    void setTarget (const juce::String& v, juce::UndoManager* um) { set (ids::target, v, um); }
    void setRange (float min, float max, juce::UndoManager* um)
    {
        set (ids::min, juce::jlimit (0.0f, 1.0f, min), um);
        set (ids::max, juce::jlimit (0.0f, 1.0f, max), um);
    }
};

/** A time signature change at the start of a bar (0-based; bar 0 uses the project's timeSigNum/timeSigDen). */
class TimeSigChange : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    int getBar() const { return getInt (ids::bar); }
    int getNumerator() const { return getInt (ids::num, 4); }
    int getDenominator() const { return getInt (ids::den, 4); }
};

/** Bars <-> ticks for a project's time signatures (the project's own from bar 0, then the TIME_SIG changes).
    A plain value: build it when needed (message thread), copy it to wherever it is used. */
class TimeSignatureMap
{
public:
    struct Section
    {
        int bar = 0; // first bar of the section
        juce::int64 startTick = 0;
        int numerator = 4, denominator = 4;
        juce::int64 barTicks() const noexcept { return (juce::int64) kPpq * 4 * numerator / juce::jmax (1, denominator); }
        juce::int64 beatTicks() const noexcept { return (juce::int64) kPpq * 4 / juce::jmax (1, denominator); }
    };

    TimeSignatureMap() = default;
    explicit TimeSignatureMap (const class Project&);
    /** Sections sorted by bar; the first starts at bar 0. */
    const std::vector<Section>& getSections() const noexcept { return sections; }

    const Section& sectionAt (juce::int64 tick) const noexcept;
    const Section& sectionForBar (int bar) const noexcept;
    juce::int64 tickOfBar (int bar) const noexcept; // start of a (0-based) bar
    int barAt (juce::int64 tick) const noexcept;    // 0-based bar containing tick
    juce::int64 barStartAt (juce::int64 tick) const noexcept;

private:
    std::vector<Section> sections{Section{}};
};

class Route : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    int getTargetInsert() const { return getInt (ids::targetInsert); }
    float getLevel() const { return getFloat (ids::level, 0.8f); }
    bool isSidechain() const { return getBool (ids::isSidechain); }
    void setLevel (float v, juce::UndoManager* um) { set (ids::level, juce::jlimit (0.0f, 1.0f, v), um); }
};

class Slot : public TreeWrapper
{
public:
    using TreeWrapper::TreeWrapper;
    int getIndex() const { return getInt (ids::index); }
    juce::String getProcessorType() const { return getString (ids::processorType); }
    juce::String getProcessorState() const { return getString (ids::processorState); }
    bool isBypassed() const { return getBool (ids::bypass); }
    float getMix() const { return getFloat (ids::mix, 1.0f); }
    void setProcessorState (const juce::String& v, juce::UndoManager* um) { set (ids::processorState, v, um); }
    void setBypassed (bool v, juce::UndoManager* um) { set (ids::bypass, v, um); }
    void setMix (float v, juce::UndoManager* um) { set (ids::mix, juce::jlimit (0.0f, 1.0f, v), um); }
};

class MixerInsert : public TreeWrapper
{
public:
    static constexpr int kNumSlots = 10;
    using TreeWrapper::TreeWrapper;

    int getIndex() const { return getInt (ids::index); }
    juce::String getName() const { return getString (ids::name); }
    juce::Colour getColourValue() const { return getColour (juce::Colour (0xff4a525a)); }
    float getVolume() const { return getFloat (ids::volume, 0.8f); }
    float getPan() const { return getFloat (ids::pan); }
    float getStereoSep() const { return getFloat (ids::stereoSep); }
    bool isMuted() const { return getBool (ids::mute); }
    bool isSolo() const { return getBool (ids::solo); }
    bool isArmed() const { return getBool (ids::armed); }
    juce::String getInputDevice() const { return getString (ids::inputDevice); }
    /** Whether an armed insert lets you hear its input (default on; off avoids feedback with speakers and a mic). */
    bool isMonitoringInput() const { return getBool (ids::monitorInput, true); }

    void setName (const juce::String& v, juce::UndoManager* um) { set (ids::name, v, um); }
    void setColour (juce::Colour v, juce::UndoManager* um) { set (ids::colour, colourToString (v), um); }
    void setVolume (float v, juce::UndoManager* um) { set (ids::volume, juce::jlimit (0.0f, 1.0f, v), um); }
    void setPan (float v, juce::UndoManager* um) { set (ids::pan, juce::jlimit (-1.0f, 1.0f, v), um); }
    void setStereoSep (float v, juce::UndoManager* um) { set (ids::stereoSep, juce::jlimit (-1.0f, 1.0f, v), um); }
    void setMuted (bool v, juce::UndoManager* um) { set (ids::mute, v, um); }
    void setSolo (bool v, juce::UndoManager* um) { set (ids::solo, v, um); }
    void setArmed (bool v, juce::UndoManager* um) { set (ids::armed, v, um); }
    void setMonitoringInput (bool v, juce::UndoManager* um) { set (ids::monitorInput, v, um); }
    void setInputDevice (const juce::String& v, juce::UndoManager* um) { set (ids::inputDevice, v, um); }

    std::vector<Slot> getSlots() const;
    Slot getSlot (int slotIndex) const;
    /** Puts a processor into a slot (replacing any existing one). */
    Slot setSlotProcessor (int slotIndex, const juce::String& processorType, juce::UndoManager* um);
    void clearSlot (int slotIndex, juce::UndoManager* um);

    std::vector<Route> getRoutes() const;
    Route addRoute (int targetInsert, float level, bool sidechain, juce::UndoManager* um);
    void removeRoute (const Route&, juce::UndoManager* um);
};

/** Owns the project tree and its undo history. Not copyable. */
class Project
{
public:
    Project();
    explicit Project (juce::ValueTree existingState);

    /** A new project: 130 BPM, 4/4, one empty pattern, master + 32 inserts, 16 playlist tracks. */
    static std::unique_ptr<Project> createDefault();

    juce::ValueTree& getState() noexcept { return state; }
    /** A deep copy of the whole tree (e.g. for rendering in the background without touching the live project). */
    juce::ValueTree getStateCopy() const { return state.createCopy(); }
    juce::UndoManager& getUndoManager() noexcept { return undo; }

    // ---- song settings
    double getBpm() const;
    void setBpm (double, juce::UndoManager*);
    int getTimeSigNumerator() const;
    int getTimeSigDenominator() const;
    void setTimeSig (int num, int den, juce::UndoManager*);
    /** Time signature changes from a later bar on (bar >= 1, 0-based). Sorted by bar. */
    std::vector<TimeSigChange> getTimeSigChanges() const;
    /** Sets the time signature from `bar` on (0-based); bar 0 sets the project's own. Replaces a change at that bar. */
    void setTimeSigAt (int bar, int num, int den, juce::UndoManager*);
    void removeTimeSigChange (int bar, juce::UndoManager*);
    float getMasterVolume() const;
    void setMasterVolume (float, juce::UndoManager*);
    float getSwing() const;
    void setSwing (float, juce::UndoManager*);
    juce::String getName() const;
    void setName (const juce::String&, juce::UndoManager*);

    // ---- channels
    std::vector<Channel> getChannels() const;
    Channel findChannel (const juce::String& id) const;
    juce::StringArray getSoloedChannelIds() const;
    Channel addChannel (const juce::String& name, const juce::String& processorType, juce::UndoManager*);
    /** Removes the channel and its note lists in all patterns. */
    void removeChannel (const juce::String& id, juce::UndoManager*);

    // ---- patterns
    std::vector<Pattern> getPatterns() const;
    Pattern findPattern (const juce::String& id) const;
    Pattern addPattern (const juce::String& name, juce::UndoManager*);
    void removePattern (const juce::String& id, juce::UndoManager*);
    /** The pattern played in pattern mode: the `currentPattern` property, or the first pattern. */
    Pattern getCurrentPattern() const;
    /** Selection is not an edit: pass nullptr as undo manager unless you really want it undoable. */
    void setCurrentPattern (const juce::String& id, juce::UndoManager* = nullptr);

    /** The channel MIDI keyboards play/record: the `selectedChannel` property, or the first channel. */
    Channel getSelectedChannel() const;
    void setSelectedChannel (const juce::String& id, juce::UndoManager* = nullptr);

    /** Recording options (no undo by default). */
    juce::int64 getRecordQuantize() const;
    void setRecordQuantize (juce::int64 ticks, juce::UndoManager* = nullptr);
    bool isRecordReplaceMode() const;
    void setRecordReplaceMode (bool replace, juce::UndoManager* = nullptr);

    // ---- playlist
    std::vector<Track> getTracks() const;
    std::vector<Clip> getClips() const;
    Clip addClip (const juce::String& kind, const juce::String& refId, int track, juce::int64 start, juce::int64 length,
                  juce::UndoManager*);
    void removeClip (const juce::String& id, juce::UndoManager*);

    // ---- automation
    std::vector<AudioFile> getAudioFiles() const;
    AudioFile findAudioFile (const juce::String& id) const;
    AudioFile addAudioFile (const juce::String& path, juce::UndoManager*);

    std::vector<Automation> getAutomations() const;
    Automation findAutomation (const juce::String& id) const;
    Automation addAutomation (const juce::String& target, const juce::String& name, juce::UndoManager*);

    // ---- MIDI controller mappings
    std::vector<ControllerMapping> getControllerMappings() const;
    /** Replaces an existing mapping of the same device, channel and controller. */
    ControllerMapping addControllerMapping (const juce::String& deviceName, int midiChannel, int cc, const juce::String& target,
                                            juce::UndoManager*);
    void removeControllerMapping (const juce::String& id, juce::UndoManager*);

    // ---- mixer
    std::vector<MixerInsert> getInserts() const;
    MixerInsert getInsert (int index) const;
    MixerInsert addInsert (juce::UndoManager*);

    // ---- sub trees (always valid; created on demand)
    juce::ValueTree getChild (const juce::Identifier& type);
    juce::ValueTree getUiState() { return getChild (ids::UI_STATE); }

    // ---- serialisation
    juce::String toXmlString() const;
    /** Parses and migrates. Returns nullptr and fills `error` on failure. */
    static std::unique_ptr<Project> fromXmlString (const juce::String& xml, juce::String& error);

private:
    juce::ValueTree getChildConst (const juce::Identifier& type) const { return state.getChildWithName (type); }

    juce::ValueTree state;
    juce::UndoManager undo;

    JUCE_DECLARE_NON_COPYABLE (Project)
};

} // namespace syntra
