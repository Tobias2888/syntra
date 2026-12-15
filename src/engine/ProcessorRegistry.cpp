#include "engine/ProcessorRegistry.h"

#include "engine/TestToneInstrument.h"
#include "fx/Effects.h"

namespace syntra
{
namespace
{
    std::vector<BuiltinInfo>& registry()
    {
        static std::vector<BuiltinInfo> r;
        return r;
    }
} // namespace

void registerBuiltin (BuiltinInfo info)
{
    jassert (info.typeId.isNotEmpty() && info.create != nullptr);
    auto& r = registry();
    for (auto& existing : r)
    {
        if (existing.typeId == info.typeId)
        {
            existing = std::move (info);
            return;
        }
    }
    r.push_back (std::move (info));
}

const std::vector<BuiltinInfo>& getBuiltins() { return registry(); }

const BuiltinInfo* findBuiltin (const juce::String& typeId)
{
    for (auto& info : registry())
        if (info.typeId == typeId)
            return &info;
    return nullptr;
}

std::unique_ptr<juce::AudioProcessor> createBuiltin (const juce::String& typeId)
{
    if (auto* info = findBuiltin (typeId))
        return info->create();
    return nullptr;
}

juce::String builtinTypeIdFrom (const juce::String& processorType)
{
    if (processorType.startsWith ("builtin:"))
        return processorType.fromFirstOccurrenceOf ("builtin:", false, false);
    return {};
}

std::unique_ptr<juce::AudioProcessor> createProcessorForType (const juce::String& processorType)
{
    auto typeId = builtinTypeIdFrom (processorType);
    if (typeId.isNotEmpty())
        return createBuiltin (typeId);
    return nullptr; // plugin hosting: M4
}

void registerCoreBuiltins()
{
    fx::registerFxBuiltins();
    registerBuiltin ({TestToneInstrument::kTypeId, "Test Tone", "Utility", ProcessorKind::Instrument,
                      [] { return std::make_unique<TestToneInstrument>(); }});
}
} // namespace syntra
