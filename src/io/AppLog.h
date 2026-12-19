#pragma once

#include <juce_core/juce_core.h>

#include <memory>

namespace syntra::io
{
juce::String hidePersonalParts (const juce::String& text);

class AppLog final : public juce::Logger
{
public:
    explicit AppLog (const juce::File& folder = getDefaultFolder());
    ~AppLog() override;

    static juce::File getDefaultFolder();
    static juce::String describeSystem();

    const juce::File& getFile() const { return file; }
    void logMessage (const juce::String& message) override;

private:
    static constexpr int kMaximumFiles = 10;

    juce::CriticalSection lock;
    juce::File file;
    std::unique_ptr<juce::FileOutputStream> stream;
};
} // namespace syntra::io
