#include "ui/SongOpener.h"

#include "hosting/PluginManager.h"
#include "ui/PluginLibrary.h"

namespace syntra
{
namespace
{
    constexpr int kIntervalMs = 50;
    constexpr juce::uint32 kWineTimeoutMs = 20000;

    juce::String getWaitingText()
    {
        const PluginLibrary& library = PluginLibrary::getInstance();
        const PluginLibrary::Progress progress = library.getProgress();
        if (!library.isPreparingWindowsPlugins() || progress.text.isEmpty())
            return TRANS ("Opening...");

        const juce::String percent = progress.total > 0 ? " " + juce::String (progress.done * 100 / progress.total) + " %" : juce::String();
        return TRANS ("Preparing plugins") + percent;
    }
} // namespace

bool usesWindowsPlugins (Project& project)
{
    const PluginManager& manager = PluginManager::getInstance();
    for (const Channel& channel : project.getChannels())
    {
        if (manager.isWindowsPlugin (channel.getProcessorType()))
            return true;
    }
    for (const MixerInsert& insert : project.getInserts())
    {
        for (const Slot& slot : insert.getSlots())
        {
            if (manager.isWindowsPlugin (slot.getProcessorType()))
                return true;
        }
    }

    return false;
}

void SongOpener::open (const juce::File& file)
{
    if (std::find (files.begin(), files.end(), file) != files.end())
        return;

    files.push_back (file);
    if (!isOpening())
    {
        startNext();
    }
}

void SongOpener::stop()
{
    stopTimer();
    files.clear();
    project = nullptr;
    wine = nullptr;
}

void SongOpener::startNext()
{
    while (!files.empty())
    {
        project = load (files.front());
        if (project != nullptr)
        {
            usesWindowsPlugins = syntra::usesWindowsPlugins (*project);
            showLoading (files.front(), getWaitingText());
            startTimer (kIntervalMs);
            return;
        }
        files.pop_front();
    }
}

bool SongOpener::isWaiting()
{
    if (!usesWindowsPlugins)
        return false;
    if (PluginLibrary::getInstance().isPreparingWindowsPlugins())
        return true;

    if (wine == nullptr)
    {
        wine = std::make_unique<juce::ChildProcess>();
        wineStart = juce::Time::getMillisecondCounter();
        return PluginManager::getInstance().getWindowsPlugins().startWine (*wine);
    }
    return wine->isRunning() && juce::Time::getMillisecondCounter() - wineStart < kWineTimeoutMs;
}

void SongOpener::timerCallback()
{
    if (isWaiting())
    {
        showLoading (files.front(), getWaitingText());
        return;
    }

    stopTimer();
    wine = nullptr;
    const juce::File file = files.front();
    finish (std::move (project), file);
    files.pop_front();
    showLoading ({}, {});
    startNext();
}
} // namespace syntra
