#pragma once

#include "model/Model.h"

#include <optional>

namespace syntra
{
enum class ImportKind
{
    Midi,
    SheetMusic,
    FlStudio,
    Sound
};

struct ImportResult
{
    juce::Result result = juce::Result::ok();
    juce::String patternId;
    bool usesInstruments = false;
    juce::StringArray notices;
};

std::optional<ImportKind> findImportKind (const juce::File& file);
bool isImportedSong (const juce::File& file);
juce::String getSongWildcard();
juce::String getImportWildcard();

ImportResult importNotes (Project& project, const juce::File& file, juce::UndoManager* undo);
std::unique_ptr<Project> importSong (const juce::File& file, ImportResult& result);
} // namespace syntra
