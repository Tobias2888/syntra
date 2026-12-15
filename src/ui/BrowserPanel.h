#pragma once

#include "ui/Icons.h"
#include "ui/UiContext.h"

namespace syntra
{
class BrowserPanel final : public ModelView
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

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    class TabBar;

    void modelChanged() override;
    void rebuild();
    void buildAssets (const juce::String& filter);
    void buildProject (const juce::String& filter);
    void chooseFolder();
    juce::String describeProject() const;

    Tab tab = Tab::Assets;
    std::unique_ptr<TabBar> tabBar;
    juce::TextEditor search;
    IconButton addFolderButton;
    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> root;
    std::array<std::unique_ptr<juce::XmlElement>, 2> openness;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String shownProject;
    bool shownFiltered = false;
};
} // namespace syntra
