#pragma once
// Per-user application settings (Session A): audio device, MCP server, recent files.
// Stored in the platform's settings folder (Linux: ~/.config/SYNTRA/SYNTRA.settings).
// Shared by the app, syntra-cli and the syntra-mcp bridge.

#include <juce_data_structures/juce_data_structures.h>

namespace syntra
{
class AppSettings
{
public:
    static constexpr int kDefaultMcpPort = 47800;
    static constexpr const char* kMcpEnabledKey = "mcpEnabled";

    /** Uses the standard settings file. */
    AppSettings();
    /** Uses a specific file (tests). */
    explicit AppSettings (const juce::File& file);

    juce::File getFile() const { return props->getFile(); }

    // ---- audio
    std::unique_ptr<juce::XmlElement> getAudioDeviceState() const;
    void setAudioDeviceState (const juce::XmlElement*);

    // ---- MCP server
    bool isMcpEnabled() const;
    void setMcpEnabled (bool);
    int getMcpPort() const;
    void setMcpPort (int);
    /** Bearer token for the MCP server; created (random, 64 hex chars) on first use. */
    juce::String getMcpToken();
    juce::String regenerateMcpToken();

    // ---- recent projects (most recent first)
    juce::StringArray getRecentProjects() const;
    void addRecentProject (const juce::File&);

    /** Generic access for other settings (e.g. UI preferences owned by Session B). */
    juce::PropertiesFile& getProperties() { return *props; }

    bool save() { return props->saveIfNeeded(); }

    static juce::PropertiesFile::Options defaultOptions();

private:
    std::unique_ptr<juce::PropertiesFile> props;
};
} // namespace syntra
