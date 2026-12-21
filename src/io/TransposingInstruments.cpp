#include "io/TransposingInstruments.h"

#include "engine/BuiltinProcessor.h"
#include "engine/ProcessorRegistry.h"

namespace syntra::io
{
namespace
{
    constexpr int kDrumBank = 128;
    const juce::String kSampledInstrumentType = makeBuiltinProcessorType ("multisampler");

    const juce::String kFlat = juce::CharPointer_UTF8 ("\xe2\x99\xad");
} // namespace

InstrumentTransposition findTransposition (int gmProgram)
{
    const auto octaveDown = InstrumentTransposition{-12, -7, {}};
    const auto octaveUp = InstrumentTransposition{12, 7, {}};
    const auto inBFlat = InstrumentTransposition{-2, -1, "B" + kFlat};
    const auto inF = InstrumentTransposition{-7, -4, "F"};
    switch (gmProgram)
    {
    case 8:  // celesta
    case 13: // xylophone
    case 72: // piccolo
        return octaveUp;
    case 9: // glockenspiel
        return {24, 14, {}};
    case 24:
    case 25:
    case 26:
    case 27:
    case 28:
    case 29:
    case 30:
    case 31: // guitars
    case 32:
    case 33:
    case 34:
    case 35:
    case 36:
    case 37: // basses (not the synth basses)
    case 43: // contrabass
        return octaveDown;
    case 56: // trumpet
    case 59: // muted trumpet
    case 64: // soprano sax
    case 71: // clarinet
        return inBFlat;
    case 60: // French horn
    case 69: // English horn
        return inF;
    case 65: // alto sax
        return {-9, -5, "E" + kFlat};
    case 66: // tenor sax: B flat, an octave lower
        return {-14, -8, "B" + kFlat};
    case 67: // baritone sax: E flat, an octave lower
        return {-21, -12, "E" + kFlat};
    default:
        return {};
    }
}

int findGmProgram (const Channel& channel)
{
    if (channel.getProcessorType() != kSampledInstrumentType)
        return -1;
    const juce::ValueTree extra = readExtraState (channel.getProcessorState());
    if (!extra.isValid() || !extra.hasProperty ("program"))
        return -1;
    const int program = juce::jlimit (0, 127, static_cast<int> (extra.getProperty ("program")));
    return static_cast<int> (extra.getProperty ("bank", 0)) == kDrumBank ? kDrumBank + program : program;
}

const std::vector<InstrumentTransposition>& getInstrumentKeys()
{
    static const std::vector<InstrumentTransposition> keys{{0, 0, {}},
                                                           {1, 1, "D" + kFlat},
                                                           {2, 1, "D"},
                                                           {-9, -5, "E" + kFlat},
                                                           {-8, -5, "E"},
                                                           {-7, -4, "F"},
                                                           {-6, -3, "G" + kFlat},
                                                           {-5, -3, "G"},
                                                           {-4, -2, "A" + kFlat},
                                                           {-3, -2, "A"},
                                                           {-2, -1, "B" + kFlat},
                                                           {-1, -1, "B"},
                                                           {12, 7, {}},
                                                           {-12, -7, {}},
                                                           {-14, -8, "B" + kFlat},
                                                           {-21, -12, "E" + kFlat}};
    return keys;
}

InstrumentTransposition findInstrumentKey (int chromatic)
{
    for (const InstrumentTransposition& key : getInstrumentKeys())
    {
        if (key.chromatic == chromatic)
            return key;
    }
    return {};
}

InstrumentTransposition findTransposition (const Channel& channel)
{
    const bool isSampled = channel.getProcessorType() == kSampledInstrumentType;
    const juce::ValueTree extra = isSampled ? readExtraState (channel.getProcessorState()) : juce::ValueTree();
    if (extra.isValid() && extra.hasProperty ("keySoundsName"))
        return findInstrumentKey (extra["transposition"]);

    return findTransposition (findGmProgram (channel));
}

int shiftKeySignature (int fifths, int shift)
{
    int result = fifths + shift;
    while (result > 7)
        result -= 12;
    while (result < -7)
        result += 12;
    return result;
}
} // namespace syntra::io
