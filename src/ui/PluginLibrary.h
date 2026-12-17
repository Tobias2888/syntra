#pragma once

#include "ui/Assets.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace syntra
{
class PluginLibrary final : public juce::ChangeBroadcaster,
                            private juce::Thread,
                            private juce::AsyncUpdater,
                            private juce::DeletedAtShutdown
{
public:
    struct Progress
    {
        int done = 0;
        int total = 0;
        juce::String file;
        juce::String text;
    };

    static PluginLibrary& getInstance();
    ~PluginLibrary() override;

    std::function<void()> onFinished;
    std::function<juce::File()> findPluginFolder;

    void scan (const juce::StringArray& extraFolders);
    void install (const juce::File& windowsInstaller, const juce::StringArray& extraFolders);
    void cancel();
    void shutDown();
    void retryFailed (const juce::StringArray& extraFolders);
    juce::File getPluginFolder() const;
    bool canRunWindowsPlugins() const;
    bool hasRuntimeFailed() const noexcept { return runtimeFailed.load(); }
    bool isScanning() const { return scanning; }
    bool isPreparingWindowsPlugins() const noexcept { return preparing.load(); }
    Progress getProgress() const;

private:
    PluginLibrary();

    void run() override;
    void start (const juce::StringArray& extraFolders);
    void prepareRuntime();
    void startWine();
    void runInstaller();
    void findPlugins();
    void handleAsyncUpdate() override;
    bool runOnMessageThread (std::function<void()> action) const;
    void showProgress (const Progress& newProgress);

    juce::StringArray folders;
    juce::File installer;
    bool scanning = false;
    std::atomic<bool> completed{false};
    std::atomic<bool> runtimeFailed{false};
    std::atomic<bool> preparing{false};
    juce::CriticalSection lock;
    Progress progress;
    static PluginLibrary* instance;
};

std::vector<juce::PluginDescription> getPlugins();
std::vector<Asset> getPluginAssets (Asset::Kind kind);
void addPluginMenu (juce::PopupMenu& menu, Asset::Kind kind, std::function<void (const Asset&)> choose);

bool isPluginType (const juce::String& processorType);
juce::String getProcessorName (const juce::String& processorType);
} // namespace syntra
