#pragma once

#include "notation/Score.h"
#include "ui/ExportJob.h"
#include "ui/OptionsPage.h"
#include "ui/PrimaryButton.h"
#include "ui/UiContext.h"

namespace syntra
{
enum class ExportFormatChoice
{
    Wav = 1,
    Mp3,
    Flac,
    Ogg,
    M4a,
    Midi,
    MusicXml,
    CompressedMusicXml,
    FlStudio,
    Pdf
};

enum class ExportRange
{
    Song = 1,
    Section,
    Pattern
};

enum class ExportParts
{
    All = 1,
    SelectedChannel
};

struct ExportChoices
{
    ExportFormatChoice format = ExportFormatChoice::Wav;
    int bits = 24;
    int bitrate = 320;
    int sampleRate = 44100;
    bool usesFullVolume = true;
    bool splitsTracks = false;
    bool isConcertPitch = false;
};

class ExportView final : public juce::Component, private juce::Timer
{
public:
    ExportView (UiContext& context, const ExportChoices& initial, const juce::String& songName, const juce::File& folder);
    ~ExportView() override;

    std::function<void (const ExportChoices&)> onChanged;

    void setFormat (ExportFormatChoice format);
    void setRange (ExportRange range);
    void setParts (ExportParts newParts);
    const ExportChoices& getChoices() const noexcept { return choices; }
    juce::String getExtension() const;
    void startExport (const juce::File& target);
    bool isExporting() const { return job != nullptr && !job->isFinished(); }
    const juce::String& getStatus() const noexcept { return status; }

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    bool isAudio() const;
    bool isSheetMusic() const;
    bool hasBits() const;
    bool hasBitrate() const;
    juce::String getFormatHint() const;
    ExportRange getRange() const { return static_cast<ExportRange> (range.getSelectedId()); }
    void addFormats();
    void fillRanges();
    void fillParts();
    void fillQualities();
    void updateOptions();
    void changed();
    void chooseTarget();
    void exportNotes (const juce::File& target);
    void startPdfExport (const juce::File& target);
    SheetOptions getSheetOptions() const;
    void exportPdf (const juce::File& target);
    void exportAudio (const juce::File& target);
    void showResult (const juce::Result& result, const std::vector<juce::File>& files);
    void audioFinished();
    void closeOrCancel();
    void timerCallback() override;

    UiContext& context;
    ExportChoices choices;
    juce::String songName;
    juce::File folder;
    OptionsPage options;
    juce::ComboBox& format;
    juce::ComboBox& range;
    juce::ComboBox& parts;
    juce::ComboBox& quality;
    juce::ComboBox& sampleRate;
    juce::ToggleButton& fullVolume;
    juce::ToggleButton& splitTracks;
    juce::ToggleButton& concertPitch;
    double progress = 0.0;
    juce::ProgressBar progressBar{progress};
    PrimaryButton exportButton;
    juce::TextButton closeButton;
    juce::TextButton showButton;
    juce::String status;
    bool statusIsError = false;
    juce::File exportedFile;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<ExportJob> job;
};
} // namespace syntra
