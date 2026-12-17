#include "hosting/WindowsPlugins.h"

#include <cstdlib>

namespace syntra
{
namespace
{
    constexpr int kCopyTimeoutMs = 600000;
    constexpr int kPrefixTimeoutMs = 180000;
    constexpr int kServerTimeoutMs = 60000;
    constexpr int kServerStartTimeoutMs = 2000;
    constexpr const char* kServerStaysOption = "-p900";
    constexpr int kPeOffsetPosition = 0x3c;
    constexpr int kMachineOffset = 4;
    constexpr int kMachine32Bit = 0x14c;
    constexpr const char* kVst3 = "VST3";
    constexpr const char* kClap = "CLAP";
    [[maybe_unused]] constexpr const char* kLv2 = "LV2";
    constexpr const char* k64BitFolder = "x86_64-win";
    constexpr const char* k32BitFolder = "x86-win";

    juce::File getHome() { return juce::File::getSpecialLocation (juce::File::userHomeDirectory); }

    [[maybe_unused]] juce::File findProgram (const juce::String& name)
    {
        const juce::String path = juce::SystemStats::getEnvironmentVariable ("PATH", "/usr/local/bin:/usr/bin:/bin");
        for (const juce::String& folder : juce::StringArray::fromTokens (path, ":", {}))
        {
            if (!juce::File::isAbsolutePath (folder))
                continue;

            const juce::File program = juce::File (folder).getChildFile (name);
            if (program.existsAsFile())
                return program;
        }

        return {};
    }

    juce::File findYabridge()
    {
        const juce::String dataHome = juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
        juce::Array<juce::File> folders;
        if (juce::File::isAbsolutePath (dataHome))
        {
            folders.add (juce::File (dataHome).getChildFile ("yabridge"));
        }
        folders.add (getHome().getChildFile (".local/share/yabridge"));
        for (const char* folder : {"/usr/lib", "/usr/lib64", "/usr/lib/x86_64-linux-gnu", "/usr/local/lib", "/usr/local/lib64"})
        {
            folders.add (juce::File (folder));
        }
        for (const juce::File& folder : folders)
        {
            if (folder.getChildFile ("libyabridge-chainloader-vst3.so").existsAsFile())
                return folder;
        }

        return {};
    }

    bool isWindowsFile (const juce::File& file)
    {
        juce::FileInputStream stream (file);
        return stream.openedOk() && stream.readByte() == 'M' && stream.readByte() == 'Z';
    }

    bool is32BitFile (const juce::File& file)
    {
        juce::FileInputStream stream (file);
        if (!stream.openedOk() || !stream.setPosition (kPeOffsetPosition))
            return false;

        const int offset = stream.readInt();
        return stream.setPosition (static_cast<juce::int64> (offset) + kMachineOffset) &&
               static_cast<juce::uint16> (stream.readShort()) == kMachine32Bit;
    }

    [[maybe_unused]] bool hasFiles (const juce::File& folder, const juce::String& pattern)
    {
        return folder.getNumberOfChildFiles (juce::File::findFiles, pattern) > 0;
    }

    [[maybe_unused]] bool isWindowsLv2 (const juce::File& bundle)
    {
        return hasFiles (bundle, "*.dll") && !hasFiles (bundle, "*.so;*.dylib");
    }

    juce::File findBridgedBinary (const juce::File& bridge)
    {
        if (!bridge.isDirectory())
            return bridge.withFileExtension (".clap-win").getLinkedTarget();

        for (const char* folder : {k64BitFolder, k32BitFolder})
        {
            const juce::File link = bridge.getChildFile ("Contents").getChildFile (folder).getChildFile (bridge.getFileName());
            if (link.isSymbolicLink())
                return link.getLinkedTarget();
        }

        return {};
    }

    bool placeLink (const juce::File& link, const juce::File& target)
    {
        if (link.isSymbolicLink() && link.getLinkedTarget() == target)
            return true;

        link.deleteFile();
        return link.getParentDirectory().createDirectory().wasOk() && target.createSymbolicLink (link, true);
    }

    bool placeCopy (const juce::File& copy, const juce::File& source)
    {
        if (copy.existsAsFile() && copy.getSize() == source.getSize())
            return true;

        return copy.getParentDirectory().createDirectory().wasOk() && source.copyFileTo (copy);
    }

    bool copyInstalledPlugins (const juce::File& from, const juce::File& to)
    {
        const juce::File target = to.getChildFile ("drive_c");
        if (target.createDirectory().failed())
            return false;
        if (!WindowsPlugins::is64BitPrefix (from))
            return true;

        for (const char* name : {"Program Files", "Program Files (x86)", "ProgramData", "users"})
        {
            const juce::File source = from.getChildFile ("drive_c").getChildFile (name);
            if (!source.isDirectory())
                continue;

            juce::ChildProcess copy;
            const juce::StringArray command{"cp", "-a", source.getFullPathName(), target.getFullPathName()};
            if (!copy.start (command, 0) || !copy.waitForProcessToFinish (kCopyTimeoutMs) || copy.getExitCode() != 0)
                return false;
        }
        return true;
    }

    juce::File choosePrefix (const juce::File& ownPrefix)
    {
        const juce::String chosen = juce::SystemStats::getEnvironmentVariable ("WINEPREFIX", {});
        if (juce::File::isAbsolutePath (chosen) && WindowsPlugins::is64BitPrefix (juce::File (chosen)))
            return juce::File (chosen);

        const juce::File standard = getHome().getChildFile (".wine");
        return WindowsPlugins::is64BitPrefix (standard) ? standard : ownPrefix;
    }
} // namespace

WindowsPlugins::WindowsPlugins()
    : WindowsPlugins (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Windows plugins"),
                      findYabridge())
{
}

WindowsPlugins::WindowsPlugins (const juce::File& dataFolder, const juce::File& yabridgeFolder)
    : runtime (dataFolder.getChildFile ("Runtime"))
    , bridges (dataFolder.getChildFile ("Bridges"))
    , ownPrefix (dataFolder.getChildFile ("Drive"))
    , previousPrefix (dataFolder.getChildFile ("Wine"))
    , systemPrefix (choosePrefix (dataFolder.getChildFile ("Wine")))
    , systemYabridge (yabridgeFolder)
{
}

WindowsPlugins::Support WindowsPlugins::getSupport() const
{
#if JUCE_WINDOWS
    return Support::Native;
#elif JUCE_LINUX && JUCE_INTEL && JUCE_64BIT
    return getWineProgram ("wine").existsAsFile() && getChainloader (kVst3).existsAsFile() ? Support::Ready : Support::Missing;
#else
    return Support::Unavailable;
#endif
}

bool WindowsPlugins::hasOwnRuntime() const
{
    return runtime.getChildFile ("wine/bin/wine").existsAsFile() &&
           runtime.getChildFile ("share/yabridge/libyabridge-chainloader-vst3.so").existsAsFile();
}

bool WindowsPlugins::usesOwnRuntime() const { return hasOwnRuntime() && is64BitPrefix (ownPrefix); }

juce::File WindowsPlugins::getWineProgram (const juce::String& name) const
{
    return usesOwnRuntime() ? runtime.getChildFile ("wine/bin").getChildFile (name) : findProgram (name);
}

juce::File WindowsPlugins::getYabridge() const { return usesOwnRuntime() ? runtime.getChildFile ("share/yabridge") : systemYabridge; }

juce::File WindowsPlugins::getPrefix() const { return usesOwnRuntime() ? ownPrefix : systemPrefix; }

juce::StringArray WindowsPlugins::getEnvironment() const { return createEnvironment (getPrefix(), usesOwnRuntime()); }

juce::StringArray WindowsPlugins::createEnvironment (const juce::File& prefix, bool isOwn) const
{
    juce::StringArray variables{"WINEPREFIX=" + prefix.getFullPathName(), "WINEARCH=win64"};
    if (isOwn)
    {
        const juce::File programs = runtime.getChildFile ("wine/bin");
        variables.add ("WINELOADER=" + programs.getChildFile ("wine").getFullPathName());
        variables.add ("WINESERVER=" + programs.getChildFile ("wineserver").getFullPathName());
        variables.add ("XDG_DATA_HOME=" + runtime.getChildFile ("share").getFullPathName());
    }
    return variables;
}

juce::StringArray WindowsPlugins::createCommand (const juce::StringArray& arguments) const
{
    juce::StringArray command{"env"};
    command.addArray (getEnvironment());
    command.addArray (arguments);
    return command;
}

bool WindowsPlugins::isBridge (const juce::String& fileOrIdentifier) const
{
    return juce::File::isAbsolutePath (fileOrIdentifier) && juce::File (fileOrIdentifier).isAChildOf (bridges);
}

bool WindowsPlugins::is64BitPrefix (const juce::File& folder)
{
    juce::FileInputStream stream (folder.getChildFile ("system.reg"));
    if (!stream.openedOk())
        return false;

    constexpr int kHeaderLines = 8;
    for (int i = 0; i < kHeaderLines && !stream.isExhausted(); ++i)
    {
        if (stream.readNextLine().trim() == "#arch=win64")
            return true;
    }

    return false;
}

bool WindowsPlugins::preparePrefix() const
{
    const juce::File prefix = getPrefix();
    if (is64BitPrefix (prefix))
        return true;

    return getSupport() == Support::Ready && createPrefix (prefix, usesOwnRuntime());
}

bool WindowsPlugins::createPrefix (const juce::File& prefix, bool isOwn) const
{
    if (prefix.createDirectory().failed())
        return false;

    const juce::File programs = runtime.getChildFile ("wine/bin");
    const juce::File wine = isOwn ? programs.getChildFile ("wine") : findProgram ("wine");
    const juce::File wineServer = isOwn ? programs.getChildFile ("wineserver") : findProgram ("wineserver");
    juce::StringArray command{"env"};
    command.addArray (createEnvironment (prefix, isOwn));
    juce::StringArray setupCommand = command;
    setupCommand.addArray ({"WINEDLLOVERRIDES=mscoree=;mshtml=", wine.getFullPathName(), "wineboot", "-i"});
    juce::ChildProcess setup;
    if (!setup.start (setupCommand, 0))
        return false;
    if (!setup.waitForProcessToFinish (kPrefixTimeoutMs))
    {
        setup.kill();
        return false;
    }

    command.addArray ({wineServer.getFullPathName(), "-w"});
    juce::ChildProcess server;
    if (server.start (command, 0))
    {
        server.waitForProcessToFinish (kServerTimeoutMs);
    }
    return is64BitPrefix (prefix);
}

bool WindowsPlugins::setUpDrive() const
{
    if (!hasOwnRuntime())
        return false;
    if (is64BitPrefix (ownPrefix))
        return true;

    const juce::File staging = ownPrefix.getSiblingFile (ownPrefix.getFileName() + ".part");
    staging.deleteRecursively();
    if (copyInstalledPlugins (previousPrefix, staging) && createPrefix (staging, true))
    {
        ownPrefix.deleteRecursively();
        if (staging.moveFileTo (ownPrefix))
            return true;
    }

    staging.deleteRecursively();
    return false;
}

bool WindowsPlugins::startWine (juce::ChildProcess& process) const
{
    if (getSupport() != Support::Ready || !is64BitPrefix (getPrefix()))
        return false;

    juce::ChildProcess server;
    if (server.start (createCommand ({getWineProgram ("wineserver").getFullPathName(), kServerStaysOption}), 0))
    {
        server.waitForProcessToFinish (kServerStartTimeoutMs);
    }
    return process.start (createCommand ({"WINEDEBUG=-all", getWineProgram ("wine").getFullPathName(), "cmd", "/c", "exit"}), 0);
}

bool WindowsPlugins::startInstaller (juce::ChildProcess& process, const juce::File& installer) const
{
    if (!installer.existsAsFile() || !preparePrefix())
        return false;

    const juce::String wine = getWineProgram ("wine").getFullPathName();
    return process.start (
        createCommand ({"WINEDLLOVERRIDES=powershell.exe=", wine, "start", "/wait", "/unix", installer.getFullPathName()}), 0);
}

void WindowsPlugins::addInstallFolders (juce::FileSearchPath& paths, const juce::String& format) const
{
    if ((format != kVst3 && format != kClap) || getSupport() != Support::Ready)
        return;

    juce::Array<juce::File> prefixes{getPrefix()};
    if (systemPrefix != previousPrefix)
    {
        prefixes.addIfNotAlreadyThere (systemPrefix);
    }
    for (const juce::File& prefix : prefixes)
    {
        for (const char* programs : {"Program Files", "Program Files (x86)"})
        {
            const juce::File folder =
                prefix.getChildFile ("drive_c").getChildFile (programs).getChildFile ("Common Files").getChildFile (format);
            if (folder.isDirectory())
            {
                paths.add (folder);
            }
        }
    }
}

juce::File WindowsPlugins::findWindowsBinary (const juce::File& plugin)
{
    if (!plugin.isDirectory())
        return isWindowsFile (plugin) ? plugin : juce::File();

    const juce::File contents = plugin.getChildFile ("Contents");
    if (contents.getChildFile ("MacOS").isDirectory() || contents.getNumberOfChildFiles (juce::File::findDirectories, "*-linux") > 0)
        return {};

    for (const char* folder : {k64BitFolder, k32BitFolder})
    {
        const juce::Array<juce::File> binaries = contents.getChildFile (folder).findChildFiles (juce::File::findFiles, false, "*.vst3");
        if (!binaries.isEmpty())
            return binaries.getFirst();
    }

    return {};
}

juce::StringArray WindowsPlugins::replaceWithBridges (const juce::StringArray& files, const juce::String& format) const
{
#if JUCE_WINDOWS
    juce::ignoreUnused (format);
    return files;
#else
    const bool isReady = getSupport() == Support::Ready;
    juce::StringArray result;
    juce::StringArray bridged;
    for (const juce::String& path : files)
    {
        const juce::File file (path);
        if (format == kLv2)
        {
            if (!isWindowsLv2 (file))
            {
                result.add (path);
            }
            continue;
        }

        if (findWindowsBinary (file) == juce::File())
        {
            result.add (path);
            continue;
        }
        if (!isReady || bridged.contains (file.getFileName()))
            continue;

        const juce::File bridge = preparePrefix() ? createBridge (file, format) : juce::File();
        if (bridge != juce::File())
        {
            bridged.add (file.getFileName());
            result.add (bridge.getFullPathName());
        }
    }
    return result;
#endif
}

juce::File WindowsPlugins::getChainloader (const juce::String& format) const
{
    const juce::File folder = getYabridge();
    if (folder == juce::File())
        return {};

    return folder.getChildFile ("libyabridge-chainloader-" + format.toLowerCase() + ".so");
}

juce::File WindowsPlugins::createBridge (const juce::File& plugin, const juce::String& format) const
{
    const juce::File binary = findWindowsBinary (plugin);
    const juce::File chainloader = getChainloader (format);
    if (binary == juce::File() || is32BitFile (binary) || !chainloader.existsAsFile())
        return {};

    const juce::String name = plugin.getFileNameWithoutExtension();
    const juce::File bridge = bridges.getChildFile (name + "." + format.toLowerCase());
    if (format == kClap)
    {
        if (!placeCopy (bridge, chainloader) || !placeLink (bridge.withFileExtension (".clap-win"), binary))
            return {};
    }
    else
    {
        const juce::File contents = bridge.getChildFile ("Contents");
        const juce::File link = contents.getChildFile (k64BitFolder).getChildFile (bridge.getFileName());
        if (!placeCopy (contents.getChildFile ("x86_64-linux").getChildFile (name + ".so"), chainloader) || !placeLink (link, binary))
            return {};
    }

    bridge.setLastModificationTime (binary.getLastModificationTime());
    return bridge;
}

void WindowsPlugins::removeStaleBridges() const
{
    for (const juce::File& bridge : bridges.findChildFiles (juce::File::findFilesAndDirectories, false, "*.vst3;*.clap"))
    {
        if (findBridgedBinary (bridge).existsAsFile())
            continue;

        bridge.withFileExtension (".clap-win").deleteFile();
        bridge.deleteRecursively();
    }
}

bool WindowsPlugins::canLoad (const juce::String& fileOrIdentifier) const
{
    if (!isBridge (fileOrIdentifier))
        return true;

    return getSupport() == Support::Ready && findBridgedBinary (juce::File (fileOrIdentifier)).existsAsFile();
}

ScopedEnvironment::ScopedEnvironment (const juce::StringArray& assignments)
{
#if JUCE_LINUX
    for (const juce::String& assignment : assignments)
    {
        const juce::String name = assignment.upToFirstOccurrenceOf ("=", false, false);
        const char* previous = std::getenv (name.toRawUTF8());
        variables.push_back ({name, previous != nullptr ? std::optional<juce::String> (juce::String::fromUTF8 (previous)) : std::nullopt});
        setenv (name.toRawUTF8(), assignment.fromFirstOccurrenceOf ("=", false, false).toRawUTF8(), 1);
    }
#else
    juce::ignoreUnused (assignments);
#endif
}

ScopedEnvironment::~ScopedEnvironment()
{
#if JUCE_LINUX
    for (const Variable& variable : variables)
    {
        if (variable.previous.has_value())
        {
            setenv (variable.name.toRawUTF8(), variable.previous->toRawUTF8(), 1);
        }
        else
        {
            unsetenv (variable.name.toRawUTF8());
        }
    }
#endif
}
} // namespace syntra
