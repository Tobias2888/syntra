#pragma once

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
    std::function<void (const juce::File&)> onOpenProject;
    std::function<void (const juce::File&)> onChooseCover;
    std::function<void (const juce::File&)> onRemoveCover;

    void refresh();
    void setSongTabs (SongTabs& tabs);
    void openProject (const juce::String& path);
    int getNumCards() const;

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override { cursor.paint (g); }
    void mouseDown (const juce::MouseEvent&) override { cursor.hide(); }
    void resized() override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    class ActionTile;
    class Card;

    struct Shelf
    {
        juce::String title;
        int y = 0;
        std::vector<std::unique_ptr<Card>> cards;
    };

    class ShelfView final : public juce::Component
    {
    public:
        explicit ShelfView (const std::vector<Shelf>& s) : shelves (s) {}
        void paint (juce::Graphics& g) override;

    private:
        const std::vector<Shelf>& shelves;
    };

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int, int) override {}
    void timerCallback() override;
    void rebuild();
    void layoutShelves();
    void loadPreviews();
    std::vector<KeyTarget> getKeyTargets();
    bool handleNavigation (const juce::KeyPress& key);
    void showPreview (const juce::String& path, const ProjectPreview& preview);
    void showMenu (const juce::String& path);
    void askToRemove (const juce::String& path);

    ProjectLibrary library;
    std::unique_ptr<ActionTile> newTile;
    std::unique_ptr<ActionTile> openTile;
    juce::MenuBarComponent menuBar;
    juce::TextButton demoButton;
    juce::Component::SafePointer<SongTabs> songTabs;
    juce::Rectangle<int> pageArea;
    juce::Viewport viewport;
    std::vector<Shelf> shelves;
    ShelfView shelfView{shelves};
    juce::StringArray shownFavorites;
    juce::StringArray shownRecents;
    std::map<juce::String, ProjectPreview> previews;
    juce::ScopedMessageBox messageBox;
    juce::TooltipWindow tooltips;
    KeyboardCursor cursor{*this, [this] { return getKeyTargets(); }};
    juce::ThreadPool loader{juce::ThreadPoolOptions{}.withNumberOfThreads (1)};
};
} // namespace syntra
