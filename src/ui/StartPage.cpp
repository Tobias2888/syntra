#include "ui/StartPage.h"

#include "ui/Controls.h"
#include "ui/MainComponent.h"
#include "ui/NameText.h"
#include "ui/ObjectActions.h"
#include "ui/Theme.h"

#include <algorithm>

namespace syntra
{
namespace
{
    constexpr int kTileSize = 124;
    constexpr int kTileLabelHeight = 30;
    constexpr int kMargin = CardGrid::kMargin;
    constexpr int kTabsHeight = 62;
    constexpr int kTabHeight = 38;
    constexpr int kTabGap = 30;
    constexpr int kGroupHeaderHeight = 44;
    constexpr int kRefreshMs = 3000;

    juce::Path placeIcon (Icon icon, juce::Rectangle<float> area)
    {
        juce::Path path = createIcon (icon);
        path.applyTransform (juce::AffineTransform::scale (area.getWidth() / 24.0f).translated (area.getX(), area.getY()));
        return path;
    }
} // namespace

class StartPage::ActionTile final : public juce::Button
{
public:
    ActionTile (Icon i, const juce::String& label, const juce::String& shortcut) : Button (label), icon (i)
    {
        setTooltip (label + " (" + shortcut + ")");
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const juce::Rectangle<float> tile = getLocalBounds().withHeight (getWidth()).toFloat().reduced (1.0f);
        g.setColour (findColour (themeControl).brighter (down ? 0.15f : (highlighted ? 0.08f : 0.0f)));
        g.fillRoundedRectangle (tile, 10.0f);
        g.setColour (findColour (highlighted ? themeAccent : themeOutline));
        g.drawRoundedRectangle (tile, 10.0f, 1.5f);
        g.setColour (findColour (highlighted ? themeAccent : themeText));
        g.fillPath (placeIcon (icon, tile.withSizeKeepingCentre (54.0f, 54.0f)));
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (getName(), getLocalBounds().removeFromBottom (kTileLabelHeight), juce::Justification::centred);
    }

private:
    Icon icon;
};

class StartPage::TabButton final : public juce::Button
{
public:
    explicit TabButton (const juce::String& label) : Button (label)
    {
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    int getIdealWidth() const { return juce::GlyphArrangement::getStringWidthInt (getFont(), getName()) + 4; }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const bool active = getToggleState();
        g.setColour (findColour (active || highlighted ? themeText : themeTextDim));
        g.setFont (getFont());
        g.drawText (getName(), getLocalBounds(), juce::Justification::centred);
        if (active)
        {
            g.setColour (findColour (themeAccent));
            g.fillRect (getLocalBounds().removeFromBottom (3));
        }
    }

private:
    static juce::Font getFont() { return juce::FontOptions (18.0f, juce::Font::bold); }
};

StartPage::StartPage (juce::PropertiesFile& settings)
    : library (settings)
    , newTile (std::make_unique<ActionTile> (Icon::Plus, TRANS ("New song"), "Ctrl+N"))
    , openTile (std::make_unique<ActionTile> (Icon::Folder, TRANS ("Open song"), "Ctrl+O"))
    , menuBar (this)
    , demoButton (TRANS ("Demo project"))
    , recentTab (std::make_unique<TabButton> (TRANS ("Recent")))
    , groupsTab (std::make_unique<TabButton> (TRANS ("Groups")))
    , backButton (Icon::Previous, TRANS ("Back to all groups"))
    , tooltips (this, 600)
{
    currentTab = library.loadTab() == static_cast<int> (Tab::Groups) ? Tab::Groups : Tab::Recent;
    recentTab->onClick = [this] { showTab (Tab::Recent); };
    groupsTab->onClick = [this] { showTab (Tab::Groups); };
    backButton.onClick = [this] { showTab (Tab::Groups); };
    grid.onMove = [this] (int from, int to)
    { juce::MessageManager::callAsync (guard ([from, to] (StartPage& page) { page.moveCard (from, to); })); };
    newTile->onClick = [this] { juce::NullCheckedInvocation::invoke (onNew); };
    openTile->onClick = [this] { juce::NullCheckedInvocation::invoke (onOpen); };
    demoButton.onClick = [this] { juce::NullCheckedInvocation::invoke (onDemo); };
    demoButton.setTooltip (TRANS ("Opens an example song to try things out"));
    demoButton.setWantsKeyboardFocus (false);
    viewport.setViewedComponent (&grid, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setWantsKeyboardFocus (false);
    for (juce::Component* child : std::initializer_list<juce::Component*>{&menuBar, newTile.get(), openTile.get(), &demoButton, &viewport,
                                                                           recentTab.get(), groupsTab.get()})
    {
        addAndMakeVisible (child);
    }
    addChildComponent (backButton);

    cursor.onMoved = [this] (const KeyTarget& target)
    {
        if (grid.isParentOf (target.component))
        {
            scrollIntoView (viewport, target.component->getBounds().expanded (kMargin));
        }
    };
    setWantsKeyboardFocus (true);
    refresh();
}

StartPage::~StartPage()
{
    menuBar.setModel (nullptr);
    stopTimer();
    loader.removeAllJobs (true, -1);
}

void StartPage::setSongTabs (SongTabs& tabs)
{
    songTabs = &tabs;
    addAndMakeVisible (tabs);
    resized();
}

void StartPage::visibilityChanged()
{
    cursor.hide();
    if (!isVisible())
    {
        stopTimer();
        return;
    }

    refresh();
    startTimer (kRefreshMs);
}

void StartPage::timerCallback()
{
    if (isShowing())
    {
        refresh();
    }
}

void StartPage::refresh()
{
    if (grid.isBusy())
        return;

    const juce::StringArray recents = library.getRecents();
    const std::vector<SongGroup> groups = library.getGroups();
    if (std::exchange (outdated, false) || recents != shownRecents || groups != shownGroups)
    {
        shownRecents = recents;
        shownGroups = groups;
        rebuild();
    }

    loadPreviews();
}

juce::Rectangle<int> StartPage::getSpot (Spot spot) const
{
    switch (spot)
    {
    case Spot::New:
        return newTile->getBounds();
    case Spot::Open:
        return openTile->getBounds();
    case Spot::Demo:
        return demoButton.getBounds();
    case Spot::Pages:
        return recentTab->getBounds().getUnion (groupsTab->getBounds()).expanded (8, 2);
    case Spot::Songs:
        return viewport.getBounds().reduced (8);
    case Spot::Tabs:
        return songTabs != nullptr ? songTabs->getBounds() : juce::Rectangle<int>();
    }

    return {};
}

void StartPage::showTab (Tab tab)
{
    grid.finishRenaming();
    currentTab = tab;
    openGroupId = {};
    outdated = true;
    library.storeTab (static_cast<int> (tab));
    cursor.hide();
    viewport.setViewPosition (0, 0);
    refresh();
}

void StartPage::showGroup (const juce::String& id)
{
    grid.finishRenaming();
    currentTab = Tab::Groups;
    openGroupId = id;
    outdated = true;
    cursor.hide();
    viewport.setViewPosition (0, 0);
    refresh();
}

const SongGroup* StartPage::findGroup (const juce::String& id) const
{
    for (const SongGroup& group : shownGroups)
    {
        if (group.id == id)
            return &group;
    }

    return nullptr;
}

void StartPage::rebuild()
{
    const SongGroup* open = findGroup (openGroupId);
    std::vector<std::unique_ptr<CoverCard>> cards;
    int numMovable = 0;
    if (currentTab == Tab::Groups && open == nullptr)
    {
        openGroupId = {};
        for (const SongGroup& group : shownGroups)
        {
            cards.push_back (createGroupCard (group));
        }
        numMovable = static_cast<int> (cards.size());
        cards.push_back (createAddCard());
    }
    else
    {
        for (const juce::String& path : open != nullptr ? open->songs : shownRecents)
        {
            cards.push_back (createSongCard (path));
        }
        numMovable = open != nullptr ? static_cast<int> (cards.size()) : 0;
    }

    recentTab->setToggleState (currentTab == Tab::Recent, juce::dontSendNotification);
    groupsTab->setToggleState (currentTab == Tab::Groups, juce::dontSendNotification);
    backButton.setVisible (open != nullptr);
    grid.setCards (std::move (cards), numMovable);
    resized();
    repaint();
}

std::function<void()> StartPage::guard (std::function<void (StartPage&)> action)
{
    const juce::Component::SafePointer<StartPage> self (this);
    return [self, action = std::move (action)]
    {
        if (self != nullptr)
        {
            action (*self);
        }
    };
}

CoverCard::Look StartPage::getSongLook (const juce::String& path) const
{
    CoverCard::Look look;
    look.title = juce::File (path).getFileNameWithoutExtension();
    const std::map<juce::String, ProjectPreview>::const_iterator preview = previews.find (path);
    if (preview != previews.end())
    {
        look.isMissing = !preview->second.exists;
        look.cover = preview->second.cover;
        look.subtitle = look.isMissing ? TRANS ("File not found") : preview->second.modified.formatted ("%d.%m.%Y  %H:%M");
    }
    if (path == loadingPath)
    {
        look.isLoading = true;
        look.subtitle = loadingText;
    }
    for (const SongGroup& group : shownGroups)
    {
        if (group.songs.contains (path) && group.id != openGroupId)
        {
            look.marks.push_back (group.colour);
        }
    }

    return look;
}

std::unique_ptr<CoverCard> StartPage::createSongCard (const juce::String& path)
{
    std::unique_ptr<CoverCard> card = std::make_unique<CoverCard> (path, getSongLook (path));
    card->setTooltip (path);
    card->onOpen = guard ([path] (StartPage& page) { page.openProject (path); });
    card->onMenu = guard ([path] (StartPage& page) { page.showSongMenu (path); });
    return card;
}

std::unique_ptr<CoverCard> StartPage::createGroupCard (const SongGroup& group)
{
    const juce::String coverKey = group.id + juce::String (group.coverVersion);
    if (groupCovers.find (coverKey) == groupCovers.end())
    {
        groupCovers[coverKey] = library.loadGroupCover (group);
    }

    CoverCard::Look look;
    look.title = group.name;
    look.subtitle = group.songs.size() == 1 ? TRANS ("1 song") : TRANS ("%1 songs").replace ("%1", juce::String (group.songs.size()));
    look.cover = groupCovers[coverKey];
    look.colour = group.colour;
    std::unique_ptr<CoverCard> card = std::make_unique<CoverCard> (group.id, look);
    card->onOpen = guard ([id = group.id] (StartPage& page) { page.showGroup (id); });
    card->onMenu = guard ([id = group.id] (StartPage& page) { page.showGroupMenu (id); });
    return card;
}

std::unique_ptr<CoverCard> StartPage::createAddCard()
{
    CoverCard::Look look;
    look.title = TRANS ("New group");
    look.isAddTile = true;
    std::unique_ptr<CoverCard> card = std::make_unique<CoverCard> (juce::String(), look);
    card->setTooltip (TRANS ("Groups keep songs together that belong together, for example an album."));
    card->onOpen = guard ([] (StartPage& page) { page.createGroup ({}); });
    return card;
}

void StartPage::moveCard (int from, int to)
{
    grid.finishRenaming();
    if (openGroupId.isEmpty())
    {
        library.moveGroup (from, to);
    }
    else
    {
        library.moveSong (openGroupId, from, to);
    }
    refresh();
}

int StartPage::getNumCards() const
{
    const std::vector<std::unique_ptr<CoverCard>>& cards = grid.getCards();
    return static_cast<int> (
        std::count_if (cards.begin(), cards.end(), [] (const std::unique_ptr<CoverCard>& card) { return !card->getLook().isAddTile; }));
}

void StartPage::loadPreviews()
{
    if (loader.getNumJobs() > 0)
        return;

    std::vector<std::pair<juce::String, ProjectPreview>> wanted;
    juce::StringArray paths = shownRecents;
    for (const SongGroup& group : shownGroups)
    {
        paths.mergeArray (group.songs);
    }
    for (const juce::String& path : paths)
    {
        wanted.emplace_back (path, previews[path]);
    }

    const juce::Component::SafePointer<StartPage> self (this);
    loader.addJob (
        [self, wanted = std::move (wanted)]
        {
            for (const std::pair<juce::String, ProjectPreview>& item : wanted)
            {
                const juce::ThreadPoolJob* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
                if (job != nullptr && job->shouldExit())
                    return;

                const ProjectPreview preview = loadProjectPreview (juce::File (item.first), item.second);
                juce::MessageManager::callAsync (
                    [self, path = item.first, preview]
                    {
                        if (self != nullptr)
                        {
                            self->showPreview (path, preview);
                        }
                    });
            }
        });
}

void StartPage::showPreview (const juce::String& path, const ProjectPreview& preview)
{
    previews[path] = preview;
    CoverCard* card = grid.findCard (path);
    if (card != nullptr)
    {
        card->setLook (getSongLook (path));
    }
}

void StartPage::showLoading (const juce::String& path, const juce::String& text)
{
    if (path == loadingPath && text == loadingText)
        return;

    const juce::String previous = std::exchange (loadingPath, path);
    loadingText = text;
    for (const juce::String& changed : juce::StringArray{previous, path})
    {
        CoverCard* card = changed.isEmpty() ? nullptr : grid.findCard (changed);
        if (card != nullptr)
        {
            card->setLook (getSongLook (changed));
        }
    }
}

void StartPage::openProject (const juce::String& path)
{
    const juce::File file (path);
    if (!file.existsAsFile())
    {
        askToRemove (path);
        return;
    }

    juce::NullCheckedInvocation::invoke (onOpenProject, file);
}

void StartPage::ask (const juce::MessageBoxOptions& options, std::function<void (StartPage&)> onAccept)
{
    messageBox = juce::AlertWindow::showScopedAsync (
        options.withIconType (juce::MessageBoxIconType::QuestionIcon).withParentComponent (this),
        [this, onAccept = std::move (onAccept)] (int result)
        {
            if (result == 1)
            {
                onAccept (*this);
            }
            juce::MessageManager::callAsync (guard (
                [] (StartPage& page)
                {
                    if (page.isShowing())
                    {
                        page.grabKeyboardFocus();
                    }
                }));
        });
}

void StartPage::askToRemove (const juce::String& path)
{
    ask (juce::MessageBoxOptions()
             .withTitle (TRANS ("File not found"))
             .withMessage (TRANS ("This song was moved, renamed or deleted:") + "\n" + path)
             .withButton (juce::MessageBoxButtonOptions (TRANS ("Remove from the list"), 1))
             .withButton (juce::MessageBoxButtonOptions (TRANS ("Keep"), 0).withRole (juce::MessageBoxButtonRole::cancel)),
         [path] (StartPage& page)
         {
             page.library.remove (path);
             page.refresh();
         });
}

void StartPage::askToDeleteGroup (const juce::String& id)
{
    const SongGroup* group = findGroup (id);
    if (group == nullptr)
        return;

    ask (juce::MessageBoxOptions()
             .withTitle (TRANS ("Delete this group?"))
             .withMessage (group->name + "\n" + TRANS ("The songs themselves are kept."))
             .withButton (juce::MessageBoxButtonOptions (TRANS ("Delete group"), 1))
             .withButton (juce::MessageBoxButtonOptions (TRANS ("Keep"), 0).withRole (juce::MessageBoxButtonRole::cancel)),
         [id] (StartPage& page)
         {
             page.library.removeGroup (id);
             page.refresh();
         });
}

juce::PopupMenu StartPage::createGroupChoices (const juce::String& path)
{
    juce::PopupMenu menu;
    for (const SongGroup& group : shownGroups)
    {
        const bool contains = group.songs.contains (path);
        juce::PopupMenu::Item item = createNameItem (group.name, guard (
                                                                     [id = group.id, path, contains] (StartPage& page)
                                                                     {
                                                                         page.library.setInGroup (id, path, !contains);
                                                                         page.refresh();
                                                                     }));
        item.setTicked (contains).setColour (group.colour);
        menu.addItem (std::move (item));
    }

    menu.addSeparator();
    menu.addItem (TRANS ("New group") + "...", guard ([path] (StartPage& page) { page.createGroup (path); }));
    return menu;
}

void StartPage::createGroup (const juce::String& firstSong)
{
    const juce::String id = library.addGroup (TRANS ("New group"));
    if (firstSong.isNotEmpty())
    {
        library.setInGroup (id, firstSong, true);
    }
    showTab (Tab::Groups);
    renameGroup (id);
}

void StartPage::renameGroup (const juce::String& id)
{
    CoverCard* card = grid.findCard (id);
    if (card == nullptr)
        return;

    scrollIntoView (viewport, card->getBounds().expanded (kMargin));
    grid.renameCard (*card,
                     [this, id] (const juce::String& name)
                     {
                         library.renameGroup (id, name);
                         juce::MessageManager::callAsync (guard ([] (StartPage& page) { page.refresh(); }));
                     });
}

void StartPage::chooseGroupCover (const juce::String& id)
{
    chooser = std::make_unique<juce::FileChooser> (
        TRANS ("Choose cover image"), juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, id] (const juce::FileChooser& result)
                          {
                              const juce::File image = result.getResult();
                              if (image == juce::File())
                                  return;
                              if (!library.setGroupCover (id, image))
                              {
                                  messageBox = juce::AlertWindow::showScopedAsync (
                                      juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle (TRANS ("Could not open the image"))
                                          .withMessage (image.getFullPathName())
                                          .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), 0).withRole (juce::MessageBoxButtonRole::cancel))
                                          .withParentComponent (this),
                                      nullptr);
                              }
                              refresh();
                          });
}

void StartPage::showGroupMenu (const juce::String& id)
{
    grid.finishRenaming();
    const SongGroup* group = findGroup (id);
    if (group == nullptr)
        return;

    juce::PopupMenu menu;
    menu.addItem (TRANS ("Open"), guard ([id] (StartPage& page) { page.showGroup (id); }));
    menu.addItem (TRANS ("Rename"), guard ([id] (StartPage& page) { page.renameGroup (id); }));
    const juce::Component::SafePointer<StartPage> self (this);
    menu.addSubMenu (TRANS ("Colour"), createColourMenu ({kPatternColours.begin(), kPatternColours.end()},
                                                         [self, id] (juce::Colour colour)
                                                         {
                                                             if (self != nullptr)
                                                             {
                                                                 self->library.setGroupColour (id, colour);
                                                                 self->refresh();
                                                             }
                                                         }));
    menu.addSeparator();
    menu.addItem (TRANS ("Choose cover image..."), guard ([id] (StartPage& page) { page.chooseGroupCover (id); }));
    const CoverCard* card = grid.findCard (id);
    if (card != nullptr && card->getLook().cover.isValid())
    {
        menu.addItem (TRANS ("Remove cover image"), guard (
                                                        [id] (StartPage& page)
                                                        {
                                                            page.library.removeGroupCover (id);
                                                            page.refresh();
                                                        }));
    }
    menu.addSeparator();
    menu.addItem (TRANS ("Delete group"), guard ([id] (StartPage& page) { page.askToDeleteGroup (id); }));
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void StartPage::showSongMenu (const juce::String& path)
{
    const juce::File file (path);
    const bool exists = file.existsAsFile();
    juce::PopupMenu menu;
    menu.addItem (TRANS ("Open"), guard ([path] (StartPage& page) { page.openProject (path); }));
    menu.addSubMenu (TRANS ("Add to group"), createGroupChoices (path));
    if (openGroupId.isNotEmpty())
    {
        menu.addItem (TRANS ("Remove from this group"), guard (
                                                            [path, id = openGroupId] (StartPage& page)
                                                            {
                                                                page.library.setInGroup (id, path, false);
                                                                page.refresh();
                                                            }));
    }
    menu.addItem (TRANS ("Show in folder"), exists, false, [file] { file.revealToUser(); });
    menu.addSeparator();
    menu.addItem (TRANS ("Choose cover image..."), exists, false,
                  guard ([file] (StartPage& page) { juce::NullCheckedInvocation::invoke (page.onChooseCover, file); }));
    if (previews[path].cover.isValid())
    {
        menu.addItem (TRANS ("Remove cover image"), exists, false,
                      guard ([file] (StartPage& page) { juce::NullCheckedInvocation::invoke (page.onRemoveCover, file); }));
    }
    if (currentTab == Tab::Recent)
    {
        menu.addSeparator();
        menu.addItem (TRANS ("Remove from the list"), guard (
                                                          [path] (StartPage& page)
                                                          {
                                                              page.library.removeRecent (path);
                                                              page.refresh();
                                                          }));
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

juce::String StartPage::getEmptyHint() const
{
    if (getNumCards() > 0)
        return {};
    if (currentTab == Tab::Recent)
        return TRANS ("Songs you save or open will show up here");

    return openGroupId.isEmpty() ? TRANS ("Groups keep songs together that belong together, for example an album.")
                                 : TRANS ("This group is empty. Open the menu of a song and choose: Add to group");
}

void StartPage::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    g.setColour (findColour (themeBackground));
    g.fillRect (pageArea.withWidth (kSidebarWidth));
    g.setColour (findColour (themeOutline));
    g.fillRect (pageArea.withTrimmedLeft (kSidebarWidth).withWidth (1));
    drawEmptyHint (g, viewport.getBounds(), getEmptyHint(), findColour (themeTextDim));

    const SongGroup* group = findGroup (openGroupId);
    if (group != nullptr)
    {
        juce::Rectangle<int> area = groupTitleArea;
        g.setColour (group->colour);
        g.fillRoundedRectangle (area.removeFromLeft (6).withSizeKeepingCentre (6, 24).toFloat(), 3.0f);
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
        g.drawText (group->name, area.withTrimmedLeft (10), juce::Justification::centredLeft);
    }
}

void StartPage::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    menuBar.setBounds (area.removeFromTop (MainComponent::kMenuHeight));
    if (songTabs != nullptr && songTabs->getParentComponent() == this)
    {
        songTabs->setBounds (area.removeFromTop (SongTabs::kHeight));
    }
    pageArea = area;
    juce::Rectangle<int> sidebar = area.removeFromLeft (kSidebarWidth).reduced ((kSidebarWidth - kTileSize) / 2, kMargin);
    newTile->setBounds (sidebar.removeFromTop (kTileSize + kTileLabelHeight));
    sidebar.removeFromTop (14);
    openTile->setBounds (sidebar.removeFromTop (kTileSize + kTileLabelHeight));
    demoButton.setBounds (sidebar.removeFromBottom (28));

    area.removeFromLeft (1);
    juce::Rectangle<int> tabs = area.removeFromTop (kTabsHeight).withTrimmedLeft (kMargin).removeFromBottom (kTabHeight + 6).withHeight (kTabHeight);
    recentTab->setBounds (tabs.removeFromLeft (recentTab->getIdealWidth()));
    tabs.removeFromLeft (kTabGap);
    groupsTab->setBounds (tabs.removeFromLeft (groupsTab->getIdealWidth()));
    area.removeFromTop (8);
    if (backButton.isVisible())
    {
        juce::Rectangle<int> header = area.removeFromTop (kGroupHeaderHeight).withTrimmedLeft (kMargin);
        backButton.setBounds (header.removeFromLeft (32).withSizeKeepingCentre (32, 32));
        groupTitleArea = header.withTrimmedLeft (12);
    }
    viewport.setBounds (area);
    layoutCards();
}

void StartPage::layoutCards() { grid.layout (viewport.getWidth() - viewport.getScrollBarThickness()); }

juce::StringArray StartPage::getMenuBarNames() { return {TRANS ("File"), TRANS ("Edit"), TRANS ("View"), TRANS ("Help")}; }

juce::PopupMenu StartPage::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu menu;
    if (index == 0)
    {
        menu.addItem (createMenuItem (TRANS ("New"), "Ctrl+N").setAction (onNew));
        menu.addItem (createMenuItem (TRANS ("Open..."), "Ctrl+O").setAction (onOpen));
        menu.addSubMenu (TRANS ("Open recent"),
                         createRecentMenu (shownRecents, [this] (const juce::File& file) { openProject (file.getFullPathName()); }),
                         !shownRecents.isEmpty());
        menu.addItem (TRANS ("Open demo project"), onDemo);
        menu.addSeparator();
        menu.addItem (TRANS ("Quit"), [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); });
        return menu;
    }
    if (index == 3)
    {
        menu.addItem (TRANS ("Quick guide"), onGuide);
        menu.addItem (TRANS ("Show log files"), onLogs);
        menu.addSeparator();
        menu.addItem (TRANS ("About SYNTRA"), onAbout);
        return menu;
    }

    menu.addItem (TRANS ("Open a song first"), false, false, nullptr);
    return menu;
}

std::vector<KeyTarget> StartPage::getKeyTargets()
{
    std::vector<KeyTarget> targets{makeKeyTarget (*this, *newTile), makeKeyTarget (*this, *openTile), makeKeyTarget (*this, demoButton),
                                   makeKeyTarget (*this, *recentTab), makeKeyTarget (*this, *groupsTab)};
    if (backButton.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, backButton));
    }
    for (const std::unique_ptr<CoverCard>& card : grid.getCards())
    {
        targets.push_back ({card.get(), getLocalArea (card.get(), card->getLocalBounds()), card->onOpen, {}, {}});
    }

    return targets;
}

bool StartPage::handleNavigation (const juce::KeyPress& key)
{
    const juce::ModifierKeys mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isAltDown())
        return false;
    if (key.isKeyCode (juce::KeyPress::tabKey))
    {
        cursor.step (mods.isShiftDown() ? -1 : 1);
        return true;
    }
    if (key == juce::KeyPress::escapeKey && openGroupId.isNotEmpty() && !cursor.isActive())
    {
        showTab (Tab::Groups);
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
        return cursor.goBack();
    if (key == juce::KeyPress::returnKey)
        return cursor.press();

    const std::array<std::pair<int, juce::Point<int>>, 4> arrows{{{juce::KeyPress::leftKey, {-1, 0}},
                                                                  {juce::KeyPress::rightKey, {1, 0}},
                                                                  {juce::KeyPress::upKey, {0, -1}},
                                                                  {juce::KeyPress::downKey, {0, 1}}}};
    for (const std::pair<int, juce::Point<int>>& arrow : arrows)
    {
        if (key.isKeyCode (arrow.first))
            return cursor.move (arrow.second, mods);
    }

    return false;
}

bool StartPage::keyPressed (const juce::KeyPress& key)
{
    if (isCurrentlyBlockedByAnotherModalComponent())
        return false;
    if (handleNavigation (key))
        return true;

    const juce::ModifierKeys command = juce::ModifierKeys::commandModifier;
    const std::array<std::pair<juce::KeyPress, const std::function<void()>*>, 3> shortcuts{
        {{juce::KeyPress ('n', command, 0), &onNew},
         {juce::KeyPress ('o', command, 0), &onOpen},
         {juce::KeyPress (juce::KeyPress::tabKey, command, 0), &onNextTab}}};
    for (const std::pair<juce::KeyPress, const std::function<void()>*>& shortcut : shortcuts)
    {
        if (key == shortcut.first)
        {
            juce::NullCheckedInvocation::invoke (*shortcut.second);
            return true;
        }
    }

    return false;
}
} // namespace syntra
