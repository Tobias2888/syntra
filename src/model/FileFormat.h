#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include <memory>
#include <vector>

namespace syntra
{
class FileVersion
{
public:
    virtual ~FileVersion() = default;

    virtual int getNumber() const = 0;
    virtual juce::Result upgrade (juce::ValueTree& root) const = 0;
};

class FileFormat
{
public:
    static inline const juce::Identifier kSavedWith{"savedWith"};

    FileFormat (const juce::Identifier& rootType, const juce::Identifier& versionProperty,
                std::vector<std::unique_ptr<FileVersion>> newerVersions);

    int getCurrentVersion() const;
    bool isNewer (const juce::ValueTree& root) const;
    juce::Result upgrade (juce::ValueTree& root) const;
    void stamp (juce::XmlElement& root) const;

    static juce::String getUpdateMessage (const juce::String& savedWith);

private:
    juce::Identifier rootType;
    juce::Identifier versionProperty;
    std::vector<std::unique_ptr<FileVersion>> versions;
};
} // namespace syntra
