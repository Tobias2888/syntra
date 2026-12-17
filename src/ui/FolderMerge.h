#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace syntra
{
struct FileMove
{
    juce::File source;
    juce::File target;
};

std::vector<FileMove> planFolderMerge (const juce::File& mainFolder, const juce::StringArray& alternativeFolders);
bool moveFileSafely (const FileMove& move, const std::function<bool()>& shouldStop = nullptr);

class FolderMerger final : public juce::ThreadWithProgressWindow
{
public:
    explicit FolderMerger (std::vector<FileMove> plannedMoves);

    std::function<void (const std::vector<FileMove>& moved, int numFailed)> onFinished;

private:
    void run() override;
    void threadComplete (bool userPressedCancel) override;

    std::vector<FileMove> moves;
    std::vector<FileMove> moved;
    int numFailed = 0;
};
} // namespace syntra
