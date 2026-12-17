#include "content/WindowsRuntime.h"

#include <juce_cryptography/juce_cryptography.h>

#include <array>
#include <cstring>

namespace syntra
{
namespace
{
    using State = InstrumentDownload::State;
    constexpr int kUnpackTimeoutMs = 300000;
    constexpr juce::int64 kUnpackedFactor = 12;
    constexpr size_t kDxgiSize = 518225;
    constexpr size_t kWaitForVBlank = 0x7e00;
    constexpr std::array<juce::uint8, 28> kUnsupportedWait{0x48, 0x83, 0xec, 0x38, 0x8b, 0x05, 0x26, 0xd2, 0x02, 0x00,
                                                           0x4c, 0x8d, 0x15, 0x5f, 0xe2, 0x00, 0x00, 0x8d, 0x50, 0x01,
                                                           0x89, 0x15, 0x16, 0xd2, 0x02, 0x00, 0x0f, 0xb6};
    constexpr std::array<juce::uint8, 28> kTimedWait{0x48, 0x83, 0xec, 0x38, 0x48, 0xc7, 0xc1, 0xfe, 0xff, 0xff, 0xff, 0xba, 0x10, 0x00,
                                                     0x00, 0x00, 0xe8, 0x7b, 0xde, 0x00, 0x00, 0x31, 0xc0, 0x48, 0x83, 0xc4, 0x38, 0xc3};

    bool unpack (const juce::File& archive, const juce::File& target)
    {
        const juce::File staging = target.getSiblingFile (target.getFileName() + ".part");
        staging.deleteRecursively();
        if (staging.createDirectory().failed())
            return false;

        juce::ChildProcess tar;
        const juce::StringArray command{"tar", "-xf", archive.getFullPathName(), "-C", staging.getFullPathName(), "--strip-components=1"};
        const bool hasUnpacked = tar.start (command, 0) && tar.waitForProcessToFinish (kUnpackTimeoutMs) && tar.getExitCode() == 0;
        tar.kill();
        completeScreenSync (staging.getChildFile ("lib/wine/x86_64-windows/dxgi.dll"));
        target.deleteRecursively();
        if (hasUnpacked && staging.moveFileTo (target))
            return true;

        staging.deleteRecursively();
        return false;
    }

    State install (const ContentPackage& package, const juce::File& target, const std::function<bool()>& shouldStop,
                   const std::function<void (int)>& showPercent)
    {
        if (target.isDirectory())
            return State::Finished;

        const juce::File folder = target.getParentDirectory();
        if (folder.createDirectory().failed() || folder.getBytesFreeOnVolume() < package.size * kUnpackedFactor)
            return State::NotSaved;

        const juce::TemporaryFile archive (folder.getChildFile ("download"));
        const State loaded = downloadPackage (package, archive.getFile(), shouldStop, showPercent);
        if (loaded != State::Unpacking)
            return loaded;
        if (juce::SHA256 (archive.getFile()).toHexString() != package.sha256)
            return State::Damaged;

        return unpack (archive.getFile(), target) ? State::Finished : State::NotSaved;
    }
} // namespace

WindowsRuntimePackages findWindowsRuntimePackages() { return {findContentPackage ("wine"), findContentPackage ("yabridge")}; }

bool completeScreenSync (const juce::File& dxgi)
{
    juce::MemoryBlock data;
    if (!dxgi.existsAsFile() || !dxgi.loadFileAsData (data) || data.getSize() != kDxgiSize)
        return false;

    juce::uint8* function = static_cast<juce::uint8*> (data.getData()) + kWaitForVBlank;
    if (std::memcmp (function, kUnsupportedWait.data(), kUnsupportedWait.size()) != 0)
        return false;

    std::memcpy (function, kTimedWait.data(), kTimedWait.size());
    return dxgi.replaceWithData (data.getData(), data.getSize());
}

InstrumentDownload::State installWindowsRuntime (const WindowsRuntimePackages& packages, const juce::File& folder,
                                                 const std::function<bool()>& shouldStop, const std::function<void (int)>& showPercent)
{
    const State bridge = install (packages.yabridge, folder.getChildFile ("share/yabridge"), shouldStop, [] (int) {});
    if (bridge != State::Finished)
        return bridge;

    return install (packages.wine, folder.getChildFile ("wine"), shouldStop, showPercent);
}
} // namespace syntra
