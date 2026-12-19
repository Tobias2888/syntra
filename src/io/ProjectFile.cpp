#include "io/ProjectFile.h"

#include "model/Migrations.h"

#include "io/Flp.h"

#include "engine/BuiltinProcessor.h"

#include <cstring>
#include <map>
#include <set>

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

    for (const Channel& channel : project.getChannels())
    {
        int index = 0;
        for (MidiEffect& effect : channel.getMidiEffects())
        {
            juce::AudioProcessor* processor = engine.getMidiEffectProcessor (channel.getId(), index++);
            if (processor != nullptr)
            {
                effect.setProcessorState (encodeProcessorState (*processor), nullptr);
            }
        }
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
    constexpr const char* kSamplesFolder = "samples/";

    bool looksLikeSamplePath (const juce::String& value)
    {
        if (value.isEmpty() || value.length() > 4096 || value.containsChar ('\n'))
            return false;
        if (value.startsWith (kSamplesFolder))
            return true;
        return juce::File::isAbsolutePath (value); // also files that are gone: loading looks for them again
    }

    /** Rewrites file paths among the properties of `tree` and its children. */
    bool mapProperties (juce::ValueTree tree, const std::function<juce::String (const juce::String&)>& fn)
    {
        bool changed = false;
        for (int i = 0; i < tree.getNumProperties(); ++i)
        {
            const auto name = tree.getPropertyName (i);
            const auto value = tree[name].toString();
            if (!tree[name].isString() || !looksLikeSamplePath (value))
                continue;
            const auto replacement = fn (value);
            if (replacement != value)
            {
                tree.setProperty (name, replacement, nullptr);
                changed = true;
            }
        }
        for (auto child : tree)
            changed = mapProperties (child, fn) || changed;
        return changed;
    }

    /** The EXTRA part of a built-in processor's state holds its file paths (sampler, multisampler ...). */
    juce::String mapProcessorState (const juce::String& base64, const std::function<juce::String (const juce::String&)>& fn)
    {
        juce::MemoryBlock data;
        if (base64.isEmpty() || !data.fromBase64Encoding (base64))
            return base64;
        auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
        if (xml == nullptr || !xml->hasTagName ("SYNTRA_PROCESSOR"))
            return base64;
        auto root = juce::ValueTree::fromXml (*xml);
        auto extra = root.getChildWithName ("EXTRA");
        if (!extra.isValid() || !mapProperties (extra, fn))
            return base64;
        juce::MemoryBlock out;
        if (auto newXml = root.createXml())
            juce::AudioProcessor::copyXmlToBinary (*newXml, out);
        return out.toBase64Encoding();
    }
} // namespace

void forEachSamplePath (juce::ValueTree project, const std::function<juce::String (const juce::String&)>& fn)
{
    for (auto file : project.getChildWithName (ids::AUDIO_FILES))
    {
        const auto path = file[ids::path].toString();
        if (path.isNotEmpty())
            if (const auto mapped = fn (path); mapped != path)
                file.setProperty (ids::path, mapped, nullptr);
    }
    auto mapState = [&] (juce::ValueTree t)
    {
        const auto state = t[ids::processorState].toString();
        if (const auto mapped = mapProcessorState (state, fn); mapped != state)
            t.setProperty (ids::processorState, mapped, nullptr);
    };
    for (auto ch : project.getChildWithName (ids::CHANNELS))
        mapState (ch);
    for (auto ins : project.getChildWithName (ids::MIXER))
        for (auto slot : ins)
            if (slot.hasType (ids::SLOT))
                mapState (slot);
}

juce::File getCollectedSamplesFolder (const juce::File& projectFile)
{
    const auto name = juce::File::createLegalFileName (projectFile.getFileNameWithoutExtension()) + "-" +
                      juce::String::toHexString (projectFile.getFullPathName().hashCode64());
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("SYNTRA")
        .getChildFile ("Collected samples")
        .getChildFile (name);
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

juce::Result saveProject (Project& project, const juce::File& file, EngineFacade* engine, const SaveOptions& options, SaveReport* report)
{
    if (file.hasFileExtension ("flp"))
        return juce::Result::fail ("SYNTRA does not write FL Studio projects; save as .snt instead");
    if (engine != nullptr)
        storeProcessorStates (project, *engine);

    // with "collect", the saved copy points to samples/<name> inside the file; the open project keeps its paths
    SaveReport localReport;
    auto& rep = report != nullptr ? *report : localReport;
    rep = {};
    std::map<juce::String, juce::String> collected; // absolute path -> name inside the archive
    juce::String xml;
    if (options.collectSamples)
    {
        auto copy = project.getStateCopy();
        std::set<juce::String> usedNames;
        forEachSamplePath (copy,
                           [&] (const juce::String& path) -> juce::String
                           {
                               const juce::File source (juce::File::isAbsolutePath (path) ? path : juce::String());
                               if (source.isDirectory())
                                   return path; // a folder setting, not a sample
                               if (!source.existsAsFile())
                               {
                                   if (!path.startsWith (kSamplesFolder))
                                       rep.missing.addIfNotAlreadyThere (path);
                                   return path;
                               }
                               auto it = collected.find (source.getFullPathName());
                               if (it == collected.end())
                               {
                                   auto name = juce::File::createLegalFileName (source.getFileName());
                                   for (int n = 2; usedNames.count (name.toLowerCase()) > 0; ++n)
                                       name =
                                           source.getFileNameWithoutExtension() + " (" + juce::String (n) + ")" + source.getFileExtension();
                                   usedNames.insert (name.toLowerCase());
                                   it = collected.emplace (source.getFullPathName(), juce::String (kSamplesFolder) + name).first;
                                   rep.collected.add (source.getFullPathName());
                               }
                               return it->second;
                           });
        if (auto x = copy.createXml())
        {
            getProjectFormat().stamp (*x);
            xml = x->toString();
        }
    }
    else
        xml = project.toXmlString();
    if (xml.isEmpty())
        return juce::Result::fail ("Could not serialise the project");

    if (!file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create folder " + file.getParentDirectory().getFullPathName());

    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream out (temp.getFile());
        if (!out.openedOk())
            return juce::Result::fail ("Could not write " + temp.getFile().getFullPathName());

        juce::ZipFile::Builder zip;
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (xml.toRawUTF8(), xml.getNumBytesAsUTF8(), true), 9, "project.xml",
                      juce::Time::getCurrentTime());
        for (auto& [source, name] : collected)
            zip.addFile (juce::File (source), 0, name); // audio does not compress well; storing is fast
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
    juce::File unpacked; // collected samples, unpacked
    if (zip.getNumEntries() > 0)
    {
        const bool isCollected = zip.getEntry ("samples/index.xml") == nullptr;
        for (int i = 0; isCollected && i < zip.getNumEntries(); ++i)
        {
            const auto* sample = zip.getEntry (i);
            if (!sample->filename.startsWith (kSamplesFolder) || sample->filename.endsWithChar ('/'))
                continue;
            if (unpacked == juce::File())
                unpacked = getCollectedSamplesFolder (file);
            const auto target = unpacked.getChildFile (sample->filename.substring ((int) std::strlen (kSamplesFolder)));
            if (!target.isAChildOf (unpacked))
                continue; // a crafted archive with ".." in a name
            if (target.existsAsFile() && target.getSize() == (juce::int64) sample->uncompressedSize)
                continue; // unpacked before
            target.getParentDirectory().createDirectory();
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            if (in != nullptr)
                if (juce::FileOutputStream out (target); out.openedOk())
                    out.writeFromInputStream (*in, -1);
        }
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
    if (project == nullptr)
        return nullptr;

    restoreSounds (*project, zip, findMoved);
    // samples: collected ones from the unpacked folder; missing ones next to the project (it may have been moved)
    const auto folder = file.getParentDirectory();
    forEachSamplePath (project->getState(),
                       [&] (const juce::String& path) -> juce::String
                       {
                           if (path.startsWith (kSamplesFolder))
                           {
                               const auto relative = path.substring ((int) std::strlen (kSamplesFolder));
                               for (auto& base : {unpacked, folder.getChildFile ("samples")})
                                   if (base != juce::File() && base.getChildFile (relative).existsAsFile())
                                       return base.getChildFile (relative).getFullPathName();
                               return path;
                           }
                           if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
                               return path;
                           const auto name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
                           juce::Array<juce::File> candidates{folder.getChildFile (name),
                                                              folder.getChildFile ("samples").getChildFile (name)};
                           if (!juce::File::isAbsolutePath (path))
                               candidates.insert (0, folder.getChildFile (path));
                           for (auto& candidate : candidates)
                               if (name.isNotEmpty() && candidate.existsAsFile())
                                   return candidate.getFullPathName();
                           return path;
                       });
    project->getUndoManager().clearUndoHistory();
    return project;
}

bool isNewerProject (const juce::File& file)
{
    juce::ZipFile zip (file);
    const juce::ZipFile::ZipEntry* entry = zip.getEntry ("project.xml");
    const std::unique_ptr<juce::InputStream> stream (entry != nullptr ? zip.createStreamForEntry (*entry) : nullptr);
    const juce::String text = stream != nullptr ? stream->readEntireStreamAsString() : file.loadFileAsString();
    const std::unique_ptr<juce::XmlElement> xml = juce::XmlDocument (text).getDocumentElement (true);
    return xml != nullptr && getProjectFormat().isNewer (juce::ValueTree::fromXml (*xml));
}

// ---- Autosaver -----------------------------------------------------------------------------------
Autosaver::Autosaver (Project& p, EngineFacade* e, juce::File dir, int intervalSeconds)
    : project (p), engine (e), directory (std::move (dir))
{
    project.getState().addListener (this);
    setInterval (intervalSeconds);
}

Autosaver::~Autosaver()
{
    stopTimer();
    project.getState().removeListener (this);
}

void Autosaver::setInterval (int seconds)
{
    if (seconds <= 0)
    {
        stopTimer();
        return;
    }

    startTimer (seconds * 1000);
}

juce::File Autosaver::getAutosaveFile() const
{
    auto name = juce::File::createLegalFileName (project.getName().isNotEmpty() ? project.getName() : juce::String ("Untitled"));
    return directory.getChildFile (name + "-autosave" + kProjectExtension);
}

juce::File Autosaver::saveIfNeeded()
{
    if (!dirty || (isNeeded != nullptr && !isNeeded()))
        return {};
    const auto file = getAutosaveFile();
    const auto result = saveProject (project, file, engine, SoundStorage::LinksOnly);
    if (result.failed())
    {
        juce::Logger::writeToLog ("Autosave failed: " + result.getErrorMessage());
        return {};
    }
    if (lastFile != file)
        lastFile.deleteFile();
    lastFile = file;
    dirty = false;
    juce::NullCheckedInvocation::invoke (onSaved, file);
    return file;
}

void Autosaver::discard()
{
    if (lastFile != juce::File())
        lastFile.deleteFile();
    lastFile = juce::File();
    dirty = false;
}
} // namespace syntra::io
