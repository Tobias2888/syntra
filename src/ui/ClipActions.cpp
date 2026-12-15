#include "ui/ClipActions.h"

#include "ui/TempoDetection.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

namespace syntra
{
namespace
{
    constexpr double kSlowestGuess = 60.0;
    constexpr double kFastestGuess = 200.0;
    constexpr double kSameTempo = 0.05;
} // namespace

const std::array<StretchMode, 4>& getStretchModes()
{
    static const std::array<StretchMode, 4> modes{
        {{"resample", NEEDS_TRANS ("Resample"), NEEDS_TRANS ("Like a tape: longer sounds lower, shorter sounds higher.")},
         {"stretch", NEEDS_TRANS ("Stretch"), NEEDS_TRANS ("Changes the length and keeps the pitch. Good for most sounds.")},
         {"transient", NEEDS_TRANS ("Stretch (drums)"), NEEDS_TRANS ("Keeps the pitch and the punch of drums and other short hits.")},
         {"speech", NEEDS_TRANS ("Stretch (voice)"), NEEDS_TRANS ("Keeps voices natural when their pitch changes.")}}};
    return modes;
}

juce::String getShownStretchMode (const Clip& clip)
{
    const juce::String mode = clip.getStretchMode();
    return mode == "none" ? juce::String ("resample") : mode;
}

void setClipStretchMode (Clip clip, const juce::String& mode, juce::UndoManager* undo)
{
    if (clip.getStretchMode() == "none")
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

ClipSpeed::Shape ClipSpeed::getShape (const Clip& clip) { return {clip.getSpeed(), clip.getLength(), clip.getOffset()}; }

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

double getSoundTempo (UiContext& context, const juce::File& file)
{
    const juce::String path = file.getFullPathName();
    const std::map<juce::String, double>::const_iterator known = context.soundTempos.find (path);
    if (known != context.soundTempos.end())
        return known->second;

    return context.soundTempos[path] = detectTempo (file);
}

double getMatchingSpeed (UiContext& context, const juce::File& file)
{
    const double target = context.project.getBpm();
    const double tempo = context.matchesTempo ? foldTempo (getSoundTempo (context, file), target) : 0.0;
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
    for (const TempoGuess& guess : guessTempos (seconds, getSoundTempo (context, juce::File (file.getPath()))))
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
