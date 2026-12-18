#pragma once
// CONTRACT FILE: base class for all built-in instruments, effects and MIDI FX (docs/PLAN.md §5.3).
//
// Rules:
//  - Parameter IDs are permanent. Never rename one; only add new ones.
//  - processBlock must be real-time safe: no allocation, locks, I/O or logging.
//  - Must work with any block size 1..4096 and sample rates 44.1–192 kHz.
//  - Return nullptr from createEditor() (the default) to get the generic knob editor.
//
// MIDI that instruments receive from the sequencer (M2, "MPE style"):
//  - Plain notes arrive on MIDI channel 1.
//  - Notes with per-note pan, fine pitch or a slide arrive on their own member channel 2..16. Before the
//    note-on, that channel gets CC 10 (pan, 64 = centre, 1 = hard left, 127 = hard right) and a pitch bend.
//    Treat channel pressure, pitch bend and CC 10 on channels 2..16 as per-note (per-voice) expression.
//  - Pitch bend range is 48 semitones on every channel (syntra::kPitchBendRangeSemitones in Sequence.h).
//    Slide notes are pitch-bend glides on the member channel of the note being slid.
//  - Note-off velocity is the note's release velocity.
//  - On stop/position jumps all 16 channels get CC 123 (all notes off) and CC 120 (all sound off).
//  - Live MIDI keyboard input is passed through unchanged (usually channel 1).
//  Easiest with JUCE: juce::MPESynthesiser with a lower MPE zone of 15 member channels, pitch bend range 48,
//  plus a voice that also follows channel 1 (legacy mode for channel 1 notes is fine).

#include "engine/NoteStretch.h"
#include "engine/ProcessorRegistry.h"

#include <juce_audio_processors/juce_audio_processors.h>

#if defined(__clang__) && defined(__has_cpp_attribute)
    #if __has_cpp_attribute(clang::nonblocking)
        #define SYNTRA_NONBLOCKING [[clang::nonblocking]]
    #endif
#endif
#ifndef SYNTRA_NONBLOCKING
    #define SYNTRA_NONBLOCKING
#endif

// Third-party plugin code (and JUCE's plugin wrappers) may lock or allocate; RealtimeSanitizer checks SYNTRA's code,
// so calls into hosted plugins are excluded with this scope guard.
#if defined(__has_feature)
    #if __has_feature(realtime_sanitizer)
        #include <sanitizer/rtsan_interface.h>
        #define SYNTRA_RTSAN_UNCHECKED_SCOPE __rtsan::ScopedDisabler syntraRtsanUnchecked
    #endif
#endif
#ifndef SYNTRA_RTSAN_UNCHECKED_SCOPE
    #define SYNTRA_RTSAN_UNCHECKED_SCOPE
#endif

namespace syntra
{
/** Real-time view of one parameter. load() returns the plain value (float params: value in units; choice: index;
    bool: 0/1) and never locks or allocates. Read parameters through ParamRef (not APVTS raw values): the engine
    applies automation on the audio thread with setFromAutomation(), which updates the parameter object without
    notifying listeners (that would lock). UI knobs should poll their value to follow automation. */
/** The stable ID of any processor parameter: the parameter ID of built-in, CLAP and hosted VST3/LV2 parameters
    (juce::RangedAudioParameter, juce::HostedAudioProcessorParameter), otherwise the parameter's index. */
juce::String parameterIdOf (const juce::AudioProcessorParameter&);
/** The parameter with that ID (see parameterIdOf), or nullptr. */
juce::AudioProcessorParameter* findParameter (const juce::AudioProcessor&, const juce::String& id);

class ParamRef
{
public:
    ParamRef() = default;
    explicit ParamRef (juce::RangedAudioParameter* p);
    /** Any parameter, including those of hosted plugins (automation then only uses its normalized value). */
    explicit ParamRef (juce::AudioProcessorParameter* p);

    float load() const noexcept;
    /** Audio thread: set from a normalized 0..1 value without notifying listeners. */
    void setFromAutomation (float normalized) const noexcept
    {
        if (param == nullptr)
            return;
        if (ranged != nullptr)
            param->setValue (juce::jlimit (0.0f, 1.0f, normalized));
        else
        {
            SYNTRA_RTSAN_UNCHECKED_SCOPE; // a hosted plugin's parameter: its own code
            param->setValue (juce::jlimit (0.0f, 1.0f, normalized));
        }
    }
    /** The parameter if it is a juce::RangedAudioParameter (built-in and CLAP), else nullptr. */
    juce::RangedAudioParameter* get() const noexcept { return ranged; }
    juce::AudioProcessorParameter* getParameter() const noexcept { return param; }
    explicit operator bool() const noexcept { return param != nullptr; }

private:
    juce::AudioProcessorParameter* param = nullptr;
    juce::RangedAudioParameter* ranged = nullptr;
    juce::AudioParameterFloat* asFloat = nullptr;
    juce::AudioParameterChoice* asChoice = nullptr;
    juce::AudioParameterBool* asBool = nullptr;
    juce::AudioParameterInt* asInt = nullptr;
};

inline constexpr int kNoteElapsedController = 102;
inline constexpr int kNoteContinuesController = 105;
inline constexpr int kNoteSpeedController = 106;
inline constexpr int kNoteStretchModeController = 109;
inline constexpr int kNoteStretchPitchController = 110;

class BuiltinProcessor : public juce::AudioProcessor
{
public:
    BuiltinProcessor (juce::String typeId, ProcessorKind kind, const BusesProperties& buses,
                      juce::AudioProcessorValueTreeState::ParameterLayout layout);

    const juce::String& getTypeId() const noexcept { return typeId; }
    ProcessorKind getKind() const noexcept { return kind; }
    juce::AudioProcessorValueTreeState& getParameterState() noexcept { return apvts; }
    /** Look parameters up once (constructor); never by name on the audio thread. */
    ParamRef paramRef (const juce::String& id) const;

    virtual bool canStartInsideNote() const noexcept { return false; }
    virtual void prepareNoteStretches (const std::vector<NoteStretch>& stretches, double rate, bool waitUntilReady)
    {
        juce::ignoreUnused (stretches, rate, waitUntilReady);
    }

    /** Default buses: instruments = stereo out; effects = stereo in/out; MIDI FX = no audio. */
    static BusesProperties defaultBuses (ProcessorKind);

    // ---- juce::AudioProcessor boilerplate
    const juce::String getName() const override;
    bool acceptsMidi() const override { return kind != ProcessorKind::Effect; }
    bool producesMidi() const override { return kind == ProcessorKind::MidiFx; }
    bool isMidiEffect() const override { return kind == ProcessorKind::MidiFx; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    /** State = APVTS parameters + whatever saveExtraState writes (sample paths, etc.). */
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

protected:
    /** Override to store non-parameter state (message thread). */
    virtual void saveExtraState (juce::ValueTree& extra) { juce::ignoreUnused (extra); }
    virtual void loadExtraState (const juce::ValueTree& extra) { juce::ignoreUnused (extra); }

    juce::AudioProcessorValueTreeState apvts;

private:
    juce::String typeId;
    ProcessorKind kind;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BuiltinProcessor)
};

/** Base64 helpers for storing processor state in the model (processorState property). */
juce::String encodeProcessorState (juce::AudioProcessor&);
bool restoreProcessorState (juce::AudioProcessor&, const juce::String& base64);
/** The EXTRA tree (what saveExtraState wrote) of a stored built-in processor state, invalid if there is none. Needs no
    processor, so it also works where the processor's code is not linked. */
juce::ValueTree readExtraState (const juce::String& base64);
} // namespace syntra
