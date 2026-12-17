#pragma once

#include "io/Export.h"

#include <juce_events/juce_events.h>

namespace syntra
{
class ExportJob final : private juce::Timer, private juce::Thread
{
public:
    ExportJob (const Project& source, const io::ExportOptions& options, const juce::File& target);
    ~ExportJob() override;

    std::function<void()> onFinished;

    double getProgress() const;
    bool isFinished() const noexcept { return finished; }
    bool isWriting() const noexcept { return writing; }
    const juce::Result& getResult() const noexcept { return result; }
    const io::ExportResult& getWritten() const noexcept { return written; }

private:
    void timerCallback() override;
    void run() override;
    void renderSlice();
    void startNextPart();
    void finishPart();
    void finish (const juce::Result& newResult);

    Project project;
    io::ExportOptions options;
    std::vector<io::ExportPart> parts;
    size_t partIndex = 0;
    std::unique_ptr<io::OfflineRender> render;
    juce::AudioBuffer<float> audio;
    io::ExportResult written;
    juce::Result writeResult = juce::Result::ok();
    juce::Result result = juce::Result::ok();
    bool writing = false;
    bool finished = false;
};
} // namespace syntra
