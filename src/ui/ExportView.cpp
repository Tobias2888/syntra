#include "ui/ExportView.h"

#include "io/Flp.h"
#include "io/MidiFile.h"
#include "io/ProjectFile.h"
#include "notation/SheetMusic.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kWidth = 560;
    constexpr int kHeight = 530;
    constexpr int kMargin = 22;
    constexpr int kButtonHeight = 32;
    constexpr int kStatusHeight = 52;
    constexpr int kProgressHeight = 22;
    constexpr int kProgressIntervalMs = 50;
    constexpr int kPdfDelayMs = 50;
    constexpr double kTailSeconds = 2.0;
    constexpr double kSectionTailSeconds = 0.0;
    constexpr std::array<int, 3> kWavBits{24, 16, 32};
    constexpr std::array<int, 2> kFlacBits{24, 16};
    constexpr std::array<int, 4> kBitrates{320, 256, 192, 128};

    juce::String translateError (const juce::String& message)
    {
        if (message.startsWith ("There are no notes") || message.startsWith ("Nothing to"))
            return TRANS ("There is nothing to export in this part of the song.");

        return juce::translate (message);
    }

    int getButtonWidth (const juce::TextButton& button)
    {
        return juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (14.0f), button.getButtonText()) + 36;
    }
} // namespace

ExportView::ExportView (UiContext& c, const ExportChoices& initial, const juce::String& name, const juce::File& startFolder)
    : context (c)
    , choices (initial)
    , songName (juce::File::createLegalFileName (name))
    , folder (startFolder)
    , format (options.addChoice (TRANS ("Format"), {}))
    , range (options.addChoice (TRANS ("What to export"), {}))
    , parts (options.addChoice (TRANS ("Instruments"), TRANS ("Choose one instrument to get a sheet for a single player.")))
    , quality (options.addChoice (TRANS ("Quality"), {}))
    , sampleRate (options.addChoice (TRANS ("Sample rate"), TRANS ("44.1 kHz is usual for music, 48 kHz for videos.")))
    , fullVolume (options.addMainSwitch (TRANS ("Use the full volume"),
                                         TRANS ("Makes the song as loud as possible without crackling. The balance stays the same.")))
    , splitTracks (options.addMainSwitch (TRANS ("A separate file for every mixer track"),
                                          TRANS ("For mixing the song in another program or for sharing single instruments.")))
    , concertPitch (
          options.addMainSwitch (TRANS ("Concert pitch"), TRANS ("Writes trumpets, saxophones, horns and guitars as they sound, for a "
                                                                 "conductor. Otherwise every part is written as its player reads it.")))
    , exportButton (TRANS ("Export..."))
    , closeButton (TRANS ("Close"))
    , showButton (TRANS ("Show in folder"))
{
    addFormats();
    fillRanges();
    fillParts();
    sampleRate.addItem ("44.1 kHz", 44100);
    sampleRate.addItem ("48 kHz", 48000);
    sampleRate.setSelectedId (choices.sampleRate, juce::dontSendNotification);
    fullVolume.setToggleState (choices.usesFullVolume, juce::dontSendNotification);
    splitTracks.setToggleState (choices.splitsTracks, juce::dontSendNotification);
    concertPitch.setToggleState (choices.isConcertPitch, juce::dontSendNotification);

    format.onChange = [this]
    {
        choices.format = static_cast<ExportFormatChoice> (format.getSelectedId());
        changed();
    };
    range.onChange = [this] { changed(); };
    parts.onChange = [this] { changed(); };
    quality.onChange = [this]
    {
        (hasBits() ? choices.bits : choices.bitrate) = quality.getSelectedId();
        changed();
    };
    sampleRate.onChange = [this]
    {
        choices.sampleRate = sampleRate.getSelectedId();
        changed();
    };
    fullVolume.onClick = [this]
    {
        choices.usesFullVolume = fullVolume.getToggleState();
        changed();
    };
    splitTracks.onClick = [this]
    {
        choices.splitsTracks = splitTracks.getToggleState();
        changed();
    };
    concertPitch.onClick = [this]
    {
        choices.isConcertPitch = concertPitch.getToggleState();
        changed();
    };

    exportButton.onClick = [this] { chooseTarget(); };
    closeButton.onClick = [this] { closeOrCancel(); };
    showButton.onClick = [this] { exportedFile.revealToUser(); };
    for (juce::Component* child : std::initializer_list<juce::Component*>{&options, &exportButton, &closeButton})
    {
        addAndMakeVisible (child);
    }
    addChildComponent (showButton);
    addChildComponent (progressBar);
    updateOptions();
    setSize (kWidth, kHeight);
}

ExportView::~ExportView() = default;

void ExportView::addFormats()
{
    const bool canEncode = io::findFfmpeg().existsAsFile();
    format.addSectionHeading (TRANS ("Music file"));
    format.addItem ("WAV", static_cast<int> (ExportFormatChoice::Wav));
    format.addItem ("MP3", static_cast<int> (ExportFormatChoice::Mp3));
    format.addItem ("FLAC", static_cast<int> (ExportFormatChoice::Flac));
    format.addItem ("OGG", static_cast<int> (ExportFormatChoice::Ogg));
    format.addItem ("M4A (AAC)", static_cast<int> (ExportFormatChoice::M4a));
    for (const ExportFormatChoice choice : {ExportFormatChoice::Mp3, ExportFormatChoice::M4a})
    {
        format.setItemEnabled (static_cast<int> (choice), canEncode);
    }
    format.addSectionHeading (TRANS ("Notes"));
    format.addItem ("MIDI", static_cast<int> (ExportFormatChoice::Midi));
    format.addItem (TRANS ("Sheet music") + " (PDF)", static_cast<int> (ExportFormatChoice::Pdf));
    format.addItem (TRANS ("Sheet music") + " (MusicXML)", static_cast<int> (ExportFormatChoice::MusicXml));
    format.addItem (TRANS ("Sheet music") + " (MXL)", static_cast<int> (ExportFormatChoice::CompressedMusicXml));
    format.addSectionHeading (TRANS ("Other programs"));
    format.addItem (TRANS ("FL Studio project (experimental)"), static_cast<int> (ExportFormatChoice::FlStudio));

    const bool needsEncoder = choices.format == ExportFormatChoice::Mp3 || choices.format == ExportFormatChoice::M4a;
    if (needsEncoder && !canEncode)
    {
        choices.format = ExportFormatChoice::Wav;
    }
    format.setSelectedId (static_cast<int> (choices.format), juce::dontSendNotification);
}

void ExportView::fillRanges()
{
    const bool hasSong = !context.project.getClips().empty();
    range.addItem (TRANS ("The whole song"), static_cast<int> (ExportRange::Song));
    range.addItem (TRANS ("The loop section in the playlist"), static_cast<int> (ExportRange::Section));
    range.addItem (TRANS ("The pattern") + " \"" + context.getSelectedPattern().getName() + "\"", static_cast<int> (ExportRange::Pattern));
    range.setItemEnabled (static_cast<int> (ExportRange::Song), hasSong);
    range.setSelectedId (static_cast<int> (hasSong ? ExportRange::Song : ExportRange::Pattern), juce::dontSendNotification);
}

void ExportView::fillParts()
{
    const Channel channel = context.getSelectedChannel();
    parts.addItem (TRANS ("All instruments"), static_cast<int> (ExportParts::All));
    if (channel.isValid())
    {
        parts.addItem (TRANS ("Only") + " \"" + channel.getName() + "\"", static_cast<int> (ExportParts::SelectedChannel));
    }
    parts.setSelectedId (static_cast<int> (ExportParts::All), juce::dontSendNotification);
}

void ExportView::fillQualities()
{
    quality.clear (juce::dontSendNotification);
    if (hasBitrate())
    {
        for (const int kbps : kBitrates)
        {
            quality.addItem (juce::String (kbps) + " kbit/s", kbps);
        }
        quality.setSelectedId (choices.bitrate, juce::dontSendNotification);
        return;
    }

    const bool isWav = choices.format == ExportFormatChoice::Wav;
    const std::vector<int> depths =
        isWav ? std::vector<int> (kWavBits.begin(), kWavBits.end()) : std::vector<int> (kFlacBits.begin(), kFlacBits.end());
    for (const int bits : depths)
    {
        const juce::String name = juce::String (bits) + " bit";
        quality.addItem (bits == 16 ? name + " (" + TRANS ("like a CD") + ")" : name, bits);
    }
    quality.setSelectedId (choices.bits == 32 && !isWav ? 24 : choices.bits, juce::dontSendNotification);
}

bool ExportView::isAudio() const { return choices.format <= ExportFormatChoice::M4a; }

bool ExportView::isSheetMusic() const
{
    return choices.format == ExportFormatChoice::Pdf || choices.format == ExportFormatChoice::MusicXml ||
           choices.format == ExportFormatChoice::CompressedMusicXml;
}

bool ExportView::hasBits() const { return choices.format == ExportFormatChoice::Wav || choices.format == ExportFormatChoice::Flac; }

bool ExportView::hasBitrate() const { return choices.format == ExportFormatChoice::Mp3 || choices.format == ExportFormatChoice::M4a; }

juce::String ExportView::getExtension() const
{
    switch (choices.format)
    {
    case ExportFormatChoice::Wav:
        return ".wav";
    case ExportFormatChoice::Mp3:
        return ".mp3";
    case ExportFormatChoice::Flac:
        return ".flac";
    case ExportFormatChoice::Ogg:
        return ".ogg";
    case ExportFormatChoice::M4a:
        return ".m4a";
    case ExportFormatChoice::Midi:
        return ".mid";
    case ExportFormatChoice::MusicXml:
        return ".musicxml";
    case ExportFormatChoice::CompressedMusicXml:
        return ".mxl";
    case ExportFormatChoice::FlStudio:
        return ".flp";
    case ExportFormatChoice::Pdf:
        return ".pdf";
    }
    return {};
}

juce::String ExportView::getFormatHint() const
{
    const juce::String encoderHint =
        io::findFfmpeg().existsAsFile() ? juce::String() : " " + TRANS ("For MP3 and M4A, the program ffmpeg has to be installed.");
    switch (choices.format)
    {
    case ExportFormatChoice::Wav:
        return TRANS ("Best quality, big file. Right for uploading to streaming services.") + encoderHint;
    case ExportFormatChoice::Mp3:
        return TRANS ("Small file that plays everywhere. Right for sending to friends.");
    case ExportFormatChoice::Flac:
        return TRANS ("Best quality, about half as big as WAV.") + encoderHint;
    case ExportFormatChoice::Ogg:
        return TRANS ("Small file, often used in games.") + encoderHint;
    case ExportFormatChoice::M4a:
        return TRANS ("Small file that sounds a bit better than MP3. Right for phones.");
    case ExportFormatChoice::Midi:
        return TRANS ("Only the notes, without sounds. Nearly every music program can open it.");
    case ExportFormatChoice::MusicXml:
        return TRANS ("Opens as sheet music in MuseScore, Sibelius, Finale and others.");
    case ExportFormatChoice::CompressedMusicXml:
        return TRANS ("The same as MusicXML, but packed into a smaller file.");
    case ExportFormatChoice::FlStudio:
        return TRANS ("Takes over notes, samples, volumes and the arrangement. Other instruments, effects and automation are left out.");
    case ExportFormatChoice::Pdf:
        return TRANS ("Sheet music for printing and playing from.");
    }
    return {};
}

void ExportView::updateOptions()
{
    const bool hasSection = isAudio() && !context.getLoop (PlayMode::Song).isEmpty() && !context.project.getClips().empty();
    range.setItemEnabled (static_cast<int> (ExportRange::Section), hasSection);
    if (getRange() == ExportRange::Section && !hasSection)
    {
        range.setSelectedId (static_cast<int> (ExportRange::Song), juce::dontSendNotification);
    }
    if (hasBits() || hasBitrate())
    {
        fillQualities();
    }

    options.setHint (format, getFormatHint());
    options.setShown (range, choices.format != ExportFormatChoice::FlStudio);
    options.setShown (parts, isSheetMusic());
    options.setShown (quality, hasBits() || hasBitrate());
    options.setShown (sampleRate, isAudio());
    options.setShown (fullVolume, isAudio() && !choices.splitsTracks);
    options.setShown (splitTracks, isAudio());
    options.setShown (concertPitch, isSheetMusic());
}

void ExportView::changed()
{
    status = {};
    showButton.setVisible (false);
    updateOptions();
    repaint();
    juce::NullCheckedInvocation::invoke (onChanged, choices);
}

void ExportView::setFormat (ExportFormatChoice newFormat)
{
    format.setSelectedId (static_cast<int> (newFormat), juce::sendNotificationSync);
}

void ExportView::setRange (ExportRange newRange) { range.setSelectedId (static_cast<int> (newRange), juce::sendNotificationSync); }

void ExportView::setParts (ExportParts newParts) { parts.setSelectedId (static_cast<int> (newParts), juce::sendNotificationSync); }

void ExportView::chooseTarget()
{
    const juce::Result created = folder.createDirectory();
    const juce::File start = created.wasOk() ? folder : folder.getParentDirectory();
    const bool splits = isAudio() && choices.splitsTracks;
    const juce::String name = getRange() == ExportRange::Pattern && choices.format != ExportFormatChoice::FlStudio
                                  ? songName + " - " + juce::File::createLegalFileName (context.getSelectedPattern().getName())
                                  : songName;
    chooser =
        splits ? std::make_unique<juce::FileChooser> (TRANS ("Choose a folder for the files"), start)
               : std::make_unique<juce::FileChooser> (TRANS ("Export"), start.getChildFile (name + getExtension()), "*" + getExtension());
    const int chooserFlags = splits ? juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories
                                    : juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                          juce::FileBrowserComponent::warnAboutOverwriting;
    chooser->launchAsync (chooserFlags,
                          [this, splits, name] (const juce::FileChooser& result)
                          {
                              const juce::File chosen = result.getResult();
                              if (chosen == juce::File())
                                  return;

                              folder = splits ? chosen : chosen.getParentDirectory();
                              startExport (splits ? chosen.getNonexistentChildFile (name, {}).getChildFile (name) : chosen);
                          });
}

void ExportView::startExport (const juce::File& target)
{
    if (isExporting())
        return;

    io::storeProcessorStates (context.project, context.engine);
    const juce::File file = target.hasFileExtension (getExtension()) ? target : juce::File (target.getFullPathName() + getExtension());
    if (isAudio())
    {
        exportAudio (file);
        return;
    }

    if (choices.format == ExportFormatChoice::Pdf)
    {
        startPdfExport (file);
        return;
    }

    exportNotes (file);
}

void ExportView::startPdfExport (const juce::File& target)
{
    status = TRANS ("Exporting...");
    statusIsError = false;
    options.setEnabled (false);
    exportButton.setEnabled (false);
    showButton.setVisible (false);
    repaint();

    const juce::Component::SafePointer<ExportView> self (this);
    juce::Timer::callAfterDelay (kPdfDelayMs,
                                 [self, target]
                                 {
                                     if (self != nullptr)
                                     {
                                         self->exportPdf (target);
                                     }
                                 });
}

SheetOptions ExportView::getSheetOptions() const
{
    SheetOptions settings;
    settings.isSong = getRange() != ExportRange::Pattern;
    settings.patternId = context.getSelectedPattern().getId();
    settings.title = settings.isSong ? songName : context.getSelectedPattern().getName();
    settings.isConcertPitch = choices.isConcertPitch;
    if (parts.getSelectedId() == static_cast<int> (ExportParts::SelectedChannel))
    {
        settings.channelId = context.getSelectedChannel().getId();
    }
    return settings;
}

void ExportView::exportPdf (const juce::File& target)
{
    showResult (exportSheetPdf (context.project, getSheetOptions(), target), {target});
}

void ExportView::exportNotes (const juce::File& target)
{
    const bool isSong = getRange() != ExportRange::Pattern;
    const juce::String patternId = context.getSelectedPattern().getId();
    juce::Result result = juce::Result::ok();
    if (choices.format == ExportFormatChoice::Midi)
    {
        result = io::exportMidiFile (context.project, {isSong, patternId}, target);
    }
    else if (choices.format == ExportFormatChoice::FlStudio)
    {
        result = io::exportFlp (context.project, target);
    }
    else
    {
        result = exportSheetMusicXml (context.project, getSheetOptions(), target);
    }
    showResult (result, {target});
}

void ExportView::exportAudio (const juce::File& target)
{
    io::ExportOptions settings;
    const bool known = io::formatFromExtension (getExtension(), settings.format);
    jassert (known);
    juce::ignoreUnused (known);
    settings.bitsPerSample = hasBits() ? quality.getSelectedId() : 24;
    settings.bitrateKbps = hasBitrate() ? choices.bitrate : 0;
    settings.normalize = choices.usesFullVolume && !choices.splitsTracks;
    settings.stems = choices.splitsTracks;
    settings.render.sampleRate = choices.sampleRate;
    settings.render.tailSeconds = kTailSeconds;
    if (getRange() == ExportRange::Pattern)
    {
        settings.render.mode = PlayMode::Pattern;
        settings.render.patternId = context.getSelectedPattern().getId();
    }
    if (getRange() == ExportRange::Section)
    {
        const juce::Range<juce::int64> section = context.getLoop (PlayMode::Song);
        settings.render.startTick = section.getStart();
        settings.render.endTick = section.getEnd();
        settings.render.tailSeconds = kSectionTailSeconds;
    }

    status = TRANS ("Exporting...");
    statusIsError = false;
    progress = 0.0;
    job = std::make_unique<ExportJob> (context.project, settings, target);
    job->onFinished = [this] { audioFinished(); };
    options.setEnabled (false);
    exportButton.setEnabled (false);
    showButton.setVisible (false);
    progressBar.setVisible (true);
    closeButton.setButtonText (TRANS ("Cancel"));
    startTimer (kProgressIntervalMs);
    resized();
    repaint();
}

void ExportView::timerCallback()
{
    progress = job != nullptr ? job->getProgress() : 0.0;
    progressBar.repaint();
}

void ExportView::audioFinished()
{
    stopTimer();
    const io::ExportResult& written = job->getWritten();
    showResult (job->getResult(), written.files);
    if (job->getResult().wasOk() && written.stats.clippedSamples > 0)
    {
        status << "\n" << TRANS ("The song is too loud in some places and may crackle. Turn down the master volume in the mixer.");
        repaint();
    }
}

void ExportView::showResult (const juce::Result& result, const std::vector<juce::File>& files)
{
    statusIsError = result.failed();
    const bool isDone = result.wasOk() && !files.empty();
    exportedFile = isDone ? files.front() : juce::File();
    status = result.failed()    ? translateError (result.getErrorMessage())
             : files.size() > 1 ? TRANS ("Done:") + " " + juce::String (files.size()) + " " + TRANS ("files")
                                : TRANS ("Done:") + " " + exportedFile.getFileName();
    options.setEnabled (true);
    exportButton.setEnabled (true);
    showButton.setVisible (isDone);
    progressBar.setVisible (false);
    closeButton.setButtonText (TRANS ("Close"));
    resized();
    repaint();
}

void ExportView::closeOrCancel()
{
    if (isExporting())
    {
        stopTimer();
        job = nullptr;
        showResult (juce::Result::ok(), {});
        status = TRANS ("The export was cancelled.");
        return;
    }

    juce::DialogWindow* window = findParentComponentOfClass<juce::DialogWindow>();
    if (window != nullptr)
    {
        window->exitModalState (0);
    }
}

void ExportView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin).withTrimmedBottom (kButtonHeight + 10).removeFromBottom (kStatusHeight);
    if (progressBar.isVisible())
    {
        area.removeFromBottom (kProgressHeight + 4);
    }
    g.setColour (findColour (statusIsError ? themeWarning : themeText));
    g.setFont (juce::FontOptions (14.0f));
    g.drawFittedText (status, area, juce::Justification::bottomLeft, 3, 0.9f);
}

void ExportView::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    juce::Rectangle<int> row = area.removeFromBottom (kButtonHeight);
    exportButton.setBounds (row.removeFromRight (getButtonWidth (exportButton)));
    row.removeFromRight (10);
    closeButton.setBounds (row.removeFromRight (getButtonWidth (closeButton)));
    showButton.setBounds (row.removeFromLeft (getButtonWidth (showButton)));
    area.removeFromBottom (10);
    progressBar.setBounds (area.withTrimmedTop (area.getHeight() - kProgressHeight));
    options.setBounds (area.withTrimmedBottom (kStatusHeight + 6));
}
} // namespace syntra
