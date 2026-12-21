#include "io/CrashReports.h"

#include "io/AppLog.h"
#include "io/CrashCapture.h"
#include "io/ServerAddress.h"

namespace syntra::io
{
namespace
{
    constexpr int kReportFormat = 1;
    constexpr const char* kReportPath = "/v1/crash";
    constexpr const char* kWaitingExtension = ".json";
    constexpr const char* kUnansweredExtension = ".unanswered";
    constexpr int kMaximumFrames = 64;
    constexpr int kMaximumText = 300;

    juce::String findValue (const juce::StringArray& lines, const juce::String& name)
    {
        for (const juce::String& line : lines)
        {
            if (line.startsWith (name + "="))
                return line.fromFirstOccurrenceOf ("=", false, false).substring (0, kMaximumText);
        }
        return {};
    }

    juce::String shortenFrame (const juce::String& frame)
    {
        const int end = frame.indexOfChar ('(');
        const juce::String path = end >= 0 ? frame.substring (0, end) : frame;
        const juce::String name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
        const juce::String place = end >= 0 ? frame.substring (end).upToFirstOccurrenceOf (" [", false, false) : juce::String();
        return (name + place.upToFirstOccurrenceOf ("[", false, false)).trim().substring (0, kMaximumText);
    }
} // namespace

std::optional<juce::String> createCrashReport (const juce::String& capturedText)
{
    if (!capturedText.contains (kCrashMarker))
        return std::nullopt;

    const juce::StringArray lines = juce::StringArray::fromLines (capturedText);
    juce::Array<juce::var> stack;
    for (int i = lines.indexOf ("stack") + 1; i > 0 && i < lines.size() && stack.size() < kMaximumFrames; ++i)
    {
        const juce::String frame = shortenFrame (lines[i]);
        if (frame.isNotEmpty())
        {
            stack.add (frame);
        }
    }

    const juce::int64 seconds = findValue (lines, "time").getLargeIntValue() - findValue (lines, "started").getLargeIntValue();
    juce::DynamicObject::Ptr report = new juce::DynamicObject();
    report->setProperty ("format", kReportFormat);
    report->setProperty ("id", juce::Uuid().toString());
    report->setProperty ("version", findValue (lines, "version"));
    report->setProperty ("system", findValue (lines, "system"));
    report->setProperty ("seconds", juce::jmax ((juce::int64) 0, seconds));
    report->setProperty ("reason", findValue (lines, "reason"));
    report->setProperty ("message", hidePersonalParts (findValue (lines, "message")));
    report->setProperty ("stack", stack);
    return juce::JSON::toString (juce::var (report.get()), true);
}

CrashReports::CrashReports (const juce::File& newFolder, const juce::String& newAddress)
    : Thread ("Crash reports"), folder (newFolder), address (newAddress)
{
}

CrashReports::~CrashReports() { stopThread (kTimeoutMs * 2); }

juce::File CrashReports::getDefaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Crash reports");
}

juce::String CrashReports::getDefaultAddress() { return getServerAddress() + kReportPath; }

juce::Array<juce::File> CrashReports::findFiles (const juce::String& extension) const
{
    juce::Array<juce::File> files = folder.findChildFiles (juce::File::findFiles, false, "*" + extension);
    files.sort();
    return files;
}

int CrashReports::countWaiting() const { return findFiles (kWaitingExtension).size(); }

int CrashReports::countUnanswered() const { return findFiles (kUnansweredExtension).size(); }

int CrashReports::collect (const std::vector<juce::File>& closedSessions, const juce::File& logFolder, CrashHandling handling)
{
    const juce::String extension = handling == CrashHandling::Send ? kWaitingExtension : kUnansweredExtension;
    int numCrashes = 0;
    for (const juce::File& session : closedSessions)
    {
        const juce::File captured = session.getChildFile (kCrashFile);
        const std::optional<juce::String> report = createCrashReport (captured.loadFileAsString());
        if (report.has_value())
        {
            ++numCrashes;
            const juce::String name = "Crash " + captured.getLastModificationTime().formatted ("%Y-%m-%d %H-%M-%S");
            if (logFolder.createDirectory().wasOk())
            {
                logFolder.getNonexistentChildFile (name, ".txt").replaceWithText (*report);
            }
            if (handling != CrashHandling::OnlyLog && findFiles (extension).size() < kMaximumWaiting && folder.createDirectory().wasOk())
            {
                folder.getNonexistentChildFile (name, extension).replaceWithText (*report);
            }
        }
        captured.deleteFile();
        if (session.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
        {
            session.deleteFile();
        }
    }
    return numCrashes;
}

void CrashReports::approve()
{
    for (const juce::File& file : findFiles (kUnansweredExtension))
    {
        file.moveFileTo (folder.getNonexistentChildFile (file.getFileNameWithoutExtension(), kWaitingExtension));
    }
}

void CrashReports::clear()
{
    juce::Array<juce::File> files = findFiles (kWaitingExtension);
    files.addArray (findFiles (kUnansweredExtension));
    for (const juce::File& file : files)
    {
        file.deleteFile();
    }
}

bool CrashReports::hasAddress() const { return address.startsWith ("https://") || address.startsWith ("http://127.0.0.1:"); }

void CrashReports::send()
{
    if (hasAddress() && countWaiting() > 0)
    {
        startThread (Priority::low);
    }
}

void CrashReports::sendNow()
{
    if (!hasAddress())
        return;

    for (const juce::File& file : findFiles (kWaitingExtension))
    {
        if (threadShouldExit())
            return;

        int status = 0;
        const juce::URL url = juce::URL (address).withPOSTData (file.loadFileAsString());
        const std::unique_ptr<juce::InputStream> stream =
            url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                       .withExtraHeaders ("Content-Type: application/json\r\nUser-Agent: SYNTRA/" SYNTRA_VERSION)
                                       .withConnectionTimeoutMs (kTimeoutMs)
                                       .withNumRedirectsToFollow (0)
                                       .withHttpRequestCmd ("POST")
                                       .withStatusCode (&status));
        const bool isStored = stream != nullptr && status >= 200 && status < 300;
        const bool isRefused = status == 400 || status == 413 || status == 422;
        if (!isStored && !isRefused)
            return;

        file.deleteFile();
    }
}
} // namespace syntra::io
