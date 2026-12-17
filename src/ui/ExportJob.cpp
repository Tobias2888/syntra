#include "ui/ExportJob.h"

#include "ui/Localisation.h"

namespace syntra
{
namespace
{
    constexpr int kTimerMs = 5;
    constexpr juce::uint32 kSliceMs = 20;
    constexpr double kRenderShare = 0.9;
    constexpr float kSilence = 1.0e-5f;
} // namespace

ExportJob::ExportJob (const Project& source, const io::ExportOptions& o, const juce::File& target)
    : Thread ("Export"), project (source.getStateCopy()), options (o), parts (io::planExport (project, options, target))
{
    startTimer (kTimerMs);
}

ExportJob::~ExportJob()
{
    stopTimer();
    waitForThreadToExit (-1);
    if (finished && result.wasOk())
        return;

    for (const juce::File& file : written.files)
    {
        file.deleteFile();
    }
}

double ExportJob::getProgress() const
{
    if (finished)
        return 1.0;

    const double rendered = render != nullptr ? render->getProgress() * kRenderShare : 0.0;
    const double part = writing ? kRenderShare : rendered;
    return (static_cast<double> (partIndex) + part) / static_cast<double> (juce::jmax (static_cast<size_t> (1), parts.size()));
}

void ExportJob::timerCallback()
{
    if (writing)
    {
        if (!isThreadRunning())
        {
            finishPart();
        }
        return;
    }
    if (render == nullptr)
    {
        startNextPart();
        return;
    }

    renderSlice();
}

void ExportJob::startNextPart()
{
    if (partIndex < parts.size())
    {
        render = std::make_unique<io::OfflineRender> (*io::createExportProject (project, parts[partIndex]), options.render);
        return;
    }

    finish (written.files.empty() ? juce::Result::fail (TRANS ("There is nothing to hear in this part of the song.")) : juce::Result::ok());
}

void ExportJob::renderSlice()
{
    const juce::uint32 start = juce::Time::getMillisecondCounter();
    while (!render->isFinished() && juce::Time::getMillisecondCounter() - start < kSliceMs)
    {
        render->advance();
        if (render->isWaiting())
            return;
    }
    if (!render->isFinished())
        return;

    const juce::Result rendered = render->getResult();
    audio = std::move (render->getAudio());
    render = nullptr;
    if (rendered.failed())
    {
        finish (rendered);
        return;
    }
    if (audio.getMagnitude (0, audio.getNumSamples()) < kSilence)
    {
        ++partIndex;
        return;
    }

    writing = startThread();
    if (!writing)
    {
        finish (juce::Result::fail (TRANS ("The file could not be written.")));
    }
}

void ExportJob::run() { writeResult = io::finishExport (audio, options, parts[partIndex], written); }

void ExportJob::finishPart()
{
    writing = false;
    audio.setSize (0, 0);
    ++partIndex;
    if (writeResult.failed())
    {
        finish (writeResult);
    }
}

void ExportJob::finish (const juce::Result& newResult)
{
    stopTimer();
    result = newResult;
    finished = true;
    juce::NullCheckedInvocation::invoke (onFinished);
}
} // namespace syntra
