#include "ui/DemoProject.h"

#include "engine/ProcessorRegistry.h"
#include "instruments/Sampler.h"
#include "instruments/Synth.h"

namespace syntra
{
namespace
{
    constexpr juce::int64 kStep = kPpq / 4;
    constexpr juce::int64 kBar = kPpq * 4;

    void addSteps (Pattern& pattern, const Channel& channel, const juce::String& bar, int repeats)
    {
        NoteList list = pattern.getNoteList (channel.getId(), true, nullptr);
        for (int i = 0; i < bar.length() * repeats; ++i)
        {
            const juce::juce_wchar step = bar[i % bar.length()];
            if (step != '-')
            {
                list.addNote (i * kStep, kStep, 60, step == 'x' ? 0.85f : 0.45f, nullptr);
            }
        }
    }

    void addChord (NoteList& list, juce::int64 start, juce::int64 length, std::initializer_list<int> keys)
    {
        for (const int key : keys)
        {
            list.addNote (start, length, key, 0.65f, nullptr);
        }
    }

    Pattern addPattern (Project& project, const juce::String& name, juce::uint32 colour)
    {
        Pattern pattern = project.addPattern (name, nullptr);
        pattern.setColour (juce::Colour (colour), nullptr);
        return pattern;
    }
} // namespace

std::unique_ptr<Project> createEmptyProject()
{
    std::unique_ptr<Project> project = Project::createDefault();
    project->getPatterns().front().setLengthTicks (kBar, nullptr);
    project->getUndoManager().clearUndoHistory();
    return project;
}

std::unique_ptr<Project> createDemoProject (const juce::File& drumKit)
{
    std::unique_ptr<Project> project = createEmptyProject();
    project->setName ("Demo", nullptr);
    project->setBpm (124.0, nullptr);

    const juce::StringArray names{"Kick", "Clap", "Hi-Hat", "Open Hat", "Bass", "Chords", "Lead", "Pad"};
    const juce::StringArray sounds{"Kick", "Clap", "Closed Hat", "Open Hat"};
    const juce::StringArray presets{"Round bass", "Electric keys", "Soft lead", "Warm pad"};
    std::vector<Channel> channels;
    for (int i = 0; i < names.size(); ++i)
    {
        const juce::File sound = drumKit.getChildFile (i < sounds.size() ? sounds[i] + ".wav" : juce::String());
        const bool sampled = i < sounds.size() && sound.existsAsFile();
        const juce::String type = sampled ? Sampler::kTypeId : Synth::kTypeId;
        Channel channel = project->addChannel (names[i], makeBuiltinProcessorType (type), nullptr);
        if (sampled)
        {
            channel.setProcessorState (Sampler::createState (sound), nullptr);
        }
        else
        {
            const int preset = Synth::getPresetNames().indexOf (presets[juce::jmax (0, i - sounds.size())]);
            channel.setProcessorState (Synth::createState (preset), nullptr);
        }
        channel.setMixerInsert (i + 1, nullptr);
        MixerInsert insert = project->getInsert (i + 1);
        insert.setName (names[i], nullptr);
        insert.setColour (channel.getColourValue(), nullptr);
        channels.push_back (channel);
    }

    Pattern drums = project->getPatterns().front();
    drums.setName ("Drums", nullptr);
    drums.setColour (juce::Colour (0xff5fa8d3), nullptr);
    addSteps (drums, channels[0], "x---x---x---x---", 1);
    addSteps (drums, channels[1], "----x-------x---", 1);
    addSteps (drums, channels[2], "x-o-x-o-x-o-x-oo", 1);
    addSteps (drums, channels[3], "--x---x---x---x-", 1);

    Pattern bass = addPattern (*project, "Bass", 0xffb388eb);
    NoteList bassNotes = bass.getNoteList (channels[4].getId(), true, nullptr);
    const std::array<int, 4> roots{45, 41, 48, 43};
    for (int bar = 0; bar < 4; ++bar)
    {
        const int root = roots[static_cast<size_t> (bar)];
        for (const int step : {0, 3, 6, 10, 14})
        {
            bassNotes.addNote (bar * kBar + step * kStep, kStep * 2, step == 10 ? root + 12 : root, 0.8f, nullptr);
        }
    }

    Pattern chords = addPattern (*project, "Chords", 0xff4ecdc4);
    NoteList chordNotes = chords.getNoteList (channels[5].getId(), true, nullptr);
    chords.getNoteList (channels[7].getId(), true, nullptr);
    addChord (chordNotes, 0, kBar, {57, 60, 64, 67});
    addChord (chordNotes, kBar, kBar, {53, 57, 60, 64});
    addChord (chordNotes, kBar * 2, kBar, {55, 60, 64, 67});
    addChord (chordNotes, kBar * 3, kBar, {55, 59, 62, 67});

    Pattern lead = addPattern (*project, "Lead", 0xffff6b9d);
    NoteList leadNotes = lead.getNoteList (channels[6].getId(), true, nullptr);
    const std::array<int, 16> melody{76, 72, 74, 76, 79, 76, 74, 72, 72, 74, 76, 79, 74, 71, 74, 67};
    for (int i = 0; i < 16; ++i)
    {
        const float velocity = i % 4 == 0 ? 0.9f : 0.5f + 0.1f * static_cast<float> (i % 3);
        leadNotes.addNote (i * kPpq, i % 4 == 3 ? kPpq : kStep * 3, melody[static_cast<size_t> (i)], velocity, nullptr);
    }

    for (int section = 0; section < 8; ++section)
    {
        const juce::int64 start = section * kBar * 4;
        if (section >= 1 && section != 5)
        {
            for (int bar = 0; bar < 4; ++bar)
            {
                project->addClip ("pattern", drums.getId(), 0, start + bar * kBar, kBar, nullptr);
            }
        }
        if (section >= 2)
        {
            project->addClip ("pattern", bass.getId(), 1, start, bass.getLengthTicks(), nullptr);
        }
        project->addClip ("pattern", chords.getId(), 2, start, chords.getLengthTicks(), nullptr);
        if (section == 3 || section == 4 || section >= 6)
        {
            project->addClip ("pattern", lead.getId(), 3, start, lead.getLengthTicks(), nullptr);
        }
    }

    Automation fade = project->addAutomation ("insert:8/volume", "Pad volume", nullptr);
    fade.addPoint (0, 0.1f, nullptr);
    fade.addPoint (kBar * 8, 0.8f, nullptr);
    fade.addPoint (kBar * 12, 0.35f, nullptr);
    fade.addPoint (kBar * 16, 0.9f, nullptr);
    project->addClip ("automation", fade.getId(), 4, 0, kBar * 16, nullptr);

    project->getUndoManager().clearUndoHistory();
    return project;
}
} // namespace syntra
