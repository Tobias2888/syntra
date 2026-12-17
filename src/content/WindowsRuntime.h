#pragma once

#include "content/InstrumentDownload.h"

namespace syntra
{
struct WindowsRuntimePackages
{
    ContentPackage wine;
    ContentPackage yabridge;

    bool isAvailable() const { return wine.url.isNotEmpty() && yabridge.url.isNotEmpty(); }
};

WindowsRuntimePackages findWindowsRuntimePackages();
bool completeScreenSync (const juce::File& dxgi);

InstrumentDownload::State installWindowsRuntime (const WindowsRuntimePackages& packages, const juce::File& folder,
                                                 const std::function<bool()>& shouldStop, const std::function<void (int)>& showPercent);
} // namespace syntra
