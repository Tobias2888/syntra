#pragma once

#include <juce_events/juce_events.h>

#include <functional>
#include <utility>

namespace syntra
{
class EditThrottle final : private juce::Timer
{
public:
    ~EditThrottle() override { stopTimer(); }

    void run (std::function<void()> edit)
    {
        waiting = std::move (edit);
        if (!isTimerRunning())
        {
            flush();
            startTimer (kIntervalMs);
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

    static constexpr int kIntervalMs = 33;

    std::function<void()> waiting;
};
} // namespace syntra
