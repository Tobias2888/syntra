#include "content/SoundPack.h"

#include "content/versions/PackVersion2.h"

namespace syntra
{
namespace
{
    constexpr int kMaximumName = 100;

    bool isSafeId (const juce::String& id) { return id.isNotEmpty() && id.length() <= 64 && id.containsOnly ("0123456789abcdefABCDEF-"); }

    bool isSafeEntry (const juce::String& entry)
    {
        const bool isInside = entry.startsWith ("sounds/") || entry.startsWith ("instruments/");
        return isInside && !entry.contains ("..") && !entry.containsAnyOf ("\\:*?\"<>|");
    }
} // namespace

const FileFormat& getPackFormat()
{
    static const FileFormat format = []
    {
        std::vector<std::unique_ptr<FileVersion>> versions;
        versions.push_back (std::make_unique<PackVersion2>());
        return FileFormat ("PACK", "formatVersion", std::move (versions));
    }();
    return format;
}

PackInstrument* SoundPack::findInstrument (const juce::String& instrumentId)
{
    const std::vector<PackInstrument>::iterator found =
        std::find_if (instruments.begin(), instruments.end(),
                      [&instrumentId] (const PackInstrument& instrument) { return instrument.id == instrumentId; });
    return found != instruments.end() ? &*found : nullptr;
}

const PackInstrument* SoundPack::findInstrument (const juce::String& instrumentId) const
{
    return const_cast<SoundPack*> (this)->findInstrument (instrumentId);
}

KeySounds SoundPack::getKeySounds (const PackInstrument& instrument) const
{
    KeySounds result;
    result.name = instrument.name;
    result.playsToEnd = instrument.playsToEnd;
    result.transposition = instrument.transposition;
    for (size_t i = 0; i < instrument.files.size(); ++i)
    {
        result.files[i] = instrument.files[i].isNotEmpty() ? getFile (instrument.files[i]).getFullPathName() : juce::String();
    }
    return result;
}

juce::StringArray SoundPack::getEntries() const
{
    juce::StringArray entries = sounds;
    for (const PackInstrument& instrument : instruments)
    {
        for (const juce::String& file : instrument.files)
        {
            entries.addIfNotAlreadyThere (file);
        }
    }
    entries.removeEmptyStrings();
    return entries;
}

juce::String SoundPack::toXml() const
{
    juce::XmlElement root ("PACK");
    getPackFormat().stamp (root);
    root.setAttribute ("id", id);
    root.setAttribute ("name", name);
    root.setAttribute ("author", author);
    for (const juce::String& sound : sounds)
    {
        root.createNewChildElement ("SOUND")->setAttribute ("file", sound);
    }
    for (const PackInstrument& instrument : instruments)
    {
        juce::XmlElement* element = root.createNewChildElement ("INSTRUMENT");
        element->setAttribute ("id", instrument.id);
        element->setAttribute ("name", instrument.name);
        element->setAttribute ("playsToEnd", instrument.playsToEnd ? 1 : 0);
        element->setAttribute ("transposition", instrument.transposition);
        for (size_t i = 0; i < instrument.files.size(); ++i)
        {
            if (instrument.files[i].isEmpty())
                continue;

            juce::XmlElement* key = element->createNewChildElement ("KEY");
            key->setAttribute ("index", static_cast<int> (i));
            key->setAttribute ("file", instrument.files[i]);
        }
    }
    return root.toString();
}

std::optional<SoundPack> SoundPack::fromXml (const juce::String& text, juce::String& error)
{
    const std::unique_ptr<juce::XmlElement> xml = juce::parseXML (text);
    juce::ValueTree root = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
    const juce::Result result = getPackFormat().upgrade (root);
    if (result.failed())
    {
        error = result.getErrorMessage();
        return std::nullopt;
    }

    SoundPack pack;
    pack.id = root["id"].toString();
    pack.name = root["name"].toString().substring (0, kMaximumName);
    pack.author = root["author"].toString().substring (0, kMaximumName);
    for (const juce::ValueTree& child : root)
    {
        if (child.hasType ("SOUND") && isSafeEntry (child["file"].toString()))
        {
            pack.sounds.addIfNotAlreadyThere (child["file"].toString());
        }
        if (!child.hasType ("INSTRUMENT") || !isSafeId (child["id"].toString()))
            continue;

        PackInstrument instrument{child["id"].toString(), child["name"].toString().substring (0, kMaximumName), child["playsToEnd"], {},
                                   child["transposition"]};
        for (const juce::ValueTree& key : child)
        {
            const int index = key["index"];
            const juce::String file = key["file"].toString();
            if (juce::isPositiveAndBelow (index, KeySounds::kNumKeys) && isSafeEntry (file))
            {
                instrument.files[static_cast<size_t> (index)] = file;
            }
        }
        pack.instruments.push_back (std::move (instrument));
    }
    if (!isSafeId (pack.id) || pack.name.trim().isEmpty())
    {
        error = TRANS ("The file is damaged or was not made by SYNTRA.");
        return std::nullopt;
    }
    return pack;
}
} // namespace syntra
