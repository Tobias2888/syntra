#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <map>

namespace syntra
{
struct ContentPackage
{
    juce::String url;
    juce::String sha256;
    juce::int64 size = 0;
};

ContentPackage findContentPackage (const juce::String& id);
bool unpackFiles (const juce::File& archive, const std::map<juce::String, juce::File>& targets);

class InstrumentDownload final : public juce::ChangeBroadcaster, private juce::Thread
{
public:
    enum class State
    {
        Idle,
        Loading,
        Unpacking,
        Finished,
        NoConnection,
        Damaged,
        NotSaved
    };

    InstrumentDownload (ContentPackage package, const juce::File& folder);
    ~InstrumentDownload() override;

    static InstrumentDownload& getInstance();

    void start();
    void stop();
    bool waitUntilDone (int timeoutMs) const { return waitForThreadToExit (timeoutMs); }
    State getState() const noexcept { return state.load(); }
    bool isBusy() const noexcept { return getState() == State::Loading || getState() == State::Unpacking; }
    bool hasFailed() const noexcept { return getState() > State::Finished; }
    int getPercent() const noexcept { return percent.load(); }
    int getMegabytes() const noexcept { return juce::roundToInt (static_cast<double> (package.size) / 1.0e6); }

private:
    void run() override;
    State install();
    State load (const juce::File& archive);
    void setState (State newState);

    ContentPackage package;
    juce::File folder;
    std::atomic<State> state{State::Idle};
    std::atomic<int> percent{0};
};

InstrumentDownload::State downloadPackage (const ContentPackage& package, const juce::File& archive,
                                           const std::function<bool()>& shouldStop, const std::function<void (int)>& showPercent);
} // namespace syntra
