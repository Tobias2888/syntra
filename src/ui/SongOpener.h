#pragma once

#include "model/Model.h"

#include <juce_events/juce_events.h>

#include <deque>
#include <functional>
#include <memory>

namespace syntra
{
class SongOpener final : private juce::Timer
{
public:
    std::function<std::unique_ptr<Project> (const juce::File&)> load;
    std::function<void (std::unique_ptr<Project>, const juce::File&)> finish;
    std::function<void (const juce::File&, const juce::String&)> showLoading;

    void open (const juce::File& file);
    bool isOpening() const noexcept { return project != nullptr; }
    void stop();

private:
    void timerCallback() override;
    void startNext();
    bool isWaiting();

    std::deque<juce::File> files;
    std::unique_ptr<Project> project;
    std::unique_ptr<juce::ChildProcess> wine;
    bool usesWindowsPlugins = false;
    juce::uint32 wineStart = 0;
};

bool usesWindowsPlugins (Project& project);
} // namespace syntra
