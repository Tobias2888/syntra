#include "ui/StartPage.h"

#include "ui/Controls.h"
#include "ui/MainComponent.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kSidebarWidth = 208;
    constexpr int kTileSize = 124;
    constexpr int kTileLabelHeight = 30;
    constexpr int kMargin = 28;
    constexpr int kCoverSize = 148;
    constexpr int kCardHeight = kCoverSize + 44;
    constexpr int kCardGap = 22;
    constexpr int kShelfHeaderHeight = 44;
    constexpr int kStarSize = 26;
    constexpr int kRefreshMs = 3000;

    juce::String getSongTitle (const juce::String& path) { return juce::File (path).getFileNameWithoutExtension(); }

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

class StartPage::Card final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Card (const juce::String& p, bool isFavorite) : path (p), title (getSongTitle (p)), favorite (isFavorite)
    {
        setTooltip (path);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void()> onOpen;
    std::function<void()> onMenu;
    std::function<void()> onToggleFavorite;

    const juce::String& getPath() const { return path; }

    void setPreview (const ProjectPreview& newPreview)
    {
        preview = newPreview;
        loaded = true;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const bool missing = loaded && !preview.exists;
        const bool highlighted = isMouseOver();
        const juce::Rectangle<float> cover = getLocalBounds().withHeight (kCoverSize).toFloat().reduced (1.0f);
        g.setOpacity (1.0f);
        drawCover (g, cover, preview.cover, title, 8.0f);
        if (missing)
        {
            g.setColour (findColour (themeBackground).withAlpha (0.75f));
            g.fillRoundedRectangle (cover, 8.0f);
        }
        g.setColour (findColour (highlighted ? themeAccent : themeOutline));
        g.drawRoundedRectangle (cover, 8.0f, highlighted ? 2.0f : 1.0f);

        if (favorite || highlighted)
        {
            const juce::Rectangle<float> star = getStarArea();
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillEllipse (star);
            g.setColour (findColour (themeAccent));
            const juce::Path shape = placeIcon (Icon::Star, star.reduced (4.0f));
            if (favorite)
            {
                g.fillPath (shape);
            }
            else
            {
                g.strokePath (shape, juce::PathStrokeType (1.5f));
            }
        }

        juce::Rectangle<int> text = getLocalBounds().withTrimmedTop (kCoverSize + 4);
        g.setColour (findColour (missing ? themeTextDim : themeText));
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (title, text.removeFromTop (20), juce::Justification::centred);
        g.setColour (findColour (missing ? themeWarning : themeTextDim));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (missing ? TRANS ("File not found") : getDateText(), text.removeFromTop (16), juce::Justification::centred);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (!getLocalBounds().contains (event.getPosition()) || event.mouseWasDraggedSinceMouseDown())
            return;

        if (event.mods.isPopupMenu())
        {
            invokeLater (onMenu);
            return;
        }
        if (event.mods.isLeftButtonDown())
        {
            invokeLater (getStarArea().contains (event.position) ? onToggleFavorite : onOpen);
        }
    }

private:
    static void invokeLater (const std::function<void()>& action)
    {
        if (action != nullptr)
        {
            juce::MessageManager::callAsync (action);
        }
    }

    juce::Rectangle<float> getStarArea() const
    {
        return juce::Rectangle<int> (getWidth() - kStarSize - 7, 7, kStarSize, kStarSize).toFloat();
    }

    juce::String getDateText() const { return loaded ? preview.modified.formatted ("%d.%m.%Y  %H:%M") : juce::String(); }

    juce::String path;
    juce::String title;
    bool favorite;
    bool loaded = false;
    ProjectPreview preview;
};

StartPage::StartPage (juce::PropertiesFile& settings)
    : library (settings)
    , newTile (std::make_unique<ActionTile> (Icon::Plus, TRANS ("New song"), "Ctrl+N"))
    , openTile (std::make_unique<ActionTile> (Icon::Folder, TRANS ("Open song"), "Ctrl+O"))
    , menuBar (this)
    , demoButton (TRANS ("Demo project"))
    , tooltips (this, 600)
{
    newTile->onClick = [this] { juce::NullCheckedInvocation::invoke (onNew); };
    openTile->onClick = [this] { juce::NullCheckedInvocation::invoke (onOpen); };
    demoButton.onClick = [this] { juce::NullCheckedInvocation::invoke (onDemo); };
    demoButton.setTooltip (TRANS ("Opens an example song to try things out"));
    demoButton.setWantsKeyboardFocus (false);
    viewport.setViewedComponent (&shelfView, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setWantsKeyboardFocus (false);
    for (juce::Component* child : std::initializer_list<juce::Component*>{&menuBar, newTile.get(), openTile.get(), &demoButton, &viewport})
    {
        addAndMakeVisible (child);
    }

    cursor.onMoved = [this] (const KeyTarget& target)
    {
        if (shelfView.isParentOf (target.component))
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
    const juce::StringArray favorites = library.getFavorites();
    const juce::StringArray recents = library.getRecents();
    if (shelves.empty() || favorites != shownFavorites || recents != shownRecents)
    {
        shownFavorites = favorites;
        shownRecents = recents;
        rebuild();
    }

    loadPreviews();
}

void StartPage::rebuild()
{
    shelves.clear();
    const std::array<std::pair<juce::String, juce::StringArray>, 2> groups{
        {{TRANS ("Favorites"), shownFavorites}, {TRANS ("Recent"), shownRecents}}};
    for (const std::pair<juce::String, juce::StringArray>& group : groups)
    {
        const bool isFavorite = &group == &groups.front();
        if (isFavorite && group.second.isEmpty())
            continue;

        Shelf shelf;
        shelf.title = group.first;
        for (const juce::String& path : group.second)
        {
            std::unique_ptr<Card> card = std::make_unique<Card> (path, isFavorite);
            const juce::Component::SafePointer<StartPage> self (this);
            const auto call = [self, path] (void (StartPage::*action) (const juce::String&))
            {
                return [self, path, action]
                {
                    if (self != nullptr)
                    {
                        (self.getComponent()->*action) (path);
                    }
                };
            };
            card->onOpen = call (&StartPage::openProject);
            card->onMenu = call (&StartPage::showMenu);
            card->onToggleFavorite = [self, path, isFavorite]
            {
                if (self != nullptr)
                {
                    self->library.setFavorite (path, !isFavorite);
                    self->refresh();
                }
            };
            const std::map<juce::String, ProjectPreview>::const_iterator known = previews.find (path);
            if (known != previews.end())
            {
                card->setPreview (known->second);
            }
            shelfView.addAndMakeVisible (*card);
            shelf.cards.push_back (std::move (card));
        }
        shelves.push_back (std::move (shelf));
    }

    layoutShelves();
    shelfView.repaint();
}

int StartPage::getNumCards() const
{
    size_t count = 0;
    for (const Shelf& shelf : shelves)
    {
        count += shelf.cards.size();
    }

    return static_cast<int> (count);
}

void StartPage::loadPreviews()
{
    if (loader.getNumJobs() > 0)
        return;

    std::vector<std::pair<juce::String, ProjectPreview>> wanted;
    for (const juce::StringArray& paths : {shownFavorites, shownRecents})
    {
        for (const juce::String& path : paths)
        {
            wanted.emplace_back (path, previews[path]);
        }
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
    for (const Shelf& shelf : shelves)
    {
        for (const std::unique_ptr<Card>& card : shelf.cards)
        {
            if (card->getPath() == path)
            {
                card->setPreview (preview);
            }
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

void StartPage::askToRemove (const juce::String& path)
{
    const juce::MessageBoxOptions options =
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle (TRANS ("File not found"))
            .withMessage (TRANS ("This song was moved, renamed or deleted:") + "\n" + path)
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Remove from the list"), 1))
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Keep"), 0).withRole (juce::MessageBoxButtonRole::cancel))
            .withParentComponent (this);
    messageBox = juce::AlertWindow::showScopedAsync (options,
                                                     [this, path] (int result)
                                                     {
                                                         if (result == 1)
                                                         {
                                                             library.remove (path);
                                                             refresh();
                                                         }
                                                         const juce::Component::SafePointer<StartPage> self (this);
                                                         juce::MessageManager::callAsync (
                                                             [self]
                                                             {
                                                                 if (self != nullptr && self->isShowing())
                                                                 {
                                                                     self->grabKeyboardFocus();
                                                                 }
                                                             });
                                                     });
}

void StartPage::showMenu (const juce::String& path)
{
    const juce::Component::SafePointer<StartPage> self (this);
    const juce::File file (path);
    const bool isFavorite = library.isFavorite (path);
    juce::PopupMenu menu;
    const auto add = [&menu, self] (const juce::String& text, bool enabled, std::function<void (StartPage&)> action)
    {
        menu.addItem (text, enabled, false,
                      [self, action]
                      {
                          if (self != nullptr)
                          {
                              action (*self);
                          }
                      });
    };
    add (TRANS ("Open"), true, [path] (StartPage& page) { page.openProject (path); });
    add (isFavorite ? TRANS ("Remove from favorites") : TRANS ("Add to favorites"), true,
         [path, isFavorite] (StartPage& page)
         {
             page.library.setFavorite (path, !isFavorite);
             page.refresh();
         });
    add (TRANS ("Show in folder"), file.existsAsFile(), [file] (StartPage&) { file.revealToUser(); });
    menu.addSeparator();
    add (TRANS ("Choose cover image..."), file.existsAsFile(),
         [file] (StartPage& page) { juce::NullCheckedInvocation::invoke (page.onChooseCover, file); });
    if (previews[path].cover.isValid())
    {
        add (TRANS ("Remove cover image"), file.existsAsFile(),
             [file] (StartPage& page) { juce::NullCheckedInvocation::invoke (page.onRemoveCover, file); });
    }
    menu.addSeparator();
    add (TRANS ("Remove from the list"), true,
         [path] (StartPage& page)
         {
             page.library.remove (path);
             page.refresh();
         });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void StartPage::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    g.setColour (findColour (themeBackground));
    g.fillRect (pageArea.withWidth (kSidebarWidth));
    g.setColour (findColour (themeOutline));
    g.fillRect (pageArea.withTrimmedLeft (kSidebarWidth).withWidth (1));
    if (getNumCards() == 0)
    {
        drawEmptyHint (g, pageArea.withTrimmedLeft (kSidebarWidth), TRANS ("Songs you save or open will show up here"),
                       findColour (themeTextDim));
    }
}

void StartPage::ShelfView::paint (juce::Graphics& g)
{
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    for (const Shelf& shelf : shelves)
    {
        if (!shelf.cards.empty())
        {
            g.drawText (shelf.title, kMargin, shelf.y, getWidth() - kMargin, kShelfHeaderHeight, juce::Justification::centredLeft);
        }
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
    viewport.setBounds (area.withTrimmedLeft (1));
    layoutShelves();
}

void StartPage::layoutShelves()
{
    const int width = viewport.getWidth() - viewport.getScrollBarThickness();
    const int columns = juce::jmax (1, (width - kMargin * 2 + kCardGap) / (kCoverSize + kCardGap));
    int y = kMargin / 2;
    for (Shelf& shelf : shelves)
    {
        shelf.y = y;
        y += kShelfHeaderHeight;
        const int count = static_cast<int> (shelf.cards.size());
        for (int i = 0; i < count; ++i)
        {
            shelf.cards[static_cast<size_t> (i)]->setBounds (kMargin + i % columns * (kCoverSize + kCardGap),
                                                             y + i / columns * (kCardHeight + kCardGap), kCoverSize, kCardHeight);
        }
        y += (count + columns - 1) / columns * (kCardHeight + kCardGap);
    }
    shelfView.setSize (juce::jmax (1, width), y + kMargin / 2);
}

juce::StringArray StartPage::getMenuBarNames() { return {TRANS ("File"), TRANS ("Edit"), TRANS ("View"), TRANS ("Help")}; }

juce::PopupMenu StartPage::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu menu;
    if (index == 0)
    {
        menu.addItem (TRANS ("New") + " (Ctrl+N)", onNew);
        menu.addItem (TRANS ("Open...") + " (Ctrl+O)", onOpen);
        menu.addItem (TRANS ("Open demo project"), onDemo);
        menu.addSeparator();
        menu.addItem (TRANS ("Quit"), [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); });
        return menu;
    }
    if (index == 3)
    {
        menu.addItem (TRANS ("About SYNTRA"), onAbout);
        return menu;
    }

    menu.addItem (TRANS ("Open a song first"), false, false, nullptr);
    return menu;
}

std::vector<KeyTarget> StartPage::getKeyTargets()
{
    std::vector<KeyTarget> targets{makeKeyTarget (*this, *newTile), makeKeyTarget (*this, *openTile), makeKeyTarget (*this, demoButton)};
    for (const Shelf& shelf : shelves)
    {
        for (const std::unique_ptr<Card>& card : shelf.cards)
        {
            targets.push_back ({card.get(),
                                getLocalArea (card.get(), card->getLocalBounds()),
                                [this, path = card->getPath()] { openProject (path); },
                                {},
                                {}});
        }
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
