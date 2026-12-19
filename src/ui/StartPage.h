#pragma once

#include "ui/CardGrid.h"
#include "ui/CoverImage.h"
#include "ui/Icons.h"
#include "ui/KeyboardCursor.h"
#include "ui/ProjectLibrary.h"
#include "ui/SongTabs.h"

#include <map>

namespace syntra
{
class StartPage final : public juce::Component, private juce::MenuBarModel, private juce::Timer
{
public:
    explicit StartPage (juce::PropertiesFile& settings);
    ~StartPage() override;

    std::function<void()> onNew;
    std::function<void()> onOpen;
    std::function<void()> onDemo;
    std::function<void()> onNextTab;
    std::function<void()> onAbout;
    std::function<void()> onGuide;
    std::function<void()> onLogs;
    std::function<void (const juce::File&)> onOpenProject;
    std::function<void (const juce::File&)> onChooseCover;
    std::function<void (const juce::File&)> onRemoveCover;

    void refresh();
    void setSongTabs (SongTabs& tabs);
    void openProject (const juce::String& path);
    void showLoading (const juce::String& path, const juce::String& text);
    int getNumCards() const;

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override { cursor.paint (g); }
    void mouseDown (const juce::MouseEvent&) override { cursor.hide(); }
    void resized() override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress& key) override;

    enum class Tab
    {
        Recent,
        Groups
    };

    enum class Spot
    {
        New,
        Open,
        Demo,
        Pages,
        Songs,
        Tabs
    };

    juce::Rectangle<int> getSpot (Spot spot) const;
    void showTab (Tab tab);
    void showGroup (const juce::String& id);

private:
    class ActionTile;
    class TabButton;

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int, int) override {}
    void timerCallback() override;
    void rebuild();
    void layoutCards();
    void loadPreviews();
    void showPreview (const juce::String& path, const ProjectPreview& preview);
    const SongGroup* findGroup (const juce::String& id) const;
    juce::Rectangle<int> getContentArea() const { return pageArea.withTrimmedLeft (kSidebarWidth + 1); }
    juce::String getEmptyHint() const;

    std::unique_ptr<CoverCard> createSongCard (const juce::String& path);
    std::unique_ptr<CoverCard> createGroupCard (const SongGroup& group);
    std::unique_ptr<CoverCard> createAddCard();
    CoverCard::Look getSongLook (const juce::String& path) const;
    std::function<void()> guard (std::function<void (StartPage&)> action);

    std::vector<KeyTarget> getKeyTargets();
    bool handleNavigation (const juce::KeyPress& key);
    void moveCard (int from, int to);
    void showSongMenu (const juce::String& path);
    void showGroupMenu (const juce::String& id);
    juce::PopupMenu createGroupChoices (const juce::String& path);
    void createGroup (const juce::String& firstSong);
    void renameGroup (const juce::String& id);
    void chooseGroupCover (const juce::String& id);
    void askToRemove (const juce::String& path);
    void askToDeleteGroup (const juce::String& id);
    void ask (const juce::MessageBoxOptions& options, std::function<void (StartPage&)> onAccept);

    static constexpr int kSidebarWidth = 208;

    ProjectLibrary library;
    std::unique_ptr<ActionTile> newTile;
    std::unique_ptr<ActionTile> openTile;
    juce::MenuBarComponent menuBar;
    juce::TextButton demoButton;
    juce::Component::SafePointer<SongTabs> songTabs;
    juce::Rectangle<int> pageArea;
    juce::Viewport viewport;
    CardGrid grid;
    std::unique_ptr<TabButton> recentTab;
    std::unique_ptr<TabButton> groupsTab;
    IconButton backButton;
    juce::Rectangle<int> groupTitleArea;
    Tab currentTab = Tab::Recent;
    juce::String openGroupId;
    bool outdated = true;
    juce::StringArray shownRecents;
    std::vector<SongGroup> shownGroups;
    std::map<juce::String, juce::Image> groupCovers;
    std::unique_ptr<juce::FileChooser> chooser;
    std::map<juce::String, ProjectPreview> previews;
    juce::String loadingPath;
    juce::String loadingText;
    juce::ScopedMessageBox messageBox;
    juce::TooltipWindow tooltips;
    KeyboardCursor cursor{*this, [this] { return getKeyTargets(); }};
    juce::ThreadPool loader{juce::ThreadPoolOptions{}.withNumberOfThreads (1)};
};
} // namespace syntra
