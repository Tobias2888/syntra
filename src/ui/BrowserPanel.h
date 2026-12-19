#pragma once

#include "ui/Assets.h"
#include "ui/Icons.h"
#include "ui/UiContext.h"

namespace syntra
{
class BrowserPanel final : public ModelView, private juce::KeyListener, private juce::ChangeListener
{
public:
    enum class Tab
    {
        Assets,
        Project
    };

    explicit BrowserPanel (UiContext& context);
    ~BrowserPanel() override;

    void setTab (Tab newTab);
    void showTempoMatching();

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool enterPressed() override;
    bool runCommand (EditCommand command) override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

private:
    class TabBar;

    void modelChanged() override;
    bool showsNotes() const override { return false; }
    void rebuild();
    void leaveSearch();
    void showDeleteMenu (const juce::String& text, const std::function<void()>& action);
    bool selectFirstItem();
    bool keyPressed (const juce::KeyPress& key, juce::Component* source) override;
    using juce::Component::keyPressed;
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void buildAssets (const juce::String& filter);
    void buildInstruments (juce::TreeViewItem& category, const juce::String& filter);
    void addMatchingSounds (juce::TreeViewItem& category, const juce::Array<juce::File>& folders, const juce::String& filter);
    void buildPacks (juce::TreeViewItem& category, bool showsInstruments, const juce::String& filter);
    void buildPlugins (juce::TreeViewItem& category, Asset::Kind kind, const juce::String& filter);
    void buildProject (const juce::String& filter);
    void chooseFolder();
    juce::String describeProject() const;

    Tab tab = Tab::Assets;
    std::unique_ptr<TabBar> tabBar;
    juce::TextEditor search;
    IconButton addFolderButton;
    juce::ToggleButton tempoButton;
    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> root;
    std::array<std::unique_ptr<juce::XmlElement>, 2> openness;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String shownProject;
    juce::TreeViewItem* downloadItem = nullptr;
    bool shownFiltered = false;
};
} // namespace syntra
