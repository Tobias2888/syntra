#include "ui/ClipJoin.h"

#include "io/Render.h"
#include "ui/ChannelActions.h"
#include "ui/ClipActions.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace syntra
{
namespace
{
    constexpr float kUnityFader = 0.8f;
    constexpr int kMostNames = 2;

    enum class JoinKind
    {
        None,
        Continue,
        Patterns,
        Sounds
    };

    struct JoinPlan
    {
        JoinKind kind = JoinKind::None;
        std::vector<std::vector<Clip>> chains;
    };

    juce::int64 getEnd (const Clip& clip) { return clip.getStart() + clip.getLength(); }

    bool isSameSpeed (const Clip& a, const Clip& b)
    {
        return std::abs (a.getSpeed() - b.getSpeed()) < 1.0e-9 && a.getStretchMode() == b.getStretchMode() &&
               juce::approximatelyEqual (a.getPitchSemis(), b.getPitchSemis());
    }

    bool isSameSound (const Clip& a, const Clip& b)
    {
        return a.getKind() == b.getKind() && a.getRefId() == b.getRefId() && isSameSpeed (a, b) && a.isMuted() == b.isMuted() &&
               a.getMixerInsert() == b.getMixerInsert() && juce::approximatelyEqual (a.getGainDb(), b.getGainDb());
    }

    bool continues (UiContext& context, const Clip& clip, const Clip& next)
    {
        const bool isTouching = clip.getTrack() == next.getTrack() && next.getStart() == getEnd (clip);
        if (!isTouching || !isSameSound (clip, next) || clip.getFadeOut() > 0 || next.getFadeIn() > 0)
            return false;

        const double gap = static_cast<double> (next.getOffset() - clip.getOffset() - clip.getLength());
        const Pattern pattern = isPatternClip (clip) ? context.project.findPattern (clip.getRefId()) : Pattern();
        if (!pattern.isValid())
            return std::abs (gap) <= 1.0;

        const double repeat = static_cast<double> (pattern.getLengthTicks()) / clip.getSpeed();
        return std::abs (std::remainder (gap, repeat)) <= 1.0;
    }

    std::vector<Clip> sortByStart (std::vector<Clip> clips)
    {
        std::stable_sort (clips.begin(), clips.end(), [] (const Clip& a, const Clip& b)
                          { return a.getStart() != b.getStart() ? a.getStart() < b.getStart() : a.getTrack() < b.getTrack(); });
        return clips;
    }

    std::vector<std::vector<Clip>> findChains (UiContext& context, const std::vector<Clip>& clips)
    {
        std::vector<std::vector<Clip>> chains;
        for (const Clip& clip : sortByStart (clips))
        {
            const std::vector<std::vector<Clip>>::iterator chain =
                std::find_if (chains.begin(), chains.end(),
                              [&context, &clip] (const std::vector<Clip>& candidate) { return continues (context, candidate.back(), clip); });
            if (chain != chains.end())
            {
                chain->push_back (clip);
            }
            else
            {
                chains.push_back ({clip});
            }
        }

        return chains;
    }

    JoinPlan planJoin (UiContext& context, const std::vector<Clip>& clips)
    {
        if (clips.size() < 2)
            return {};

        JoinPlan plan;
        plan.chains = findChains (context, clips);
        std::set<int> tracks;
        for (const Clip& clip : clips)
        {
            tracks.insert (clip.getTrack());
        }
        if (plan.chains.size() < clips.size() && plan.chains.size() == tracks.size())
        {
            plan.kind = JoinKind::Continue;
            return plan;
        }

        const Clip& first = clips.front();
        const bool isAlike = std::all_of (clips.begin(), clips.end(), [&first] (const Clip& clip)
                                          { return clip.getKind() == first.getKind() && clip.isMuted() == first.isMuted(); });
        if (isAlike && first.getKind() == "audio")
        {
            plan.kind = JoinKind::Sounds;
        }
        if (isAlike && isPatternClip (first))
        {
            plan.kind = JoinKind::Patterns;
        }
        return plan;
    }

    juce::Range<juce::int64> getRange (const std::vector<Clip>& clips)
    {
        juce::int64 end = 0;
        for (const Clip& clip : clips)
        {
            end = juce::jmax (end, getEnd (clip));
        }

        return {clips.front().getStart(), end};
    }

    juce::String getSourceName (const Project& project, const Clip& clip)
    {
        return isPatternClip (clip) ? project.findPattern (clip.getRefId()).getName() : project.findAudioFile (clip.getRefId()).getName();
    }

    juce::String createJoinedName (const Project& project, const std::vector<Clip>& clips)
    {
        juce::StringArray names;
        for (const Clip& clip : clips)
        {
            names.addIfNotAlreadyThere (getSourceName (project, clip));
        }
        if (names.size() == 1)
            return findFreeName (project, names[0]);

        const juce::String joined = names.joinIntoString (" + ", 0, kMostNames);
        return names.size() > kMostNames ? joined + " + ..." : joined;
    }

    void placeJoined (Project& project, const std::vector<Clip>& clips, const juce::String& source, juce::UndoManager* undo)
    {
        const juce::int64 length = getRange (clips).getLength();
        Clip joined = clips.front();
        joined.getTree().setProperty (ids::refId, source, undo);
        joined.setOffset (0, undo);
        joined.setLength (length, undo);
        for (size_t i = 1; i < clips.size(); ++i)
        {
            project.removeClip (clips[i].getId(), undo);
        }
    }

    Clip joinChain (Project& project, const std::vector<Clip>& chain, juce::UndoManager* undo)
    {
        Clip joined = chain.front();
        joined.setLength (getEnd (chain.back()) - joined.getStart(), undo);
        joined.setFadeOut (chain.back().getFadeOut(), undo);
        for (size_t i = 1; i < chain.size(); ++i)
        {
            project.removeClip (chain[i].getId(), undo);
        }

        return joined;
    }

    struct NoteTarget
    {
        const Clip& clip;
        juce::int64 patternLength = 1;
        juce::int64 start = 0;
        double speed = 1.0;
        double joinedSpeed = 1.0;
        int transpose = 0;
        float gain = 1.0f;
        bool keepsFadeIn = false;
        bool keepsFadeOut = false;
    };

    float getFadeLevel (const NoteTarget& target, double tick)
    {
        const double fadeIn = static_cast<double> (target.clip.getFadeIn());
        const double fadeOut = static_cast<double> (target.clip.getFadeOut());
        const double left = static_cast<double> (target.clip.getLength()) - tick;
        const double rise = target.keepsFadeIn || fadeIn <= 0.0 ? 1.0 : juce::jlimit (0.0, 1.0, tick / fadeIn);
        const double fall = target.keepsFadeOut || fadeOut <= 0.0 ? 1.0 : juce::jlimit (0.0, 1.0, left / fadeOut);
        return static_cast<float> (rise * fall);
    }

    void addNotes (NoteList list, const std::vector<Note>& notes, const NoteTarget& target, juce::UndoManager* undo)
    {
        const double offset = static_cast<double> (target.clip.getOffset()) * target.speed;
        const double length = static_cast<double> (target.clip.getLength()) * target.speed;
        const double repeat = static_cast<double> (target.patternLength);
        const double scale = target.joinedSpeed / target.speed;
        const double shift = static_cast<double> (target.clip.getStart() - target.start) * target.joinedSpeed;
        for (double round = std::floor (offset / repeat) * repeat; round < offset + length; round += repeat)
        {
            for (const Note& note : notes)
            {
                const double start = round + static_cast<double> (note.getStart()) - offset;
                const double end = juce::jmin (length, round + repeat - offset, start + static_cast<double> (note.getLength()));
                const bool isInside = static_cast<double> (note.getStart()) < repeat && start > -0.5 && end - start >= 0.5;
                if (!isInside)
                    continue;

                Note copy (note.getTree().createCopy());
                const juce::int64 newStart = std::llround (shift + start * scale);
                copy.setStart (newStart, nullptr);
                copy.setLength (std::llround (shift + end * scale) - newStart, nullptr);
                copy.setKey (note.getKey() + target.transpose, nullptr);
                copy.setVelocity (note.getVelocity() * target.gain * getFadeLevel (target, start / target.speed), nullptr);
                list.getTree().appendChild (copy.getTree(), undo);
            }
        }
    }

    NoteList getJoinedList (Pattern pattern, const NoteList& source, juce::UndoManager* undo)
    {
        NoteList list = pattern.getNoteList (source.getChannelId(), false, undo);
        if (list.isValid())
            return list;

        list = pattern.getNoteList (source.getChannelId(), true, undo);
        list.setKeySig (source.getKeySig(), undo);
        list.setClef (source.getClef(), undo);
        return list;
    }

    Clip joinPatterns (UiContext& context, const std::vector<Clip>& clips, juce::UndoManager* undo)
    {
        Project& project = context.project;
        const juce::Range<juce::int64> range = getRange (clips);
        Clip joined = clips.front();
        const bool sharesSpeed =
            std::all_of (clips.begin(), clips.end(), [&joined] (const Clip& clip) { return isSameSpeed (joined, clip); });
        const double speed = sharesSpeed ? joined.getSpeed() : 1.0;
        const juce::Colour colour = project.findPattern (joined.getRefId()).getColourValue();
        Pattern pattern = project.addPattern (createJoinedName (project, clips), undo);
        pattern.setColour (colour, undo);
        setListed (pattern, false, undo);
        pattern.setLengthTicks (std::llround (static_cast<double> (range.getLength()) * speed), undo);

        juce::int64 lastFade = 0;
        for (const Clip& clip : clips)
        {
            const Pattern source = project.findPattern (clip.getRefId());
            if (!source.isValid())
                continue;

            const juce::String mode = clip.getStretchMode();
            const bool isTransposed = !sharesSpeed && mode != "none" && mode != "resample";
            NoteTarget target{clip, juce::jmax (static_cast<juce::int64> (1), source.getLengthTicks()), range.getStart(), clip.getSpeed(), speed};
            target.transpose = isTransposed ? juce::roundToInt (clip.getPitchSemis()) : 0;
            target.gain = juce::Decibels::decibelsToGain (clip.getGainDb() - joined.getGainDb());
            target.keepsFadeIn = clip == joined;
            target.keepsFadeOut = getEnd (clip) == range.getEnd() && lastFade == 0;
            lastFade = target.keepsFadeOut ? clip.getFadeOut() : lastFade;
            for (const NoteList& list : source.getNoteLists())
            {
                if (!source.isHeard (list, false))
                    continue;

                addNotes (getJoinedList (pattern, list, undo), list.getNotes(), target, undo);
            }
        }

        placeJoined (project, clips, pattern.getId(), undo);
        joined.setFadeOut (lastFade, undo);
        if (!sharesSpeed)
        {
            joined.setSpeed (1.0, undo);
            joined.setPitchSemis (0.0f, undo);
            joined.setStretchMode ("none", undo);
        }
        return joined;
    }

    std::unique_ptr<Project> createSoundProject (const Project& project, const std::vector<Clip>& clips)
    {
        std::unique_ptr<Project> copy = std::make_unique<Project> (project.getStateCopy());
        std::set<juce::String> joined;
        for (const Clip& clip : clips)
        {
            joined.insert (clip.getId());
        }
        for (Clip& clip : copy->getClips())
        {
            const bool setsTempo = clip.getKind() == "automation" && copy->findAutomation (clip.getRefId()).getTarget() == "tempo";
            if (joined.count (clip.getId()) == 0 && !setsTempo)
            {
                copy->removeClip (clip.getId(), nullptr);
                continue;
            }
            clip.setMixerInsert (0, nullptr);
            clip.setMuted (setsTempo && clip.isMuted(), nullptr);
        }
        for (const Channel& channel : copy->getChannels())
        {
            copy->removeChannel (channel.getId(), nullptr);
        }
        for (Track& track : copy->getTracks())
        {
            track.setMuted (false, nullptr);
        }
        for (MixerInsert& insert : copy->getInserts())
        {
            for (int slot = 0; slot < MixerInsert::kNumSlots; ++slot)
            {
                insert.clearSlot (slot, nullptr);
            }
            insert.setVolume (kUnityFader, nullptr);
            insert.setPan (0.0f, nullptr);
            insert.setStereoSep (0.0f, nullptr);
            insert.setMuted (false, nullptr);
            insert.setSolo (false, nullptr);
            insert.setArmed (false, nullptr);
        }
        copy->setMasterVolume (kUnityFader, nullptr);
        return copy;
    }

    Clip joinSounds (UiContext& context, const std::vector<Clip>& clips, juce::UndoManager* undo)
    {
        const juce::Range<juce::int64> range = getRange (clips);
        const juce::String name = juce::File::createLegalFileName (createJoinedName (context.project, clips));
        const juce::File file = context.getRecordingFolder().getNonexistentChildFile (name, ".wav", false);
        io::RenderOptions options;
        options.startTick = range.getStart();
        options.endTick = range.getEnd();
        options.tailSeconds = 0.0;
        options.bitsPerSample = 32;
        juce::MouseCursor::showWaitCursor();
        const juce::Result result = io::renderToWavFile (*createSoundProject (context.project, clips), options, file);
        juce::MouseCursor::hideWaitCursor();
        if (result.failed())
            return {};

        placeJoined (context.project, clips, context.project.addAudioFile (file.getFullPathName(), undo).getId(), undo);
        Clip joined = clips.front();
        joined.setSpeed (1.0, undo);
        joined.setPitchSemis (0.0f, undo);
        joined.setStretchMode ("none", undo);
        joined.setGainDb (0.0f, undo);
        joined.setFadeIn (0, undo);
        joined.setFadeOut (0, undo);
        return joined;
    }
} // namespace

bool canJoinClips (UiContext& context, const std::vector<Clip>& clips) { return planJoin (context, clips).kind != JoinKind::None; }

Clip findJoinPartner (UiContext& context, const Clip& clip)
{
    Clip previous;
    for (const Clip& other : context.project.getClips())
    {
        if (other == clip || other.getTrack() != clip.getTrack() || !canJoinClips (context, {clip, other}))
            continue;
        if (other.getStart() == getEnd (clip))
            return other;
        if (getEnd (other) == clip.getStart())
        {
            previous = other;
        }
    }

    return previous;
}

std::vector<Clip> joinClips (UiContext& context, const std::vector<Clip>& clips, juce::UndoManager* undo)
{
    const JoinPlan plan = planJoin (context, clips);
    std::vector<Clip> result;
    if (plan.kind == JoinKind::Continue)
    {
        for (const std::vector<Clip>& chain : plan.chains)
        {
            result.push_back (joinChain (context.project, chain, undo));
        }
    }
    if (plan.kind == JoinKind::Patterns)
    {
        result.push_back (joinPatterns (context, sortByStart (clips), undo));
    }
    if (plan.kind == JoinKind::Sounds)
    {
        const Clip joined = joinSounds (context, sortByStart (clips), undo);
        result = joined.isValid() ? std::vector<Clip>{joined} : clips;
    }

    return result;
}
} // namespace syntra
