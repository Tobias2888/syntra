#pragma once

#include <juce_core/juce_core.h>

namespace syntra
{
struct SoundTarget
{
    enum class Kind
    {
        Clip,
        Channel,
        File
    };

    Kind kind = Kind::File;
    juce::String id;
};
} // namespace syntra
