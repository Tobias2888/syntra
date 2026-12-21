#pragma once

#include "ui/DockLayout.h"
#include "ui/Icons.h"

#include <optional>

namespace syntra
{
enum class PanelChoice
{
    None,
    Candidate,
    Other
};

class PanelWindow final : public juce::Component, public juce::DragAndDropContainer, public juce::SettableTooltipClient
{
public:
    static constexpr int kTitleHeight = 26;

    struct Tab
    {
        PanelId id;
        juce::String title;

        bool operator== (const Tab&) const = default;
    };

    PanelWindow (PanelId id, const juce::String& title, Icon icon, juce::Component& content);

    std::function<void()> onClose;
    std::function<void()> onPress;
    std::function<void()> onFloatingMoved;
    std::function<void (PanelId)> onToggleFloating;
    std::function<void (PanelId)> onToggleFullscreen;
    std::function<void (juce::Component&)> onMenu;
    std::function<bool (const juce::KeyPress&)> onKeyPressed;
    std::function<bool (bool)> onKeyStateChanged;
    std::function<void()> onDragStarted;
    std::function<void (PanelId)> onSelectTab;
    std::function<void (PanelId, juce::Point<int>, bool)> onDockDrag;

    void setFloating (bool shouldFloat);
    void setFullscreen (bool shouldFill);
    void setSelected (bool shouldBeSelected);
    void setChoice (PanelChoice newChoice);
    void setTabs (std::vector<Tab> newTabs);
    void openAsWindow (juce::Component& owner, bool onTop, bool fillsScreen);
    void returnTo (juce::Component& parent);

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;
    void moved() override;
    bool keyPressed (const juce::KeyPress& key) override;
    bool keyStateChanged (bool isKeyDown) override;
    void userTriedToCloseWindow() override;

private:
    bool isTitleBarEvent (const juce::MouseEvent& event) const;
    juce::Rectangle<int> getTabArea (size_t index) const;
    PanelId getTabAt (juce::Point<int> position) const;
    void dragOperationStarted (const juce::DragAndDropTarget::SourceDetails& details) override;

    PanelId id;
    juce::Path icon;
    juce::Component& content;
    IconButton menuButton;
    IconButton maximiseButton;
    IconButton closeButton;
    juce::ComponentDragger dragger;
    juce::ComponentBoundsConstrainer constrainer;
    juce::ResizableBorderComponent border;
    std::vector<Tab> tabs;
    std::unique_ptr<juce::TooltipWindow> tooltips;
    bool fillingScreen = false;
    PanelId pressedTab;
    bool floating = false;
    bool fullscreen = false;
    bool selected = false;
    PanelChoice choice = PanelChoice::None;
    bool draggingTitle = false;
};

class Workspace final : public juce::Component, private juce::ComponentListener
{
public:
    explicit Workspace (UiContext& context);
    ~Workspace() override;

    void addPanel (PanelId id, const juce::String& title, Icon icon, std::unique_ptr<juce::Component> content);
    void setPanelTitle (PanelId id, const juce::String& title);
    void restoreLayout();
    void resetLayout();
    void showPanel (PanelId id);
    void selectPanel (PanelId id);
    void togglePanel (PanelId id);
    void toggleFloating (PanelId id);
    void toggleFullscreen (PanelId id);
    void toggleAlwaysOnTop (PanelId id);
    bool exitFullscreen();
    bool isChoosing() const { return choice.has_value(); }
    std::optional<PanelId> getChoice() const { return choice; }
    void stepChoice (int offset);
    void moveChoice (juce::Point<int> direction);
    void finishChoosing (bool accept);
    void setDialogOpen (bool isOpen);
    void setFloatingHidden (bool shouldHide);
    void dockPanel (PanelId id, PanelId target, DockZone zone);
    bool isPanelOpen (PanelId id) const;
    bool isPanelFloating (PanelId id) const;
    bool isPanelFullscreen (PanelId id) const;
    bool isPanelAlwaysOnTop (PanelId id) const;
    juce::Component* getContent (PanelId id) const;
    PanelId getActivePanel() const { return activePanel; }

    std::function<void()> onLayoutChanged;
    std::function<void()> onPanelPressed;
    std::function<void (PanelId, juce::PopupMenu&)> onAddMenuItems;
    std::function<bool (const juce::KeyPress&)> onKeyPressed;
    std::function<bool (bool)> onKeyStateChanged;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;

private:
    class SplitterBar;
    class DropIndicator;

    struct Panel
    {
        PanelId id;
        juce::String title;
        std::unique_ptr<juce::Component> content;
        std::unique_ptr<PanelWindow> window;
        juce::Rectangle<int> floatingBounds;
        juce::Rectangle<int> windowBounds;
        bool open = true;
        bool floating = false;
        bool alwaysOnTop = false;
        bool maximised = false;
    };

    struct DropTarget
    {
        std::optional<PanelId> neighbour;
        DockZone zone;
        juce::Rectangle<int> preview;
    };

    Panel* findPanel (PanelId id) const;
    bool isDocked (PanelId id) const;
    void arrange();
    void layoutChanged();
    void closePanel (PanelId id);
    void showMenu (PanelId id, juce::Component& button);
    void dragPanel (PanelId id, juce::Point<int> position, bool released);
    std::optional<DropTarget> findDropTarget (PanelId dragged, juce::Point<int> position) const;
    void placeFloating (Panel& panel);
    void floatingMoved (Panel& panel);
    void componentMovedOrResized (juce::Component& component, bool wasMoved, bool wasResized) override;
    void raiseFloating();
    std::vector<PanelId> getChoices() const;
    void startChoosing();
    void choose (PanelId id);
    void stopChoosing();
    void store();

    UiContext& context;
    DockLayout layout;
    PanelId activePanel = PanelId::ChannelRack;
    std::optional<PanelId> fullscreenPanel;
    std::optional<PanelId> choice;
    std::optional<PanelId> fullscreenBeforeChoice;
    std::vector<PanelId> tabsBeforeChoice;
    bool placing = false;
    bool mainWindowMoving = false;
    bool dialogOpen = false;
    bool floatingHidden = false;
    juce::Component::SafePointer<juce::Component> mainWindow;
    DockLayout::Arrangement arrangement;
    std::vector<std::unique_ptr<Panel>> panels;
    std::vector<std::unique_ptr<SplitterBar>> splitterBars;
    std::unique_ptr<DropIndicator> dropIndicator;
};
} // namespace syntra
