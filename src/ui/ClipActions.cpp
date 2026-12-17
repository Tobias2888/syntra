#include "ui/ClipActions.h"

#include "ui/ChannelActions.h"

#include "ui/TempoDetection.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <set>

namespace syntra
{
namespace
{
    constexpr double kSlowestGuess = 60.0;
    constexpr double kFastestGuess = 200.0;
    constexpr double kSameTempo = 0.05;
    constexpr double kLoopTolerance = 0.01;
    constexpr double kShortestSilence = 0.01;
    constexpr float kSilentLevel = 0.002f;
    constexpr double kKeptBefore = 0.002;
    constexpr double kKeptAfter = 0.02;
    constexpr int kSearchBlock = 8192;

    int findLoud (const juce::AudioBuffer<float>& audio, int numSamples, bool fromEnd)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const int sample = fromEnd ? numSamples - 1 - i : i;
            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            {
                if (std::abs (audio.getSample (channel, sample)) > kSilentLevel)
                    return sample;
            }
        }
        return -1;
    }

    juce::Range<double> findAudibleRange (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0)
            return {};

        juce::AudioBuffer<float> block (juce::jlimit (1, 2, static_cast<int> (reader->numChannels)), kSearchBlock);
        const juce::int64 length = reader->lengthInSamples;
        juce::int64 first = -1;
        for (juce::int64 start = 0; start < length && first < 0; start += kSearchBlock)
        {
            const int size = static_cast<int> (juce::jmin (static_cast<juce::int64> (kSearchBlock), length - start));
            reader->read (&block, 0, size, start, true, true);
            const int found = findLoud (block, size, false);
            first = found >= 0 ? start + found : -1;
        }
        if (first < 0)
            return {};

        juce::int64 last = first;
        for (juce::int64 end = length; end > first; end -= kSearchBlock)
        {
            const juce::int64 start = juce::jmax (first, end - kSearchBlock);
            const int size = static_cast<int> (end - start);
            reader->read (&block, 0, size, start, true, true);
            const int found = findLoud (block, size, true);
            if (found >= 0)
            {
                last = start + found + 1;
                break;
            }
        }
        const double rate = reader->sampleRate;
        return {juce::jmax (0.0, static_cast<double> (first) / rate - kKeptBefore),
                juce::jmin (static_cast<double> (length) / rate, static_cast<double> (last) / rate + kKeptAfter)};
    }
} // namespace

const std::vector<StretchMode>& getStretchModes (bool isPattern)
{
    static const std::vector<StretchMode> sounds{
        {"resample", NEEDS_TRANS ("Resample"), NEEDS_TRANS ("Like a tape: longer sounds lower, shorter sounds higher.")},
        {"stretch", NEEDS_TRANS ("Stretch"), NEEDS_TRANS ("Changes the length and keeps the pitch. Good for most sounds.")},
        {"transient", NEEDS_TRANS ("Stretch (drums)"), NEEDS_TRANS ("Keeps the pitch and the punch of drums and other short hits.")},
        {"speech", NEEDS_TRANS ("Stretch (voice)"), NEEDS_TRANS ("Keeps voices natural when their pitch changes.")}};
    static const std::vector<StretchMode> patterns = []
    {
        std::vector<StretchMode> modes = sounds;
        modes.push_back (
            {"notes", NEEDS_TRANS ("Notes only"), NEEDS_TRANS ("Only the notes get faster or slower. Every sound plays as usual.")});
        return modes;
    }();
    return isPattern ? patterns : sounds;
}

bool isPatternClip (const Clip& clip) { return clip.getKind() == "pattern"; }

juce::String getShownStretchMode (const Clip& clip)
{
    const juce::String mode = clip.getStretchMode();
    return mode == "none" ? juce::String ("resample") : mode;
}

namespace
{
    bool hasSharedSource (const Clip& clip) { return clip.getKind() == "pattern" || clip.getKind() == "automation"; }

    juce::String getNameInProject (const Project& project, const Clip& clip)
    {
        return clip.getKind() == "pattern" ? project.findPattern (clip.getRefId()).getName()
                                           : project.findAutomation (clip.getRefId()).getName();
    }

    juce::String createUniqueName (const Project& project, const juce::String& name)
    {
        std::set<juce::String> used;
        for (const Pattern& pattern : project.getPatterns())
        {
            used.insert (pattern.getName());
        }
        for (const Automation& automation : project.getAutomations())
        {
            used.insert (automation.getName());
        }

        const int hash = name.lastIndexOf (" #");
        const bool isNumbered = hash > 0 && name.substring (hash + 2).isNotEmpty() && name.substring (hash + 2).containsOnly ("0123456789");
        const juce::String base = isNumbered ? name.substring (0, hash) : name;
        int number = 2;
        while (used.count (base + " #" + juce::String (number)) > 0)
        {
            ++number;
        }
        return base + " #" + juce::String (number);
    }

    juce::String cloneSource (Project& project, const Clip& clip, juce::UndoManager* undo)
    {
        const juce::String name = createUniqueName (project, getNameInProject (project, clip));
        if (clip.getKind() == "pattern")
        {
            Pattern pattern = clonePattern (project, project.findPattern (clip.getRefId()), undo);
            pattern.setName (name, undo);
            return pattern.getId();
        }

        Automation source = project.findAutomation (clip.getRefId());
        Automation automation = project.addAutomation (source.getTarget(), name, undo);
        for (const juce::ValueTree& point : source.getTree())
        {
            automation.getTree().appendChild (point.createCopy(), undo);
        }
        return automation.getId();
    }
} // namespace

juce::String findFreeName (const Project& project, const juce::String& name) { return createUniqueName (project, name); }

bool canMakeUnique (UiContext& context, const std::vector<Clip>& clips)
{
    const std::vector<Clip> all = context.project.getClips();
    return std::any_of (clips.begin(), clips.end(),
                        [&all, &clips] (const Clip& clip)
                        {
                            return hasSharedSource (clip) &&
                                   std::any_of (all.begin(), all.end(),
                                                [&clip, &clips] (const Clip& other)
                                                {
                                                    return other.getKind() == clip.getKind() && other.getRefId() == clip.getRefId() &&
                                                           std::find (clips.begin(), clips.end(), other) == clips.end();
                                                });
                        });
}

void makeClipsUnique (UiContext& context, const std::vector<Clip>& clips)
{
    if (!canMakeUnique (context, clips))
        return;

    juce::UndoManager* undo = context.beginEdit (TRANS ("Make unique"));
    std::map<juce::String, std::vector<Clip>> groups;
    for (const Clip& clip : clips)
    {
        if (hasSharedSource (clip) && getNameInProject (context.project, clip).isNotEmpty())
        {
            groups[clip.getKind() + clip.getRefId()].push_back (clip);
        }
    }
    for (std::pair<const juce::String, std::vector<Clip>>& group : groups)
    {
        if (!canMakeUnique (context, group.second))
            continue;

        const juce::String source = cloneSource (context.project, group.second.front(), undo);
        for (Clip& clip : group.second)
        {
            clip.getTree().setProperty (ids::refId, source, undo);
        }
        if (group.second.front().getKind() == "pattern")
        {
            context.selectPattern (source);
        }
    }
}

void setClipStretchMode (Clip clip, const juce::String& mode, juce::UndoManager* undo)
{
    if (clip.getStretchMode() == "none" && !isPatternClip (clip))
    {
        clip.setSpeed (1.0, undo);
    }
    if (mode == "resample")
    {
        clip.setPitchSemis (0.0f, undo);
    }
    clip.setStretchMode (mode, undo);
}

void setClipPitch (Clip clip, float semitones, juce::UndoManager* undo)
{
    if (getShownStretchMode (clip) == "resample")
    {
        setClipStretchMode (clip, "stretch", undo);
    }
    clip.setPitchSemis (semitones, undo);
}

void setClipSpeed (Clip clip, double speed, juce::UndoManager* undo) { ClipSpeed().set (clip, speed, undo); }

ClipSpeed::Shape ClipSpeed::getShape (const Clip& clip)
{
    return {clip.getSpeed(), clip.getLength(), clip.getOffset(), clip.getFadeIn(), clip.getFadeOut()};
}

void ClipSpeed::set (Clip clip, double speed, juce::UndoManager* undo)
{
    if (clip.getKind() == "audio" && clip.getStretchMode() == "none")
    {
        setClipStretchMode (clip, "resample", undo);
    }
    if (getShape (clip) != last)
    {
        base = getShape (clip);
    }

    clip.setSpeed (speed, undo);
    const double factor = base.speed / clip.getSpeed();
    clip.setLength (juce::jmax (static_cast<juce::int64> (1), std::llround (static_cast<double> (base.length) * factor)), undo);
    clip.setOffset (std::llround (static_cast<double> (base.offset) * factor), undo);
    clip.setFadeIn (std::llround (static_cast<double> (base.fadeIn) * factor), undo);
    clip.setFadeOut (std::llround (static_cast<double> (base.fadeOut) * factor), undo);
    last = getShape (clip);
}

double getSoundSeconds (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    return reader != nullptr && reader->sampleRate > 0.0 ? static_cast<double> (reader->lengthInSamples) / reader->sampleRate : 0.0;
}

juce::int64 secondsToTicks (double seconds, double bpm) { return std::llround (seconds * bpm / 60.0 * kPpq); }

const SoundInfo& getSoundInfo (UiContext& context, const juce::File& file)
{
    const juce::String key = file.getFullPathName() + "|" + juce::String (file.getLastModificationTime().toMilliseconds());
    const std::map<juce::String, SoundInfo>::iterator known = context.sounds.find (key);
    if (known != context.sounds.end())
        return known->second;

    SoundInfo& info = context.sounds[key];
    info.seconds = getSoundSeconds (file);
    info.tempo = detectTempo (file);
    info.audible = findAudibleRange (file);
    return info;
}

juce::Range<double> getImportedRange (const SoundInfo& sound)
{
    const juce::Range<double> everything (0.0, sound.seconds);
    const double bars = sound.seconds * sound.tempo / 240.0;
    const bool isLoop = bars > 0.5 && std::abs (bars - std::round (bars)) < kLoopTolerance;
    const bool hasSilence = sound.audible.getLength() > 0.0 && sound.audible.getLength() < sound.seconds - kShortestSilence;
    return hasSilence && !isLoop ? sound.audible : everything;
}

double getMatchingSpeed (UiContext& context, const juce::File& file)
{
    const double target = context.project.getBpm();
    const double tempo = context.matchesTempo ? foldTempo (getSoundInfo (context, file).tempo, target) : 0.0;
    return tempo > 0.0 ? target / tempo : 1.0;
}

std::vector<TempoGuess> guessTempos (double seconds, double known)
{
    std::vector<TempoGuess> guesses;
    if (seconds <= 0.0)
        return guesses;

    if (known > 0.0)
    {
        guesses.push_back ({known, juce::roundToInt (seconds * known / 60.0)});
    }
    for (int beats = 1; beats <= 1024; beats *= 2)
    {
        const double bpm = beats * 60.0 / seconds;
        if (bpm >= kSlowestGuess && bpm <= kFastestGuess && std::abs (bpm - known) > kSameTempo)
        {
            guesses.push_back ({bpm, beats});
        }
    }
    return guesses;
}

void addTempoItems (juce::PopupMenu& menu, UiContext& context, const Clip& clip, double seconds)
{
    const AudioFile file = context.project.findAudioFile (clip.getRefId());
    for (const TempoGuess& guess : guessTempos (seconds, getSoundInfo (context, juce::File (file.getPath())).tempo))
    {
        const juce::String text = juce::String (guess.bpm, 1) + " BPM  (" + juce::String (guess.beats) + " " + TRANS ("beats") + ")";
        menu.addItem (text,
                      [&context, clip, guess]
                      {
                          juce::UndoManager* undo = context.beginEdit (TRANS ("Fit to tempo"));
                          setClipSpeed (clip, context.project.getBpm() / guess.bpm, undo);
                      });
    }
    if (menu.getNumItems() == 0)
    {
        menu.addItem (TRANS ("No tempo found"), false, false, nullptr);
    }
}
} // namespace syntra
