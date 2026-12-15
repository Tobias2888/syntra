#include "instruments/Instruments.h"

#include "engine/ProcessorRegistry.h"
#include "instruments/Sampler.h"

namespace syntra
{
void registerInstrumentBuiltins()
{
    registerBuiltin ({Sampler::kTypeId, "Sampler", "Sampler", ProcessorKind::Instrument, [] { return std::make_unique<Sampler>(); }});
}
} // namespace syntra
