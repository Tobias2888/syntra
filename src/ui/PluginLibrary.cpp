#include "ui/PluginLibrary.h"

#include "content/WindowsRuntime.h"
#include "engine/BuiltinProcessor.h"
#include "engine/ProcessorRegistry.h"
#include "hosting/PluginManager.h"

#include <map>

namespace syntra
{
namespace
{
    constexpr int kStopTimeoutMs = 4000;
    constexpr int kWaitMs = 40;
    constexpr int kInstallerWaitMs = 300;
    constexpr int kLargestFlatMenu = 24;
    const juce::String kLv2 ("LV2");
    const juce::StringArray kPreferredFormats{"LV2", "CLAP", "VST3"};

    struct MessageJob
    {
        std::function<void()> action;
        juce::WaitableEvent finished;
    };

    struct ScanJob
    {
        juce::AudioPluginFormat* format;
        juce::String file;
    };

    juce::String getMaker (const juce::PluginDescription& plugin)
    {
        return plugin.manufacturerName.trim().isEmpty() ? TRANS ("Other") : plugin.manufacturerName.trim();
    }
} // namespace

PluginLibrary* PluginLibrary::instance = nullptr;

PluginLibrary& PluginLibrary::getInstance()
{
    if (instance == nullptr)
    {
        instance = new PluginLibrary();
    }

    return *instance;
}

PluginLibrary::PluginLibrary() : Thread ("Plugin scan") {}

PluginLibrary::~PluginLibrary()
{
    stopThread (kStopTimeoutMs);
    cancelPendingUpdate();
    instance = nullptr;
}

void PluginLibrary::scan (const juce::StringArray& extraFolders)
{
    if (scanning)
        return;

    installer = juce::File();
    start (extraFolders);
}

void PluginLibrary::install (const juce::File& windowsInstaller, const juce::StringArray& extraFolders)
{
    if (scanning)
        return;

    installer = windowsInstaller;
    start (extraFolders);
}

juce::File PluginLibrary::getPluginFolder() const
{
    if (findPluginFolder == nullptr)
        return {};

    const juce::File folder = findPluginFolder();
    folder.createDirectory();
    return folder;
}

void PluginLibrary::start (const juce::StringArray& extraFolders)
{
    folders = extraFolders;
    const juce::File ownFolder = getPluginFolder();
    if (ownFolder != juce::File())
    {
        folders.addIfNotAlreadyThere (ownFolder.getFullPathName());
    }
    scanning = true;
    completed = false;
    preparing = canRunWindowsPlugins();
    showProgress ({});
    startThread (juce::Thread::Priority::low);
}

void PluginLibrary::cancel() { signalThreadShouldExit(); }

void PluginLibrary::shutDown()
{
    onFinished = nullptr;
    findPluginFolder = nullptr;
    removeAllChangeListeners();
    stopThread (kStopTimeoutMs);
    cancelPendingUpdate();
}

void PluginLibrary::retryFailed (const juce::StringArray& extraFolders)
{
    if (scanning)
        return;

    PluginManager::getInstance().getKnownPluginList().clearBlacklistedFiles();
    scan (extraFolders);
}

PluginLibrary::Progress PluginLibrary::getProgress() const
{
    const juce::ScopedLock scope (lock);
    return progress;
}

void PluginLibrary::showProgress (const Progress& newProgress)
{
    {
        const juce::ScopedLock scope (lock);
        progress = newProgress;
    }
    triggerAsyncUpdate();
}

bool PluginLibrary::runOnMessageThread (std::function<void()> action) const
{
    const std::shared_ptr<MessageJob> job = std::make_shared<MessageJob>();
    job->action = std::move (action);
    juce::MessageManager::callAsync (
        [job]
        {
            job->action();
            job->finished.signal();
        });
    while (!job->finished.wait (kWaitMs))
    {
        if (threadShouldExit())
            return false;
    }

    return true;
}

void PluginLibrary::run()
{
    prepareRuntime();
    startWine();
    preparing = false;
    runInstaller();
    findPlugins();
    completed = true;
    triggerAsyncUpdate();
}

bool PluginLibrary::canRunWindowsPlugins() const
{
    const WindowsPlugins::Support support = PluginManager::getInstance().getWindowsPlugins().getSupport();
    return support == WindowsPlugins::Support::Ready ||
           (support == WindowsPlugins::Support::Missing && findWindowsRuntimePackages().isAvailable());
}

void PluginLibrary::prepareRuntime()
{
    PluginManager& manager = PluginManager::getInstance();
    const WindowsPlugins& windowsPlugins = manager.getWindowsPlugins();
    const WindowsPlugins::Support support = windowsPlugins.getSupport();
    const WindowsRuntimePackages packages = findWindowsRuntimePackages();
    const bool canInstall = support == WindowsPlugins::Support::Missing || support == WindowsPlugins::Support::Ready;
    if (!canInstall || !packages.isAvailable())
        return;
    if (installer == juce::File() && !manager.hasWindowsPlugins (folders))
        return;

    if (!windowsPlugins.hasOwnRuntime())
    {
        const juce::String text = TRANS ("Downloading support for Windows plugins");
        showProgress ({0, 100, {}, text});
        const InstrumentDownload::State state = installWindowsRuntime (
            packages, windowsPlugins.getRuntimeFolder(), [this] { return threadShouldExit(); },
            [this, &text] (int percent) { showProgress ({percent, 100, {}, text}); });
        runtimeFailed = state != InstrumentDownload::State::Finished && state != InstrumentDownload::State::Idle;
    }
    if (windowsPlugins.hasOwnRuntime() && !threadShouldExit())
    {
        showProgress ({0, 0, {}, TRANS ("Setting up Windows plugins")});
        runtimeFailed = !windowsPlugins.setUpDrive();
    }
    showProgress ({});
}

void PluginLibrary::startWine()
{
    PluginManager& manager = PluginManager::getInstance();
    const juce::Array<juce::PluginDescription> plugins = manager.getKnownPluginList().getTypes();
    const bool hasBridges = std::any_of (plugins.begin(), plugins.end(), [&manager] (const juce::PluginDescription& plugin)
                                         { return manager.getWindowsPlugins().isBridge (plugin.fileOrIdentifier); });
    juce::ChildProcess process;
    if (!hasBridges || !manager.getWindowsPlugins().startWine (process))
        return;

    while (process.isRunning() && !threadShouldExit())
    {
        wait (kWaitMs);
    }
}

void PluginLibrary::runInstaller()
{
    if (installer == juce::File() || threadShouldExit())
        return;

    showProgress ({0, 0, {}, TRANS ("Follow the steps in the setup window")});
    juce::ChildProcess process;
    if (!PluginManager::getInstance().getWindowsPlugins().startInstaller (process, installer))
        return;

    while (process.isRunning() && !threadShouldExit())
    {
        wait (kInstallerWaitMs);
    }
    showProgress ({});
}

void PluginLibrary::findPlugins()
{
    PluginManager& manager = PluginManager::getInstance();
    juce::KnownPluginList& known = manager.getKnownPluginList();
    std::vector<ScanJob> jobs;
    manager.removeMissingPlugins();
    for (juce::AudioPluginFormat* format : manager.getFormatManager().getFormats())
    {
        const std::shared_ptr<juce::StringArray> files = std::make_shared<juce::StringArray>();
        const std::function<void()> search = [format, files, &manager, extra = folders]
        { *files = manager.findPluginFiles (*format, extra); };
        if (format->getName() != kLv2)
        {
            search();
        }
        else if (!runOnMessageThread (search))
        {
            return;
        }

        const juce::StringArray failed = known.getBlacklistedFiles();
        for (const juce::String& file : *files)
        {
            if (threadShouldExit())
                return;
            if (!failed.contains (file) && !known.isListingUpToDate (file, *format))
            {
                jobs.push_back ({format, file});
            }
        }
    }

    const int total = static_cast<int> (jobs.size());
    for (int i = 0; i < total; ++i)
    {
        if (threadShouldExit())
            return;

        const ScanJob& job = jobs[static_cast<size_t> (i)];
        showProgress ({i, total, job.file});
        const std::shared_ptr<bool> found = std::make_shared<bool> (false);
        const std::function<void()> scanFile = [found, name = job.format->getName(), file = job.file, &manager]
        { *found = !manager.scanFile (name, file).found.isEmpty(); };
        if (job.format->getName() != kLv2)
        {
            scanFile();
        }
        else if (!runOnMessageThread (scanFile))
        {
            return;
        }
        if (!*found && !threadShouldExit())
        {
            known.addToBlacklist (job.file);
        }
    }
    showProgress ({total, total, {}});
}

void PluginLibrary::handleAsyncUpdate()
{
    if (scanning && completed)
    {
        waitForThreadToExit (kStopTimeoutMs);
        scanning = false;
        juce::NullCheckedInvocation::invoke (onFinished);
    }
    sendChangeMessage();
}

std::vector<juce::PluginDescription> getPlugins()
{
    const juce::Array<juce::PluginDescription> types = PluginManager::getInstance().getKnownPluginList().getTypes();
    std::vector<juce::PluginDescription> plugins (types.begin(), types.end());
    std::sort (plugins.begin(), plugins.end(),
               [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
               {
                   const int order = a.name.compareNatural (b.name);
                   return order != 0 ? order < 0 : a.pluginFormatName > b.pluginFormatName;
               });
    return plugins;
}

std::vector<Asset> getPluginAssets (Asset::Kind kind)
{
    std::vector<Asset> assets;
    std::map<juce::String, size_t> indexOfName;
    std::vector<int> preferences;
    for (const juce::PluginDescription& plugin : getPlugins())
    {
        if (plugin.isInstrument != (kind == Asset::Kind::Instrument))
            continue;

        const Asset asset{kind, PluginManager::processorTypeFor (plugin), plugin.name};
        const int preference = kPreferredFormats.indexOf (plugin.pluginFormatName);
        const std::pair<std::map<juce::String, size_t>::iterator, bool> added =
            indexOfName.emplace (plugin.name.toLowerCase(), assets.size());
        const size_t index = added.first->second;
        if (added.second)
        {
            assets.push_back (asset);
            preferences.push_back (preference);
        }
        else if (preference > preferences[index])
        {
            assets[index] = asset;
            preferences[index] = preference;
        }
    }
    return assets;
}

void addPluginMenu (juce::PopupMenu& menu, Asset::Kind kind, std::function<void (const Asset&)> choose)
{
    const std::vector<Asset> assets = getPluginAssets (kind);
    if (assets.empty())
        return;

    std::map<juce::String, juce::String> makers;
    for (const juce::PluginDescription& plugin : getPlugins())
    {
        makers[PluginManager::processorTypeFor (plugin)] = getMaker (plugin);
    }

    std::map<juce::String, juce::PopupMenu> groups;
    juce::PopupMenu plugins;
    const bool isLong = assets.size() > static_cast<size_t> (kLargestFlatMenu);
    for (const Asset& asset : assets)
    {
        juce::PopupMenu& target = isLong ? groups[makers[asset.value]] : plugins;
        target.addItem (asset.name, [asset, choose] { choose (asset); });
    }
    for (const std::pair<const juce::String, juce::PopupMenu>& group : groups)
    {
        plugins.addSubMenu (group.first, group.second);
    }
    menu.addSeparator();
    menu.addSubMenu (TRANS ("Plugins"), plugins);
}

bool isPluginType (const juce::String& processorType) { return processorType.startsWith ("plugin:"); }

juce::String getProcessorName (const juce::String& processorType)
{
    const BuiltinInfo* info = findBuiltin (builtinTypeIdFrom (processorType));
    if (info != nullptr)
        return info->displayName;

    juce::String format;
    juce::String file;
    int uniqueId = 0;
    if (!PluginManager::parseProcessorType (processorType, format, file, uniqueId))
        return processorType.fromLastOccurrenceOf (":", false, false);

    for (const juce::PluginDescription& plugin : PluginManager::getInstance().getKnownPluginList().getTypes())
    {
        if (PluginManager::processorTypeFor (plugin) == processorType)
            return plugin.name;
    }

    const juce::String name = file.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
    const int dot = name.lastIndexOfChar ('.');
    return dot > 0 ? name.substring (0, dot) : name;
}
} // namespace syntra
