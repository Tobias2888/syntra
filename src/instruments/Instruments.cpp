#include "instruments/Instruments.h"

#include "engine/ProcessorRegistry.h"
#include "instruments/DrumSynth.h"
#include "instruments/SampledInstrument.h"
#include "instruments/PlayHelper.h"
#include "instruments/Sampler.h"
#include "instruments/Synth.h"

namespace syntra
{
void registerInstrumentBuiltins()
{
    registerBuiltin ({Sampler::kTypeId, "Sampler", "Sampler", ProcessorKind::Instrument, [] { return std::make_unique<Sampler>(); }});
    registerBuiltin ({Synth::kTypeId, "SYNTRA Synth", "Synth", ProcessorKind::Instrument, [] { return std::make_unique<Synth>(); }});
    registerBuiltin ({DrumSynth::kTypeId, "Drum Synth", "Drums", ProcessorKind::Instrument, [] { return std::make_unique<DrumSynth>(); }});
    registerBuiltin ({SampledInstrument::kTypeId, "Instrument", "Sampler", ProcessorKind::Instrument,
                      [] { return std::make_unique<SampledInstrument>(); }});
    registerBuiltin ({PlayHelper::kTypeId, "Play helper", "Playing", ProcessorKind::MidiFx, [] { return std::make_unique<PlayHelper>(); }});
}
} // namespace syntra
