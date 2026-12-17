#pragma once

#include "ui/Icons.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

namespace syntra
{
class CoverCard final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    static constexpr int kCoverSize = 148;
    static constexpr int kTitleLineHeight = 18;
    static constexpr int kMaxTitleLines = 2;
    static constexpr int kSubtitleHeight = 16;
    static constexpr int kHeight = kCoverSize + 4 + kTitleLineHeight * kMaxTitleLines + kSubtitleHeight + 4;

    struct Look
    {
        juce::String title;
        juce::String subtitle;
        juce::Image cover;
        std::optional<juce::Colour> colour;
        std::vector<juce::Colour> marks;
        bool isMissing = false;
        bool isAddTile = false;
        bool isLoading = false;
    };

    CoverCard (const juce::String& id, const Look& look);

    std::function<void()> onOpen;
    std::function<void()> onMenu;
    std::function<void (const juce::MouseEvent&)> onDrag;
    std::function<void()> onDrop;

    const juce::String& getId() const { return id; }
    const Look& getLook() const { return look; }
    void setLook (const Look& newLook);
    juce::StringArray getTitleLines() const;
    juce::Rectangle<int> getTitleArea() const;
    juce::String getTooltip() override;

    void paint (juce::Graphics& g) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;

private:
    void timerCallback() override { repaint(); }
    void paintLoading (juce::Graphics& g, juce::Rectangle<float> cover) const;
    juce::Rectangle<float> getMenuArea() const;
    void paintMenuButton (juce::Graphics& g) const;

    juce::String id;
    Look look;
    bool dragging = false;
};
} // namespace syntra
