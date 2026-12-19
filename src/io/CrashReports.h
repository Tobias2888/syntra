#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

namespace syntra::io
{
std::optional<juce::String> createCrashReport (const juce::String& capturedText);

enum class CrashHandling
{
    OnlyLog,
    WaitForAnswer,
    Send
};

class CrashReports final : private juce::Thread
{
public:
    explicit CrashReports (const juce::File& folder = getDefaultFolder(), const juce::String& address = getDefaultAddress());
    ~CrashReports() override;

    static juce::File getDefaultFolder();
    static juce::String getDefaultAddress();

    int collect (const std::vector<juce::File>& closedSessions, const juce::File& logFolder, CrashHandling handling);
    int countWaiting() const;
    int countUnanswered() const;
    bool hasAddress() const;
    void approve();
    void clear();
    void send();
    void sendNow();

private:
    static constexpr int kMaximumWaiting = 20;
    static constexpr int kTimeoutMs = 10000;

    void run() override { sendNow(); }
    juce::Array<juce::File> findFiles (const juce::String& extension) const;

    juce::File folder;
    juce::String address;
};
} // namespace syntra::io
