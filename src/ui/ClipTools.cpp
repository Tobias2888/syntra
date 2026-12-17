#include "ui/ClipTools.h"

#include "ui/ClipActions.h"

namespace syntra
{
namespace
{
    juce::int64 getEnd (const Clip& clip) { return clip.getStart() + clip.getLength(); }

    Clip copyClip (Project& project, Clip source, juce::UndoManager* undo)
    {
        Clip copy = project.addClip (source.getKind(), source.getRefId(), source.getTrack(), source.getStart(), source.getLength(), undo);
        const juce::ValueTree properties = source.getTree();
        for (int i = 0; i < properties.getNumProperties(); ++i)
        {
            const juce::Identifier property = properties.getPropertyName (i);
            if (property != ids::id)
            {
                copy.getTree().setProperty (property, properties[property], undo);
            }
        }

        return copy;
    }

    juce::int64 getMaterialLength (UiContext& context, const Clip& clip)
    {
        const juce::File file (context.project.findAudioFile (clip.getRefId()).getPath());
        const double speed = clip.getStretchMode() == "none" ? 1.0 : clip.getSpeed();
        return secondsToTicks (getSoundSeconds (file) / speed, context.project.getBpm());
    }

    struct Crossfade
    {
        juce::int64 extension = 0;
        juce::int64 pull = 0;
        juce::int64 length = 0;
    };

    Crossfade planCrossfade (UiContext& context, const Clip& clip, const Clip& next)
    {
        const juce::int64 shorter = juce::jmin (clip.getLength(), next.getLength());
        Crossfade result;
        result.length = juce::jmin (getEnd (clip) - next.getStart(), shorter);
        if (result.length > 0)
            return result;

        const juce::int64 wanted = juce::jmin (context.getBeatTicks() / 2, shorter / 2);
        const juce::int64 unused = clip.getKind() == "audio" ? getMaterialLength (context, clip) - clip.getOffset() - clip.getLength() : wanted;
        result.extension = juce::jlimit (static_cast<juce::int64> (0), wanted, unused);
        result.pull = juce::jmin (wanted - result.extension, next.getOffset());
        result.length = result.extension + result.pull;
        return result;
    }
} // namespace

std::vector<Clip> sliceClips (UiContext& context, const std::vector<Clip>& clips, juce::int64 tick, juce::UndoManager* undo)
{
    std::vector<Clip> created;
    for (Clip clip : clips)
    {
        const juce::int64 first = tick - clip.getStart();
        if (first <= 0 || first >= clip.getLength())
            continue;

        Clip second = copyClip (context.project, clip, undo);
        second.setStart (tick, undo);
        second.setLength (clip.getLength() - first, undo);
        second.setOffset (clip.getOffset() + first, undo);
        second.setFadeIn (0, undo);
        second.setFadeOut (juce::jmin (clip.getFadeOut(), second.getLength()), undo);
        clip.setLength (first, undo);
        clip.setFadeOut (0, undo);
        clip.setFadeIn (juce::jmin (clip.getFadeIn(), first), undo);
        created.push_back (second);
    }

    return created;
}

juce::int64 getSlippedOffset (UiContext& context, const Clip& clip, juce::int64 offset)
{
    const juce::int64 earliest = 0;
    if (clip.getKind() == "audio")
        return juce::jlimit (earliest, juce::jmax (earliest, clip.getOffset(), getMaterialLength (context, clip) - clip.getLength()), offset);

    const Pattern pattern = isPatternClip (clip) ? context.project.findPattern (clip.getRefId()) : Pattern();
    if (!pattern.isValid())
        return juce::jmax (earliest, offset);

    const double repeat = static_cast<double> (pattern.getLengthTicks()) / clip.getSpeed();
    const double wrapped = static_cast<double> (offset) - std::floor (static_cast<double> (offset) / repeat) * repeat;
    return std::llround (wrapped);
}

Clip findCrossfadePartner (UiContext& context, const Clip& clip)
{
    if (clip.getKind() == "automation")
        return {};

    Clip best;
    for (const Clip& other : context.project.getClips())
    {
        const bool follows = other.getStart() > clip.getStart() && other.getStart() <= getEnd (clip) && getEnd (other) > getEnd (clip);
        if (other == clip || !follows || other.getKind() == "automation" || planCrossfade (context, clip, other).length <= 0)
            continue;

        const int distance = std::abs (other.getTrack() - clip.getTrack());
        if (!best.isValid() || distance < std::abs (best.getTrack() - clip.getTrack()))
        {
            best = other;
        }
    }

    return best;
}

void crossfadeClips (UiContext& context, Clip clip, Clip next, juce::UndoManager* undo)
{
    const Crossfade plan = planCrossfade (context, clip, next);
    if (plan.length <= 0)
        return;

    clip.setLength (clip.getLength() + plan.extension, undo);
    if (plan.pull > 0)
    {
        next.setStart (next.getStart() - plan.pull, undo);
        next.setOffset (next.getOffset() - plan.pull, undo);
        next.setLength (next.getLength() + plan.pull, undo);
    }
    clip.setFadeIn (juce::jmin (clip.getFadeIn(), clip.getLength() - plan.length), undo);
    clip.setFadeOut (plan.length, undo);
    next.setFadeOut (juce::jmin (next.getFadeOut(), next.getLength() - plan.length), undo);
    next.setFadeIn (plan.length, undo);
}
} // namespace syntra
