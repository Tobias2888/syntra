#pragma once

#include <juce_events/juce_events.h>

#include <functional>
#include <utility>

namespace syntra
{
class EditThrottle final : private juce::Timer
{
public:
    explicit EditThrottle (int interval = 33) : intervalMs (interval) {}
    ~EditThrottle() override { stopTimer(); }

    void run (std::function<void()> edit)
    {
        waiting = std::move (edit);
        if (!isTimerRunning())
        {
            flush();
            startTimer (intervalMs);
        }
    }

    void finish()
    {
        stopTimer();
        flush();
    }

private:
    void timerCallback() override
    {
        if (waiting == nullptr)
        {
            stopTimer();
            return;
        }

        flush();
    }

    void flush()
    {
        const std::function<void()> edit = std::exchange (waiting, nullptr);
        if (edit != nullptr)
        {
            edit();
        }
    }

    int intervalMs;

    std::function<void()> waiting;
};
} // namespace syntra
