#include "instruments/MovedSounds.h"

namespace syntra
{
namespace
{
    struct SearchFolders
    {
        juce::CriticalSection lock;
        juce::StringArray folders;
    };

    SearchFolders& getSearchFolders()
    {
        static SearchFolders search;
        return search;
    }
} // namespace

void setProjectFolders (const juce::StringArray& folders)
{
    SearchFolders& search = getSearchFolders();
    const juce::ScopedLock scope (search.lock);
    search.folders = folders;
}

juce::File findMovedSound (const juce::File& file)
{
    if (file == juce::File() || file.existsAsFile())
        return file;

    SearchFolders& search = getSearchFolders();
    const juce::ScopedLock scope (search.lock);
    const juce::String path = file.getFullPathName();
    for (const juce::String& name : {kRecordingsFolder, kExportsFolder})
    {
        const int position = path.lastIndexOf (juce::File::getSeparatorString() + name + juce::File::getSeparatorString());
        if (position < 0)
            continue;

        for (const juce::String& folder : search.folders)
        {
            const juce::File candidate = juce::File (folder).getChildFile (path.substring (position + 1));
            if (candidate.existsAsFile())
                return candidate;
        }
    }

    return file;
}

void relinkMovedSounds (Project& project)
{
    for (AudioFile& sound : project.getAudioFiles())
    {
        if (!juce::File::isAbsolutePath (sound.getPath()))
            continue;

        const juce::String path = findMovedSound (juce::File (sound.getPath())).getFullPathName();
        if (path != sound.getPath())
        {
            sound.setPath (path, nullptr);
        }
    }
}
} // namespace syntra
