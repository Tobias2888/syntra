#include "content/PackLibrary.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace syntra
{
namespace
{
    constexpr juce::int64 kLargestPack = 2000000000;
    constexpr juce::int64 kLargestDescription = 4000000;

    bool isPlayable (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (file.existsAsFile() ? formats.createReaderFor (file) : nullptr);
        return reader != nullptr && reader->lengthInSamples > 0;
    }

    bool hasSoundExtension (const juce::String& entry)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        return juce::File::createFileWithoutCheckingPath (entry).hasFileExtension (
            formats.getWildcardForAllFormats().removeCharacters ("*"));
    }

    juce::Result failDamaged() { return juce::Result::fail (TRANS ("The file is damaged or was not made by SYNTRA.")); }
} // namespace

PackLibrary::PackLibrary() { load(); }

PackLibrary& PackLibrary::getInstance()
{
    static PackLibrary library;
    return library;
}

juce::File PackLibrary::getDefaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Packs");
}

void PackLibrary::setFolder (const juce::File& newFolder)
{
    folder = newFolder;
    load();
    sendChangeMessage();
}

void PackLibrary::load()
{
    packs.clear();
    for (const juce::File& directory : folder.findChildFiles (juce::File::findDirectories, false))
    {
        juce::String error;
        std::optional<SoundPack> pack = SoundPack::fromXml (directory.getChildFile (kPackDescription).loadFileAsString(), error);
        if (!pack.has_value() || pack->id != directory.getFileName())
            continue;

        pack->folder = directory;
        packs.push_back (std::move (*pack));
    }
    std::sort (packs.begin(), packs.end(),
               [] (const SoundPack& first, const SoundPack& second) { return first.name.compareNatural (second.name) < 0; });
}

const SoundPack* PackLibrary::find (const juce::String& id) const { return const_cast<PackLibrary*> (this)->findEditable (id); }

SoundPack* PackLibrary::findEditable (const juce::String& id)
{
    const std::vector<SoundPack>::iterator found =
        std::find_if (packs.begin(), packs.end(), [&id] (const SoundPack& pack) { return pack.id == id; });
    return found != packs.end() ? &*found : nullptr;
}

bool PackLibrary::store (const SoundPack& pack) const
{
    return pack.folder.createDirectory().wasOk() && pack.folder.getChildFile (kPackDescription).replaceWithText (pack.toXml());
}

juce::String PackLibrary::findFreeName (const juce::String& name) const
{
    const auto isTaken = [this] (const juce::String& candidate)
    { return std::any_of (packs.begin(), packs.end(), [&candidate] (const SoundPack& pack) { return pack.name == candidate; }); };
    juce::String candidate = name;
    for (int number = 2; isTaken (candidate); ++number)
    {
        candidate = name + " " + juce::String (number);
    }
    return candidate;
}

juce::String PackLibrary::create (const juce::String& name)
{
    SoundPack pack;
    pack.id = juce::Uuid().toString();
    pack.name = findFreeName (name);
    pack.folder = folder.getChildFile (pack.id);
    if (!store (pack))
        return {};

    const juce::String id = pack.id;
    packs.push_back (std::move (pack));
    sendChangeMessage();
    return id;
}

void PackLibrary::change (const juce::String& id, const std::function<void (SoundPack&)>& edit)
{
    SoundPack* pack = findEditable (id);
    if (pack == nullptr)
        return;

    edit (*pack);
    store (*pack);
    sendChangeMessage();
}

void PackLibrary::remove (const juce::String& id)
{
    const SoundPack* pack = find (id);
    if (pack == nullptr)
        return;

    pack->folder.deleteRecursively();
    std::erase_if (packs, [&id] (const SoundPack& other) { return other.id == id; });
    sendChangeMessage();
}

juce::String PackLibrary::copyInto (const SoundPack& pack, const juce::File& file, const juce::String& subfolder)
{
    if (!isPlayable (file))
        return {};

    const juce::File directory = pack.folder.getChildFile (subfolder);
    const juce::String legalName = juce::File::createLegalFileName (file.getFileNameWithoutExtension()).replaceCharacter ('.', '_').trim();
    const juce::String name = legalName.isNotEmpty() ? legalName : juce::String ("Sound");
    if (directory.createDirectory().failed())
        return {};

    const juce::File target = directory.getNonexistentChildFile (name, file.getFileExtension(), true);
    return file.copyFileTo (target) ? subfolder + "/" + target.getFileName() : juce::String();
}

juce::String PackLibrary::addInstrument (const juce::String& id, const juce::String& name)
{
    const juce::String instrumentId = juce::Uuid().toString();
    change (id, [&] (SoundPack& pack) { pack.instruments.push_back ({instrumentId, name, false, {}}); });
    return instrumentId;
}

int PackLibrary::addSounds (const juce::String& id, const juce::Array<juce::File>& files)
{
    int numAdded = 0;
    change (id,
            [&files, &numAdded] (SoundPack& pack)
            {
                for (const juce::File& file : files)
                {
                    const juce::String entry = copyInto (pack, file, "sounds");
                    if (entry.isNotEmpty())
                    {
                        pack.sounds.add (entry);
                        ++numAdded;
                    }
                }
                pack.sounds.sortNatural();
            });
    return numAdded;
}

bool PackLibrary::setKeySound (const juce::String& id, const juce::String& instrumentId, int key, const juce::File& file)
{
    bool isSet = false;
    change (id,
            [&] (SoundPack& pack)
            {
                PackInstrument* instrument = pack.findInstrument (instrumentId);
                if (instrument == nullptr || !juce::isPositiveAndBelow (key, KeySounds::kNumKeys))
                    return;

                const juce::String entry = file != juce::File() ? copyInto (pack, file, "instruments/" + instrumentId) : juce::String();
                if (file != juce::File() && entry.isEmpty())
                    return;

                instrument->files[static_cast<size_t> (key)] = entry;
                isSet = true;
            });
    return isSet;
}

juce::Result PackLibrary::exportPack (const juce::String& id, const juce::File& target) const
{
    const SoundPack* pack = find (id);
    if (pack == nullptr || pack->isEmpty())
        return juce::Result::fail (TRANS ("The pack is empty."));

    const juce::String description = pack->toXml();
    juce::ZipFile::Builder archive;
    archive.addEntry (std::make_unique<juce::MemoryInputStream> (description.toRawUTF8(), description.getNumBytesAsUTF8(), true), 9,
                      kPackDescription, juce::Time::getCurrentTime());
    for (const juce::String& entry : pack->getEntries())
    {
        const juce::File file = pack->getFile (entry);
        if (!file.existsAsFile())
            return juce::Result::fail (TRANS ("A sound of the pack is missing:") + "\n" + file.getFileName());

        archive.addFile (file, 0, entry);
    }

    const juce::TemporaryFile temporary (target);
    {
        juce::FileOutputStream output (temporary.getFile());
        if (output.failedToOpen() || !archive.writeToStream (output, nullptr))
            return juce::Result::fail (TRANS ("The file could not be written."));
    }
    return temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok()
                                                        : juce::Result::fail (TRANS ("The file could not be written."));
}

std::optional<SoundPack> PackLibrary::readPack (const juce::File& file, juce::String& error)
{
    juce::ZipFile archive (file);
    const juce::ZipFile::ZipEntry* entry = archive.getEntry (kPackDescription);
    const std::unique_ptr<juce::InputStream> stream (entry != nullptr ? archive.createStreamForEntry (*entry) : nullptr);
    if (stream == nullptr || entry->uncompressedSize > kLargestDescription)
    {
        error = failDamaged().getErrorMessage();
        return std::nullopt;
    }

    juce::MemoryBlock text;
    stream->readIntoMemoryBlock (text, static_cast<juce::pointer_sized_int> (kLargestDescription));
    return SoundPack::fromXml (text.toString(), error);
}

juce::Result PackLibrary::importPack (const juce::File& file)
{
    juce::String error;
    std::optional<SoundPack> pack = readPack (file, error);
    if (!pack.has_value())
        return juce::Result::fail (error);

    juce::ZipFile archive (file);
    juce::int64 total = 0;
    for (const juce::String& name : pack->getEntries())
    {
        const juce::ZipFile::ZipEntry* entry = archive.getEntry (name);
        total += entry != nullptr ? entry->uncompressedSize : 0;
        if (entry == nullptr || entry->uncompressedSize < 0 || total > kLargestPack || !hasSoundExtension (name))
            return failDamaged();
    }

    const juce::File unpacked = folder.getChildFile ("import-" + juce::Uuid().toString());
    const juce::ScopeGuard cleanUp{[&unpacked] { unpacked.deleteRecursively(); }};
    for (const juce::String& name : pack->getEntries())
    {
        const juce::ZipFile::ZipEntry* entry = archive.getEntry (name);
        const std::unique_ptr<juce::InputStream> stream (archive.createStreamForEntry (*entry));
        const juce::File target = unpacked.getChildFile (name);
        if (stream == nullptr || !target.isAChildOf (unpacked) || target.getParentDirectory().createDirectory().failed())
            return failDamaged();

        juce::FileOutputStream output (target);
        if (output.failedToOpen() || output.writeFromInputStream (*stream, entry->uncompressedSize) != entry->uncompressedSize)
            return juce::Result::fail (TRANS ("The file could not be written."));
    }

    pack->folder = folder.getChildFile (pack->id);
    for (const juce::String& name : pack->getEntries())
    {
        const juce::File target = pack->getFile (name);
        if (target.getParentDirectory().createDirectory().failed() || !unpacked.getChildFile (name).moveFileTo (target))
            return juce::Result::fail (TRANS ("The file could not be written."));
    }
    if (!store (*pack))
        return juce::Result::fail (TRANS ("The file could not be written."));

    load();
    sendChangeMessage();
    return juce::Result::ok();
}
} // namespace syntra
