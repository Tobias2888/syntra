#pragma once

#include "ui/UiContext.h"

namespace syntra
{
struct StretchMode
{
    const char* id;
    const char* name;
    const char* description;
};

struct TempoGuess
{
    double bpm;
    int beats;
};

class ClipSpeed
{
public:
    void set (Clip clip, double speed, juce::UndoManager* undo);

private:
    struct Shape
    {
        double speed = 0.0;
        juce::int64 length = 0;
        juce::int64 offset = 0;
        juce::int64 fadeIn = 0;
        juce::int64 fadeOut = 0;

        bool operator== (const Shape&) const = default;
    };

    static Shape getShape (const Clip& clip);

    Shape base;
    Shape last;
};

const std::vector<StretchMode>& getStretchModes (bool isPattern);
bool isPatternClip (const Clip& clip);
juce::String getShownStretchMode (const Clip& clip);
bool canMakeUnique (UiContext& context, const std::vector<Clip>& clips);
void makeClipsUnique (UiContext& context, const std::vector<Clip>& clips);
juce::String findFreeName (const Project& project, const juce::String& name);
void setClipStretchMode (Clip clip, const juce::String& mode, juce::UndoManager* undo);
void setClipPitch (Clip clip, float semitones, juce::UndoManager* undo);
void setClipSpeed (Clip clip, double speed, juce::UndoManager* undo);

double getSoundSeconds (const juce::File& file);
juce::int64 secondsToTicks (double seconds, double bpm);
std::vector<TempoGuess> guessTempos (double seconds, double known);
const SoundInfo& getSoundInfo (UiContext& context, const juce::File& file);
juce::Range<double> getImportedRange (const SoundInfo& sound);
double getMatchingSpeed (UiContext& context, const juce::File& file);
void addTempoItems (juce::PopupMenu& menu, UiContext& context, const Clip& clip, double seconds);
} // namespace syntra
