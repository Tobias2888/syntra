#include "engine/ProcessorRegistry.h"
#include "instruments/Instruments.h"
#include "instruments/SampledInstrument.h"
#include "instruments/Synth.h"
#include "io/Flp.h"
#include "io/MidiFile.h"
#include "io/MusicXml.h"
#include "ui/DemoProject.h"
#include "ui/ExportView.h"
#include "ui/InstrumentSounds.h"
#include "ui/Localisation.h"
#include "ui/MainComponent.h"
#include "ui/SongImport.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
struct ImportExportFixture
{
    ImportExportFixture()
    {
        registerCoreBuiltins();
        registerInstrumentBuiltins();
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        folder.createDirectory();
    }

    ~ImportExportFixture()
    {
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        folder.deleteRecursively();
    }

    juce::File getFile (const juce::String& name) const { return folder.getChildFile (name); }

    juce::File writeMidi() const
    {
        const double beat = 480.0;
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote (480);
        juce::MidiMessageSequence tempo;
        tempo.addEvent (juce::MidiMessage::tempoMetaEvent (600000));
        midi.addTrack (tempo);
        const std::array<std::tuple<const char*, int, int>, 4> tracks{
            {{"Melody", 1, 40}, {"Cello 2", 2, -1}, {"Beat", 10, -1}, {"Thing", 3, -1}}};
        for (const std::tuple<const char*, int, int>& track : tracks)
        {
            juce::MidiMessageSequence notes;
            notes.addEvent (juce::MidiMessage::textMetaEvent (3, std::get<0> (track)));
            if (std::get<2> (track) >= 0)
            {
                notes.addEvent (juce::MidiMessage::programChange (std::get<1> (track), std::get<2> (track)));
            }
            notes.addEvent (juce::MidiMessage::noteOn (std::get<1> (track), 60, 0.8f));
            notes.addEvent (juce::MidiMessage::noteOff (std::get<1> (track), 60), beat);
            midi.addTrack (notes);
        }

        const juce::File file = getFile ("tune.mid");
        juce::FileOutputStream stream (file);
        midi.writeTo (stream);
        return file;
    }

    SyntraLookAndFeel lookAndFeel;
    juce::File folder =
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-export-" + juce::Uuid().toString());
};

juce::String getSoundState (int bank, int program) { return SampledInstrument::createState (bank, program); }

void runTimers (juce::uint32 milliseconds)
{
    const juce::uint32 start = juce::Time::getMillisecondCounter();
    while (juce::Time::getMillisecondCounter() - start < milliseconds)
    {
        juce::Timer::callPendingTimersSynchronously();
        juce::Thread::sleep (1);
    }
}

bool waitForExport (const ExportView& view)
{
    const juce::uint32 start = juce::Time::getMillisecondCounter();
    while (view.isExporting() && juce::Time::getMillisecondCounter() - start < 60000)
    {
        runTimers (10);
    }
    return !view.isExporting();
}

double getSeconds (const juce::File& file)
{
    juce::AudioBuffer<float> audio;
    double sampleRate = 0.0;
    const juce::Result result = io::readAudioFile (file, audio, sampleRate);
    return result.wasOk() ? audio.getNumSamples() / sampleRate : -1.0;
}
} // namespace

TEST_CASE ("An imported MIDI file becomes a song with fitting instruments", "[ui][import]")
{
    const ImportExportFixture fixture;
    ImportResult result;
    const std::unique_ptr<Project> song = importSong (fixture.writeMidi(), result);
    REQUIRE (song != nullptr);
    CHECK (result.usesInstruments);
    CHECK (song->getBpm() == 100.0);
    CHECK (song->getPatterns().size() == 1);
    REQUIRE (song->getClips().size() == 1);
    CHECK (song->getClips().front().getRefId() == result.patternId);

    const std::vector<Channel> channels = song->getChannels();
    REQUIRE (channels.size() == 4);
    CHECK (channels[0].getProcessorState() == getSoundState (0, 40));
    CHECK (channels[1].getProcessorState() == getSoundState (0, 42));
    CHECK (channels[2].getProcessorState() == getSoundState (128, 0));
    CHECK (channels[3].getProcessorState() == getSoundState (0, 0));
}

TEST_CASE ("Importing into a song keeps its tempo and is undone in one step", "[ui][import]")
{
    const ImportExportFixture fixture;
    const std::unique_ptr<Project> song = createDemoProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (song->getState());
    MainComponent content (*song, *engine);
    const size_t numChannels = song->getChannels().size();
    const size_t numClips = song->getClips().size();
    int numQuestions = 0;
    content.fileActions.showMessage = [&numQuestions] (const juce::MessageBoxOptions&, std::function<void (int)>) { ++numQuestions; };

    content.importFile (fixture.writeMidi());
    CHECK (song->getBpm() == 124.0);
    CHECK (song->getChannels().size() == numChannels + 4);
    CHECK (song->getClips().size() == numClips);
    CHECK (song->getCurrentPattern().getName() == "tune");

    REQUIRE (song->getUndoManager().undo());
    CHECK (song->getChannels().size() == numChannels);

    numQuestions = 0;
    const juce::File broken = fixture.getFile ("broken.musicxml");
    broken.replaceWithText ("<html/>");
    content.importFile (broken);
    CHECK (numQuestions == 1);
    CHECK (song->getChannels().size() == numChannels);
}

TEST_CASE ("Sheet music survives export and import, also compressed", "[ui][import][export]")
{
    const ImportExportFixture fixture;
    const std::unique_ptr<Project> song = createDemoProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (song->getState());
    UiContext context (*song, *engine);
    for (const ExportFormatChoice format : {ExportFormatChoice::MusicXml, ExportFormatChoice::CompressedMusicXml, ExportFormatChoice::Midi})
    {
        ExportView view (context, {}, "Demo", fixture.folder);
        view.setFormat (format);
        const juce::File file = fixture.getFile ("notes" + view.getExtension());
        view.startExport (file);
        INFO (view.getStatus());
        REQUIRE (file.existsAsFile());

        ImportResult result;
        const std::unique_ptr<Project> imported = importSong (file, result);
        REQUIRE (imported != nullptr);
        CHECK (imported->getBpm() == 124.0);
        CHECK (imported->getChannels().size() == (format == ExportFormatChoice::Midi ? 7 : 4));
        CHECK (imported->getPatterns().front().getLengthTicks() == kPpq * 4 * 32);
    }
}

TEST_CASE ("FL Studio songs open with a notice and missing sounds are named", "[ui][import][flp]")
{
    const ImportExportFixture fixture;
    const std::unique_ptr<Project> song = createDemoProject();
    const juce::File file = fixture.getFile ("song.flp");
    REQUIRE (io::exportFlp (*song, file).wasOk());
    ImportResult result;
    const std::unique_ptr<Project> imported = importSong (file, result);
    REQUIRE (imported != nullptr);
    CHECK_FALSE (result.notices.isEmpty());
    CHECK (imported->getClips().size() > 10);
}

TEST_CASE ("Only known files can be imported", "[ui][import]")
{
    CHECK (findImportKind (juce::File ("/a/song.MID")) == ImportKind::Midi);
    CHECK (findImportKind (juce::File ("/a/song.mxl")) == ImportKind::SheetMusic);
    CHECK (findImportKind (juce::File ("/a/song.flp")) == ImportKind::FlStudio);
    CHECK (findImportKind (juce::File ("/a/song.wav")) == ImportKind::Sound);
    CHECK_FALSE (findImportKind (juce::File ("/a/song.txt")).has_value());
    CHECK_FALSE (isImportedSong (juce::File ("/a/song.wav")));
}

TEST_CASE ("The export window writes the song, a section, a pattern or every track", "[ui][export]")
{
    const ImportExportFixture fixture;
    const std::unique_ptr<Project> song = createDemoProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (song->getState());
    UiContext context (*song, *engine);
    context.setLoop (PlayMode::Song, {kPpq * 16, kPpq * 24});
    ExportView view (context, {}, "Demo", fixture.folder);

    view.setRange (ExportRange::Section);
    const juce::File section = fixture.getFile ("section.wav");
    view.startExport (section);
    CHECK (view.isExporting());
    REQUIRE (waitForExport (view));
    INFO (view.getStatus());
    CHECK (std::abs (getSeconds (section) - 8 * 60.0 / 124.0) < 0.01);

    view.setFormat (ExportFormatChoice::Flac);
    view.setRange (ExportRange::Pattern);
    const juce::File pattern = fixture.getFile ("pattern.flac");
    view.startExport (pattern);
    REQUIRE (waitForExport (view));
    CHECK (getSeconds (pattern) > 3.0);

    ExportChoices stems;
    stems.splitsTracks = true;
    ExportView split (context, stems, "Demo", fixture.folder);
    split.setRange (ExportRange::Section);
    split.startExport (fixture.getFile ("stems/Demo"));
    REQUIRE (waitForExport (split));
    CHECK (fixture.getFile ("stems").getNumberOfChildFiles (juce::File::findFiles, "*.wav") > 1);
}

TEST_CASE ("The export window writes sheet music for everyone or one instrument", "[ui][export][sheet]")
{
    const ImportExportFixture fixture;
    const std::unique_ptr<Project> song = createDemoProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (song->getState());
    UiContext context (*song, *engine);
    ExportView view (context, {}, "Demo", fixture.folder);
    view.setFormat (ExportFormatChoice::Pdf);
    view.startExport (fixture.getFile ("all"));
    runTimers (200);
    CHECK (fixture.getFile ("all.pdf").loadFileAsString().startsWith ("%PDF-"));

    view.setParts (ExportParts::SelectedChannel);
    view.startExport (fixture.getFile ("one"));
    runTimers (200);
    INFO (view.getStatus());
    REQUIRE (fixture.getFile ("one.pdf").existsAsFile());
    CHECK (fixture.getFile ("one.pdf").getSize() < fixture.getFile ("all.pdf").getSize());
}

TEST_CASE ("A cancelled export leaves no file behind", "[ui][export]")
{
    const ImportExportFixture fixture;
    const std::unique_ptr<Project> song = createDemoProject();
    const juce::File target = fixture.getFile ("song.wav");
    {
        ExportJob job (*song, {}, target);
        for (int i = 0; i < 500 && job.getProgress() <= 0.0; ++i)
        {
            runTimers (10);
        }
        CHECK (job.getProgress() > 0.0);
        CHECK_FALSE (job.isFinished());
    }
    CHECK_FALSE (target.exists());
}

TEST_CASE ("Export window pictures", "[.exportpictures]")
{
    const juce::String path = juce::SystemStats::getEnvironmentVariable ("SYNTRA_PICTURE_FOLDER", {});
    REQUIRE (path.isNotEmpty());
    const ImportExportFixture fixture;
    const std::unique_ptr<Project> song = createDemoProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (song->getState());
    UiContext context (*song, *engine);
    setLanguage (Language::German);
    for (int format = 1; format <= static_cast<int> (ExportFormatChoice::Pdf); ++format)
    {
        ExportView view (context, {}, "Demo", fixture.folder);
        view.setFormat (static_cast<ExportFormatChoice> (format));
        if (format == 1)
        {
            view.startExport (fixture.getFile ("song"));
            runTimers (300);
        }
        if (format == 6)
        {
            view.startExport (fixture.getFile ("song"));
        }
        const juce::Image image = view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        juce::MemoryOutputStream data;
        juce::PNGImageFormat().writeImageToStream (image, data);
        juce::File (path).getChildFile ("export" + juce::String (format) + ".png").replaceWithData (data.getData(), data.getDataSize());
    }
    setLanguage (Language::English);
}
