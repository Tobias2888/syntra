#pragma once

#include "ui/UiContext.h"

namespace syntra
{
enum class DockZone
{
    Left,
    Right,
    Top,
    Bottom,
    Centre
};

class DockLayout
{
public:
    struct Stack
    {
        juce::Rectangle<int> area;
        std::vector<PanelId> panels;
        PanelId active;
    };

    struct Splitter
    {
        juce::Rectangle<int> area;
        bool sideBySide;
        juce::ValueTree before;
        juce::ValueTree after;
        double sizeBefore;
        double sizeAfter;
        int pixelsBefore;
        int pixelsAfter;
    };

    struct Arrangement
    {
        std::vector<Stack> stacks;
        std::vector<Splitter> splitters;
    };

    DockLayout();

    bool restore (const juce::ValueTree& state);
    juce::ValueTree createState() const;

    Arrangement arrange (juce::Rectangle<int> area, const std::function<bool (PanelId)>& isDocked) const;
    void movePanel (PanelId panel, PanelId target, DockZone zone);
    void movePanelToEdge (PanelId panel, DockZone zone);
    void activate (PanelId panel);

    static void moveSplitter (const Splitter& start, int pixels);

private:
    juce::ValueTree findStack (PanelId panel) const;
    void removePanel (PanelId panel);
    void insertBeside (juce::ValueTree node, juce::ValueTree stack, DockZone zone, double share);

    juce::ValueTree root;
};
} // namespace syntra
