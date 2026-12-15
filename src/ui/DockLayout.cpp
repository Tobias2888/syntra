#include "ui/DockLayout.h"

namespace syntra
{
namespace
{
    const juce::Identifier kDock ("DOCK");
    const juce::Identifier kSplit ("SPLIT");
    const juce::Identifier kStack ("STACK");
    const juce::Identifier kSideBySide ("sideBySide");
    const juce::Identifier kSize ("size");
    const juce::Identifier kPanels ("panels");
    const juce::Identifier kActive ("active");
    constexpr int kNumPanels = 6;
    constexpr int kGap = 5;
    constexpr int kMinimumPixels = 120;
    constexpr double kEdgeShare = 0.25;

    juce::ValueTree createStack (PanelId panel, double size)
    {
        const int id = static_cast<int> (panel);
        return {kStack, {{kPanels, juce::String (id)}, {kActive, id}, {kSize, size}}};
    }

    juce::ValueTree createSplit (bool sideBySide, double size, std::initializer_list<juce::ValueTree> children)
    {
        juce::ValueTree split (kSplit, {{kSideBySide, sideBySide}, {kSize, size}});
        for (const juce::ValueTree& child : children)
        {
            split.appendChild (child, nullptr);
        }

        return split;
    }

    std::vector<PanelId> getPanels (const juce::ValueTree& stack)
    {
        std::vector<PanelId> panels;
        for (const juce::String& token : juce::StringArray::fromTokens (stack[kPanels].toString(), " ", ""))
        {
            panels.push_back (static_cast<PanelId> (token.getIntValue()));
        }

        return panels;
    }

    void setPanels (juce::ValueTree stack, const std::vector<PanelId>& panels)
    {
        juce::StringArray tokens;
        for (const PanelId panel : panels)
        {
            tokens.add (juce::String (static_cast<int> (panel)));
        }

        stack.setProperty (kPanels, tokens.joinIntoString (" "), nullptr);
    }

    std::vector<PanelId> filterPanels (const juce::ValueTree& stack, const std::function<bool (PanelId)>& isDocked)
    {
        std::vector<PanelId> panels = getPanels (stack);
        panels.erase (std::remove_if (panels.begin(), panels.end(), [&isDocked] (PanelId id) { return !isDocked (id); }), panels.end());
        return panels;
    }

    bool hasContent (const juce::ValueTree& node, const std::function<bool (PanelId)>& isDocked)
    {
        if (node.hasType (kStack))
            return !filterPanels (node, isDocked).empty();

        return std::any_of (node.begin(), node.end(), [&isDocked] (const juce::ValueTree& child) { return hasContent (child, isDocked); });
    }

    void arrangeNode (const juce::ValueTree& node, juce::Rectangle<int> area, const std::function<bool (PanelId)>& isDocked,
                      DockLayout::Arrangement& result)
    {
        if (node.hasType (kStack))
        {
            const std::vector<PanelId> panels = filterPanels (node, isDocked);
            const PanelId active = static_cast<PanelId> (static_cast<int> (node[kActive]));
            const bool activeVisible = std::find (panels.begin(), panels.end(), active) != panels.end();
            result.stacks.push_back ({area, panels, activeVisible ? active : panels.front()});
            return;
        }

        std::vector<juce::ValueTree> children;
        double total = 0.0;
        for (const juce::ValueTree& child : node)
        {
            if (hasContent (child, isDocked))
            {
                children.push_back (child);
                total += static_cast<double> (child[kSize]);
            }
        }

        const bool sideBySide = node[kSideBySide];
        const int numGaps = static_cast<int> (children.size()) - 1;
        const int available = juce::jmax (0, (sideBySide ? area.getWidth() : area.getHeight()) - numGaps * kGap);
        double used = 0.0;
        int previousEnd = 0;
        int previousPixels = 0;
        for (size_t i = 0; i < children.size(); ++i)
        {
            used += static_cast<double> (children[i][kSize]);
            const int end = juce::roundToInt (used / total * available);
            const int pixels = end - previousEnd;
            if (i > 0)
            {
                const juce::Rectangle<int> gap = sideBySide ? area.removeFromLeft (kGap) : area.removeFromTop (kGap);
                result.splitters.push_back (
                    {gap, sideBySide, children[i - 1], children[i], children[i - 1][kSize], children[i][kSize], previousPixels, pixels});
            }

            arrangeNode (children[i], sideBySide ? area.removeFromLeft (pixels) : area.removeFromTop (pixels), isDocked, result);
            previousEnd = end;
            previousPixels = pixels;
        }
    }

    bool collectPanels (const juce::ValueTree& node, std::array<int, static_cast<size_t> (kNumPanels)>& counts)
    {
        if (static_cast<double> (node[kSize]) <= 0.0)
            return false;
        if (node.hasType (kSplit))
            return node.getNumChildren() > 1 && std::all_of (node.begin(), node.end(), [&counts] (const juce::ValueTree& child)
                                                             { return collectPanels (child, counts); });
        if (!node.hasType (kStack))
            return false;

        for (const PanelId panel : getPanels (node))
        {
            const int id = static_cast<int> (panel);
            if (!juce::isPositiveAndBelow (id, kNumPanels))
                return false;

            ++counts[static_cast<size_t> (id)];
        }

        return true;
    }

    juce::ValueTree findStackIn (const juce::ValueTree& node, PanelId panel)
    {
        if (node.hasType (kStack))
        {
            const std::vector<PanelId> panels = getPanels (node);
            return std::find (panels.begin(), panels.end(), panel) != panels.end() ? node : juce::ValueTree();
        }

        for (const juce::ValueTree& child : node)
        {
            const juce::ValueTree found = findStackIn (child, panel);
            if (found.isValid())
                return found;
        }

        return {};
    }
} // namespace

DockLayout::DockLayout() : root (kDock)
{
    const juce::ValueTree editors = createStack (PanelId::PianoRoll, 0.6);
    setPanels (editors, {PanelId::PianoRoll, PanelId::Instrument});
    const juce::ValueTree middle = createSplit (false, 0.42, {createStack (PanelId::ChannelRack, 0.4), editors});
    const juce::ValueTree right = createSplit (false, 0.45, {createStack (PanelId::Playlist, 0.55), createStack (PanelId::Mixer, 0.45)});
    root.appendChild (createSplit (true, 1.0, {createStack (PanelId::Browser, 0.13), middle, right}), nullptr);
}

bool DockLayout::restore (const juce::ValueTree& state)
{
    std::array<int, static_cast<size_t> (kNumPanels)> counts{};
    if (!state.hasType (kDock) || state.getNumChildren() != 1 || !collectPanels (state.getChild (0), counts))
        return false;

    const bool addInstrument = counts[static_cast<size_t> (PanelId::Instrument)] == 0;
    counts[static_cast<size_t> (PanelId::Instrument)] += addInstrument ? 1 : 0;
    if (std::any_of (counts.begin(), counts.end(), [] (int count) { return count != 1; }))
        return false;

    root = state.createCopy();
    if (addInstrument)
    {
        const juce::ValueTree stack = findStack (PanelId::PianoRoll);
        std::vector<PanelId> panels = getPanels (stack);
        panels.push_back (PanelId::Instrument);
        setPanels (stack, panels);
    }
    return true;
}

juce::ValueTree DockLayout::createState() const { return root.createCopy(); }

DockLayout::Arrangement DockLayout::arrange (juce::Rectangle<int> area, const std::function<bool (PanelId)>& isDocked) const
{
    Arrangement result;
    if (hasContent (root.getChild (0), isDocked))
    {
        arrangeNode (root.getChild (0), area, isDocked, result);
    }

    return result;
}

void DockLayout::movePanel (PanelId panel, PanelId target, DockZone zone)
{
    if (panel == target)
        return;

    removePanel (panel);
    juce::ValueTree stack = findStack (target);
    if (zone != DockZone::Centre)
    {
        insertBeside (stack, createStack (panel, 1.0), zone, 0.5);
        return;
    }

    std::vector<PanelId> panels = getPanels (stack);
    panels.push_back (panel);
    setPanels (stack, panels);
    stack.setProperty (kActive, static_cast<int> (panel), nullptr);
}

void DockLayout::movePanelToEdge (PanelId panel, DockZone zone)
{
    const std::vector<PanelId> first = getPanels (root.getChild (0));
    if (zone == DockZone::Centre || (root.getChild (0).hasType (kStack) && first.size() == 1))
        return;

    removePanel (panel);
    insertBeside (root.getChild (0), createStack (panel, 1.0), zone, kEdgeShare);
}

void DockLayout::activate (PanelId panel) { findStack (panel).setProperty (kActive, static_cast<int> (panel), nullptr); }

void DockLayout::moveSplitter (const Splitter& start, int pixels)
{
    const int total = start.pixelsBefore + start.pixelsAfter;
    const int minimum = juce::jmin (kMinimumPixels, start.pixelsBefore, start.pixelsAfter);
    if (total <= 0)
        return;

    const int before = juce::jlimit (minimum, total - minimum, start.pixelsBefore + pixels);
    const double size = start.sizeBefore + start.sizeAfter;
    const double sizeBefore = size * juce::jlimit (0.01, 0.99, static_cast<double> (before) / total);
    juce::ValueTree (start.before).setProperty (kSize, sizeBefore, nullptr);
    juce::ValueTree (start.after).setProperty (kSize, size - sizeBefore, nullptr);
}

juce::ValueTree DockLayout::findStack (PanelId panel) const { return findStackIn (root.getChild (0), panel); }

void DockLayout::removePanel (PanelId panel)
{
    juce::ValueTree stack = findStack (panel);
    std::vector<PanelId> panels = getPanels (stack);
    panels.erase (std::remove (panels.begin(), panels.end(), panel), panels.end());
    if (!panels.empty())
    {
        setPanels (stack, panels);
        stack.setProperty (kActive, static_cast<int> (panels.front()), nullptr);
        return;
    }

    juce::ValueTree split = stack.getParent();
    split.removeChild (stack, nullptr);
    if (!split.hasType (kSplit) || split.getNumChildren() != 1)
        return;

    juce::ValueTree remaining = split.getChild (0);
    juce::ValueTree parent = split.getParent();
    const int index = parent.indexOf (split);
    split.removeChild (remaining, nullptr);
    remaining.setProperty (kSize, split[kSize], nullptr);
    parent.removeChild (split, nullptr);
    parent.addChild (remaining, index, nullptr);
}

void DockLayout::insertBeside (juce::ValueTree node, juce::ValueTree stack, DockZone zone, double share)
{
    const bool sideBySide = zone == DockZone::Left || zone == DockZone::Right;
    const bool before = zone == DockZone::Left || zone == DockZone::Top;
    juce::ValueTree parent = node.getParent();
    const double size = node[kSize];
    const int index = parent.indexOf (node);
    if (parent.hasType (kSplit) && static_cast<bool> (parent[kSideBySide]) == sideBySide)
    {
        stack.setProperty (kSize, size * share, nullptr);
        node.setProperty (kSize, size * (1.0 - share), nullptr);
        parent.addChild (stack, before ? index : index + 1, nullptr);
        return;
    }

    parent.removeChild (node, nullptr);
    stack.setProperty (kSize, share, nullptr);
    node.setProperty (kSize, 1.0 - share, nullptr);
    parent.addChild (before ? createSplit (sideBySide, size, {stack, node}) : createSplit (sideBySide, size, {node, stack}), index,
                     nullptr);
}
} // namespace syntra
