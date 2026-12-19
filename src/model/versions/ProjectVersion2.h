#pragma once

#include "model/FileFormat.h"

namespace syntra
{
class ProjectVersion2 final : public FileVersion
{
public:
    int getNumber() const override { return 2; }
    juce::Result upgrade (juce::ValueTree&) const override { return juce::Result::ok(); }
};
} // namespace syntra
