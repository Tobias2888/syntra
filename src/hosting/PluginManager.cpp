#include "hosting/PluginManager.h"

#include "hosting/ClapFormat.h"
#include "io/AppSettings.h"

namespace syntra
{
PluginManager* PluginManager::instance = nullptr;

PluginManager& PluginManager::getInstance()
{
    if (instance == nullptr)
        instance = new PluginManager();
    return *instance;
}

PluginManager::PluginManager()
{
    juce::addDefaultFormatsToManager (formatManager);
    formatManager.addFormat (std::make_unique<ClapPluginFormat>());
}

PluginManager::~PluginManager()
{
    if (instance == this)
        instance = nullptr;
}

void PluginManager::loadLv2Bundle (const juce::String& bundlePath)
{
    for (auto* format : formatManager.getFormats())
        if (format->getName() == "LV2")
        {
            juce::OwnedArray<juce::PluginDescription> found;
            format->findAllTypesForFile (found, bundlePath);
            for (auto* d : found)
                lv2Bundles[d->fileOrIdentifier] = bundlePath;
        }
}

juce::StringArray PluginManager::getEnvironment (const juce::String& fileOrIdentifier) const
{
    if (windowsPlugins.isBridge (fileOrIdentifier))
        return windowsPlugins.getEnvironment();

    return pluginDocuments.getEnvironment (fileOrIdentifier);
}

juce::String PluginManager::processorTypeFor (const juce::PluginDescription& d)
{
    return "plugin:" + d.pluginFormatName + ":" + d.fileOrIdentifier + ":" + juce::String (d.uniqueId);
}

bool PluginManager::parseProcessorType (const juce::String& type, juce::String& format, juce::String& fileOrIdentifier, int& uniqueId)
{
    if (!type.startsWith ("plugin:"))
        return false;
    const auto rest = type.fromFirstOccurrenceOf ("plugin:", false, false);
    format = rest.upToFirstOccurrenceOf (":", false, false);
    const auto afterFormat = rest.fromFirstOccurrenceOf (":", false, false);
    fileOrIdentifier = afterFormat.upToLastOccurrenceOf (":", false, false);
    uniqueId = afterFormat.fromLastOccurrenceOf (":", false, false).getIntValue();
    return format.isNotEmpty() && fileOrIdentifier.isNotEmpty();
}

juce::File PluginManager::getScannerExecutable() const
{
    if (scanner != juce::File())
        return scanner;
    const auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
#if JUCE_WINDOWS
    return dir.getChildFile ("syntra-scanner.exe");
#else
    return dir.getChildFile ("syntra-scanner");
#endif
}

PluginManager::ScanResult PluginManager::scanFile (const juce::String& formatName, const juce::String& fileOrIdentifier, int timeoutMs)
{
    const juce::StringArray environment = getEnvironment (fileOrIdentifier);
    const ScopedEnvironment scope (environment);
    ScanResult result;
    const auto exe = getScannerExecutable();

    if (formatName == "LV2" && juce::File::isAbsolutePath (fileOrIdentifier) && juce::File (fileOrIdentifier).isDirectory())
    {
        // LV2 discovery reads TTL metadata only, so it is safe in-process; this also registers the bundle
        loadLv2Bundle (fileOrIdentifier);
        for (auto& [uri, bundle] : lv2Bundles)
            if (bundle == fileOrIdentifier)
                for (auto* format : formatManager.getFormats())
                    if (format->getName() == "LV2")
                    {
                        juce::OwnedArray<juce::PluginDescription> found;
                        format->findAllTypesForFile (found, fileOrIdentifier);
                        for (auto* d : found)
                            if (d->fileOrIdentifier == uri)
                                result.found.add (*d);
                    }
        for (auto& d : result.found)
            knownPlugins.addType (d);
        if (result.found.isEmpty())
            result.error = "No LV2 plugin found in " + fileOrIdentifier;
        else
            ++listVersion;
        return result;
    }

    if (!exe.existsAsFile())
    {
        // No helper: scan in-process (a crashing plugin would take us down; only used in tests/dev setups)
        for (auto* format : formatManager.getFormats())
            if (format->getName() == formatName)
            {
                juce::OwnedArray<juce::PluginDescription> found;
                format->findAllTypesForFile (found, fileOrIdentifier);
                for (auto* d : found)
                    result.found.add (*d);
            }
        if (result.found.isEmpty())
            result.error = "No plugin found in " + fileOrIdentifier;
        return result;
    }

    // The helper writes its result to a file: waiting for the process (with the timeout) never depends on reading
    // its output, so a plugin that hangs (licence dialog, network check) cannot block the scan.
    juce::TemporaryFile resultFile (".xml");
    juce::ChildProcess child;
    juce::StringArray command;
    if (!environment.isEmpty())
    {
        command.add ("env");
        command.addArray (environment);
    }
    command.addArray (juce::StringArray{exe.getFullPathName(), formatName, fileOrIdentifier, resultFile.getFile().getFullPathName()});
    if (!child.start (command, 0))
    {
        result.error = "Could not start " + exe.getFullPathName();
        return result;
    }
    if (!child.waitForProcessToFinish (timeoutMs))
    {
        child.kill();
        result.error = "Scanning timed out after " + juce::String (timeoutMs / 1000) + " s (the plugin may be waiting for input)";
        return result;
    }
    if (child.getExitCode() != 0)
    {
        result.error = "The plugin crashed or failed while scanning (exit code " + juce::String (child.getExitCode()) + ")";
        return result;
    }
    const auto output = resultFile.getFile().loadFileAsString();

    const auto xmlText = output.fromFirstOccurrenceOf ("<?xml", true, false);
    if (auto xml = juce::parseXML (xmlText))
        for (auto* e : xml->getChildIterator())
        {
            juce::PluginDescription d;
            if (d.loadFromXml (*e))
                result.found.add (d);
        }
    for (auto& d : result.found)
        knownPlugins.addType (d);
    if (!result.found.isEmpty())
        ++listVersion;
    if (result.found.isEmpty())
        result.error = "No plugin found in " + fileOrIdentifier;
    return result;
}

juce::StringArray PluginManager::findPluginFiles (juce::AudioPluginFormat& format, const juce::StringArray& extraFolders)
{
    juce::FileSearchPath paths = format.getDefaultLocationsToSearch();
    for (const juce::String& folder : extraFolders)
    {
        paths.add (juce::File (folder));
    }
    windowsPlugins.addInstallFolders (paths, format.getName());
    paths.removeRedundantPaths();

    const juce::StringArray files = format.searchPathsForPlugins (paths, true, true);
    return windowsPlugins.replaceWithBridges (files, format.getName());
}

bool PluginManager::hasWindowsPlugins (const juce::StringArray& extraFolders)
{
    for (juce::AudioPluginFormat* format : formatManager.getFormats())
    {
        if (format->getName() == "LV2")
            continue;

        juce::FileSearchPath paths = format->getDefaultLocationsToSearch();
        for (const juce::String& folder : extraFolders)
        {
            paths.add (juce::File (folder));
        }
        windowsPlugins.addInstallFolders (paths, format->getName());
        for (const juce::String& file : format->searchPathsForPlugins (paths, true, true))
        {
            if (WindowsPlugins::findWindowsBinary (juce::File (file)) != juce::File())
                return true;
        }
    }

    return false;
}

bool PluginManager::isWindowsPlugin (const juce::String& processorType) const
{
    juce::String format, file;
    int uid = 0;
    return parseProcessorType (processorType, format, file, uid) && windowsPlugins.isBridge (file);
}

void PluginManager::removeMissingPlugins()
{
    windowsPlugins.removeStaleBridges();
    for (const juce::PluginDescription& plugin : knownPlugins.getTypes())
    {
        if (plugin.pluginFormatName == "LV2" || juce::File (plugin.fileOrIdentifier).exists())
            continue;

        knownPlugins.removeType (plugin);
    }
}

int PluginManager::scanAll (const juce::StringArray& extraFolders, std::function<void (int, int, const juce::String&)> progress)
{
    struct Job
    {
        juce::AudioPluginFormat* format;
        juce::String file;
    };
    std::vector<Job> jobs;
    removeMissingPlugins();
    for (auto* format : formatManager.getFormats())
    {
        for (auto& file : findPluginFiles (*format, extraFolders))
            if (!knownPlugins.isListingUpToDate (file, *format) && !knownPlugins.getBlacklistedFiles().contains (file))
                jobs.push_back ({format, file});
    }

    int added = 0;
    for (size_t i = 0; i < jobs.size(); ++i)
    {
        if (progress != nullptr)
            progress ((int) i, (int) jobs.size(), jobs[i].file);
        auto r = scanFile (jobs[i].format->getName(), jobs[i].file);
        if (r.error.isNotEmpty() && r.found.isEmpty())
        {
            knownPlugins.addToBlacklist (jobs[i].file);
            continue;
        }
        for (auto& d : r.found)
            if (knownPlugins.addType (d))
                ++added;
    }
    if (progress != nullptr)
        progress ((int) jobs.size(), (int) jobs.size(), {});
    return added;
}

std::unique_ptr<juce::AudioPluginInstance> PluginManager::createInstance (const juce::String& processorType, juce::String& error)
{
    juce::String formatName, file;
    int uid = 0;
    if (!parseProcessorType (processorType, formatName, file, uid))
    {
        error = "Not a plugin type: " + processorType;
        return nullptr;
    }

    if (!windowsPlugins.canLoad (file))
    {
        error = "Plugin not found: " + file;
        return nullptr;
    }

    auto find = [&]() -> std::optional<juce::PluginDescription>
    {
        for (auto& d : knownPlugins.getTypes())
            if (d.pluginFormatName == formatName && d.fileOrIdentifier == file && (uid == 0 || d.uniqueId == uid))
                return d;
        return std::nullopt;
    };

    auto description = find();
    if (!description)
    {
        // not scanned yet (project from another machine, or a fresh install): scan that file now
        for (auto& d : scanFile (formatName, file).found)
            knownPlugins.addType (d);
        description = find();
    }
    if (!description)
    {
        error = "Plugin not found: " + file;
        return nullptr;
    }

    const ScopedEnvironment environment (getEnvironment (file));
    if (formatName == "LV2")
        if (auto it = lv2Bundles.find (file); it != lv2Bundles.end())
            loadLv2Bundle (it->second); // make sure the bundle is known to the LV2 world

    return formatManager.createPluginInstance (*description, 48000.0, 512, error);
}

void PluginManager::loadFrom (AppSettings& settings)
{
    if (auto xml = settings.getProperties().getXmlValue ("knownPlugins"))
        knownPlugins.recreateFromXml (*xml);
    ++listVersion;
    if (auto xml = settings.getProperties().getXmlValue ("lv2Bundles"))
        for (auto* e : xml->getChildIterator())
            lv2Bundles[e->getStringAttribute ("uri")] = e->getStringAttribute ("path");
}

void PluginManager::saveTo (AppSettings& settings) const
{
    if (auto xml = knownPlugins.createXml())
        settings.getProperties().setValue ("knownPlugins", xml.get());
    juce::XmlElement bundles ("LV2BUNDLES");
    for (auto& [uri, path] : lv2Bundles)
    {
        auto* e = bundles.createNewChildElement ("BUNDLE");
        e->setAttribute ("uri", uri);
        e->setAttribute ("path", path);
    }
    settings.getProperties().setValue ("lv2Bundles", &bundles);
}
} // namespace syntra
