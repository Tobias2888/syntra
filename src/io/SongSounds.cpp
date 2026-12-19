#include "io/SongSounds.h"

#include "engine/BuiltinProcessor.h"

#include <juce_cryptography/juce_cryptography.h>

#include <map>

namespace syntra::io
{
namespace
{
    constexpr juce::int64 kLargestArchive = 2000000000;
    constexpr int kHashLength = 32;
    const juce::String kIndexEntry ("samples/index.xml");
    const juce::String kSamplerType ("builtin:sampler");
    const juce::String kKeySoundsType ("builtin:multisampler");
    constexpr int kNumKeySounds = 12;
    const juce::String kExtra ("EXTRA");
    const juce::String kFile ("file");

    struct HashedFile
    {
        juce::int64 size = 0;
        juce::int64 modified = 0;
        juce::String hash;
    };

    struct SharedState
    {
        juce::CriticalSection lock;
        juce::File folder;
        std::map<juce::String, HashedFile> hashes;
    };

    SharedState& getShared()
    {
        static SharedState shared;
        return shared;
    }

    juce::String getHash (const juce::File& file)
    {
        const juce::int64 size = file.getSize();
        const juce::int64 modified = file.getLastModificationTime().toMilliseconds();
        SharedState& shared = getShared();
        const juce::ScopedLock scope (shared.lock);
        HashedFile& known = shared.hashes[file.getFullPathName()];
        if (known.hash.isEmpty() || known.size != size || known.modified != modified)
        {
            known = {size, modified, juce::MD5 (file).toHexString()};
        }
        return known.hash;
    }

    juce::String getComputerId()
    {
        const juce::File file = getSoundFolder().getChildFile ("computer.txt");
        const juce::String known = file.loadFileAsString().trim();
        if (known.isNotEmpty())
            return known;

        const juce::String created = juce::Uuid().toString();
        file.create();
        file.replaceWithText (created);
        return created;
    }

    std::unique_ptr<juce::XmlElement> readSamplerState (const Channel& channel)
    {
        juce::MemoryBlock state;
        const bool hasSounds = channel.getProcessorType() == kSamplerType || channel.getProcessorType() == kKeySoundsType;
        if (!hasSounds || !state.fromBase64Encoding (channel.getProcessorState()))
            return nullptr;

        return juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    }

    juce::StringArray getPathAttributes()
    {
        juce::StringArray names{kFile};
        for (int i = 0; i < kNumKeySounds; ++i)
        {
            names.add ("key" + juce::String (i));
        }
        return names;
    }

    juce::StringArray getSamplerPaths (const juce::XmlElement* state)
    {
        const juce::XmlElement* extra = state != nullptr ? state->getChildByName (kExtra) : nullptr;
        juce::StringArray paths;
        for (const juce::String& name : getPathAttributes())
        {
            paths.addIfNotAlreadyThere (extra != nullptr ? extra->getStringAttribute (name) : juce::String());
        }
        paths.removeEmptyStrings();
        return paths;
    }

    juce::String getFileName (const juce::String& path)
    {
        const juce::String name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
        return juce::File::createLegalFileName (name);
    }

    std::unique_ptr<juce::XmlElement> readIndex (juce::ZipFile& archive)
    {
        const juce::ZipFile::ZipEntry* entry = archive.getEntry (kIndexEntry);
        const std::unique_ptr<juce::InputStream> stream (entry != nullptr ? archive.createStreamForEntry (*entry) : nullptr);
        return stream != nullptr ? juce::parseXML (stream->readEntireStreamAsString()) : nullptr;
    }

    bool isExisting (const juce::String& path) { return juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile(); }

    juce::File unpack (juce::ZipFile& archive, const juce::XmlElement& sound)
    {
        const juce::String hash = sound.getStringAttribute ("hash");
        const juce::String name = getFileName (sound.getStringAttribute ("path"));
        if (hash.length() != kHashLength || !hash.containsOnly ("0123456789abcdef") || name.isEmpty())
            return {};

        const juce::File target = getSoundFolder().getChildFile (hash).getChildFile (name);
        if (target.existsAsFile() && getHash (target) == hash)
            return target;

        const juce::ZipFile::ZipEntry* entry = archive.getEntry (sound.getStringAttribute ("entry"));
        const std::unique_ptr<juce::InputStream> stream (entry != nullptr ? archive.createStreamForEntry (*entry) : nullptr);
        if (stream == nullptr || target.getParentDirectory().createDirectory().failed())
            return {};

        const juce::TemporaryFile temporary (target);
        {
            juce::FileOutputStream output (temporary.getFile());
            if (output.failedToOpen() || output.writeFromInputStream (*stream, entry->uncompressedSize) != entry->uncompressedSize)
                return {};
        }
        if (juce::MD5 (temporary.getFile()).toHexString() != hash || !temporary.overwriteTargetFileWithTemporary())
            return {};

        return target;
    }

    void replacePaths (Project& project, const std::map<juce::String, juce::String>& replacements)
    {
        for (AudioFile& sound : project.getAudioFiles())
        {
            const std::map<juce::String, juce::String>::const_iterator found = replacements.find (sound.getPath());
            if (found != replacements.end())
            {
                sound.setPath (found->second, nullptr);
            }
        }
        for (Channel& channel : project.getChannels())
        {
            const std::unique_ptr<juce::XmlElement> state = readSamplerState (channel);
            juce::XmlElement* extra = state != nullptr ? state->getChildByName (kExtra) : nullptr;
            bool isChanged = false;
            for (const juce::String& name : getPathAttributes())
            {
                const juce::String path = extra != nullptr ? extra->getStringAttribute (name) : juce::String();
                const std::map<juce::String, juce::String>::const_iterator found = replacements.find (path);
                if (path.isNotEmpty() && found != replacements.end())
                {
                    extra->setAttribute (name, found->second);
                    isChanged = true;
                }
            }
            if (!isChanged)
                continue;

            juce::MemoryBlock block;
            juce::AudioProcessor::copyXmlToBinary (*state, block);
            channel.setProcessorState (block.toBase64Encoding(), nullptr);
        }
    }
} // namespace

void setSoundFolder (const juce::File& folder)
{
    SharedState& shared = getShared();
    const juce::ScopedLock scope (shared.lock);
    shared.folder = folder;
}

juce::File getSoundFolder()
{
    SharedState& shared = getShared();
    const juce::ScopedLock scope (shared.lock);
    if (shared.folder != juce::File())
        return shared.folder;

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Song sounds");
}

juce::StringArray findSoundPaths (const Project& project)
{
    juce::StringArray paths;
    for (const Clip& clip : project.getClips())
    {
        const AudioFile sound = clip.getKind() == "audio" ? project.findAudioFile (clip.getRefId()) : AudioFile();
        if (sound.isValid())
        {
            paths.addIfNotAlreadyThere (sound.getPath());
        }
    }
    for (const Channel& channel : project.getChannels())
    {
        paths.mergeArray (getSamplerPaths (readSamplerState (channel).get()));
    }
    paths.removeEmptyStrings();
    return paths;
}

void addSounds (juce::ZipFile::Builder& archive, const juce::StringArray& paths, const juce::File& previousSong, bool includesAll)
{
    if (paths.isEmpty())
        return;

    juce::ZipFile previous (previousSong);
    const std::unique_ptr<juce::XmlElement> previousIndex = readIndex (previous);
    juce::XmlElement index ("SOUNDS");
    index.setAttribute ("computer", getComputerId());
    juce::int64 total = 0;
    for (const juce::String& path : paths)
    {
        const juce::String entryName = "samples/" + juce::String (index.getNumChildElements() + 1) + "-" + getFileName (path);
        if (isExisting (path))
        {
            const juce::File file = juce::File (path).withSymbolicLinksResolved();
            if (!includesAll || !file.hasReadAccess() || total + file.getSize() > kLargestArchive)
                continue;

            total += file.getSize();
            archive.addFile (file, 0, entryName);
            juce::XmlElement* sound = index.createNewChildElement ("SOUND");
            sound->setAttribute ("path", path);
            sound->setAttribute ("entry", entryName);
            sound->setAttribute ("hash", getHash (file));
            continue;
        }

        const juce::XmlElement* kept = previousIndex != nullptr ? previousIndex->getChildByAttribute ("path", path) : nullptr;
        const juce::ZipFile::ZipEntry* entry = kept != nullptr ? previous.getEntry (kept->getStringAttribute ("entry")) : nullptr;
        const std::unique_ptr<juce::InputStream> stream (entry != nullptr ? previous.createStreamForEntry (*entry) : nullptr);
        if (stream == nullptr || total + entry->uncompressedSize > kLargestArchive)
            continue;

        juce::MemoryBlock data;
        stream->readIntoMemoryBlock (data);
        total += static_cast<juce::int64> (data.getSize());
        archive.addEntry (std::make_unique<juce::MemoryInputStream> (std::move (data)), 0, entryName, entry->fileTime);
        juce::XmlElement* sound = index.createNewChildElement ("SOUND");
        sound->setAttribute ("path", path);
        sound->setAttribute ("entry", entryName);
        sound->setAttribute ("hash", kept->getStringAttribute ("hash"));
    }
    if (index.getNumChildElements() == 0)
        return;

    const juce::String text = index.toString();
    archive.addEntry (std::make_unique<juce::MemoryInputStream> (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 9, kIndexEntry,
                      juce::Time::getCurrentTime());
}

void restoreSounds (Project& project, juce::ZipFile& archive, const SoundFinder& findMoved)
{
    const std::unique_ptr<juce::XmlElement> index = readIndex (archive);
    if (index == nullptr)
        return;

    const juce::StringArray used = findSoundPaths (project);
    const bool isSameComputer = index->getStringAttribute ("computer") == getComputerId();
    std::map<juce::String, juce::String> replacements;
    for (const juce::XmlElement* sound : index->getChildIterator())
    {
        const juce::String path = sound->getStringAttribute ("path");
        if (!used.contains (path))
            continue;
        if (isExisting (path) && (isSameComputer || getHash (juce::File (path)) == sound->getStringAttribute ("hash")))
            continue;
        if (isSameComputer && findMoved != nullptr && juce::File::isAbsolutePath (path) && findMoved (juce::File (path)).existsAsFile())
            continue;

        const juce::File unpacked = unpack (archive, *sound);
        if (unpacked != juce::File())
        {
            replacements[path] = unpacked.getFullPathName();
        }
    }
    if (!replacements.empty())
    {
        replacePaths (project, replacements);
    }
}
} // namespace syntra::io
