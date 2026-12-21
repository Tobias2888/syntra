#pragma once

#include "model/FileFormat.h"

namespace syntra
{
class ProjectVersion4 final : public FileVersion
{
public:
    int getNumber() const override { return 4; }
    juce::Result upgrade (juce::ValueTree&) const override { return juce::Result::ok(); }
};
} // namespace syntra
