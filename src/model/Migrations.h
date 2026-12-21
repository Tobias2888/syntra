#pragma once
// CONTRACT FILE: project schema versioning. Every schema change bumps kSchemaVersion and adds
// a new class in src/model/versions (docs/FILE_FORMATS.md).

#include "model/FileFormat.h"

#include <juce_data_structures/juce_data_structures.h>

namespace syntra
{
inline constexpr int kSchemaVersion = 4;

const FileFormat& getProjectFormat();

/** Upgrades a PROJECT tree in place to kSchemaVersion. Fails for unknown/newer versions. */
juce::Result migrateProject (juce::ValueTree& project);
} // namespace syntra
