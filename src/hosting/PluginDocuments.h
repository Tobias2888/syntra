#pragma once

#include <juce_core/juce_core.h>

namespace syntra
{
class PluginDocuments
{
public:
    PluginDocuments();
    PluginDocuments (const juce::File& dataFolder, const juce::File& documentsFolder);

    juce::StringArray getEnvironment (const juce::String& fileOrIdentifier) const;

private:
    juce::File data;
    juce::File documents;
};
} // namespace syntra
