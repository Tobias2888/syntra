#include "io/AppSettings.h"

#include "engine/AudioDevices.h"

#include <random>

namespace syntra
{
juce::PropertiesFile::Options AppSettings::defaultOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "SYNTRA";
    o.filenameSuffix = ".settings";
#if JUCE_LINUX || JUCE_BSD
    o.folderName = ".config/SYNTRA"; // JUCE puts settings in ~/<folderName> on Linux
#else
    o.folderName = "SYNTRA";
#endif
    o.osxLibrarySubFolder = "Application Support";
    o.storageFormat = juce::PropertiesFile::storeAsXML;
    o.millisecondsBeforeSaving = 500;
    return o;
}

AppSettings::AppSettings() : props (std::make_unique<juce::PropertiesFile> (defaultOptions())) {}

AppSettings::AppSettings (const juce::File& file) : props (std::make_unique<juce::PropertiesFile> (file, defaultOptions())) {}

std::unique_ptr<juce::XmlElement> AppSettings::getAudioDeviceState() const
{
    const std::unique_ptr<juce::XmlElement> saved = props->getXmlValue ("audioDeviceState");
    return saved != nullptr ? std::make_unique<juce::XmlElement> (fromPortableAudioState (*saved)) : nullptr;
}

void AppSettings::setAudioDeviceState (const juce::XmlElement* xml)
{
    if (xml == nullptr)
    {
        props->removeValue ("audioDeviceState");
        return;
    }

    const juce::XmlElement state = toPortableAudioState (*xml);
    props->setValue ("audioDeviceState", &state);
}

bool AppSettings::isMcpEnabled() const { return props->getBoolValue (kMcpEnabledKey, false); }
void AppSettings::setMcpEnabled (bool b) { props->setValue (kMcpEnabledKey, b); }
int AppSettings::getMcpPort() const { return juce::jlimit (1024, 65535, props->getIntValue ("mcpPort", kDefaultMcpPort)); }
void AppSettings::setMcpPort (int port) { props->setValue ("mcpPort", juce::jlimit (1024, 65535, port)); }

juce::String AppSettings::getMcpToken()
{
    auto token = props->getValue ("mcpToken");
    if (token.length() < 32)
        token = regenerateMcpToken();
    return token;
}

juce::String AppSettings::regenerateMcpToken()
{
    // std::random_device uses the OS secure source (getrandom / rand_s / arc4random) on all our platforms
    std::random_device rd;
    juce::String token;
    for (int i = 0; i < 8; ++i)
        token << juce::String::toHexString ((int) rd()).paddedLeft ('0', 8);
    props->setValue ("mcpToken", token);
    props->saveIfNeeded();
    return token;
}

juce::StringArray AppSettings::getRecentProjects() const
{
    juce::StringArray list;
    list.addTokens (props->getValue ("recentProjects"), "\n", {});
    list.removeEmptyStrings();
    return list;
}

void AppSettings::addRecentProject (const juce::File& f)
{
    auto list = getRecentProjects();
    list.removeString (f.getFullPathName());
    list.insert (0, f.getFullPathName());
    while (list.size() > 100)
        list.remove (list.size() - 1);
    props->setValue ("recentProjects", list.joinIntoString ("\n"));
}
} // namespace syntra
