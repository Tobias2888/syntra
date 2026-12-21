#include "engine/Engine.h"
#include "instruments/Instruments.h"
#include "instruments/SampledInstrument.h"
#include "io/ProjectFile.h"
#include "io/TransposingInstruments.h"
#include "ui/BrowserPanel.h"
#include "ui/DemoProject.h"
#include "ui/PackAssets.h"
#include "ui/PackMaker.h"
#include "ui/SyntraLookAndFeel.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace syntra;

namespace
{
constexpr double kRate = 48000.0;

struct PackFixture
{
    PackFixture()
    {
        registerCoreBuiltins();
        registerInstrumentBuiltins();
        folder.createDirectory();
        library.setFolder (folder.getChildFile ("Packs"));
    }
    ~PackFixture()
    {
        library.setFolder (folder.getChildFile ("none"));
        folder.deleteRecursively();
    }

    juce::File writeTone (const juce::String& name, double frequency, double seconds = 1.0) const
    {
        juce::AudioBuffer<float> audio (1, static_cast<int> (seconds * kRate));
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            audio.setSample (0, i, static_cast<float> (0.5 * std::sin (juce::MathConstants<double>::twoPi * frequency * i / kRate)));
        }
        const juce::File file = folder.getChildFile (name + ".wav");
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const std::unique_ptr<juce::AudioFormatWriter> writer = juce::WavAudioFormat().createWriterFor (
            stream, juce::AudioFormatWriterOptions().withSampleRate (kRate).withNumChannels (1).withBitsPerSample (16));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        return file;
    }

    std::pair<juce::String, juce::String> createPack()
    {
        const juce::String id = library.create ("Test pack");
        library.addSounds (id, {writeTone ("Bell", 800.0)});
        const juce::String instrument = library.addInstrument (id, "Tones");
        CHECK (library.setKeySound (id, instrument, 0, writeTone ("Low", 300.0)));
        CHECK (library.setKeySound (id, instrument, 7, writeTone ("High", 500.0)));
        return {id, instrument};
    }

    KeySounds getSounds (const std::pair<juce::String, juce::String>& ids) const
    {
        const SoundPack* pack = library.find (ids.first);
        return pack->getKeySounds (*pack->findInstrument (ids.second));
    }

    juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-packs-" + juce::Uuid().toString());
    PackLibrary& library = PackLibrary::getInstance();
};

double measureFrequency (const juce::AudioBuffer<float>& audio)
{
    int crossings = 0;
    for (int i = 4801; i < 4800 + 24000; ++i)
    {
        crossings += audio.getSample (0, i - 1) < 0.0f && audio.getSample (0, i) >= 0.0f ? 1 : 0;
    }
    return crossings * 2.0;
}
} // namespace

TEST_CASE ("Keys play their own sound and other octaves move its pitch", "[packs][instruments]")
{
    PackFixture fixture;
    KeySounds sounds = fixture.getSounds (fixture.createPack());
    CHECK (measureFrequency (renderPackKey (sounds, 60, kRate)) == Catch::Approx (300.0).margin (4.0));
    CHECK (measureFrequency (renderPackKey (sounds, 48, kRate)) == Catch::Approx (150.0).margin (4.0));
    CHECK (measureFrequency (renderPackKey (sounds, 67, kRate)) == Catch::Approx (500.0).margin (4.0));
    CHECK (measureFrequency (renderPackKey (sounds, 55, kRate)) == Catch::Approx (250.0).margin (4.0));
    CHECK (measureFrequency (renderPackKey (sounds, 62, kRate)) == Catch::Approx (300.0 * std::exp2 (2.0 / 12.0)).margin (4.0));
    CHECK (sounds.findSource (60 + 6) == 7);
    CHECK_FALSE (KeySounds().findSource (60).has_value());
}

TEST_CASE ("Sounds can ring to their end after the note", "[packs][instruments]")
{
    PackFixture fixture;
    KeySounds sounds = fixture.getSounds (fixture.createPack());
    sounds.playsToEnd = GENERATE (true, false);
    SampledInstrument instrument;
    REQUIRE (restoreProcessorState (instrument, SampledInstrument::createState (sounds)));
    CHECK (instrument.getKeySounds() == sounds);
    instrument.prepareToPlay (kRate, 512);
    juce::AudioBuffer<float> block (2, 512);
    float late = 0.0f;
    float stopped = 0.0f;
    for (int i = 0; i < 70; ++i)
    {
        juce::MidiBuffer midi;
        if (i == 0)
        {
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        }
        if (i == 5)
        {
            midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        }
        if (i == 40)
        {
            midi.addEvent (juce::MidiMessage::allSoundOff (1), 0);
        }
        instrument.processBlock (block, midi);
        late = i == 35 ? block.getMagnitude (0, 512) : late;
        stopped = i == 60 ? block.getMagnitude (0, 512) : stopped;
    }
    CHECK ((late > 0.2f) == sounds.playsToEnd);
    CHECK (stopped < 0.001f);
}

TEST_CASE ("A pack survives export and import", "[packs]")
{
    PackFixture fixture;
    const std::pair<juce::String, juce::String> ids = fixture.createPack();
    const juce::File file = fixture.folder.getChildFile ("Test" + kPackExtension);
    REQUIRE (fixture.library.exportPack (ids.first, file).wasOk());
    fixture.library.remove (ids.first);
    CHECK (fixture.library.getPacks().empty());

    REQUIRE (fixture.library.importPack (file).wasOk());
    REQUIRE (fixture.library.getPacks().size() == 1);
    const SoundPack& pack = fixture.library.getPacks().front();
    CHECK (pack.name == "Test pack");
    CHECK (pack.sounds == juce::StringArray{"sounds/Bell.wav"});
    REQUIRE (getPackInstruments (pack).size() == 1);
    CHECK (measureFrequency (renderPackKey (*findPackInstrument (getPackInstruments (pack)[0].value), 60, kRate)) ==
           Catch::Approx (300.0).margin (4.0));
    REQUIRE (fixture.library.importPack (file).wasOk());
    CHECK (fixture.library.getPacks().size() == 1);
}

TEST_CASE ("Sounds with unusual file names stay in their pack", "[packs]")
{
    PackFixture fixture;
    const juce::String id = fixture.library.create ("Names");
    CHECK (fixture.library.addSounds (id, {fixture.writeTone ("a...b", 300.0), fixture.writeTone ("...", 300.0)}) == 2);
    fixture.library.setFolder (fixture.folder.getChildFile ("Packs"));
    CHECK (fixture.library.find (id)->sounds.size() == 2);
}

TEST_CASE ("Newer, damaged and dangerous packs are refused", "[packs]")
{
    PackFixture fixture;
    const juce::File file = fixture.folder.getChildFile ("Bad" + kPackExtension);
    const auto write = [&file] (const juce::String& description, const juce::String& entry)
    {
        juce::ZipFile::Builder archive;
        archive.addEntry (std::make_unique<juce::MemoryInputStream> (description.toRawUTF8(), description.getNumBytesAsUTF8(), true), 9,
                          kPackDescription, {});
        archive.addEntry (std::make_unique<juce::MemoryInputStream> ("data", 4, true), 9, entry, {});
        file.deleteFile();
        juce::FileOutputStream output (file);
        archive.writeToStream (output, nullptr);
    };
    const juce::String start = "<PACK formatVersion=\"1\" id=\"abc\" name=\"Bad\">";

    write ("<PACK formatVersion=\"7\" savedWith=\"3.0.0\" id=\"abc\" name=\"New\"/>", "sounds/a.wav");
    CHECK (fixture.library.importPack (file).getErrorMessage().contains ("3.0.0"));
    write (start + "<SOUND file=\"sounds/a.sh\"/></PACK>", "sounds/a.sh");
    CHECK (fixture.library.importPack (file).failed());
    write (start + "<SOUND file=\"sounds/a.wav\"/></PACK>", "sounds/b.wav");
    CHECK (fixture.library.importPack (file).failed());
    write (start.replace ("abc", "../abc") + "</PACK>", "sounds/a.wav");
    CHECK (fixture.library.importPack (file).failed());
    file.replaceWithText ("no archive");
    CHECK (fixture.library.importPack (file).failed());

    juce::String error;
    const std::optional<SoundPack> pack =
        SoundPack::fromXml (start + "<SOUND file=\"sounds/../../x.wav\"/><SOUND file=\"/etc/x.wav\"/></PACK>", error);
    REQUIRE (pack.has_value());
    CHECK (pack->sounds.isEmpty());
}

TEST_CASE ("Songs carry the sounds of pack instruments", "[packs][io]")
{
    PackFixture fixture;
    const std::pair<juce::String, juce::String> ids = fixture.createPack();
    const juce::File song = fixture.folder.getChildFile ("song.snt");
    {
        const std::unique_ptr<Project> project = createDemoProject();
        Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, kRate, 512});
        UiContext context (*project, engine);
        const std::optional<Asset> dragged =
            Asset::fromDescription (getPackInstruments (*fixture.library.find (ids.first))[0].toDescription());
        REQUIRE (dragged.has_value());
        const Channel channel = addAssetChannel (context, *dragged, nullptr);
        CHECK (channel.getName() == "Tones");
        REQUIRE (dynamic_cast<SampledInstrument*> (engine.getChannelProcessor (channel.getId())) != nullptr);
        REQUIRE (io::saveProject (*project, song, &engine).wasOk());
    }
    fixture.library.remove (ids.first);

    juce::String error;
    const std::unique_ptr<Project> loaded = io::loadProject (song, error);
    REQUIRE (loaded != nullptr);
    SampledInstrument instrument;
    REQUIRE (restoreProcessorState (instrument, loaded->getChannels().back().getProcessorState()));
    REQUIRE (instrument.getKeySounds().has_value());
    CHECK (measureFrequency (renderPackKey (*instrument.getKeySounds(), 60, kRate)) == Catch::Approx (300.0).margin (4.0));
}

TEST_CASE ("The pack maker shows and changes packs", "[packs][ui]")
{
    SyntraLookAndFeel lookAndFeel;
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    {
        PackFixture fixture;
        const std::unique_ptr<Project> project = createDemoProject();
        const std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
        UiContext context (*project, *engine);
        PackMaker maker (context);
        CHECK (maker.getPackId().isEmpty());
        const std::pair<juce::String, juce::String> ids = fixture.createPack();
        maker.showPack (ids.first);
        CHECK (maker.getInstrumentId() == ids.second);
        maker.setKeySound (3, fixture.folder.getChildFile ("Bell.wav"));
        CHECK (fixture.getSounds (ids).files[3].endsWith ("Bell.wav"));
        CHECK (maker.isInterestedInFileDrag ({fixture.folder.getChildFile ("Bell.wav").getFullPathName()}));
        CHECK_FALSE (maker.isInterestedInFileDrag ({"/tmp/text.txt"}));
        CHECK_FALSE (maker.createComponentSnapshot (maker.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isNull());
        fixture.library.remove (ids.first);
        maker.showPack (ids.first);
        CHECK (maker.getInstrumentId().isEmpty());
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

namespace
{
void checkInstrumentKeys (PackFixture& packs)
{
    const std::pair<juce::String, juce::String> ids = packs.createPack();
    const std::unique_ptr<Project> project = createEmptyProject();
    const std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    UiContext context{*project, *engine};
    PackMaker maker (context);
    maker.showPack (ids.first);
    juce::ComboBox* keys = nullptr;
    for (juce::Component* child : maker.getChildren())
    {
        keys = keys != nullptr ? keys : dynamic_cast<juce::ComboBox*> (child);
        CHECK ((!child->isVisible() || maker.getLocalBounds().contains (child->getBounds())));
    }
    REQUIRE (keys != nullptr);
    CHECK (keys->isVisible());
    CHECK (keys->getSelectedItemIndex() == 0);

    const juce::String value = "pack:" + ids.first + ":" + ids.second;
    for (int i = 0; i < keys->getNumItems(); ++i)
    {
        keys->setSelectedItemIndex (i, juce::sendNotificationSync);
        const io::InstrumentTransposition wanted = io::getInstrumentKeys()[static_cast<size_t> (i)];
        const std::optional<KeySounds> sounds = findPackInstrument (value);
        REQUIRE (sounds.has_value());
        Channel channel = project->addChannel ("Horn", makeBuiltinProcessorType (SampledInstrument::kTypeId), nullptr);
        channel.setProcessorState (SampledInstrument::createState (*sounds), nullptr);
        const io::InstrumentTransposition found = io::findTransposition (channel);
        CHECK (found.chromatic == wanted.chromatic);
        CHECK (found.diatonic == wanted.diatonic);
        CHECK (found.key == wanted.key);
        CHECK (std::abs (wanted.getWrittenFifthsShift()) <= 7);
    }

    keys->setSelectedItemIndex (5, juce::sendNotificationSync);
    const juce::File file = packs.folder.getChildFile ("keys" + kPackExtension);
    REQUIRE (packs.library.exportPack (ids.first, file).wasOk());
    packs.library.remove (ids.first);
    REQUIRE (packs.library.importPack (file).wasOk());
    CHECK (packs.library.find (ids.first)->findInstrument (ids.second)->transposition == -7);

    juce::String error;
    const juce::String instrument = "<INSTRUMENT id=\"abc\" name=\"A\" playsToEnd=\"1\"/>";
    const std::optional<SoundPack> old =
        SoundPack::fromXml ("<PACK formatVersion=\"1\" id=\"abc\" name=\"Old\">" + instrument + "</PACK>", error);
    REQUIRE (old.has_value());
    CHECK (old->instruments.front().transposition == 0);
    CHECK (old->instruments.front().playsToEnd);
}
} // namespace

TEST_CASE ("A pack instrument is written in its key", "[packs][notation]")
{
    SyntraLookAndFeel lookAndFeel;
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    {
        PackFixture packs;
        checkInstrumentKeys (packs);
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}
