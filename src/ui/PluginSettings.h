#pragma once

#include "ui/Icons.h"
#include "ui/PluginLibrary.h"

namespace syntra
{
class PluginSettings final : public juce::Component, private juce::ChangeListener
{
public:
    PluginSettings (bool searchesAtStart, const juce::StringArray& extraFolders);
    ~PluginSettings() override;

    std::function<void (bool searchesAtStart, const juce::StringArray& folders)> onChanged;

    void addFolder (const juce::String& folder);
    void removeFolder (int index);
    int getNumPlugins() const { return static_cast<int> (plugins.size()); }

    void paint (juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

private:
    class PluginRows;
    class FolderRows;

    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void refresh();
    void toggleSearch();
    void chooseFolder();
    void chooseInstaller();
    void changed();
    juce::String getStatus() const;

    juce::StringArray folders;
    std::vector<juce::PluginDescription> plugins;
    int numFailed = 0;
    double progress = 0.0;
    juce::TextButton searchButton;
    juce::TextButton retryButton;
    juce::ProgressBar progressBar{progress};
    juce::ToggleButton startSwitch;
    std::unique_ptr<PluginRows> pluginRows;
    juce::ListBox pluginList;
    std::unique_ptr<FolderRows> folderRows;
    juce::ListBox folderList;
    juce::TextButton addButton;
    juce::TextButton openButton;
    juce::TextButton installButton;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> introArea;
    juce::Rectangle<int> statusArea;
    juce::Rectangle<int> ownFolderArea;
    juce::Rectangle<int> windowsArea;
    juce::Rectangle<int> folderTitleArea;
};
} // namespace syntra
