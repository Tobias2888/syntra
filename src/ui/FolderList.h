#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>
#include <vector>

namespace syntra
{
class FolderList final : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr int kRowHeight = 28;

    explicit FolderList (const juce::StringArray& initialFolders);

    std::function<void (const juce::StringArray&)> onChanged;

    void addFolder (const juce::String& folder);
    void removeFolder (int index);
    void moveFolder (int index, int newIndex);
    void showStatus (const juce::File& newActiveFolder);
    int getNeededHeight() const;

    juce::String getTooltip() override;
    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;

private:
    int findRow (juce::Point<int> position) const;
    bool isOverCross (juce::Point<int> position) const;
    void paintRow (juce::Graphics& g, int index) const;
    void chooseFolder();
    void changed();

    juce::StringArray folders;
    std::vector<bool> available;
    juce::File activeFolder;
    juce::TextButton addButton;
    std::unique_ptr<juce::FileChooser> chooser;
    std::optional<int> dragged;
    std::optional<int> insertion;
};
} // namespace syntra
