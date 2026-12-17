#pragma once

#include "ui/Preferences.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
class SettingsView final : public juce::Component
{
public:
    enum class Page
    {
        General,
        Recording,
        Audio,
        Plugins,
        Graphics
    };

    SettingsView (juce::AudioDeviceManager& deviceManager, const Preferences& preferences);
    ~SettingsView() override;

    std::function<void (const Preferences&)> onChanged;

    void showPage (Page page);
    juce::Component* getPage (Page page) const;
    void resetPage (Page page);

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    class NavigationButton;
    class ScrollPage;
    class FolderField;

    struct Entry
    {
        std::unique_ptr<NavigationButton> button;
        std::unique_ptr<juce::Component> page;
    };

    void addPage (const juce::String& title, std::unique_ptr<juce::Component> page);
    std::unique_ptr<juce::Component> createGeneralPage();
    std::unique_ptr<juce::Component> createRecordingPage();
    std::unique_ptr<juce::Component> createPluginPage();
    std::unique_ptr<juce::Component> createGraphicsPage();
    void bindSwitch (juce::ToggleButton& button, bool& value);
    void replacePage (Page page, std::unique_ptr<juce::Component> content);
    void resetAudio();
    void changed();

    juce::AudioDeviceManager& deviceManager;

    Preferences preferences;
    std::vector<Entry> entries;
    juce::TextButton resetButton;
    Page currentPage = Page::General;
};
} // namespace syntra
