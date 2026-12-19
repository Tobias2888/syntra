#include "io/Sessions.h"

namespace syntra::io
{
namespace
{
    const juce::String kLeftPrefix ("left-");
    const juce::String kInfoFile ("info.xml");
} // namespace

juce::File Sessions::getDefaultRoot()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Sessions");
}

juce::String Sessions::getDefaultLockName()
{
    return "SYNTRA-" + juce::String::toHexString (juce::SystemStats::getLogonName().hashCode64());
}

Sessions::Sessions (const juce::File& newRoot, const juce::String& lockName) : root (newRoot)
{
    for (size_t i = 0; i < kNumSlots; ++i)
    {
        slots.push_back (std::make_unique<juce::InterProcessLock> (lockName + "-" + juce::String (i)));
    }
    for (size_t i = 0; i < slots.size() && !ownSlot.has_value(); ++i)
    {
        if (slots[i]->enter (0))
        {
            ownSlot = i;
        }
    }

    takeOverClosedSessions();
    folder = root.getChildFile (ownSlot.has_value() ? juce::String (*ownSlot) : "extra-" + juce::Uuid().toString());
    folder.createDirectory();
}

Sessions::~Sessions()
{
    folder.deleteRecursively();
    if (ownSlot.has_value())
    {
        slots[*ownSlot]->exit();
    }
}

void Sessions::takeOverClosedSessions()
{
    for (size_t i = 0; i < slots.size(); ++i)
    {
        const bool isOwn = ownSlot == i;
        const juce::File left = root.getChildFile (juce::String (i));
        if (!left.isDirectory() || (!isOwn && !slots[i]->enter (0)))
            continue;

        if (left.getNumberOfChildFiles (juce::File::findFilesAndDirectories) > 0)
        {
            left.moveFileTo (root.getChildFile (kLeftPrefix + juce::Uuid().toString()));
        }
        if (!isOwn)
        {
            slots[i]->exit();
        }
    }
}

bool Sessions::isOnlyInstance() const
{
    if (!ownSlot.has_value())
        return false;

    for (size_t i = 0; i < slots.size(); ++i)
    {
        if (i == *ownSlot)
            continue;
        if (!slots[i]->enter (0))
            return false;

        slots[i]->exit();
    }

    return true;
}

void Sessions::storeSongInfo (const juce::File& copy, const juce::File& original, const juce::String& name)
{
    juce::XmlElement info ("SONG");
    info.setAttribute ("copy", copy.getFileName());
    info.setAttribute ("name", name);
    info.setAttribute ("path", original.getFullPathName());
    info.writeTo (copy.getSiblingFile (kInfoFile));
}

std::vector<juce::File> Sessions::findLeftFolders() const
{
    juce::Array<juce::File> found = root.findChildFiles (juce::File::findDirectories, false, kLeftPrefix + "*");
    found.sort();
    return {found.begin(), found.end()};
}

std::vector<UnsavedSong> Sessions::findUnsavedSongs() const
{
    std::vector<UnsavedSong> songs;
    for (const juce::File& left : findLeftFolders())
    {
        juce::Array<juce::File> infos = left.getChildFile ("songs").findChildFiles (juce::File::findFiles, true, kInfoFile);
        infos.sort();
        for (const juce::File& file : infos)
        {
            const std::unique_ptr<juce::XmlElement> info = juce::parseXML (file);
            if (info == nullptr)
                continue;

            const juce::File copy = file.getSiblingFile (info->getStringAttribute ("copy"));
            const juce::String path = info->getStringAttribute ("path");
            if (copy.existsAsFile())
            {
                songs.push_back (
                    {copy, juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File(), info->getStringAttribute ("name")});
            }
        }
    }
    return songs;
}

void Sessions::removeUnsavedSongs() const
{
    for (const juce::File& left : findLeftFolders())
    {
        left.getChildFile ("songs").deleteRecursively();
        if (left.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
        {
            left.deleteFile();
        }
    }
}
} // namespace syntra::io
