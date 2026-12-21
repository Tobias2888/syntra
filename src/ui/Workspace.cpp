#include "ui/Workspace.h"

#include "ui/Cursors.h"
#include "ui/EditThrottle.h"
#include "ui/KeyboardCursor.h"
#include "ui/NameText.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kTitleHeight = PanelWindow::kTitleHeight;
    constexpr int kSplitterIntervalMs = 16;
    constexpr int kBorder = 5;
    constexpr int kMinimumWidth = 300;
    constexpr int kMinimumHeight = 160;
    constexpr int kEdgeDropSize = 18;
    constexpr int kTabPadding = 14;
    constexpr int kMenuButtonWidth = 18;
    constexpr int kTitleTextX = 48;
    constexpr int kTooltipDelayMs = 600;
    constexpr int kMinimumVisible = 60;
    constexpr float kSideDropShare = 0.28f;
    const juce::Identifier kWorkspace ("WORKSPACE");
    const juce::Identifier kPanel ("PANEL");
    const juce::Identifier kDock ("DOCK");
    const juce::Identifier kId ("id");
    const juce::Identifier kOpen ("open");
    const juce::Identifier kFloating ("floating");
    const juce::Identifier kAlwaysOnTop ("alwaysOnTop");
    const juce::Identifier kBounds ("bounds");

    juce::Rectangle<int> getZoneArea (juce::Rectangle<int> area, DockZone zone, float share)
    {
        switch (zone)
        {
        case DockZone::Left:
            return area.removeFromLeft (juce::roundToInt (static_cast<float> (area.getWidth()) * share));
        case DockZone::Right:
            return area.removeFromRight (juce::roundToInt (static_cast<float> (area.getWidth()) * share));
        case DockZone::Top:
            return area.removeFromTop (juce::roundToInt (static_cast<float> (area.getHeight()) * share));
        case DockZone::Bottom:
            return area.removeFromBottom (juce::roundToInt (static_cast<float> (area.getHeight()) * share));
        case DockZone::Centre:
            return area;
        }

        return area;
    }

    juce::Rectangle<int> keepOnScreen (juce::Rectangle<int> bounds)
    {
        const juce::Displays& displays = juce::Desktop::getInstance().getDisplays();
        const juce::Displays::Display* nearest = displays.getDisplayForRect (bounds);
        if (nearest == nullptr)
            return bounds;

        const juce::Rectangle<int> area = nearest->userBounds.getLargestIntegerWithin();
        const juce::Rectangle<int> titleBar = bounds.withHeight (kTitleHeight).getIntersection (area);
        const bool reachable = titleBar.getWidth() >= kMinimumVisible && titleBar.getHeight() >= kTitleHeight / 2;
        return reachable ? bounds : bounds.constrainedWithin (area);
    }

    std::pair<DockZone, float> findNearestSide (juce::Rectangle<int> area, juce::Point<int> position)
    {
        const juce::Point<float> offset = (position - area.getPosition()).toFloat();
        const float width = static_cast<float> (juce::jmax (1, area.getWidth()));
        const float height = static_cast<float> (juce::jmax (1, area.getHeight()));
        const std::array<std::pair<DockZone, float>, 4> sides{{{DockZone::Left, offset.x / width},
                                                               {DockZone::Right, 1.0f - offset.x / width},
                                                               {DockZone::Top, offset.y / height},
                                                               {DockZone::Bottom, 1.0f - offset.y / height}}};
        return *std::min_element (sides.begin(), sides.end(), [] (const std::pair<DockZone, float>& a, const std::pair<DockZone, float>& b)
                                  { return a.second < b.second; });
    }

    constexpr int kChoiceWidth = 330;
    constexpr int kChoiceHeight = 62;

    void hideKeyCursor (juce::Component* content)
    {
        ModelView* view = dynamic_cast<ModelView*> (content);
        if (view != nullptr)
        {
            view->hideKeyCursor();
        }
    }
} // namespace

class Workspace::SplitterBar final : public juce::Component
{
public:
    SplitterBar() { setRepaintsOnMouseActivity (true); }

    std::function<void (bool)> onMoved;

    void update (const DockLayout::Splitter& newSplitter)
    {
        splitter = newSplitter;
        setBounds (splitter.area);
        setMouseCursor (splitter.sideBySide ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    }

    void paint (juce::Graphics& g) override
    {
        if (isMouseOverOrDragging())
        {
            g.fillAll (findColour (themeAccent).withAlpha (0.7f));
        }
    }

    void mouseDown (const juce::MouseEvent&) override { start = splitter; }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        const juce::Point<int> offset = event.getScreenPosition() - event.getMouseDownScreenPosition();
        moves.run (
            [this, distance = start.sideBySide ? offset.x : offset.y]
            {
                DockLayout::moveSplitter (start, distance);
                onMoved (false);
            });
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        moves.finish();
        onMoved (true);
    }

private:
    DockLayout::Splitter splitter{};
    DockLayout::Splitter start{};
    EditThrottle moves{kSplitterIntervalMs};
};

class Workspace::DropIndicator final : public juce::Component
{
public:
    DropIndicator()
    {
        setInterceptsMouseClicks (false, false);
        setAlwaysOnTop (true);
    }

    void paint (juce::Graphics& g) override
    {
        const juce::Rectangle<float> area = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (findColour (themeAccent).withAlpha (0.25f));
        g.fillRoundedRectangle (area, 5.0f);
        g.setColour (findColour (themeAccent));
        g.drawRoundedRectangle (area, 5.0f, 2.0f);
    }
};

PanelWindow::PanelWindow (PanelId panelId, const juce::String& title, Icon iconType, juce::Component& c)
    : Component (title)
    , id (panelId)
    , icon (createIcon (iconType))
    , content (c)
    , menuButton (Icon::Menu, TRANS ("Panel options"))
    , maximiseButton (Icon::Maximise, TRANS ("Maximize"))
    , closeButton (Icon::Close, TRANS ("Close panel"))
    , border (this, &constrainer)
    , pressedTab (panelId)
{
    setOpaque (true);
    constrainer.setMinimumSize (kMinimumWidth, kMinimumHeight);
    constrainer.setMinimumOnscreenAmounts (kTitleHeight, 60, kTitleHeight, 60);
    menuButton.setFramed (false);
    menuButton.onClick = [this] { juce::NullCheckedInvocation::invoke (onMenu, menuButton); };
    maximiseButton.setFramed (false);
    maximiseButton.onClick = [this] { juce::NullCheckedInvocation::invoke (onToggleFullscreen, id); };
    closeButton.setFramed (false);
    closeButton.onClick = [this] { juce::NullCheckedInvocation::invoke (onClose); };

    addChildComponent (border);
    addAndMakeVisible (content);
    addAndMakeVisible (menuButton);
    addAndMakeVisible (maximiseButton);
    addAndMakeVisible (closeButton);
    content.addMouseListener (this, true);
    border.addMouseListener (this, false);
}

void PanelWindow::setFloating (bool shouldFloat)
{
    if (floating == shouldFloat && border.isVisible() == shouldFloat)
        return;

    floating = shouldFloat;
    border.setVisible (floating);
    resized();
}

void PanelWindow::setFullscreen (bool shouldFill)
{
    if (std::exchange (fullscreen, shouldFill) == shouldFill)
        return;

    maximiseButton.setIcon (fullscreen ? Icon::Restore : Icon::Maximise);
    maximiseButton.setTooltip (fullscreen ? TRANS ("Restore size") : TRANS ("Maximize"));
}

void PanelWindow::setSelected (bool shouldBeSelected)
{
    if (selected == shouldBeSelected)
        return;

    selected = shouldBeSelected;
    repaint();
}

void PanelWindow::setChoice (PanelChoice newChoice)
{
    if (std::exchange (choice, newChoice) != newChoice)
    {
        repaint();
    }
}

void PanelWindow::setTabs (std::vector<Tab> newTabs)
{
    if (tabs == newTabs)
        return;

    tabs = std::move (newTabs);
    repaint();
}

void PanelWindow::openAsWindow (juce::Component& owner, bool onTop, bool fillsScreen)
{
    if (isOnDesktop() && isAlwaysOnTop() == onTop && fillingScreen == fillsScreen)
        return;

    fillingScreen = fillsScreen;
    setVisible (false);
    if (isOnDesktop())
    {
        removeFromDesktop();
    }
    setAlwaysOnTop (onTop);
    setWantsKeyboardFocus (true);
    addToDesktop (juce::DesktopWindowOptions()
                      .withStyleFlags (juce::ComponentPeer::windowAppearsOnTaskbar | juce::ComponentPeer::windowIsResizable)
                      .withAssociatedComponent (&owner));
    tooltips = std::make_unique<juce::TooltipWindow> (this, kTooltipDelayMs);
}

void PanelWindow::returnTo (juce::Component& parent)
{
    if (getParentComponent() == &parent)
        return;

    tooltips.reset();
    setVisible (false);
    setAlwaysOnTop (false);
    setWantsKeyboardFocus (false);
    parent.addChildComponent (*this);
}

void PanelWindow::moved()
{
    if (isOnDesktop())
    {
        juce::NullCheckedInvocation::invoke (onFloatingMoved);
    }
}

bool PanelWindow::keyPressed (const juce::KeyPress& key) { return isOnDesktop() && onKeyPressed != nullptr && onKeyPressed (key); }

bool PanelWindow::keyStateChanged (bool isKeyDown)
{
    return isOnDesktop() && onKeyStateChanged != nullptr && onKeyStateChanged (isKeyDown);
}

void PanelWindow::userTriedToCloseWindow() { juce::NullCheckedInvocation::invoke (onClose); }

void PanelWindow::dragOperationStarted (const juce::DragAndDropTarget::SourceDetails&)
{
    juce::NullCheckedInvocation::invoke (onDragStarted);
}

void PanelWindow::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    juce::Rectangle<int> title = getLocalBounds().removeFromTop (kTitleHeight);
    const juce::Colour header = findColour (themePanelHeader);
    g.setGradientFill (
        juce::ColourGradient::vertical (header.brighter (0.06f), 0.0f, header.darker (0.12f), static_cast<float> (kTitleHeight)));
    g.fillRect (title);

    title.removeFromLeft (kMenuButtonWidth + 6);
    const juce::Rectangle<int> iconArea = title.removeFromLeft (16).withSizeKeepingCentre (16, 16);
    g.setColour (findColour (themeAccent));
    g.fillPath (icon, juce::AffineTransform::scale (16.0f / 24.0f)
                          .translated (static_cast<float> (iconArea.getX()), static_cast<float> (iconArea.getY())));

    title.setLeft (kTitleTextX);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    if (tabs.size() < 2)
    {
        g.setColour (findColour (themeText));
        g.drawText (getName(), title, juce::Justification::centredLeft);
        return;
    }

    for (size_t i = 0; i < tabs.size(); ++i)
    {
        const juce::Rectangle<int> area = getTabArea (i);
        const bool active = tabs[i].id == id;
        if (active)
        {
            g.setColour (findColour (themePanel));
            g.fillRect (area);
            g.setColour (findColour (themeAccent));
            g.fillRect (area.withHeight (2));
        }

        g.setColour (findColour (active ? themeText : themeTextDim));
        g.drawText (tabs[i].title, area, juce::Justification::centred);
    }
}

void PanelWindow::paintOverChildren (juce::Graphics& g)
{
    g.setColour (selected ? findColour (themeAccent) : findColour (themeOutline).withAlpha (0.7f));
    g.drawRect (getLocalBounds());
    if (choice == PanelChoice::None)
        return;

    g.setColour (findColour (themeBackground).withAlpha (choice == PanelChoice::Candidate ? 0.35f : 0.65f));
    g.fillRect (getLocalBounds());
    if (choice == PanelChoice::Other)
        return;

    g.setColour (findColour (themeAccent));
    g.drawRect (getLocalBounds(), 3);

    const juce::Rectangle<int> card = getLocalBounds().withSizeKeepingCentre (juce::jmin (kChoiceWidth, getWidth() - 12), kChoiceHeight);
    g.setColour (findColour (themePanelHeader));
    g.fillRoundedRectangle (card.toFloat(), 8.0f);
    g.setColour (findColour (themeAccent));
    g.drawRoundedRectangle (card.toFloat(), 8.0f, 1.5f);

    juce::Rectangle<int> text = card.reduced (10, 8);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawFittedText (getName(), text.removeFromTop (24), juce::Justification::centred, 1);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    g.drawFittedText (TRANS ("Arrow keys or Tab: choose, Enter: open, Esc: cancel"), text, juce::Justification::centred, 2);
}

void PanelWindow::resized()
{
    border.setBounds (getLocalBounds());
    border.setBorderThickness (juce::BorderSize<int> (3, kBorder, kBorder, kBorder));
    const int margin = floating ? kBorder - 1 : 0;
    juce::Rectangle<int> area = getLocalBounds().reduced (1);
    juce::Rectangle<int> title = area.removeFromTop (kTitleHeight - 1);
    closeButton.setBounds (title.removeFromRight (kTitleHeight).reduced (5));
    maximiseButton.setBounds (title.removeFromRight (kTitleHeight).reduced (5));
    menuButton.setBounds (4, 4, kMenuButtonWidth, kTitleHeight - 8);
    content.setBounds (area.withTrimmedLeft (margin).withTrimmedRight (margin).withTrimmedBottom (margin));
    moved();
}

bool PanelWindow::isTitleBarEvent (const juce::MouseEvent& event) const
{
    return event.eventComponent == this && event.getMouseDownY() < kTitleHeight;
}

juce::Rectangle<int> PanelWindow::getTabArea (size_t index) const
{
    const juce::Font font (juce::FontOptions (13.0f, juce::Font::bold));
    int x = kTitleTextX;
    for (size_t i = 0; i < index; ++i)
    {
        x += juce::GlyphArrangement::getStringWidthInt (font, tabs[i].title) + kTabPadding * 2;
    }

    return {x, 0, juce::GlyphArrangement::getStringWidthInt (font, tabs[index].title) + kTabPadding * 2, kTitleHeight};
}

PanelId PanelWindow::getTabAt (juce::Point<int> position) const
{
    for (size_t i = 0; i < tabs.size(); ++i)
    {
        if (tabs.size() > 1 && getTabArea (i).contains (position))
            return tabs[i].id;
    }

    return id;
}

void PanelWindow::mouseDown (const juce::MouseEvent& event)
{
    juce::NullCheckedInvocation::invoke (onPress);
    draggingTitle = isTitleBarEvent (event) && event.mods.isLeftButtonDown();
    if (floating)
    {
        toFront (isOnDesktop());
    }
    if (!draggingTitle)
        return;

    pressedTab = getTabAt (event.getPosition());
    if (floating)
    {
        dragger.startDraggingComponent (this, event);
    }
}

void PanelWindow::mouseDrag (const juce::MouseEvent& event)
{
    if (!draggingTitle || fullscreen || !event.mouseWasDraggedSinceMouseDown())
        return;

    setMouseCursor (getClosedHandCursor());
    if (floating)
    {
        dragger.dragComponent (this, event, &constrainer);
        return;
    }

    juce::NullCheckedInvocation::invoke (onDockDrag, pressedTab, event.getEventRelativeTo (getParentComponent()).getPosition(), false);
}

void PanelWindow::mouseUp (const juce::MouseEvent& event)
{
    const bool wasDraggingTitle = std::exchange (draggingTitle, false);
    const bool dragged = event.mouseWasDraggedSinceMouseDown();
    setMouseCursor (juce::MouseCursor::NormalCursor);
    if (isTitleBarEvent (event) && event.mods.isPopupMenu())
    {
        juce::NullCheckedInvocation::invoke (onToggleFloating, getTabAt (event.getPosition()));
        return;
    }
    if (fullscreen)
        return;
    if (floating)
    {
        if (dragged && (wasDraggingTitle || event.eventComponent == &border))
        {
            juce::NullCheckedInvocation::invoke (onFloatingMoved);
        }
        return;
    }
    if (!wasDraggingTitle)
        return;
    if (dragged)
    {
        juce::NullCheckedInvocation::invoke (onDockDrag, pressedTab, event.getEventRelativeTo (getParentComponent()).getPosition(), true);
        return;
    }
    if (pressedTab != id)
    {
        juce::NullCheckedInvocation::invoke (onSelectTab, pressedTab);
    }
}

void PanelWindow::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (isTitleBarEvent (event) && !event.mods.isPopupMenu())
    {
        juce::NullCheckedInvocation::invoke (onToggleFullscreen, getTabAt (event.getPosition()));
    }
}

Workspace::Workspace (UiContext& c) : context (c), dropIndicator (std::make_unique<DropIndicator>())
{
    setOpaque (true);
    addChildComponent (*dropIndicator);
    setWantsKeyboardFocus (true);
}

Workspace::~Workspace()
{
    if (mainWindow != nullptr)
    {
        mainWindow->removeComponentListener (this);
    }
}

void Workspace::setPanelTitle (PanelId id, const juce::String& title)
{
    Panel* panel = findPanel (id);
    if (panel == nullptr)
        return;

    panel->title = title;
    panel->window->setName (title);
    arrange();
    panel->window->repaint();
}

void Workspace::addPanel (PanelId id, const juce::String& title, Icon icon, std::unique_ptr<juce::Component> content)
{
    std::unique_ptr<Panel> panel = std::make_unique<Panel>();
    Panel& reference = *panel;
    panel->id = id;
    panel->open = id != PanelId::Instrument;
    panel->title = title;
    panel->content = std::move (content);
    panel->window = std::make_unique<PanelWindow> (id, title, icon, *panel->content);
    panel->window->onClose = [this, id] { closePanel (id); };
    panel->window->onMenu = [this, id] (juce::Component& button) { showMenu (id, button); };
    panel->window->onToggleFullscreen = [this] (PanelId tab) { toggleFullscreen (tab); };
    panel->window->onPress = [this, id]
    {
        stopChoosing();
        selectPanel (id);
        hideKeyCursor (getContent (id));
        juce::NullCheckedInvocation::invoke (onPanelPressed);
    };
    panel->window->onFloatingMoved = [this, &reference] { floatingMoved (reference); };
    panel->window->onKeyPressed = [this] (const juce::KeyPress& key) { return onKeyPressed != nullptr && onKeyPressed (key); };
    panel->window->onKeyStateChanged = [this] (bool isDown) { return onKeyStateChanged != nullptr && onKeyStateChanged (isDown); };
    panel->window->onDragStarted = [this] { raiseFloating(); };
    panel->window->onToggleFloating = [this] (PanelId tab) { toggleFloating (tab); };
    panel->window->onSelectTab = [this] (PanelId tab) { showPanel (tab); };
    panel->window->onDockDrag = [this] (PanelId tab, juce::Point<int> position, bool released) { dragPanel (tab, position, released); };

    panel->window->setSelected (id == activePanel);

    addAndMakeVisible (*panel->window);
    panels.push_back (std::move (panel));
}

void Workspace::restoreLayout()
{
    const juce::ValueTree state = context.project.getUiState().getChildWithName (kWorkspace);
    if (layout.restore (state.getChildWithName (kDock)))
    {
        for (const juce::ValueTree& child : state)
        {
            Panel* panel = child.hasType (kPanel) ? findPanel (static_cast<PanelId> (static_cast<int> (child[kId]))) : nullptr;
            const juce::StringArray bounds = juce::StringArray::fromTokens (child[kBounds].toString(), " ", "");
            if (panel == nullptr || bounds.size() != 4)
                continue;

            panel->open = child[kOpen];
            panel->floatingBounds = {bounds[0].getIntValue(), bounds[1].getIntValue(), bounds[2].getIntValue(), bounds[3].getIntValue()};
            if (panel->floatingBounds.getWidth() < kMinimumVisible)
            {
                panel->floatingBounds = {};
            }
            panel->floating = static_cast<bool> (child[kFloating]) && !panel->floatingBounds.isEmpty();
            panel->alwaysOnTop = child[kAlwaysOnTop];
        }
    }

    arrange();
}

void Workspace::resetLayout()
{
    layout = DockLayout();
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        panel->open = panel->id != PanelId::Instrument;
        panel->floating = false;
        panel->alwaysOnTop = false;
        panel->maximised = false;
    }

    fullscreenPanel.reset();
    layoutChanged();
}

void Workspace::showPanel (PanelId id)
{
    Panel* panel = findPanel (id);
    if (panel == nullptr)
        return;

    panel->open = true;
    selectPanel (id);
    if (!panel->floating && fullscreenPanel != id)
    {
        fullscreenPanel.reset();
    }
    layout.activate (id);
    layoutChanged();
    if (panel->floating)
    {
        panel->window->toFront (true);
    }
}

void Workspace::selectPanel (PanelId id)
{
    activePanel = id;
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        panel->window->setSelected (panel->id == activePanel);
        if (panel->id != activePanel)
        {
            hideKeyCursor (panel->content.get());
        }
    }
    context.panelSelected (id);
}

std::vector<PanelId> Workspace::getChoices() const
{
    std::vector<PanelId> choices;
    for (const DockLayout::Stack& stack : arrangement.stacks)
    {
        choices.insert (choices.end(), stack.panels.begin(), stack.panels.end());
    }
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        if (panel->open && panel->floating && panel->window->isVisible())
        {
            choices.push_back (panel->id);
        }
    }

    return choices;
}

void Workspace::startChoosing()
{
    fullscreenBeforeChoice = std::exchange (fullscreenPanel, std::nullopt);
    if (fullscreenBeforeChoice.has_value())
    {
        arrange();
    }

    tabsBeforeChoice.clear();
    for (const DockLayout::Stack& stack : arrangement.stacks)
    {
        tabsBeforeChoice.push_back (stack.active);
    }

    juce::Component* focused = getCurrentlyFocusedComponent();
    if (dynamic_cast<juce::TextEditor*> (focused) == nullptr)
        return;

    PanelWindow* window = dynamic_cast<PanelWindow*> (focused->getTopLevelComponent());
    (window != nullptr ? static_cast<juce::Component*> (window) : this)->grabKeyboardFocus();
}

void Workspace::stepChoice (int offset)
{
    const bool starting = !isChoosing();
    if (starting)
    {
        startChoosing();
    }

    const std::vector<PanelId> choices = getChoices();
    const int count = static_cast<int> (choices.size());
    if (count == 0)
        return;

    const std::vector<PanelId>::const_iterator current = std::find (choices.begin(), choices.end(), choice.value_or (activePanel));
    if (current == choices.end())
    {
        choose (choices.front());
        return;
    }

    const int index = static_cast<int> (current - choices.begin());
    choose (choices[static_cast<size_t> (starting ? index : (index + offset + count) % count)]);
}

void Workspace::moveChoice (juce::Point<int> direction)
{
    if (!isChoosing())
        return;

    std::vector<PanelId> visible;
    std::vector<juce::Rectangle<int>> areas;
    for (const PanelId id : getChoices())
    {
        const PanelWindow& window = *findPanel (id)->window;
        if (window.isVisible())
        {
            visible.push_back (id);
            areas.push_back (window.getScreenBounds());
        }
    }

    const int current = static_cast<int> (std::find (visible.begin(), visible.end(), *choice) - visible.begin());
    const int next = findNeighbour (areas, current, direction);
    if (next >= 0)
    {
        choose (visible[static_cast<size_t> (next)]);
    }
}

void Workspace::choose (PanelId id)
{
    choice = id;
    if (!findPanel (id)->floating && !findPanel (id)->window->isVisible())
    {
        layout.activate (id);
        arrange();
    }
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        panel->window->setChoice (panel->id == id ? PanelChoice::Candidate : PanelChoice::Other);
    }
}

void Workspace::stopChoosing()
{
    choice.reset();
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        panel->window->setChoice (PanelChoice::None);
    }
}

void Workspace::finishChoosing (bool accept)
{
    if (!isChoosing())
        return;

    const PanelId chosen = *choice;
    stopChoosing();
    if (!accept)
    {
        for (const PanelId id : tabsBeforeChoice)
        {
            layout.activate (id);
        }
        fullscreenPanel = fullscreenBeforeChoice;
        layoutChanged();
        return;
    }
    if (fullscreenBeforeChoice == chosen)
    {
        fullscreenPanel = chosen;
    }

    showPanel (chosen);
    if (!findPanel (chosen)->floating && isShowing())
    {
        grabKeyboardFocus();
    }
}

void Workspace::togglePanel (PanelId id)
{
    Panel* panel = findPanel (id);
    if (panel == nullptr)
        return;
    const bool covered = fullscreenPanel.has_value() && fullscreenPanel != id && !panel->floating;
    if (!panel->open || !panel->window->isVisible() || covered)
    {
        showPanel (id);
        return;
    }

    closePanel (id);
}

void Workspace::closePanel (PanelId id)
{
    findPanel (id)->open = false;
    if (fullscreenPanel == id)
    {
        fullscreenPanel.reset();
    }
    layoutChanged();
}

void Workspace::toggleFullscreen (PanelId id)
{
    Panel* panel = findPanel (id);
    if (panel == nullptr)
        return;
    if (panel->floating)
    {
        panel->maximised = !panel->maximised;
        layoutChanged();
        return;
    }
    if (fullscreenPanel.has_value())
    {
        fullscreenPanel.reset();
        layoutChanged();
        return;
    }

    fullscreenPanel = id;
    showPanel (id);
}

bool Workspace::exitFullscreen()
{
    Panel* active = findPanel (activePanel);
    const bool maximised = active != nullptr && std::exchange (active->maximised, false);
    if (!maximised && !fullscreenPanel.has_value())
        return false;
    if (!maximised)
    {
        fullscreenPanel.reset();
    }
    layoutChanged();
    return true;
}

void Workspace::toggleAlwaysOnTop (PanelId id)
{
    Panel* panel = findPanel (id);
    if (panel == nullptr)
        return;

    panel->alwaysOnTop = !panel->alwaysOnTop;
    layoutChanged();
}

void Workspace::showMenu (PanelId id, juce::Component& button)
{
    const bool floating = isPanelFloating (id);
    const juce::Component::SafePointer<Workspace> self (this);
    const std::function<std::function<void()> (void (Workspace::*) (PanelId))> call = [self, id] (void (Workspace::*action) (PanelId))
    {
        return [self, id, action]
        {
            if (self != nullptr)
            {
                (self.getComponent()->*action) (id);
            }
        };
    };

    juce::PopupMenu menu;
    juce::NullCheckedInvocation::invoke (onAddMenuItems, id, menu);
    menu.addItem (createMenuItem (floating ? TRANS ("Dock") : TRANS ("Undock"), TRANS ("Right click")).setAction (call (&Workspace::toggleFloating)));
    menu.addItem (createMenuItem (TRANS ("Maximize"), TRANS ("Double click"))
                      .setTicked (isPanelFullscreen (id))
                      .setAction (call (&Workspace::toggleFullscreen)));
    menu.addItem (TRANS ("Always on top"), floating, isPanelAlwaysOnTop (id), call (&Workspace::toggleAlwaysOnTop));
    menu.addSeparator();
    menu.addItem (TRANS ("Close"), call (&Workspace::closePanel));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button));
}

void Workspace::toggleFloating (PanelId id)
{
    Panel* panel = findPanel (id);
    if (panel == nullptr || getWidth() <= 0 || getHeight() <= 0)
        return;

    fullscreenPanel.reset();
    arrange();
    panel->floating = !panel->floating;
    panel->maximised = false;
    if (panel->floating && panel->floatingBounds.isEmpty())
    {
        panel->floatingBounds = panel->window->getScreenBounds().translated (16, 12);
    }

    layout.activate (id);
    layoutChanged();
    if (panel->floating)
    {
        panel->window->toFront (true);
    }
}

void Workspace::dockPanel (PanelId id, PanelId target, DockZone zone)
{
    Panel* panel = findPanel (id);
    if (panel == nullptr)
        return;

    panel->floating = false;
    panel->maximised = false;
    panel->open = true;
    layout.movePanel (id, target, zone);
    layoutChanged();
}

bool Workspace::isPanelOpen (PanelId id) const
{
    const Panel* panel = findPanel (id);
    return panel != nullptr && panel->open;
}

bool Workspace::isPanelFloating (PanelId id) const
{
    const Panel* panel = findPanel (id);
    return panel != nullptr && panel->floating;
}

bool Workspace::isPanelFullscreen (PanelId id) const
{
    const Panel* panel = findPanel (id);
    return fullscreenPanel == id || (panel != nullptr && panel->maximised);
}

bool Workspace::isPanelAlwaysOnTop (PanelId id) const
{
    const Panel* panel = findPanel (id);
    return panel != nullptr && panel->alwaysOnTop;
}

juce::Component* Workspace::getContent (PanelId id) const
{
    const Panel* panel = findPanel (id);
    return panel == nullptr ? nullptr : panel->content.get();
}

void Workspace::paint (juce::Graphics& g) { g.fillAll (findColour (themeBackground)); }

void Workspace::resized() { arrange(); }

void Workspace::parentHierarchyChanged()
{
    juce::Component* topLevel = getTopLevelComponent();
    if (mainWindow != topLevel)
    {
        if (mainWindow != nullptr)
        {
            mainWindow->removeComponentListener (this);
        }
        mainWindow = topLevel;
        topLevel->addComponentListener (this);
    }
    arrange();
}

void Workspace::componentMovedOrResized (juce::Component&, bool wasMoved, bool)
{
    if (!wasMoved || mainWindowMoving)
        return;

    mainWindowMoving = true;
    const juce::Component::SafePointer<Workspace> self (this);
    juce::MessageManager::callAsync (
        [self]
        {
            if (self != nullptr)
            {
                self->mainWindowMoving = false;
            }
        });
}

void Workspace::floatingMoved (Panel& panel)
{
    if (placing)
        return;
    if (mainWindowMoving && panel.window->isOnDesktop())
    {
        const juce::ScopedValueSetter<bool> scope (placing, true);
        panel.window->setBounds (panel.windowBounds);
        return;
    }

    panel.windowBounds = panel.window->getScreenBounds();
    if (!panel.maximised)
    {
        panel.floatingBounds = panel.windowBounds;
    }
    if (!juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        store();
    }
}

void Workspace::raiseFloating()
{
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        if (panel->open && panel->floating)
        {
            panel->window->toFront (false);
        }
    }
}

void Workspace::setDialogOpen (bool isOpen)
{
    dialogOpen = isOpen;
    arrange();
}

void Workspace::setFloatingHidden (bool shouldHide)
{
    if (floatingHidden == shouldHide)
        return;

    floatingHidden = shouldHide;
    arrange();
}

void Workspace::placeFloating (Panel& panel)
{
    const juce::Rectangle<int> size = panel.floatingBounds.withSize (juce::jmax (kMinimumWidth, panel.floatingBounds.getWidth()),
                                                                     juce::jmax (kMinimumHeight, panel.floatingBounds.getHeight()));
    panel.window->setTabs ({});
    if (getPeer() == nullptr)
    {
        panel.window->returnTo (*this);
        panel.window->setAlwaysOnTop (panel.alwaysOnTop);
        panel.window->setBounds (panel.maximised ? getLocalBounds() : getLocalArea (nullptr, size));
        panel.window->setVisible (true);
        return;
    }

    panel.floatingBounds = keepOnScreen (size);
    const juce::Displays::Display* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (panel.floatingBounds);
    const bool fill = panel.maximised && display != nullptr;
    const bool focused = panel.window->hasKeyboardFocus (true);
    panel.window->openAsWindow (*this, panel.alwaysOnTop, fill);
    panel.windowBounds = fill ? display->userBounds.getLargestIntegerWithin() : panel.floatingBounds;
    panel.window->setBounds (panel.windowBounds);
    const bool covered = floatingHidden || (dialogOpen && panel.windowBounds.intersects (getTopLevelComponent()->getScreenBounds()));
    panel.window->setVisible (!covered);
    if (focused && !covered)
    {
        panel.window->toFront (true);
    }
}

Workspace::Panel* Workspace::findPanel (PanelId id) const
{
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        if (panel->id == id)
            return panel.get();
    }

    return nullptr;
}

bool Workspace::isDocked (PanelId id) const
{
    const Panel* panel = findPanel (id);
    return panel != nullptr && panel->open && !panel->floating;
}

void Workspace::arrange()
{
    if (getWidth() <= 0 || getHeight() <= 0)
        return;

    const juce::ScopedValueSetter<bool> scope (placing, true);
    arrangement = layout.arrange (getLocalBounds().reduced (3), [this] (PanelId id) { return isDocked (id); });
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        panel->window->setFloating (panel->floating && !panel->maximised);
        panel->window->setFullscreen (isPanelFullscreen (panel->id));
        if (panel->open && panel->floating)
        {
            placeFloating (*panel);
            continue;
        }

        panel->window->returnTo (*this);
        panel->window->setAlwaysOnTop (false);
        const bool active = std::any_of (arrangement.stacks.begin(), arrangement.stacks.end(),
                                         [&panel] (const DockLayout::Stack& stack) { return stack.active == panel->id; });
        panel->window->setVisible (active && isDocked (panel->id));
    }

    for (const DockLayout::Stack& stack : arrangement.stacks)
    {
        std::vector<PanelWindow::Tab> tabs;
        for (const PanelId id : stack.panels)
        {
            tabs.push_back ({id, findPanel (id)->title});
        }

        PanelWindow& window = *findPanel (stack.active)->window;
        window.setTabs (std::move (tabs));
        window.setBounds (stack.area);
    }

    Panel* filled = fullscreenPanel.has_value() ? findPanel (*fullscreenPanel) : nullptr;
    if (filled != nullptr)
    {
        filled->window->setTabs ({});
        filled->window->setBounds (getLocalBounds());
        filled->window->setVisible (true);
    }

    while (splitterBars.size() < arrangement.splitters.size())
    {
        splitterBars.push_back (std::make_unique<SplitterBar>());
        addChildComponent (*splitterBars.back(), 0);
        splitterBars.back()->onMoved = [this] (bool finished)
        {
            arrange();
            if (finished)
            {
                store();
            }
        };
    }
    for (size_t i = 0; i < splitterBars.size(); ++i)
    {
        const bool used = i < arrangement.splitters.size();
        splitterBars[i]->setVisible (used);
        if (used)
        {
            splitterBars[i]->update (arrangement.splitters[i]);
        }
    }
}

void Workspace::layoutChanged()
{
    arrange();
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        if (!panel->floating)
        {
            panel->window->toBack();
        }
    }
    if (fullscreenPanel.has_value())
    {
        findPanel (*fullscreenPanel)->window->toFront (false);
    }

    store();
    juce::NullCheckedInvocation::invoke (onLayoutChanged);
}

void Workspace::dragPanel (PanelId id, juce::Point<int> position, bool released)
{
    const std::optional<DropTarget> target = findDropTarget (id, position);
    dropIndicator->setVisible (target.has_value() && !released);
    if (!target.has_value())
        return;
    if (!released)
    {
        dropIndicator->setBounds (target->preview);
        dropIndicator->toFront (false);
        return;
    }
    if (target->neighbour.has_value())
    {
        dockPanel (id, *target->neighbour, target->zone);
        return;
    }

    layout.movePanelToEdge (id, target->zone);
    layoutChanged();
}

std::optional<Workspace::DropTarget> Workspace::findDropTarget (PanelId dragged, juce::Point<int> position) const
{
    const juce::Rectangle<int> bounds = getLocalBounds();
    if (!bounds.contains (position) || arrangement.stacks.empty())
        return std::nullopt;
    if (!bounds.reduced (kEdgeDropSize).contains (position) && arrangement.stacks.size() > 1)
    {
        const DockZone zone = findNearestSide (bounds, position).first;
        return DropTarget{std::nullopt, zone, getZoneArea (bounds, zone, 0.25f)};
    }

    for (const DockLayout::Stack& stack : arrangement.stacks)
    {
        if (!stack.area.contains (position))
            continue;

        const std::vector<PanelId>::const_iterator neighbour =
            std::find_if (stack.panels.begin(), stack.panels.end(), [dragged] (PanelId id) { return id != dragged; });
        const bool ownStack = std::find (stack.panels.begin(), stack.panels.end(), dragged) != stack.panels.end();
        const std::pair<DockZone, float> side = findNearestSide (stack.area, position);
        const DockZone zone = side.second < kSideDropShare && position.y > stack.area.getY() + kTitleHeight ? side.first : DockZone::Centre;
        if (neighbour == stack.panels.end() || (ownStack && zone == DockZone::Centre))
            return std::nullopt;

        return DropTarget{*neighbour, zone, getZoneArea (stack.area, zone, 0.5f)};
    }

    return std::nullopt;
}

void Workspace::store()
{
    juce::ValueTree state (kWorkspace);
    state.appendChild (layout.createState(), nullptr);
    for (const std::unique_ptr<Panel>& panel : panels)
    {
        const juce::Rectangle<int> bounds = panel->floatingBounds;
        const juce::StringArray values{juce::String (bounds.getX()), juce::String (bounds.getY()), juce::String (bounds.getWidth()),
                                       juce::String (bounds.getHeight())};
        state.appendChild ({kPanel,
                            {{kId, static_cast<int> (panel->id)},
                             {kOpen, panel->open},
                             {kFloating, panel->floating},
                             {kAlwaysOnTop, panel->alwaysOnTop},
                             {kBounds, values.joinIntoString (" ")}}},
                           nullptr);
    }

    juce::ValueTree uiState = context.project.getUiState();
    uiState.removeChild (uiState.getChildWithName (kWorkspace), nullptr);
    uiState.appendChild (state, nullptr);
}
} // namespace syntra
