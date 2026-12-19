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

struct SaveOptions
{
    /** "Collect & save": copy every sample the project uses (audio clips, samples of built-in instruments) into the
        .snt file, so it opens complete on another computer. */
    bool collectSamples = false;
};

struct SaveReport
{
    juce::StringArray collected; // sample files copied into the project file
    juce::StringArray missing;   // referenced but not found (left as they are)
};

juce::Result saveProject (Project&, const juce::File& file, EngineFacade* engine, const SaveOptions&, SaveReport* report = nullptr);

/** Loads and migrates a project. Returns nullptr and sets `error` on failure. Collected samples are unpacked
    into getCollectedSamplesFolder (file). Sample paths that do not exist are looked for relative to the project,
    in its folder and in its samples folder (by file name). */
std::unique_ptr<Project> loadProject (const juce::File& file, juce::String& error, const SoundFinder& findMoved = {});

bool isNewerProject (const juce::File& file);

/** Where the samples collected inside a project file are unpacked when it is opened. */
juce::File getCollectedSamplesFolder (const juce::File& projectFile);

/** Calls `fn` for every sample path in a project tree (AUDIO_FILE paths and file paths in the extra state of
    built-in processors). `fn` may return a new path to store, or the same one. */
void forEachSamplePath (juce::ValueTree project, const std::function<juce::String (const juce::String&)>& fn);

/** Watches a project and saves a copy to `directory` every `intervalSeconds` if it changed. */
class Autosaver final : private juce::Timer, private juce::ValueTree::Listener
{
public:
    Autosaver (Project&, EngineFacade*, juce::File directory, int intervalSeconds = 120);
    ~Autosaver() override;

    /** Saves now if there are unsaved changes. Returns the file written, or {} if nothing was saved. */
    juce::File saveIfNeeded();
    juce::File getAutosaveFile() const;
    void setInterval (int seconds);
    void discard();
    void markDirty() { dirty = true; }

    std::function<bool()> isNeeded;
    std::function<void (const juce::File&)> onSaved;

private:
    void timerCallback() override { saveIfNeeded(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { dirty = true; }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { dirty = true; }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { dirty = true; }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { dirty = true; }

    Project& project;
    EngineFacade* engine;
    juce::File directory;
    juce::File lastFile;
    bool dirty = false;
};
} // namespace syntra::io
