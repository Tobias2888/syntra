#include "model/FileFormat.h"

namespace syntra
{
FileFormat::FileFormat (const juce::Identifier& type, const juce::Identifier& property,
                        std::vector<std::unique_ptr<FileVersion>> newerVersions)
    : rootType (type), versionProperty (property), versions (std::move (newerVersions))
{
    for (size_t i = 0; i < versions.size(); ++i)
    {
        jassert (versions[i]->getNumber() == static_cast<int> (i) + 2);
    }
}

int FileFormat::getCurrentVersion() const { return versions.empty() ? 1 : versions.back()->getNumber(); }

bool FileFormat::isNewer (const juce::ValueTree& root) const
{
    return root.hasType (rootType) && static_cast<int> (root[versionProperty]) > getCurrentVersion();
}

juce::Result FileFormat::upgrade (juce::ValueTree& root) const
{
    if (isNewer (root))
        return juce::Result::fail (getUpdateMessage (root[kSavedWith].toString()));

    const int saved = root[versionProperty];
    if (!root.hasType (rootType) || saved < 1)
        return juce::Result::fail (TRANS ("The file is damaged or was not made by SYNTRA."));

    for (const std::unique_ptr<FileVersion>& version : versions)
    {
        if (version->getNumber() <= saved)
            continue;

        const juce::Result result = version->upgrade (root);
        if (result.failed())
            return result;

        root.setProperty (versionProperty, version->getNumber(), nullptr);
    }
    return juce::Result::ok();
}

void FileFormat::stamp (juce::XmlElement& root) const
{
    root.setAttribute (versionProperty, getCurrentVersion());
    root.setAttribute (kSavedWith, SYNTRA_VERSION);
}

juce::String FileFormat::getUpdateMessage (const juce::String& savedWith)
{
    const juce::String version = savedWith.isNotEmpty() ? "SYNTRA " + savedWith : TRANS ("a newer version of SYNTRA");
    return TRANS ("This file was made with %1. You have SYNTRA %2. Please update SYNTRA to open it.")
        .replace ("%1", version)
        .replace ("%2", SYNTRA_VERSION);
}
} // namespace syntra
