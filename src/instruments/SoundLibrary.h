#pragma once

#include "instruments/SoundFont.h"

namespace syntra
{
class SoundLibrary final
{
public:
    static constexpr int kDrumBank = 128;
    static inline const juce::String kFileName{"FluidR3_GM.sf2"};

    struct Entry
    {
        const char* group;
        const char* name;
        int bank;
        int program;
        int previewKey;
        float trim;
    };

    static SoundLibrary& getInstance();

    static const std::vector<Entry>& getEntries();
    static int findEntry (int bank, int program);

    static juce::File getDownloadFolder();
    juce::File getFile() const;
    void setFile (const juce::File& newFile);
    bool isInstalled() const { return getFile().existsAsFile(); }
    std::shared_ptr<const SampleProgram> load (int bank, int program);

private:
    juce::CriticalSection lock;
    juce::File customFile;
    juce::File openFile;
    std::unique_ptr<SoundFont> font;
    std::map<std::pair<int, int>, std::weak_ptr<const SampleProgram>> programs;
};
} // namespace syntra
