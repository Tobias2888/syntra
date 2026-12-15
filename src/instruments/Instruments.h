#pragma once
// Session B owns this folder. Scaffolding from Session A: the CLI and the app call this function
// so both can render projects that use B's instruments.

namespace syntra
{
/** Registers all built-in instruments and MIDI FX of Session B (sampler, synth, drum synth, ...). */
void registerInstrumentBuiltins();
} // namespace syntra
