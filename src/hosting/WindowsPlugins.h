#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

namespace syntra
{
class WindowsPlugins
{
public:
    enum class Support
    {
        Native,
        Unavailable,
        Missing,
        Ready
    };

    WindowsPlugins();
    WindowsPlugins (const juce::File& dataFolder, const juce::File& yabridgeFolder);

    Support getSupport() const;
    bool hasOwnRuntime() const;
    const juce::File& getRuntimeFolder() const noexcept { return runtime; }
    juce::StringArray getEnvironment() const;
    bool isBridge (const juce::String& fileOrIdentifier) const;

    bool preparePrefix() const;
    bool setUpDrive() const;
    bool startWine (juce::ChildProcess& process) const;
    bool startInstaller (juce::ChildProcess& process, const juce::File& installer) const;

    void addInstallFolders (juce::FileSearchPath& paths, const juce::String& format) const;
    juce::StringArray replaceWithBridges (const juce::StringArray& files, const juce::String& format) const;
    juce::File createBridge (const juce::File& plugin, const juce::String& format) const;
    void removeStaleBridges() const;
    bool canLoad (const juce::String& fileOrIdentifier) const;

    static juce::File findWindowsBinary (const juce::File& plugin);
    static bool is64BitPrefix (const juce::File& folder);

private:
    bool usesOwnRuntime() const;
    bool createPrefix (const juce::File& prefix, bool isOwn) const;
    juce::File getWineProgram (const juce::String& name) const;
    juce::File getYabridge() const;
    juce::File getPrefix() const;
    juce::File getChainloader (const juce::String& format) const;
    juce::StringArray createEnvironment (const juce::File& prefix, bool isOwn) const;
    juce::StringArray createCommand (const juce::StringArray& arguments) const;

    juce::File runtime;
    juce::File bridges;
    juce::File ownPrefix;
    juce::File previousPrefix;
    juce::File systemPrefix;
    juce::File systemYabridge;
};

class ScopedEnvironment
{
public:
    explicit ScopedEnvironment (const juce::StringArray& assignments);
    ~ScopedEnvironment();

private:
    struct Variable
    {
        juce::String name;
        std::optional<juce::String> previous;
    };

    std::vector<Variable> variables;

    JUCE_DECLARE_NON_COPYABLE (ScopedEnvironment)
};

class ScopedWineEnvironment final : public ScopedEnvironment
{
public:
    ScopedWineEnvironment (const WindowsPlugins& windowsPlugins, const juce::String& fileOrIdentifier)
        : ScopedEnvironment (windowsPlugins.isBridge (fileOrIdentifier) ? windowsPlugins.getEnvironment() : juce::StringArray())
    {
    }
};
} // namespace syntra
