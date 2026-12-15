#pragma once

#include "ui/Icons.h"

#include <functional>
#include <optional>
#include <vector>

namespace syntra
{
class SongTabs final : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int kHeight = 30;

    struct Item
    {
        juce::String name;
        bool unsaved = false;
        juce::Image cover;
    };

    SongTabs();

    std::function<void (int)> onSelect;
    std::function<void (int)> onClose;
    std::function<void (int, int)> onMove;
    std::function<void()> onHome;
    std::function<void()> onNew;

    void setItems (std::vector<Item> newItems, std::optional<int> activeIndex);
    juce::Rectangle<int> getTabArea (int index) const;
    juce::Rectangle<int> getCloseArea (int index) const;

    juce::String getTooltip() override;
    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseExit (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;

private:
    std::optional<int> findTab (juce::Point<int> position) const;
    int getTabWidth() const;
    juce::Rectangle<int> placeClose (int index, juce::Rectangle<int> tab) const;
    void paintTab (juce::Graphics& g, int index, juce::Rectangle<int> area) const;
    void moveTab (int from, int to);
    void setHovered (std::optional<int> index, bool overClose);

    std::vector<Item> items;
    std::optional<int> active;
    std::optional<int> hovered;
    std::optional<int> pressed;
    bool closeHovered = false;
    bool closePressed = false;
    bool dragging = false;
    int grabOffset = 0;
    int draggedX = 0;
    IconButton homeButton;
    IconButton newButton;
};
} // namespace syntra
