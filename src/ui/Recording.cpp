#include "ui/Recording.h"

namespace syntra
{
namespace
{
    const juce::Identifier kSilencedChannels ("recordingSilenced");
    constexpr juce::uint32 kCountInGraceMs = 600;
    constexpr juce::uint32 kStartGraceMs = 600;
} // namespace

Recording::Recording (Project& p, EngineFacade& e) : project (p), engine (e), metronome (e) { restoreOthers(); }

Recording::~Recording()
{
    stopTimer();
    restoreOthers();
}

void Recording::setOptions (const RecordingOptions& newOptions)
{
    options = newOptions;
    applyOptions();
    if (active)
    {
        restoreOthers();
        silenceOthers();
    }
    updateMetronome();
}

void Recording::setArmed (bool shouldRecord)
{
    if (armed == shouldRecord)
        return;

    armed = shouldRecord;
    applyOptions();
    engine.setRecordArmed (armed);
    if (!armed && countingIn)
    {
        cancel();
    }
    update();
}

void Recording::applyOptions()
{
    if (!armed)
        return;

    project.setRecordQuantize (options.quantizeTicks);
    project.setRecordReplaceMode (options.replacesNotes);
}

void Recording::start()
{
    if (!armed)
    {
        engine.play();
        return;
    }

    active = true;
    starting = true;
    startDeadline = juce::Time::getMillisecondCounter() + kStartGraceMs;
    metronomeSuppressed = false;
    silenceOthers();
    if (options.countInBars <= 0)
    {
        engine.play();
        updateMetronome();
        return;
    }

    const int beats = options.countInBars * project.getTimeSigNumerator();
    const double beatMs = 60000.0 / project.getBpm() * 4.0 / project.getTimeSigDenominator();
    countingIn = true;
    countInDeadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (beats * beatMs) + kCountInGraceMs;
    metronome.startCountIn (beats);
    updateMetronome();
    startTimer (1);
}

void Recording::cancel()
{
    stopTimer();
    countingIn = false;
    starting = false;
    active = false;
    metronome.cancelCountIn();
    restoreOthers();
    updateMetronome();
}

void Recording::timerCallback()
{
    if (metronome.isCountInDone() || juce::Time::getMillisecondCounter() > countInDeadline)
    {
        finishCountIn();
    }
}

void Recording::finishCountIn()
{
    stopTimer();
    countingIn = false;
    startDeadline = juce::Time::getMillisecondCounter() + kStartGraceMs;
    engine.play();
    updateMetronome();
}

void Recording::toggleMetronome()
{
    metronomeOn = !metronome.isEnabled();
    metronomeSuppressed = !metronomeOn;
    updateMetronome();
}

void Recording::updateMetronome()
{
    const bool helpsRecording = active && options.metronome && !metronomeSuppressed;
    metronome.setEnabled (countingIn || metronomeOn || helpsRecording);
}

void Recording::update()
{
    const juce::int64 beatTicks = kPpq * 4 / project.getTimeSigDenominator();
    metronome.setMetre (beatTicks, project.getTimeSigNumerator());
    if (countingIn)
        return;

    const bool playing = engine.getTransportState().playing;
    if (playing || juce::Time::getMillisecondCounter() > startDeadline)
    {
        starting = false;
    }

    const bool shouldBeActive = armed && (playing || starting);
    if (shouldBeActive && (!active || silencedFor != project.getSelectedChannel().getId()))
    {
        restoreOthers();
        silenceOthers();
    }
    if (!shouldBeActive && active)
    {
        restoreOthers();
        metronomeSuppressed = false;
    }

    active = shouldBeActive;
    updateMetronome();
}

void Recording::silenceOthers()
{
    silencedFor = project.getSelectedChannel().getId();
    if (options.playsOtherChannels)
        return;

    juce::StringArray silenced;
    for (Channel& channel : project.getChannels())
    {
        if (channel.getId() == silencedFor || channel.isMuted())
            continue;

        channel.setMuted (true, nullptr);
        silenced.add (channel.getId());
    }
    project.getUiState().setProperty (kSilencedChannels, silenced.joinIntoString (" "), nullptr);
}

void Recording::restoreOthers()
{
    juce::ValueTree uiState = project.getUiState();
    const juce::StringArray silenced = juce::StringArray::fromTokens (uiState[kSilencedChannels].toString(), " ", "");
    uiState.removeProperty (kSilencedChannels, nullptr);
    for (const juce::String& id : silenced)
    {
        Channel channel = project.findChannel (id);
        if (channel.isValid())
        {
            channel.setMuted (false, nullptr);
        }
    }
}
} // namespace syntra
