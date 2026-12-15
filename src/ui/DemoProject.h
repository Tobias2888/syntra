#pragma once

#include "model/Model.h"

namespace syntra
{
std::unique_ptr<Project> createEmptyProject();
std::unique_ptr<Project> createDemoProject (const juce::File& drumKit = {});
} // namespace syntra
