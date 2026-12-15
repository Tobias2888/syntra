#pragma once

#include "ui/Assets.h"
#include "ui/Controls.h"
#include "ui/Icons.h"

namespace syntra
{
class ChannelRow;
class DeletionEffect;

class ChannelRack final : public ModelView, public juce::DragAndDropTarget, private juce::ScrollBar::Listener, private juce::Timer
{
public:
    explicit ChannelRack (UiContext& context);
    ~ChannelRack() override;

    void renameSelectedChannel();

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;

    bool isInterestedInDragSource (const SourceDetails& details) override;
    void itemDragMove (const SourceDetails& details) override;
    void itemDragExit (const SourceDetails& details) override;
    void itemDropped (const SourceDetails& details) override;

private:
    class LengthHandle;

    struct Drop
    {
        int index;
        bool replace;
    };

    struct Pull
    {
        float x;
        bool free;
    };

    void modelChanged() override;
    void scrollBarMoved (juce::ScrollBar* bar, double start) override;
    void timerCallback() override;
    void showAddMenu();
    void rebuildRows (const std::vector<Channel>& channels);
    void setStepScroll (float newScroll);
    void pullLength();
    float getVisibleStepWidth() const;
    juce::String getLengthText() const;
    Drop findDrop (juce::Point<int> position) const;

    juce::Viewport viewport;
    juce::Component rowContainer;
    std::vector<std::unique_ptr<ChannelRow>> rows;
    juce::TextButton addButton;
    Knob swingKnob;
    juce::ScrollBar stepScrollBar;
    std::unique_ptr<LengthHandle> lengthHandle;
    std::unique_ptr<DeletionEffect> deletions;
    juce::String shownPattern;
    float stepScroll = 0.0f;
    juce::uint32 followPausedUntil = 0;
    std::optional<Drop> drop;
    std::optional<Pull> pull;
};
} // namespace syntra
