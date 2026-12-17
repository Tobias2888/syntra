#include "ui/SongImport.h"

#include "engine/ProcessorRegistry.h"
#include "instruments/SampledInstrument.h"
#include "instruments/SoundLibrary.h"
#include "instruments/Synth.h"
#include "io/Flp.h"
#include "io/MidiFile.h"
#include "io/MusicXml.h"
#include "ui/Assets.h"
#include "ui/DemoProject.h"
#include "ui/InstrumentSounds.h"

namespace syntra
{
namespace
{
    constexpr int kMaxMissingFiles = 5;

    juce::String translateError (const juce::String& message)
    {
        return message.startsWith ("The MIDI file contains no notes") || message.startsWith ("The score has no notes")
                   ? TRANS ("The file contains no notes.")
                   : message;
    }

    struct Alias
    {
        const char* word;
        InstrumentSound sound;
    };

    const std::vector<Alias> kAliases{{"drum", {SoundLibrary::kDrumBank, 0}},
                                      {"drumset", {SoundLibrary::kDrumBank, 0}},
                                      {"percussion", {SoundLibrary::kDrumBank, 0}},
                                      {"schlagzeug", {SoundLibrary::kDrumBank, 0}},
                                      {"string", {0, 48}},
                                      {"streicher", {0, 48}},
                                      {"contrabass", {0, 43}},
                                      {"kontrabass", {0, 43}},
                                      {"horn", {0, 60}},
                                      {"sax", {0, 65}},
                                      {"saxophone", {0, 65}},
                                      {"saxophon", {0, 65}},
                                      {"brass", {0, 61}},
                                      {"choir", {0, 52}},
                                      {"chor", {0, 52}},
                                      {"voice", {0, 52}},
                                      {"vocal", {0, 52}},
                                      {"gesang", {0, 52}}};

    bool containsName (const juce::String& text, const juce::String& name)
    {
        for (const char* ending : {"", "s", "n"})
        {
            if (text.containsWholeWordIgnoreCase (name + ending))
                return true;
        }
        return false;
    }

    std::optional<InstrumentSound> findSoundByName (const juce::String& name)
    {
        const std::vector<SoundLibrary::Entry>& entries = SoundLibrary::getEntries();
        const SoundLibrary::Entry* best = nullptr;
        int bestLength = 0;
        for (const SoundLibrary::Entry& entry : entries)
        {
            for (const juce::String& known : {juce::String (entry.name), juce::translate (entry.name)})
            {
                if (known.length() > bestLength && containsName (name, known))
                {
                    best = &entry;
                    bestLength = known.length();
                }
            }
        }
        if (best != nullptr)
            return InstrumentSound{best->bank, best->program};

        for (const Alias& alias : kAliases)
        {
            if (containsName (name, alias.word))
                return alias.sound;
        }
        for (const SoundLibrary::Entry& entry : entries)
        {
            if (containsName (name, entry.group) || containsName (name, juce::translate (entry.group)))
                return InstrumentSound{entry.bank, entry.program};
        }
        return std::nullopt;
    }

    InstrumentSound findSound (const juce::String& name, int instrument)
    {
        if (instrument >= io::kFirstDrumKit)
        {
            const int kit = instrument - io::kFirstDrumKit;
            return {SoundLibrary::kDrumBank, SoundLibrary::findEntry (SoundLibrary::kDrumBank, kit) >= 0 ? kit : 0};
        }
        if (instrument >= 0 && SoundLibrary::findEntry (0, instrument) >= 0)
            return {0, instrument};

        return findSoundByName (name).value_or (InstrumentSound{});
    }

    void setSound (Channel channel, const InstrumentSound& sound, juce::UndoManager* undo)
    {
        channel.setProcessorState (SampledInstrument::createState (sound.bank, sound.program), undo);
        channel.setProcessorType (makeBuiltinProcessorType (SampledInstrument::kTypeId), undo);
    }

    bool hasContent (const Project& project)
    {
        if (!project.getClips().empty())
            return true;

        for (const Pattern& pattern : project.getPatterns())
        {
            for (const NoteList& list : pattern.getNoteLists())
            {
                if (!list.getNotes().empty())
                    return true;
            }
        }
        return false;
    }

    std::unique_ptr<Project> importFlStudioSong (const juce::File& file, ImportResult& result)
    {
        juce::String error;
        io::FlpImportResult imported;
        std::unique_ptr<Project> project = io::importFlp (file, error, &imported);
        if (project == nullptr)
        {
            result.result = juce::Result::fail (error);
            return nullptr;
        }

        const juce::String replacedType = makeBuiltinProcessorType (Synth::kTypeId);
        for (const Channel& channel : project->getChannels())
        {
            const std::optional<InstrumentSound> sound = findSoundByName (channel.getName());
            if (channel.getProcessorType() == replacedType && sound.has_value())
            {
                setSound (channel, *sound, nullptr);
                result.usesInstruments = true;
            }
        }

        result.notices.add (TRANS ("Notes, sounds and the arrangement were taken over. Effects, automation and the settings of plugins "
                                   "cannot be read, so some channels sound different."));
        if (!imported.missingFiles.isEmpty())
        {
            juce::StringArray names;
            for (const juce::String& path : imported.missingFiles)
            {
                names.add (path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
            }
            const int hidden = names.size() - kMaxMissingFiles;
            names.removeRange (kMaxMissingFiles, names.size());
            result.notices.add (TRANS ("These sounds were not found. Put them into the folder of the file and import it again:") + "\n" +
                                names.joinIntoString ("\n") + (hidden > 0 ? "\n+ " + juce::String (hidden) : juce::String()));
        }
        return project;
    }
} // namespace

std::optional<ImportKind> findImportKind (const juce::File& file)
{
    static const juce::String soundExtensions = getSoundWildcard().removeCharacters ("*");
    if (file.hasFileExtension ("mid;midi"))
        return ImportKind::Midi;
    if (file.hasFileExtension ("musicxml;mxl;xml"))
        return ImportKind::SheetMusic;
    if (file.hasFileExtension ("flp"))
        return ImportKind::FlStudio;
    if (file.hasFileExtension (soundExtensions))
        return ImportKind::Sound;

    return std::nullopt;
}

bool isImportedSong (const juce::File& file)
{
    const std::optional<ImportKind> kind = findImportKind (file);
    return kind.has_value() && kind != ImportKind::Sound;
}

juce::String getSongWildcard() { return "*.mid;*.midi;*.musicxml;*.mxl;*.xml;*.flp"; }

juce::String getImportWildcard() { return getSongWildcard() + ";" + getSoundWildcard(); }

ImportResult importNotes (Project& project, const juce::File& file, juce::UndoManager* undo)
{
    const bool wasEmpty = !hasContent (project);
    const juce::String processorType = makeBuiltinProcessorType (SampledInstrument::kTypeId);
    juce::StringArray channelIds;
    std::vector<int> instruments;
    ImportResult result;
    if (findImportKind (file) == ImportKind::Midi)
    {
        io::MidiImportResult imported;
        result.result = io::importMidiFile (project, file, {processorType, wasEmpty}, undo, &imported);
        result.patternId = imported.patternId;
        channelIds = imported.channelIds;
        instruments = imported.instruments;
    }
    else
    {
        io::MusicXmlImportResult imported;
        result.result = io::importMusicXml (project, file, {processorType, wasEmpty}, undo, &imported);
        result.patternId = imported.patternId;
        channelIds = imported.channelIds;
        instruments = imported.instruments;
        if (!imported.warnings.isEmpty())
        {
            result.notices.add (TRANS ("Grace notes were left out."));
        }
    }
    if (result.result.failed())
    {
        result.result = juce::Result::fail (translateError (result.result.getErrorMessage()));
        return result;
    }

    for (int i = 0; i < channelIds.size(); ++i)
    {
        const Channel channel = project.findChannel (channelIds[i]);
        setSound (channel, findSound (channel.getName(), instruments[static_cast<size_t> (i)]), undo);
    }
    result.usesInstruments = true;
    if (wasEmpty)
    {
        project.addClip ("pattern", result.patternId, 0, 0, project.findPattern (result.patternId).getLengthTicks(), undo);
    }
    return result;
}

std::unique_ptr<Project> importSong (const juce::File& file, ImportResult& result)
{
    if (findImportKind (file) == ImportKind::FlStudio)
        return importFlStudioSong (file, result);

    std::unique_ptr<Project> project = createEmptyProject();
    const juce::String emptyPatternId = project->getCurrentPattern().getId();
    result = importNotes (*project, file, nullptr);
    if (result.result.failed())
        return nullptr;

    project->removePattern (emptyPatternId, nullptr);
    project->setName (project->findPattern (result.patternId).getName(), nullptr);
    return project;
}
} // namespace syntra
