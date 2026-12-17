#include "content/InstrumentDownload.h"

#include "SyntraContent.h"
#include "instruments/SoundLibrary.h"

#include <juce_cryptography/juce_cryptography.h>

namespace syntra
{
namespace
{
    constexpr int kStopTimeoutMs = 20000;
    constexpr int kConnectionTimeoutMs = 15000;
    constexpr int kBufferSize = 1 << 16;
    constexpr int kTarBlock = 512;
    constexpr int kTarNameLength = 100;
    constexpr int kTarSizeOffset = 124;
    constexpr int kTarSizeLength = 12;
    constexpr juce::int64 kUnpackedFactor = 3;
    const juce::String kPackageId ("fluidr3-gm");
    const juce::String kLicenceFile ("FluidR3_GM-LICENSE.txt");

    struct SharedDownload final : private juce::DeletedAtShutdown
    {
        ~SharedDownload() override { instance = nullptr; }

        InstrumentDownload download{findContentPackage (kPackageId), SoundLibrary::getDownloadFolder()};
        static inline SharedDownload* instance = nullptr;
    };

    juce::int64 readOctal (const char* text, int length)
    {
        juce::int64 value = 0;
        for (int i = 0; i < length && text[i] >= '0' && text[i] <= '7'; ++i)
        {
            value = value * 8 + (text[i] - '0');
        }
        return value;
    }

    bool copyStream (juce::InputStream& source, juce::OutputStream* target, juce::int64 size)
    {
        juce::HeapBlock<char> buffer (kBufferSize);
        while (size > 0)
        {
            const int wanted = static_cast<int> (juce::jmin (size, static_cast<juce::int64> (kBufferSize)));
            const int count = source.read (buffer, wanted);
            if (count <= 0 || (target != nullptr && !target->write (buffer, static_cast<size_t> (count))))
                return false;

            size -= count;
        }
        return true;
    }
} // namespace

ContentPackage findContentPackage (const juce::String& id)
{
    const juce::var manifest = juce::JSON::parse (juce::String::fromUTF8 (syntraContent::manifest_json, syntraContent::manifest_jsonSize));
    const juce::Array<juce::var>* entries = manifest["entries"].getArray();
    for (int i = 0; entries != nullptr && i < entries->size(); ++i)
    {
        const juce::var& entry = entries->getReference (i);
        const juce::Array<juce::var>* downloads = entry["downloads"].getArray();
        if (entry["id"].toString() != id || downloads == nullptr || downloads->isEmpty())
            continue;

        const juce::var& download = downloads->getReference (0);
        return {download["url"].toString(), download["sha256"].toString(), static_cast<juce::int64> (download["size"])};
    }
    return {};
}

bool unpackFiles (const juce::File& archive, const std::map<juce::String, juce::File>& targets)
{
    juce::FileInputStream file (archive);
    if (!file.openedOk())
        return false;

    juce::GZIPDecompressorInputStream stream (&file, false, juce::GZIPDecompressorInputStream::gzipFormat);
    size_t numUnpacked = 0;
    std::array<char, kTarBlock> header{};
    while (numUnpacked < targets.size() && stream.read (header.data(), kTarBlock) == kTarBlock && header[0] != 0)
    {
        const juce::String path = juce::String::fromUTF8 (header.data(), static_cast<int> (strnlen (header.data(), kTarNameLength)));
        const juce::int64 size = readOctal (header.data() + kTarSizeOffset, kTarSizeLength);
        const std::map<juce::String, juce::File>::const_iterator target = targets.find (path.fromLastOccurrenceOf ("/", false, false));
        std::unique_ptr<juce::FileOutputStream> output;
        if (target != targets.end())
        {
            target->second.deleteFile();
            output = target->second.createOutputStream();
            if (output == nullptr)
                return false;
        }
        if (!copyStream (stream, output.get(), size))
            return false;
        if (output != nullptr)
        {
            output->flush();
            if (output->getStatus().failed())
                return false;

            ++numUnpacked;
        }
        if (!copyStream (stream, nullptr, (kTarBlock - size % kTarBlock) % kTarBlock))
            return false;
    }
    return numUnpacked == targets.size();
}

InstrumentDownload::InstrumentDownload (ContentPackage p, const juce::File& f)
    : Thread ("Instrument download"), package (std::move (p)), folder (f)
{
}

InstrumentDownload::~InstrumentDownload() { stopThread (kStopTimeoutMs); }

InstrumentDownload& InstrumentDownload::getInstance()
{
    if (SharedDownload::instance == nullptr)
    {
        SharedDownload::instance = new SharedDownload();
    }
    return SharedDownload::instance->download;
}

void InstrumentDownload::start()
{
    if (isThreadRunning())
        return;

    percent = 0;
    setState (State::Loading);
    startThread (juce::Thread::Priority::low);
}

void InstrumentDownload::stop()
{
    removeAllChangeListeners();
    stopThread (kStopTimeoutMs);
}

void InstrumentDownload::setState (State newState)
{
    state = newState;
    sendChangeMessage();
}

void InstrumentDownload::run() { setState (install()); }

InstrumentDownload::State InstrumentDownload::install()
{
    if (folder.createDirectory().failed() || folder.getBytesFreeOnVolume() < package.size * kUnpackedFactor)
        return State::NotSaved;

    const juce::TemporaryFile archive (folder.getChildFile ("download.tar.gz"));
    const State loaded = load (archive.getFile());
    if (loaded != State::Unpacking)
        return loaded;

    setState (State::Unpacking);
    if (juce::SHA256 (archive.getFile()).toHexString() != package.sha256)
        return State::Damaged;

    const juce::TemporaryFile sounds (folder.getChildFile (SoundLibrary::kFileName));
    const std::map<juce::String, juce::File> targets{{SoundLibrary::kFileName, sounds.getFile()},
                                                     {"COPYING", folder.getChildFile (kLicenceFile)}};
    return unpackFiles (archive.getFile(), targets) && sounds.overwriteTargetFileWithTemporary() ? State::Finished : State::NotSaved;
}

InstrumentDownload::State InstrumentDownload::load (const juce::File& archive)
{
    return downloadPackage (
        package, archive, [this] { return threadShouldExit(); },
        [this] (int newPercent)
        {
            percent = newPercent;
            sendChangeMessage();
        });
}

InstrumentDownload::State downloadPackage (const ContentPackage& package, const juce::File& archive,
                                           const std::function<bool()>& shouldStop, const std::function<void (int)>& showPercent)
{
    using State = InstrumentDownload::State;
    int status = 0;
    const std::unique_ptr<juce::InputStream> input =
        juce::URL (package.url)
            .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                    .withConnectionTimeoutMs (kConnectionTimeoutMs)
                                    .withStatusCode (&status));
    if (input == nullptr || status >= 400)
        return State::NoConnection;

    juce::FileOutputStream output (archive);
    if (output.failedToOpen())
        return State::NotSaved;

    juce::HeapBlock<char> buffer (kBufferSize);
    juce::int64 done = 0;
    int percent = 0;
    while (done < package.size)
    {
        if (shouldStop())
            return State::Idle;

        const int count = input->read (buffer, kBufferSize);
        if (count <= 0)
            return State::NoConnection;
        if (!output.write (buffer, static_cast<size_t> (count)))
            return State::NotSaved;

        done += count;
        const int newPercent = static_cast<int> (done * 100 / package.size);
        if (std::exchange (percent, newPercent) != newPercent)
        {
            showPercent (newPercent);
        }
    }
    output.flush();
    return output.getStatus().wasOk() ? State::Unpacking : State::NotSaved;
}
} // namespace syntra
