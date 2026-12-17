#include "io/ProjectFile.h"

#include "io/Flp.h"

#include "engine/BuiltinProcessor.h"

namespace syntra::io
{
void storeProcessorStates (Project& project, EngineFacade& engine)
{
    for (auto& ch : project.getChannels())
        if (auto* p = engine.getChannelProcessor (ch.getId()))
        {
            const auto encoded = encodeProcessorState (*p);
            if (encoded != ch.getProcessorState())
                ch.setProcessorState (encoded, nullptr);
        }

    for (auto& ins : project.getInserts())
        for (auto& slot : ins.getSlots())
            if (auto* p = engine.getSlotProcessor (ins.getIndex(), slot.getIndex()))
            {
                const auto encoded = encodeProcessorState (*p);
                if (encoded != slot.getProcessorState())
                    slot.setProcessorState (encoded, nullptr);
            }
}

namespace
{
    juce::Result writeArchive (const juce::String& xml, const juce::StringArray& sounds, const juce::File& file, SoundStorage storage)
    {
        juce::TemporaryFile temp (file);
        {
            juce::FileOutputStream out (temp.getFile());
            if (!out.openedOk())
                return juce::Result::fail ("Could not write " + temp.getFile().getFullPathName());

            juce::ZipFile::Builder zip;
            zip.addEntry (std::make_unique<juce::MemoryInputStream> (xml.toRawUTF8(), xml.getNumBytesAsUTF8(), true), 9, "project.xml",
                          juce::Time::getCurrentTime());
            addSounds (zip, sounds, file, storage == SoundStorage::InSong);
            if (!zip.writeToStream (out, nullptr))
                return juce::Result::fail ("Could not write the project archive");
            out.flush();
            if (out.getStatus().failed())
                return out.getStatus();
        }

        if (!temp.overwriteTargetFileWithTemporary())
            return juce::Result::fail ("Could not replace " + file.getFullPathName());
        return juce::Result::ok();
    }
} // namespace

juce::Result saveProject (Project& project, const juce::File& file, EngineFacade* engine, SoundStorage storage)
{
    if (file.hasFileExtension ("flp"))
        return juce::Result::fail ("SYNTRA does not write FL Studio projects; save as .snt instead");
    if (engine != nullptr)
        storeProcessorStates (project, *engine);

    const auto xml = project.toXmlString();
    if (xml.isEmpty())
        return juce::Result::fail ("Could not serialise the project");

    if (!file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create folder " + file.getParentDirectory().getFullPathName());

    const juce::StringArray sounds = findSoundPaths (project);
    const juce::Result written = writeArchive (xml, sounds, file, storage);
    if (written.wasOk() || sounds.isEmpty() || storage == SoundStorage::LinksOnly)
        return written;

    return writeArchive (xml, {}, file, SoundStorage::LinksOnly);
}

std::unique_ptr<Project> loadProject (const juce::File& file, juce::String& error, const SoundFinder& findMoved)
{
    if (!file.existsAsFile())
    {
        error = "File not found: " + file.getFullPathName();
        return nullptr;
    }

    if (file.hasFileExtension ("flp"))
    {
        // FL Studio projects are imported (best effort); the result is a new, unsaved SYNTRA project
        FlpImportResult imported;
        auto project = importFlp (file, error, &imported);
        if (project != nullptr)
            for (auto& line : imported.log)
                DBG ("FLP import: " << line);
        return project;
    }

    juce::String xml;
    juce::ZipFile zip (file);
    if (zip.getNumEntries() > 0)
    {
        const auto* entry = zip.getEntry ("project.xml");
        if (entry == nullptr)
        {
            error = "The file is not a SYNTRA project (project.xml missing)";
            return nullptr;
        }
        std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*entry));
        if (in == nullptr)
        {
            error = "Could not read project.xml";
            return nullptr;
        }
        xml = in->readEntireStreamAsString();
    }
    else
    {
        xml = file.loadFileAsString(); // plain XML
    }

    std::unique_ptr<Project> project = Project::fromXmlString (xml, error);
    if (project != nullptr)
    {
        restoreSounds (*project, zip, findMoved);
    }
    return project;
}

// ---- Autosaver -----------------------------------------------------------------------------------
Autosaver::Autosaver (Project& p, EngineFacade* e, juce::File dir, int intervalSeconds)
    : project (p), engine (e), directory (std::move (dir))
{
    project.getState().addListener (this);
    startTimer (intervalSeconds * 1000);
}

Autosaver::~Autosaver()
{
    stopTimer();
    project.getState().removeListener (this);
}

juce::File Autosaver::getDefaultDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA").getChildFile ("autosave");
}

juce::File Autosaver::getAutosaveFile() const
{
    auto name = juce::File::createLegalFileName (project.getName().isNotEmpty() ? project.getName() : juce::String ("Untitled"));
    return directory.getChildFile (name + "-autosave" + kProjectExtension);
}

juce::File Autosaver::saveIfNeeded()
{
    if (!dirty)
        return {};
    const auto file = getAutosaveFile();
    const auto result = saveProject (project, file, engine, SoundStorage::LinksOnly);
    if (result.failed())
    {
        DBG ("Autosave failed: " << result.getErrorMessage());
        return {};
    }
    dirty = false;
    return file;
}
} // namespace syntra::io
