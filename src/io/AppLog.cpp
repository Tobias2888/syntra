#include "io/AppLog.h"

namespace syntra::io
{
namespace
{
    constexpr int kShortestHiddenName = 3;

    const juce::File& getHomeFolder()
    {
        static const juce::File home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
        return home;
    }
} // namespace

juce::String hidePersonalParts (const juce::String& text)
{
    static const juce::String user = juce::SystemStats::getLogonName();
    juce::String result = text.replace (getHomeFolder().getFullPathName(), "~");
    for (const char separator : {'/', '\\'})
    {
        const juce::String folder = juce::String::charToString (separator) + user;
        result = user.length() >= kShortestHiddenName ? result.replace (folder, juce::String::charToString (separator) + "user") : result;
    }
    return result;
}

juce::File AppLog::getDefaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Logs");
}

juce::String AppLog::describeSystem()
{
    const juce::String bits = juce::SystemStats::isOperatingSystem64Bit() ? "64 bit" : "32 bit";
    return juce::SystemStats::getOperatingSystemName() + ", " + bits + ", " + juce::SystemStats::getCpuModel().trim() + ", " +
           juce::String (juce::SystemStats::getNumCpus()) + " threads, " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) +
           " MB";
}

AppLog::AppLog (const juce::File& folder)
{
    if (folder.createDirectory().failed())
        return;

    juce::Array<juce::File> old = folder.findChildFiles (juce::File::findFiles, false, "SYNTRA *.log");
    old.sort();
    for (int i = 0; i <= old.size() - kMaximumFiles; ++i)
    {
        old.getReference (i).deleteFile();
    }

    file = folder.getNonexistentChildFile ("SYNTRA " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".log");
    stream = file.createOutputStream();
    logMessage ("SYNTRA " SYNTRA_VERSION);
    logMessage (describeSystem());
}

AppLog::~AppLog()
{
    if (getCurrentLogger() == this)
    {
        setCurrentLogger (nullptr);
    }
}

void AppLog::logMessage (const juce::String& message)
{
    const juce::ScopedLock scope (lock);
    if (stream == nullptr)
        return;

    *stream << juce::Time::getCurrentTime().formatted ("%H:%M:%S ") << hidePersonalParts (message) << juce::newLine;
    stream->flush();
}
} // namespace syntra::io
