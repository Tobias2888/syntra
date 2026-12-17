#include "hosting/PluginDocuments.h"

namespace syntra
{
namespace
{
    const juce::String kSurge ("Surge XT");
    const juce::String kReadme ("README.txt");

    bool isSurge (const juce::String& fileOrIdentifier)
    {
        return fileOrIdentifier.containsIgnoreCase ("surge xt") || fileOrIdentifier.containsIgnoreCase ("surge-xt");
    }

    bool holdsUserFiles (const juce::File& folder)
    {
        for (const juce::File& file : folder.findChildFiles (juce::File::findFiles, true))
        {
            if (file.getFileName() != kReadme)
                return true;
        }

        return false;
    }
} // namespace

PluginDocuments::PluginDocuments()
    : PluginDocuments (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Plugin data"),
                       juce::File::getSpecialLocation (juce::File::userDocumentsDirectory))
{
}

PluginDocuments::PluginDocuments (const juce::File& dataFolder, const juce::File& documentsFolder)
    : data (dataFolder), documents (documentsFolder)
{
}

juce::StringArray PluginDocuments::getEnvironment (const juce::String& fileOrIdentifier) const
{
#if JUCE_LINUX
    if (!isSurge (fileOrIdentifier) || holdsUserFiles (documents.getChildFile (kSurge)))
        return {};

    const juce::File config = data.getChildFile ("Config");
    const juce::File folders = config.getChildFile ("user-dirs.dirs");
    const juce::String text = "XDG_DOCUMENTS_DIR=" + data.getFullPathName().quoted() + "\n";
    if (config.createDirectory().failed())
        return {};
    if (folders.loadFileAsString() != text && !folders.replaceWithText (text))
        return {};

    return {"XDG_CONFIG_HOME=" + config.getFullPathName()};
#else
    juce::ignoreUnused (fileOrIdentifier);
    return {};
#endif
}
} // namespace syntra
