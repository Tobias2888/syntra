#pragma once

#include "ui/Assets.h"
#include "ui/Controls.h"
#include "ui/Icons.h"

namespace syntra
{
class ChannelRow;

class ChannelRack final : public ModelView, public juce::DragAndDropTarget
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
    void modelChanged() override;
    void showAddMenu();
    void updatePage();
    void triggerRefresh();
    const ChannelRow* findRowAt (juce::Point<int> position) const;

    juce::Viewport viewport;
    juce::Component rowContainer;
    std::vector<std::unique_ptr<ChannelRow>> rows;
    juce::TextButton addButton;
    Knob swingKnob;
    IconButton previousPage;
    IconButton nextPage;
    int page = 0;
    int visiblePages = 1;
    int fittingPages = 1;
    std::optional<juce::Rectangle<int>> dropArea;
};
} // namespace syntra
