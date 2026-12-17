#pragma once
// Saving and loading .snt project files (Session A).
// A .snt file is a zip archive containing `project.xml` (the model) and a `samples/` folder with the sounds it uses
// (SongSounds.h). Plain XML files are accepted on load too.

#include "engine/EngineFacade.h"
#include "io/SongSounds.h"
#include "model/Model.h"

namespace syntra::io
{
inline const juce::String kProjectExtension{".snt"};

enum class SoundStorage
{
    InSong,
    LinksOnly
};

/** Copies the current state of every channel's processor into the model (processorState), without
    undo. Call before saving or rendering from a live engine. */
void storeProcessorStates (Project&, EngineFacade&);

/** Writes the project atomically (temp file + rename). If `engine` is given, processor states are
    stored first. */
juce::Result saveProject (Project&, const juce::File& file, EngineFacade* engine = nullptr, SoundStorage storage = SoundStorage::InSong);

/** Loads and migrates a project. Returns nullptr and sets `error` on failure. */
std::unique_ptr<Project> loadProject (const juce::File& file, juce::String& error, const SoundFinder& findMoved = {});

/** Watches a project and saves a copy to `directory` every `intervalSeconds` if it changed. */
class Autosaver final : private juce::Timer, private juce::ValueTree::Listener
{
public:
    Autosaver (Project&, EngineFacade*, juce::File directory, int intervalSeconds = 120);
    ~Autosaver() override;

    /** Saves now if there are unsaved changes. Returns the file written, or {} if nothing was saved. */
    juce::File saveIfNeeded();
    juce::File getAutosaveFile() const;
    static juce::File getDefaultDirectory();

private:
    void timerCallback() override { saveIfNeeded(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { dirty = true; }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { dirty = true; }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { dirty = true; }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { dirty = true; }

    Project& project;
    EngineFacade* engine;
    juce::File directory;
    bool dirty = false;
};
} // namespace syntra::io
