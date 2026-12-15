#pragma once

#include "ui/DockLayout.h"
#include "ui/Icons.h"

#include <optional>

namespace syntra
{
class PanelWindow final : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Tab
    {
        PanelId id;
        juce::String title;
    };

    PanelWindow (PanelId id, const juce::String& title, Icon icon, juce::Component& content);

    std::function<void()> onClose;
    std::function<void()> onPress;
    std::function<void()> onFloatingMoved;
    std::function<void (PanelId)> onToggleFloating;
    std::function<void (PanelId)> onToggleFullscreen;
    std::function<void (juce::Component&)> onMenu;
    std::function<void (PanelId)> onSelectTab;
    std::function<void (PanelId, juce::Point<int>, bool)> onDockDrag;

    void setFloating (bool shouldFloat);
    void setFullscreen (bool shouldFill);
    void setTabs (std::vector<Tab> newTabs);

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

private:
    bool isTitleBarEvent (const juce::MouseEvent& event) const;
    juce::Rectangle<int> getTabArea (size_t index) const;
    PanelId getTabAt (juce::Point<int> position) const;

    PanelId id;
    juce::Path icon;
    juce::Component& content;
    IconButton menuButton;
    IconButton closeButton;
    juce::ComponentDragger dragger;
    juce::ComponentBoundsConstrainer constrainer;
    juce::ResizableBorderComponent border;
    std::vector<Tab> tabs;
    PanelId pressedTab;
    bool floating = false;
    bool fullscreen = false;
    bool draggingTitle = false;
};

class Workspace final : public juce::Component
{
public:
    explicit Workspace (UiContext& context);
    ~Workspace() override;

    void addPanel (PanelId id, const juce::String& title, Icon icon, std::unique_ptr<juce::Component> content);
    void restoreLayout();
    void resetLayout();
    void showPanel (PanelId id);
    void togglePanel (PanelId id);
    void toggleFloating (PanelId id);
    void toggleFullscreen (PanelId id);
    void toggleAlwaysOnTop (PanelId id);
    bool exitFullscreen();
    void dockPanel (PanelId id, PanelId target, DockZone zone);
    bool isPanelOpen (PanelId id) const;
    bool isPanelFloating (PanelId id) const;
    bool isPanelFullscreen (PanelId id) const { return fullscreenPanel == id; }
    bool isPanelAlwaysOnTop (PanelId id) const;
    juce::Component* getContent (PanelId id) const;
    PanelId getActivePanel() const { return activePanel; }

    std::function<void()> onLayoutChanged;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    class SplitterBar;
    class DropIndicator;

    struct Panel
    {
        PanelId id;
        juce::String title;
        std::unique_ptr<juce::Component> content;
        std::unique_ptr<PanelWindow> window;
        juce::Rectangle<float> floatingBounds;
        bool open = true;
        bool floating = false;
        bool alwaysOnTop = false;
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
    void storeFloatingBounds (Panel& panel);
    void store();

    UiContext& context;
    DockLayout layout;
    PanelId activePanel = PanelId::ChannelRack;
    std::optional<PanelId> fullscreenPanel;
    DockLayout::Arrangement arrangement;
    std::vector<std::unique_ptr<Panel>> panels;
    std::vector<std::unique_ptr<SplitterBar>> splitterBars;
    std::unique_ptr<DropIndicator> dropIndicator;
};
} // namespace syntra
