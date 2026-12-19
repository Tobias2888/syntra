#include "ui/PluginSettings.h"

#include "hosting/PluginManager.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kRowHeight = 28;
    constexpr int kButtonHeight = 28;
    constexpr int kFolderListHeight = 86;
    constexpr int kGap = 10;
    constexpr int kRemoveWidth = 28;

    juce::KnownPluginList& getKnownPlugins() { return PluginManager::getInstance().getKnownPluginList(); }

    WindowsPlugins::Support getWindowsSupport() { return PluginManager::getInstance().getWindowsPlugins().getSupport(); }

    juce::String describeWindowsSupport()
    {
        const PluginLibrary& library = PluginLibrary::getInstance();
        if (getWindowsSupport() == WindowsPlugins::Support::Native)
            return {};
        if (getWindowsSupport() == WindowsPlugins::Support::Unavailable)
            return TRANS ("Windows plugins do not run on this computer.");
        if (library.hasRuntimeFailed())
            return TRANS ("Support for Windows plugins could not be downloaded. Try again later.");
        if (library.canRunWindowsPlugins())
            return TRANS ("Windows plugins work too. Does yours have a setup file?");

        return TRANS ("To use Windows plugins, install Wine and yabridge.");
    }

    void paintRow (juce::Graphics& g, const juce::Component& colours, int row, int width, int height)
    {
        g.setColour (colours.findColour (themeControl).withAlpha (row % 2 == 0 ? 0.35f : 0.15f));
        g.fillRect (0, 0, width, height);
    }
} // namespace

class PluginSettings::PluginRows final : public juce::ListBoxModel
{
public:
    explicit PluginRows (PluginSettings& s) : settings (s) {}

    int getNumRows() override { return static_cast<int> (settings.plugins.size()); }

    juce::String getTooltipForRow (int row) override
    {
        return juce::isPositiveAndBelow (row, getNumRows()) ? settings.plugins[static_cast<size_t> (row)].fileOrIdentifier : juce::String();
    }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
    {
        if (!juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const juce::PluginDescription& plugin = settings.plugins[static_cast<size_t> (row)];
        paintRow (g, settings, row, width, height);
        juce::Rectangle<int> area = juce::Rectangle<int> (width, height).reduced (8, 0);
        const juce::Rectangle<int> format = area.removeFromRight (44);
        const juce::Rectangle<int> kind = area.removeFromRight (84);
        const juce::Rectangle<int> maker = area.removeFromRight (area.getWidth() * 2 / 5);
        g.setFont (juce::FontOptions (13.0f));
        g.setColour (settings.findColour (themeText));
        g.drawText (plugin.name, area, juce::Justification::centredLeft);
        g.setColour (settings.findColour (themeTextDim));
        g.drawText (plugin.manufacturerName, maker, juce::Justification::centredLeft);
        g.drawText (plugin.isInstrument ? TRANS ("Instrument") : TRANS ("Effect"), kind, juce::Justification::centredLeft);
        g.drawText (plugin.pluginFormatName, format, juce::Justification::centredRight);
    }

private:
    PluginSettings& settings;
};

class PluginSettings::FolderRows final : public juce::ListBoxModel
{
public:
    explicit FolderRows (PluginSettings& s) : settings (s) {}

    int getNumRows() override { return settings.folders.size(); }

    juce::String getTooltipForRow (int row) override { return settings.folders[row]; }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
    {
        paintRow (g, settings, row, width, height);
        juce::Rectangle<int> area (width, height);
        const juce::Rectangle<float> cross = area.removeFromRight (kRemoveWidth).toFloat().withSizeKeepingCentre (9.0f, 9.0f);
        g.setFont (juce::FontOptions (13.0f));
        g.setColour (settings.findColour (themeText));
        g.drawText (settings.folders[row], area.reduced (8, 0), juce::Justification::centredLeft);
        g.setColour (settings.findColour (themeTextDim));
        g.drawLine ({cross.getTopLeft(), cross.getBottomRight()}, 1.5f);
        g.drawLine ({cross.getBottomLeft(), cross.getTopRight()}, 1.5f);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& event) override
    {
        if (event.x > event.eventComponent->getWidth() - kRemoveWidth)
        {
            settings.removeFolder (row);
        }
    }

    void deleteKeyPressed (int row) override { settings.removeFolder (row); }

private:
    PluginSettings& settings;
};

PluginSettings::PluginSettings (bool searchesAtStart, const juce::StringArray& extraFolders)
    : folders (extraFolders)
    , retryButton (TRANS ("Try again"))
    , pluginRows (std::make_unique<PluginRows> (*this))
    , folderRows (std::make_unique<FolderRows> (*this))
    , addButton (TRANS ("Add folder") + "...")
    , openButton (TRANS ("Open folder"))
    , installButton (TRANS ("Run setup file") + "...")
{
    searchButton.onClick = [this] { toggleSearch(); };
    retryButton.setTooltip (TRANS ("Searches the plugins once more that could not be loaded"));
    retryButton.onClick = [this] { PluginLibrary::getInstance().retryFailed (folders); };
    startSwitch.setButtonText (TRANS ("Look for new plugins when SYNTRA starts"));
    startSwitch.setToggleState (searchesAtStart, juce::dontSendNotification);
    startSwitch.onClick = [this] { changed(); };
    addButton.onClick = [this] { chooseFolder(); };
    openButton.setTooltip (PluginLibrary::getInstance().getPluginFolder().getFullPathName());
    openButton.onClick = [] { PluginLibrary::getInstance().getPluginFolder().startAsProcess(); };
    installButton.setTooltip (TRANS ("Installs a Windows plugin from its .exe or .msi file"));
    installButton.onClick = [this] { chooseInstaller(); };
    for (juce::Button* button :
         std::initializer_list<juce::Button*>{&searchButton, &retryButton, &startSwitch, &addButton, &openButton, &installButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }

    pluginList.setModel (pluginRows.get());
    folderList.setModel (folderRows.get());
    for (juce::ListBox* list : {&pluginList, &folderList})
    {
        list->setRowHeight (kRowHeight);
        addAndMakeVisible (*list);
    }
    addChildComponent (progressBar);
    lookAndFeelChanged();
    PluginLibrary::getInstance().addChangeListener (this);
    getKnownPlugins().addChangeListener (this);
    refresh();
}

void PluginSettings::lookAndFeelChanged()
{
    for (juce::ListBox* list : {&pluginList, &folderList})
    {
        list->setColour (juce::ListBox::backgroundColourId, findColour (themeCanvas));
    }
}

PluginSettings::~PluginSettings()
{
    getKnownPlugins().removeChangeListener (this);
    PluginLibrary::getInstance().removeChangeListener (this);
}

void PluginSettings::changeListenerCallback (juce::ChangeBroadcaster*) { refresh(); }

void PluginSettings::refresh()
{
    PluginLibrary& library = PluginLibrary::getInstance();
    const PluginLibrary::Progress current = library.getProgress();
    plugins = getPlugins();
    numFailed = getKnownPlugins().getBlacklistedFiles().size();
    progress = current.total > 0 ? static_cast<double> (current.done) / current.total : -1.0;
    progressBar.setVisible (library.isScanning());
    const juce::String name = juce::File::createFileWithoutCheckingPath (current.file).getFileNameWithoutExtension();
    const juce::String text = current.file.isEmpty() ? TRANS ("Looking for plugins...") : name;
    progressBar.setTextToDisplay (current.text.isEmpty() ? text : current.text);
    searchButton.setButtonText (library.isScanning() ? TRANS ("Cancel") : TRANS ("Look for plugins now"));
    retryButton.setVisible (numFailed > 0 && !library.isScanning());
    installButton.setVisible (library.canRunWindowsPlugins());
    installButton.setEnabled (!library.isScanning());
    pluginList.updateContent();
    folderList.updateContent();
    repaint();
}

void PluginSettings::toggleSearch()
{
    PluginLibrary& library = PluginLibrary::getInstance();
    if (library.isScanning())
    {
        library.cancel();
        return;
    }

    library.scan (folders);
}

void PluginSettings::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose a folder with plugins"),
                                                   juce::File::getSpecialLocation (juce::File::userHomeDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& result)
                          {
                              if (result.getResult().isDirectory())
                              {
                                  addFolder (result.getResult().getFullPathName());
                                  PluginLibrary::getInstance().scan (folders);
                              }
                          });
}

void PluginSettings::chooseInstaller()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Choose the setup file of a Windows plugin"),
                                                   PluginLibrary::getInstance().getPluginFolder(), "*.exe;*.msi");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& result)
                          {
                              if (result.getResult().existsAsFile())
                              {
                                  PluginLibrary::getInstance().install (result.getResult(), folders);
                              }
                          });
}

void PluginSettings::addFolder (const juce::String& folder)
{
    folders.addIfNotAlreadyThere (folder);
    changed();
    refresh();
}

void PluginSettings::removeFolder (int index)
{
    folders.remove (index);
    changed();
    refresh();
}

void PluginSettings::changed() { juce::NullCheckedInvocation::invoke (onChanged, startSwitch.getToggleState(), folders); }

juce::String PluginSettings::getStatus() const
{
    if (plugins.empty() && numFailed == 0)
        return TRANS ("No plugins found yet");

    const juce::String found = TRANS ("Plugins found") + ": " + juce::String (getNumPlugins());
    return numFailed > 0 ? found + "   " + TRANS ("Could not be loaded") + ": " + juce::String (numFailed) : found;
}

void PluginSettings::paint (juce::Graphics& g)
{
    g.setFont (juce::FontOptions (13.0f));
    g.setColour (findColour (themeTextDim));
    g.drawFittedText (TRANS ("Plugins are extra instruments and effects from other makers. SYNTRA loads VST3, LV2 and CLAP. Install them "
                             "as usual or put them into your plugins folder."),
                      introArea, juce::Justification::topLeft, 3);
    g.setColour (findColour (themeText));
    g.drawText (getStatus(), statusArea, juce::Justification::centredLeft);
    g.drawText (TRANS ("Your plugins folder"), ownFolderArea, juce::Justification::centredLeft);
    g.drawFittedText (describeWindowsSupport(), windowsArea, juce::Justification::centredLeft, 1);
    g.drawText (TRANS ("Also look in these folders"), folderTitleArea, juce::Justification::centredLeft);
}

void PluginSettings::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    introArea = area.removeFromTop (38);
    area.removeFromTop (kGap);
    juce::Rectangle<int> search = area.removeFromTop (kButtonHeight);
    searchButton.setBounds (search.removeFromLeft (190));
    search.removeFromLeft (kGap);
    progressBar.setBounds (search);
    area.removeFromTop (4);
    juce::Rectangle<int> status = area.removeFromTop (kButtonHeight);
    retryButton.setBounds (status.removeFromRight (120));
    statusArea = status;
    area.removeFromTop (4);
    juce::Rectangle<int> ownFolder = area.removeFromTop (kButtonHeight);
    openButton.setBounds (ownFolder.removeFromRight (150));
    ownFolderArea = ownFolder;
    area.removeFromTop (4);
    if (getWindowsSupport() != WindowsPlugins::Support::Native)
    {
        juce::Rectangle<int> windows = area.removeFromTop (kButtonHeight);
        installButton.setBounds (windows.removeFromRight (150));
        windowsArea = PluginLibrary::getInstance().canRunWindowsPlugins() ? windows : windows.withRight (area.getRight());
        area.removeFromTop (4);
    }

    folderList.setBounds (area.removeFromBottom (kFolderListHeight));
    area.removeFromBottom (4);
    juce::Rectangle<int> title = area.removeFromBottom (kButtonHeight);
    addButton.setBounds (title.removeFromRight (150));
    folderTitleArea = title;
    area.removeFromBottom (4);
    startSwitch.setBounds (area.removeFromBottom (kButtonHeight));
    pluginList.setBounds (area.withTrimmedBottom (kGap));
}
} // namespace syntra
