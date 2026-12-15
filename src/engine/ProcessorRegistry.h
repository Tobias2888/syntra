#pragma once
// CONTRACT FILE: registry of built-in processors (docs/PLAN.md §5.3).
//
// Registration is explicit (no static initialisers, which the linker may drop from static libs):
//   - Session A: registerCoreBuiltins()        (engine/ProcessorRegistry.cpp: test tone, later fx/)
//   - Session B: registerInstrumentBuiltins()  (instruments/, added by B)
// The app, CLI and tests call the register functions once at startup, before creating an engine.

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>
#include <vector>

namespace syntra
{
enum class ProcessorKind
{
    Instrument,
    Effect,
    MidiFx
};

struct BuiltinInfo
{
    juce::String typeId;      // permanent, e.g. "sampler"; stored as "builtin:<typeId>"
    juce::String displayName; // shown in the UI
    juce::String category;    // e.g. "Synth", "Drums", "Dynamics", "Delay & Reverb"
    ProcessorKind kind = ProcessorKind::Instrument;
    std::function<std::unique_ptr<juce::AudioProcessor>()> create;
};

/** Message thread only. Registering an existing typeId replaces it. */
void registerBuiltin (BuiltinInfo);
const std::vector<BuiltinInfo>& getBuiltins();
const BuiltinInfo* findBuiltin (const juce::String& typeId);
std::unique_ptr<juce::AudioProcessor> createBuiltin (const juce::String& typeId);

/** Registers Session A's processors (test tone, built-in effects). Safe to call more than once. */
void registerCoreBuiltins();

/** "builtin:sampler" -> "sampler"; anything else -> empty string. */
juce::String builtinTypeIdFrom (const juce::String& processorType);
inline juce::String makeBuiltinProcessorType (const juce::String& typeId) { return "builtin:" + typeId; }

/** Creates a processor for a model processorType string: built-ins and plugins ("plugin:...", via PluginManager).
    nullptr if it cannot be created (unknown type, missing plugin). Message thread. */
std::unique_ptr<juce::AudioProcessor> createProcessorForType (const juce::String& processorType);
} // namespace syntra
