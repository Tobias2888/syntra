#include "ui/SoundReplacement.h"

#include "engine/ProcessorRegistry.h"
#include "instruments/Sampler.h"
#include "ui/ProcessorEdit.h"

#include <cmath>

namespace syntra
{
namespace
{
    Clip findClip (const Project& project, const juce::String& id)
    {
        for (const Clip& clip : project.getClips())
        {
            if (clip.getId() == id && clip.getKind() == "audio")
                return clip;
        }
        return {};
    }

    double getTicksPerSecond (const Project& project, const Clip& clip)
    {
        const double speed = clip.getStretchMode() == "none" ? 1.0 : clip.getSpeed();
        return project.getBpm() * kPpq / 60.0 / speed;
    }

    juce::String getSamplerState (UiContext& context, const Channel& channel)
    {
        juce::AudioProcessor* running = context.engine.getChannelProcessor (channel.getId());
        return running != nullptr ? encodeProcessorState (*running) : channel.getProcessorState();
    }

    juce::RangedAudioParameter* findParameter (Sampler& sampler, const juce::String& id)
    {
        for (juce::AudioProcessorParameter* parameter : sampler.getParameters())
        {
            juce::RangedAudioParameter* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
            if (ranged != nullptr && ranged->paramID == id)
                return ranged;
        }
        return nullptr;
    }

    void moveMarkers (Sampler& sampler, const SoundDocument& sound, int previousLength)
    {
        juce::RangedAudioParameter* start = findParameter (sampler, "start");
        juce::RangedAudioParameter* end = findParameter (sampler, "end");
        if (start == nullptr || end == nullptr || previousLength <= 0)
            return;

        const double from = sound.mapStart (static_cast<double> (start->getValue()) * previousLength) / sound.getLength();
        const double to = sound.mapEnd (static_cast<double> (end->getValue()) * previousLength) / sound.getLength();
        const bool isEmpty = to <= from;
        start->setValueNotifyingHost (isEmpty ? 0.0f : juce::jlimit (0.0f, 1.0f, static_cast<float> (from)));
        end->setValueNotifyingHost (isEmpty ? 1.0f : juce::jlimit (0.0f, 1.0f, static_cast<float> (to)));
    }

    juce::File createEditedFile (UiContext& context, const juce::File& original)
    {
        const juce::String suffix = " " + TRANS ("edited");
        const juce::String name = original.getFileNameWithoutExtension().upToLastOccurrenceOf (suffix, false, false);
        return context.getRecordingFolder().getNonexistentChildFile (name + suffix, ".wav");
    }

    bool moveClip (const Project& project, Clip clip, const SoundDocument& sound, bool isTarget, juce::UndoManager* undo)
    {
        const double ticksPerSample = getTicksPerSecond (project, clip) / sound.getSampleRate();
        const double start = sound.mapStart (static_cast<double> (clip.getOffset()) / ticksPerSample);
        const double end = sound.mapEnd (static_cast<double> (clip.getOffset() + clip.getLength()) / ticksPerSample);
        const bool isGone = end - start < 1.0;
        if (isGone && !isTarget)
            return false;

        const double length = isGone ? static_cast<double> (sound.getLength()) : end - start;
        clip.setOffset (isGone ? 0 : std::llround (start * ticksPerSample), undo);
        clip.setLength (std::llround (length * ticksPerSample), undo);
        clip.setFadeIn (juce::jmin (clip.getFadeIn(), clip.getLength()), undo);
        clip.setFadeOut (juce::jmin (clip.getFadeOut(), clip.getLength() - clip.getFadeIn()), undo);
        return true;
    }

    void replaceInClips (UiContext& context, const Clip& target, const SoundDocument& sound, const juce::File& file, bool includesOthers)
    {
        Project& project = context.project;
        juce::UndoManager* undo = context.beginEdit (TRANS ("Edit sound"));
        const juce::String previousId = target.getRefId();
        AudioFile added = project.addAudioFile (file.getFullPathName(), undo);
        added.setOriginalBpm (project.findAudioFile (previousId).getOriginalBpm(), undo);
        for (Clip& clip : project.getClips())
        {
            const bool isTarget = clip == target;
            const bool isShared = includesOthers && clip.getKind() == "audio" && clip.getRefId() == previousId;
            if (!isTarget && !isShared)
                continue;
            if (!moveClip (project, clip, sound, isTarget, undo))
            {
                project.removeClip (clip.getId(), undo);
                continue;
            }

            clip.getTree().setProperty (ids::refId, added.getId(), undo);
        }
    }

    void replaceInChannel (UiContext& context, Channel channel, const SoundDocument& sound, const juce::File& file)
    {
        const juce::String before = getSamplerState (context, channel);
        Sampler sampler;
        restoreProcessorState (sampler, before);
        SoundDocument previous;
        const int previousLength = previous.load (sampler.getFile()).wasOk() ? previous.getLength() : 0;
        sampler.loadFile (file);
        moveMarkers (sampler, sound, previousLength);
        const juce::String after = encodeProcessorState (sampler);
        juce::UndoManager* undo = context.beginEdit (TRANS ("Edit sound"));
        if (context.engine.getChannelProcessor (channel.getId()) == nullptr)
        {
            channel.setProcessorState (after, undo);
            return;
        }

        changeProcessorState (context, channel.getId(), before, after, undo);
    }
} // namespace

bool hasEditableSound (const Channel& channel) { return channel.getProcessorType() == makeBuiltinProcessorType (Sampler::kTypeId); }

juce::File findSoundFile (UiContext& context, const SoundTarget& target)
{
    if (target.kind == SoundTarget::Kind::File)
        return juce::File (target.id);
    if (target.kind == SoundTarget::Kind::Clip)
    {
        const juce::String path = context.project.findAudioFile (findClip (context.project, target.id).getRefId()).getPath();
        return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    }

    const Channel channel = context.project.findChannel (target.id);
    if (!channel.isValid() || !hasEditableSound (channel))
        return {};

    Sampler sampler;
    restoreProcessorState (sampler, getSamplerState (context, channel));
    return sampler.getFile();
}

int countOtherClips (const Project& project, const SoundTarget& target)
{
    const Clip clip = target.kind == SoundTarget::Kind::Clip ? findClip (project, target.id) : Clip();
    if (!clip.isValid())
        return 0;

    const std::vector<Clip> clips = project.getClips();
    const std::ptrdiff_t numShared = std::ranges::count_if (
        clips, [&clip] (const Clip& other) { return other.getKind() == "audio" && other.getRefId() == clip.getRefId(); });
    return static_cast<int> (numShared) - 1;
}

juce::Range<double> getClipSeconds (const Project& project, const Clip& clip)
{
    const double ticksPerSecond = getTicksPerSecond (project, clip);
    return juce::Range<double>::withStartAndLength (static_cast<double> (clip.getOffset()) / ticksPerSecond,
                                                    static_cast<double> (clip.getLength()) / ticksPerSecond);
}

juce::Result replaceSound (UiContext& context, const SoundTarget& target, const SoundDocument& sound, bool includesOtherClips)
{
    const Clip clip = target.kind == SoundTarget::Kind::Clip ? findClip (context.project, target.id) : Clip();
    const Channel channel = target.kind == SoundTarget::Kind::Channel ? context.project.findChannel (target.id) : Channel();
    if (!clip.isValid() && !channel.isValid())
        return juce::Result::fail ("This sound is no longer part of the song");

    const juce::File file = createEditedFile (context, findSoundFile (context, target));
    const juce::Result saved = sound.save (file);
    if (saved.failed())
        return saved;

    if (clip.isValid())
    {
        replaceInClips (context, clip, sound, file, includesOtherClips);
    }
    else
    {
        replaceInChannel (context, channel, sound, file);
    }
    return juce::Result::ok();
}
} // namespace syntra
