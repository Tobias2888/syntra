#include "engine/Renderer.h"

#include "model/Model.h"

namespace syntra
{
namespace
{
    constexpr juce::int64 kLongestHitTicks = kPpq / 4;
}

Renderer::Renderer() = default;

Renderer::~Renderer()
{
    // Only valid once the audio callback has been removed.
    delete pending.exchange (nullptr);
    delete current;
    delete pendingPreview.exchange (nullptr);
    delete preview;
    collectGarbage();
}

void Renderer::publish (std::unique_ptr<RenderSnapshot> snapshot)
{
    auto* old = pending.exchange (nullptr, std::memory_order_acq_rel);
    snapshot->resumesNotes = snapshot->resumesNotes || (old != nullptr && old->resumesNotes);
    pending.store (snapshot.release(), std::memory_order_release);
    delete old; // never seen by the audio thread
}

void Renderer::collectGarbage()
{
    RenderSnapshot* s = nullptr;
    while (retired.pop (s))
        delete s;
    PreviewBuffer* p = nullptr;
    while (retiredPreviews.pop (p))
        delete p;
}

void Renderer::publishPreview (std::unique_ptr<PreviewBuffer> buffer)
{
    previewPlaying = buffer != nullptr;
    delete pendingPreview.exchange (buffer.release(), std::memory_order_acq_rel);
}

void Renderer::retirePreview() noexcept
{
    if (preview != nullptr && retiredPreviews.push (preview))
        preview = nullptr;
    // if the queue is full the old preview simply stays allocated until the next swap
    previewPos = 0;
}

void Renderer::mixPreview (float* const* output, int numOutputChannels, int numSamples) noexcept
{
    if (auto* next = pendingPreview.exchange (nullptr, std::memory_order_acq_rel))
    {
        retirePreview();
        if (preview == nullptr)
            preview = next;
        else
            retiredPreviews.push (next); // could not retire the old one; drop the new one
        previewPos = 0;
    }

    if (preview == nullptr)
        return;

    const int remaining = preview->audio.getNumSamples() - previewPos;
    const int n = juce::jmin (remaining, numSamples);
    if (n > 0 && preview->sampleRate == deviceSampleRate.load())
    {
        for (int ch = 0; ch < juce::jmin (2, numOutputChannels); ++ch)
            if (output[ch] != nullptr)
                juce::FloatVectorOperations::add (
                    output[ch], preview->audio.getReadPointer (juce::jmin (ch, preview->audio.getNumChannels() - 1), previewPos), n);
        previewPos += n;
    }
    if (n <= 0 || previewPos >= preview->audio.getNumSamples())
    {
        retirePreview();
        previewPlaying = false;
    }
}

bool Renderer::pushCommand (const EngineCommand& c) noexcept { return commands.push (c); }

void Renderer::setDeviceConfig (double sampleRate, int maxBlockSize) noexcept
{
    deviceSampleRate.store (sampleRate);
    deviceMaxBlock.store (maxBlockSize);
}

TransportState Renderer::getTransportState() const noexcept
{
    TransportState s;
    s.playing = playing.load();
    s.tick = tick.load();
    s.bpm = bpm.load();
    s.mode = mode.load() == 0 ? PlayMode::Pattern : PlayMode::Song;
    s.loopStart = loopStart.load();
    s.loopEnd = loopEnd.load();
    s.recordingEnd = recordingEnd.load();
    return s;
}

Renderer::Run Renderer::getRun() const noexcept
{
    const juce::uint64 packed = run.load();
    if (packed == kNoRun)
        return {};

    return {(juce::int64) (packed >> 32), (juce::int64) (packed & 0xffffffff)};
}

void Renderer::storeRun() noexcept
{
    runEnd = playPos;
    run.store (((juce::uint64) runStart << 32) | ((juce::uint64) playPos & 0xffffffff));
}

void Renderer::forgetRun() noexcept
{
    runEnd = -1.0;
    run.store (kNoRun);
}

bool Renderer::isReplaced (const RenderSnapshot& snapshot, juce::int64 channelHash) const noexcept
{
    return snapshot.replacesWhileRecording && snapshot.liveChannelHash == channelHash && mode.load() == 0 && recordArmed.load() &&
           playing.load();
}

MeterReading Renderer::readMeter (int insert) const noexcept
{
    if (!juce::isPositiveAndBelow (insert, kMaxInserts))
        return {};
    auto& m = meters[(size_t) insert];
    MeterReading r;
    r.peakL = m.peakL.exchange (0.0f);
    r.peakR = m.peakR.exchange (0.0f);
    r.rmsL = m.rmsL.load();
    r.rmsR = m.rmsR.load();
    return r;
}

// ---- notes ---------------------------------------------------------------------------------------
void Renderer::sendAllNotesOff() noexcept
{
    numActiveNotes = 0;
    if (current == nullptr)
        return;
    for (auto& ch : current->channels)
    {
        for (juce::uint8 midiChannel0 = 0; midiChannel0 < 16; ++midiChannel0) // member channels carry expressive notes
        {
            const juce::uint8 allNotesOff[] = {(juce::uint8) (0xb0 | midiChannel0), 123, 0};
            const juce::uint8 allSoundOff[] = {(juce::uint8) (0xb0 | midiChannel0), 120, 0};
            ch.midi.addEvent (allNotesOff, 3, 0);
            ch.midi.addEvent (allSoundOff, 3, 0);
        }
    }
}

void Renderer::releaseActiveNotes (RenderSnapshot& target) noexcept
{
    for (int i = 0; i < numActiveNotes; ++i)
    {
        for (auto& ch : target.channels)
        {
            if (ch.idHash == activeNotes[(size_t) i].channelHash)
            {
                const juce::uint8 off[] = {(juce::uint8) (0x80 | activeNotes[(size_t) i].midiChannel0), activeNotes[(size_t) i].key, 0};
                ch.midi.addEvent (off, 3, 0);
                break;
            }
        }
    }
    numActiveNotes = 0;
}

void Renderer::handleCommand (const EngineCommand& c) noexcept
{
    switch (c.type)
    {
    case EngineCommand::Type::NoteOn:
    case EngineCommand::Type::NoteOff:
    {
        if (current == nullptr)
            return;
        for (auto& ch : current->channels)
        {
            if (ch.idHash != c.channelHash)
                continue;
            if (c.type == EngineCommand::Type::NoteOff && isSequenceNoteDown (ch.idHash, c.key, 0))
                break;
            const auto status = (juce::uint8) (c.type == EngineCommand::Type::NoteOn ? 0x90 : 0x80);
            const auto vel =
                (juce::uint8) juce::jlimit (c.type == EngineCommand::Type::NoteOn ? 1 : 0, 127, juce::roundToInt (c.velocity * 127.0f));
            const juce::uint8 data[] = {status, (juce::uint8) juce::jlimit (0, 127, c.key), vel};
            ch.midi.addEvent (data, 3, 0);
        }
        break;
    }
    case EngineCommand::Type::AllNotesOff:
        sendAllNotesOff();
        break;
    case EngineCommand::Type::Play:
        if (playing.load())
        {
            playId.store (c.a);
            break;
        }
        forgetRun();
        heard.reset();
        heardTick.store ((juce::int64) playPos);
        recordingEnd.store (-1);
        playing.store (true);
        playId.store (c.a);
        resumeNotes();
        break;
    case EngineCommand::Type::Stop:
        playing.store (false);
        forgetRun();
        nextPieceTick = -1.0;
        sendAllNotesOff();
        playPos = loopEnd.load() > loopStart.load() ? (double) loopStart.load() : 0.0;
        tick.store ((juce::int64) playPos);
        break;
    case EngineCommand::Type::SetPosition:
        samplePosition = 0;
        if (current != nullptr)
            releaseActiveNotes (*current);
        playPos = (double) juce::jmax ((juce::int64) 0, c.a);
        tick.store ((juce::int64) playPos);
        heardTick.store ((juce::int64) playPos);
        heard.reset();
        if (playing.load())
        {
            resumeNotes();
        }
        break;
    case EngineCommand::Type::SetLoop:
        loopStart.store (c.a);
        loopEnd.store (c.b);
        break;
    case EngineCommand::Type::SetLoopRestart:
        loopRestart = c.a;
        break;
    case EngineCommand::Type::StopPreview:
        retirePreview();
        previewPlaying = false;
        break;
    case EngineCommand::Type::SetMode:
        if (current != nullptr)
            releaseActiveNotes (*current);
        mode.store ((int) c.a);
        heard.reset();
        playPos = 0.0;
        tick.store (0);
        break;
    }
}

// ---- sequencer -----------------------------------------------------------------------------------
void Renderer::emitEvents (const CompiledSequence& seq, juce::int64 fromTick, juce::int64 toTick, bool includeOffsAtTo, double startTick,
                           double ticksPerSample, int sampleBase, int numSamples) noexcept
{
    for (size_t i = seq.lowerBound (fromTick); i < seq.events.size(); ++i)
    {
        const auto& e = seq.events[i];
        if (e.tick > toTick || (e.tick == toTick && !(includeOffsAtTo && e.isNoteOff())))
            break;

        if (!juce::isPositiveAndBelow (e.channel, (int) current->channels.size()))
            continue;
        auto& ch = current->channels[(size_t) e.channel];
        if (isReplaced (*current, ch.idHash) && !(e.isNoteOff() && isSequenceNoteDown (ch.idHash, e.key, e.status & 0x0f)))
            continue;

        const int sample = juce::jlimit (0, numSamples - 1, sampleBase + (int) std::floor (((double) e.tick - startTick) / ticksPerSample));
        const juce::uint8 data[] = {e.status, e.key, e.velocity};
        sendNoteStretch (ch, e, sample);
        ch.midi.addEvent (data, 3, sample);

        const auto ch0 = (juce::uint8) (e.status & 0x0f);
        if (e.isNoteOn())
        {
            if (numActiveNotes < kMaxActiveNotes)
                activeNotes[(size_t) numActiveNotes++] = {ch.idHash, e.key, ch0, e.tick, e.length, e.stretch};
        }
        else if (e.isNoteOff())
        {
            for (int n = 0; n < numActiveNotes; ++n)
            {
                const auto& a = activeNotes[(size_t) n];
                if (a.channelHash == ch.idHash && a.key == e.key && a.midiChannel0 == ch0)
                {
                    activeNotes[(size_t) n] = activeNotes[(size_t) --numActiveNotes];
                    break;
                }
            }
        }
    }
}

void Renderer::pushLiveMidi (const juce::uint8* data, int size) noexcept
{
    if (size < 1 || size > 3)
        return;
    LiveMidi m;
    std::copy (data, data + size, m.data);
    m.size = size;
    const juce::SpinLock::ScopedLockType lock (liveMidiProducerLock);
    liveMidi.push (m);
}

void Renderer::handleLiveMidi() noexcept
{
    LiveMidi m;
    while (liveMidi.pop (m))
    {
        if (current == nullptr)
            continue;

        // A note-off goes to the channel its note-on went to, even if the selection changed meanwhile (issue #14).
        juce::int64 target = current->liveChannelHash;
        const auto type = m.data[0] & 0xf0;
        const bool isNote = m.size == 3 && (type == 0x90 || type == 0x80);
        if (isNote)
        {
            auto& held = liveNoteChannel[(size_t) (m.data[0] & 0x0f)][(size_t) (m.data[1] & 0x7f)];
            if (type == 0x90 && m.data[2] > 0)
                held = target;
            else
            {
                if (held != 0)
                    target = held;
                held = 0;
            }
        }

        for (auto& ch : current->channels)
        {
            if (ch.idHash != target)
                continue;
            ch.midi.addEvent (m.data, m.size, 0);
            if (playing.load() && recordArmed.load() && isNote)
                recorded.push ({(juce::int64) playPos, ch.idHash, m.data[0], m.data[1], m.data[2]});
            break;
        }
    }
}

void Renderer::scheduleClicks (double startTick, double endTick, double ticksPerSample, int sampleBase, int numSamples) noexcept
{
    // beats are counted from the start of the time signature section (song mode: signatures can change at bars)
    const bool song = mode.load() == 1;
    auto section = current->sectionAt (startTick, song);
    auto beat = juce::jmax ((juce::int64) 1, section.beatTicks());
    auto b = section.startTick + (juce::int64) std::ceil ((startTick - (double) section.startTick) / (double) beat) * beat;
    while ((double) b < endTick && numClicks < (int) clicks.size())
    {
        const auto next = current->sectionAt ((double) b, song);
        if (next.startTick != section.startTick)
        {
            section = next;
            beat = juce::jmax ((juce::int64) 1, section.beatTicks());
            b = section.startTick + ((b - section.startTick + beat - 1) / beat) * beat;
            if ((double) b >= endTick)
                break;
        }
        const int sample = juce::jlimit (0, numSamples - 1, sampleBase + (int) std::floor (((double) b - startTick) / ticksPerSample));
        clicks[(size_t) numClicks++] = {sample, (b - section.startTick) % juce::jmax ((juce::int64) 1, section.barTicks()) == 0};
        b += beat;
    }
}

void Renderer::renderClicks (float* const* output, int numOutputChannels, int offset, int numSamples) noexcept
{
    int next = 0;
    for (int i = 0; i < numSamples; ++i)
    {
        while (next < numClicks && clicks[(size_t) next].sample <= i)
        {
            clickLength = juce::jmax (1, (int) (current->sampleRate * 0.03));
            clickRemaining = clickLength;
            clickPhase = 0.0;
            clickInc = juce::MathConstants<double>::twoPi * (clicks[(size_t) next].accent ? 1500.0 : 1000.0) / current->sampleRate;
            ++next;
        }
        if (clickRemaining <= 0)
            continue;
        const float v = 0.35f * (float) std::sin (clickPhase) * (float) clickRemaining / (float) clickLength;
        clickPhase += clickInc;
        --clickRemaining;
        for (int ch = 0; ch < juce::jmin (2, numOutputChannels); ++ch)
            if (output[ch] != nullptr)
                output[ch][offset + i] += v;
    }
    numClicks = 0;
}

void Renderer::addSongPiece (double startTick, int sample, int numSamples) noexcept
{
    if (mode.load() == 0 || numSamples <= 0 || numSongPieces >= (int) songPieces.size())
        return;

    const double ticksPerSample = current->bpm / 60.0 * kPpq / current->sampleRate;
    const bool jumped = std::abs (startTick - nextPieceTick) > ticksPerSample * 2.0;
    nextPieceTick = startTick + ticksPerSample * numSamples;
    songPieces[(size_t) numSongPieces++] = {startTick, sample, numSamples, jumped};
}

void Renderer::renderAudioClips (double ticksPerSample) noexcept
{
    for (int i = 0; i < numSongPieces; ++i)
    {
        const SongPiece& piece = songPieces[(size_t) i];
        for (AudioClipRender& clip : current->audioClips)
        {
            auto& ins = current->inserts[(size_t) clip.insertPos];
            clip.addTo (ins.clipPdc.isActive() ? ins.clipInput : ins.buffer, current->songTime, current->sampleRate, piece.startTick,
                        ticksPerSample, piece.sample, piece.numSamples, piece.jumped);
        }
    }
    numSongPieces = 0;
}

void Renderer::applyClipLevels (RenderSnapshot::ChannelRender& channel, juce::AudioBuffer<float>& audio, bool startsNotes) noexcept
{
    const double ticksPerSample = current->bpm / 60.0 * kPpq / current->sampleRate;
    const int numSamples = audio.getNumSamples();
    for (int position = 0; position < numSamples; position += kClipLevelBlockSize)
    {
        const int size = juce::jmin (kClipLevelBlockSize, numSamples - position);
        const ClipLevel* loudest = nullptr;
        double from = 0.0;
        double to = 0.0;
        for (int i = 0; i < numSongPieces; ++i)
        {
            const SongPiece& piece = songPieces[(size_t) i];
            const int last = position + size - 1;
            if (last < piece.sample || last >= piece.sample + piece.numSamples)
                continue;

            from = piece.startTick + (position - piece.sample) * ticksPerSample;
            to = from + size * ticksPerSample;
            for (const ClipLevel& clip : channel.clipLevels)
            {
                if (clip.isActive (to) && (loudest == nullptr || clip.levelAt (to) > loudest->levelAt (to)))
                {
                    loudest = &clip;
                }
            }
        }

        const bool isNeutral = channel.clipLevels.empty() || (loudest == nullptr && startsNotes);
        const float target = loudest != nullptr ? loudest->levelAt (to) : (isNeutral ? 1.0f : channel.clipLevel);
        const bool startsFade = loudest != nullptr && loudest->fadeIn > 0 && loudest->start != channel.clipStart;
        const float start = startsFade ? loudest->levelAt (from) : channel.clipLevel;
        for (int c = 0; c < audio.getNumChannels(); ++c)
        {
            audio.applyGainRamp (c, position, size, start, target);
        }
        channel.clipLevel = target;
        channel.clipStart = loudest != nullptr ? loudest->start : -1;
    }
}

void Renderer::releaseSequenceNotes (int sample) noexcept
{
    for (int i = 0; i < numActiveNotes; ++i)
    {
        for (auto& ch : current->channels)
        {
            if (ch.idHash == activeNotes[(size_t) i].channelHash)
            {
                const juce::uint8 off[] = {(juce::uint8) (0x80 | activeNotes[(size_t) i].midiChannel0), activeNotes[(size_t) i].key, 0};
                ch.midi.addEvent (off, 3, sample);
                break;
            }
        }
    }
    numActiveNotes = 0;
}

void Renderer::stopRecordingAt (juce::int64 regionStart, juce::int64 regionEnd) noexcept
{
    recordingEnd.store (regionEnd);
    endedInBlock = true;
    nextPieceTick = -1.0;
    runEnd = -1.0;
    playPos = (double) regionStart;
    tick.store (regionStart);
    playing.store (false);
}

void Renderer::scheduleSequence (int numSamples) noexcept
{
    const auto& seq = mode.load() == 0 ? current->patternSequence : current->songSequence;
    const double ticksPerSample = current->bpm / 60.0 * kPpq / current->sampleRate;

    const bool hasLoop = loopEnd.load() > loopStart.load();
    const juce::Range<juce::int64> region = getRegion (*current);
    const juce::int64 regionStart = region.getStart();
    const juce::int64 regionEnd = region.getEnd();

    if (regionEnd <= regionStart)
    {
        heard.mark (0, playPos, ticksPerSample);
        playPos += ticksPerSample * numSamples;
        tick.store ((juce::int64) playPos);
        return;
    }

    const bool restartsInside = loopRestart > regionStart && loopRestart < regionEnd;
    const juce::int64 restart = restartsInside ? loopRestart : regionStart;
    if (playPos < (double) regionStart || playPos >= (double) regionEnd)
        playPos = (double) regionStart;
    if (playPos != runEnd)
        runStart = playPos;
    heard.mark (0, playPos, ticksPerSample);

    double start = playPos;
    double end = start + ticksPerSample * numSamples;
    int sampleBase = 0;

    for (int guard = 0; guard < 64; ++guard)
    {
        if (end < (double) regionEnd)
        {
            addSongPiece (start, sampleBase, numSamples - sampleBase);
            if (metronome.load())
                scheduleClicks (start, end, ticksPerSample, sampleBase, numSamples);
            emitEvents (seq, (juce::int64) std::ceil (start), (juce::int64) std::ceil (end), false, start, ticksPerSample, sampleBase,
                        numSamples);
            playPos = end;
            break;
        }

        // The chunk crosses the region end: play up to it (including note-offs exactly at the end),
        // release anything still sounding, then continue from the region start.
        if (metronome.load())
            scheduleClicks (start, (double) regionEnd, ticksPerSample, sampleBase, numSamples);
        emitEvents (seq, (juce::int64) std::ceil (start), regionEnd, true, start, ticksPerSample, sampleBase, numSamples);
        const int pieceStart = sampleBase;
        sampleBase = juce::jlimit (0, numSamples - 1, sampleBase + (int) std::floor (((double) regionEnd - start) / ticksPerSample));
        addSongPiece (start, pieceStart, sampleBase - pieceStart);
        releaseSequenceNotes (sampleBase);
        if (recordArmed.load() && hasLoop)
        {
            stopRecordingAt (regionStart, regionEnd);
            return;
        }

        const double remaining = end - (double) regionEnd;
        start = (double) restart;
        end = start + remaining;
        heard.mark (sampleBase, start, ticksPerSample);
        playPos = start;
        resumeNotes (sampleBase);
        playPos = end;
        runStart = start;
    }

    tick.store ((juce::int64) playPos);
    storeRun();
}

// ---- processing ----------------------------------------------------------------------------------
void Renderer::updateMeter (int insert, const float* l, const float* r, int numSamples) noexcept
{
    if (!juce::isPositiveAndBelow (insert, kMaxInserts))
        return;

    float peakL = 0.0f, peakR = 0.0f;
    double sumL = 0.0, sumR = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        const float a = std::abs (l[i]), b = std::abs (r[i]);
        peakL = juce::jmax (peakL, a);
        peakR = juce::jmax (peakR, b);
        sumL += (double) a * a;
        sumR += (double) b * b;
    }

    auto& m = meters[(size_t) insert];
    if (peakL > m.peakL.load (std::memory_order_relaxed))
        m.peakL.store (peakL, std::memory_order_relaxed);
    if (peakR > m.peakR.load (std::memory_order_relaxed))
        m.peakR.store (peakR, std::memory_order_relaxed);
    if (numSamples > 0)
    {
        m.rmsL.store ((float) std::sqrt (sumL / numSamples), std::memory_order_relaxed);
        m.rmsR.store ((float) std::sqrt (sumR / numSamples), std::memory_order_relaxed);
    }
}

void Renderer::carryOverState (RenderSnapshot& from, RenderSnapshot& to) noexcept
{
    // gains: continue from what was applied last so changes glide instead of jumping
    for (auto& ch : to.channels)
        for (auto& old : from.channels)
            if (old.idHash == ch.idHash)
            {
                ch.rampL = old.rampL;
                ch.rampR = old.rampR;
                ch.clipLevel = old.clipLevel;
                ch.clipStart = old.clipStart;
                ch.pdc.takeOver (old.pdc);
                break;
            }
    for (AudioClipRender& clip : to.audioClips)
    {
        for (const AudioClipRender& old : from.audioClips)
        {
            if (old.idHash == clip.idHash)
            {
                clip.ramp = old.ramp;
                break;
            }
        }
    }
    for (auto& ins : to.inserts)
        for (auto& old : from.inserts)
            if (old.index == ins.index)
            {
                ins.rampL = old.rampL;
                ins.rampR = old.rampR;
                ins.clipPdc.takeOver (old.clipPdc);
                // delays in flight: same route (by model index of the other end) and same delay
                for (size_t i = 0; i < ins.sends.size(); ++i)
                    for (size_t j = 0; j < old.sends.size(); ++j)
                        if (to.inserts[(size_t) ins.sends[i].first].index == from.inserts[(size_t) old.sends[j].first].index &&
                            i < ins.sendRamps.size() && j < old.sendRamps.size())
                            ins.sendRamps[i] = old.sendRamps[j];
                for (size_t i = 0; i < ins.sends.size(); ++i)
                    for (size_t j = 0; j < old.sends.size(); ++j)
                        if (to.inserts[(size_t) ins.sends[i].first].index == from.inserts[(size_t) old.sends[j].first].index)
                            if (i < ins.sendPdc.size() && j < old.sendPdc.size())
                                ins.sendPdc[i].takeOver (old.sendPdc[j]);
                for (size_t i = 0; i < ins.sidechainSources.size(); ++i)
                    for (size_t j = 0; j < old.sidechainSources.size(); ++j)
                        if (to.inserts[(size_t) ins.sidechainSources[i].first].index ==
                            from.inserts[(size_t) old.sidechainSources[j].first].index)
                            if (i < ins.sidechainPdc.size() && j < old.sidechainPdc.size())
                                ins.sidechainPdc[i].takeOver (old.sidechainPdc[j]);
                for (auto& slot : ins.slots)
                    for (auto& oldSlot : old.slots)
                        if (oldSlot.processor == slot.processor)
                            slot.dryPdc.takeOver (oldSlot.dryPdc);
                break;
            }
}

bool Renderer::isSequenceNoteDown (juce::int64 channelHash, int key, int midiChannel0, int ignored) const noexcept
{
    for (int i = 0; i < numActiveNotes; ++i)
    {
        const ActiveNote& a = activeNotes[(size_t) i];
        if (i != ignored && a.channelHash == channelHash && a.key == key && a.midiChannel0 == midiChannel0)
            return true;
    }

    return false;
}

void Renderer::sendNoteValue (RenderSnapshot::ChannelRender& channel, const SeqEvent& event, int controller, int value, int sample) noexcept
{
    for (int part = 0; part < 3; ++part)
    {
        const juce::uint8 data[] = {(juce::uint8) (0xb0 | (event.status & 0x0f)), (juce::uint8) (controller + part),
                                    (juce::uint8) ((value >> (7 * part)) & 0x7f)};
        channel.midi.addEvent (data, 3, sample);
    }
}

void Renderer::sendNoteStretch (RenderSnapshot::ChannelRender& channel, const SeqEvent& event, int sample) noexcept
{
    if (!channel.startsInsideNotes || !event.isNoteOn() || !event.stretch.isChanged())
        return;

    sendNoteValue (channel, event, kNoteSpeedController, event.stretch.getSpeedCode(), sample);
    const juce::uint8 status = (juce::uint8) (0xb0 | (event.status & 0x0f));
    const juce::uint8 stretchMode[] = {status, (juce::uint8) kNoteStretchModeController, event.stretch.mode};
    const juce::uint8 pitch[] = {status, (juce::uint8) kNoteStretchPitchController, (juce::uint8) (64 + event.stretch.pitch)};
    channel.midi.addEvent (stretchMode, 3, sample);
    channel.midi.addEvent (pitch, 3, sample);
}

void Renderer::continueAt (RenderSnapshot& snapshot, const SeqEvent& event, int sample) noexcept
{
    const bool isPattern = mode.load() == 0;
    RenderSnapshot::ChannelRender& channel = snapshot.channels[(size_t) event.channel];
    if (channel.startsInsideNotes)
    {
        const double seconds = isPattern ? (playPos - (double) event.tick) * 60.0 / (snapshot.bpm * kPpq)
                                         : snapshot.songTime.secondsAt (playPos) - snapshot.songTime.secondsAt ((double) event.tick);
        const int elapsed = (int) juce::jlimit (0.0, (double) (1 << 21) - 1.0, seconds * 1000.0);
        sendNoteValue (channel, event, kNoteElapsedController, elapsed, sample);
        sendNoteStretch (channel, event, sample);
    }

    const CompiledSequence& sequence = isPattern ? snapshot.patternSequence : snapshot.songSequence;
    const int midiChannel0 = event.status & 0x0f;
    for (size_t i = sequence.lowerBound (event.tick); midiChannel0 > 0 && i < sequence.events.size(); ++i)
    {
        const SeqEvent& expression = sequence.events[i];
        if ((double) expression.tick > playPos)
            break;
        if (expression.isNoteOn() || expression.isNoteOff() || expression.channel != event.channel ||
            (expression.status & 0x0f) != midiChannel0)
            continue;

        const juce::uint8 data[] = {expression.status, expression.key, expression.velocity};
        channel.midi.addEvent (data, 3, sample);
    }

    const juce::uint8 on[] = {event.status, event.key, event.velocity};
    channel.midi.addEvent (on, 3, sample);
}

juce::Range<juce::int64> Renderer::getRegion (const RenderSnapshot& snapshot) const noexcept
{
    const juce::int64 start = loopStart.load();
    const juce::int64 end = loopEnd.load();
    if (end > start)
        return {start, end};

    return {0, mode.load() == 0 ? snapshot.patternSequence.length : snapshot.songSequence.length};
}

void Renderer::resumeNotes (int sample) noexcept
{
    if (current == nullptr)
        return;

    const juce::Range<juce::int64> region = getRegion (*current);
    if (!region.isEmpty() && (playPos < (double) region.getStart() || playPos >= (double) region.getEnd()))
    {
        playPos = (double) region.getStart();
    }
    startNotesInside (nullptr, *current, true, sample);
}

void Renderer::startNotesInside (const RenderSnapshot* from, RenderSnapshot& to, bool skipsShortNotes, int sample) noexcept
{
    const bool isPattern = mode.load() == 0;
    const CompiledSequence& sequence = isPattern ? to.patternSequence : to.songSequence;
    for (const SeqEvent& event : sequence.events)
    {
        if ((double) event.tick >= playPos)
            return;
        if (!event.isNoteOn() || (double) (event.tick + event.length) <= playPos || numActiveNotes >= kMaxActiveNotes ||
            !juce::isPositiveAndBelow (event.channel, (int) to.channels.size()))
            continue;

        const RenderSnapshot::ChannelRender& channel = to.channels[(size_t) event.channel];
        const juce::uint8 midiChannel0 = (juce::uint8) (event.status & 0x0f);
        const bool isHit = !channel.startsInsideNotes && event.length <= kLongestHitTicks;
        if (isReplaced (to, channel.idHash) || (skipsShortNotes && isHit) || isSequenceNoteDown (channel.idHash, event.key, midiChannel0))
            continue;

        bool isNew = true;
        const CompiledSequence* before = from == nullptr ? nullptr : (isPattern ? &from->patternSequence : &from->songSequence);
        for (size_t i = before == nullptr ? 0 : before->lowerBound (event.tick);
             before != nullptr && i < before->events.size() && before->events[i].tick == event.tick && isNew; ++i)
        {
            const SeqEvent& old = before->events[i];
            isNew = !(old.status == event.status && old.key == event.key && old.channel == event.channel);
        }
        if (isNew)
        {
            continueAt (to, event, sample);
            activeNotes[(size_t) numActiveNotes++] = {channel.idHash, event.key, midiChannel0, event.tick, event.length, event.stretch};
        }
    }
}

const SeqEvent* Renderer::findReplacement (const RenderSnapshot& from, const RenderSnapshot& to, int oldChannel, int newChannel,
                                           int replaced) const noexcept
{
    const bool isPattern = mode.load() == 0;
    const CompiledSequence& before = isPattern ? from.patternSequence : from.songSequence;
    const CompiledSequence& after = isPattern ? to.patternSequence : to.songSequence;
    for (const SeqEvent& event : after.events)
    {
        if ((double) event.tick > playPos)
            return nullptr;
        if (!event.isNoteOn() || event.channel != newChannel || (double) (event.tick + event.length) <= playPos)
            continue;

        bool isNew = true;
        for (size_t e = before.lowerBound (event.tick); e < before.events.size() && before.events[e].tick == event.tick && isNew; ++e)
        {
            const SeqEvent& old = before.events[e];
            isNew = !(old.isNoteOn() && old.channel == oldChannel && old.key == event.key && old.status == event.status &&
                      old.stretch == event.stretch);
        }
        if (isNew && !isSequenceNoteDown (to.channels[(size_t) newChannel].idHash, event.key, event.status & 0x0f, replaced))
            return &event;
    }

    return nullptr;
}

void Renderer::releaseChangedNotes (const RenderSnapshot& from, RenderSnapshot& to) noexcept
{
    // A sounding note keeps playing if the same note (same start, key and MIDI channel) still exists on the same processor
    // in the new sequence and has not ended there yet; its note-off then comes from the new sequence. A note that was moved
    // continues as the new note at the playhead. Everything else is released.
    const auto& seq = mode.load() == 0 ? to.patternSequence : to.songSequence;
    for (int i = 0; i < numActiveNotes;)
    {
        auto& a = activeNotes[(size_t) i];
        const juce::AudioProcessor* oldProcessor = nullptr;
        int oldIndex = -1;
        for (size_t c = 0; c < from.channels.size(); ++c)
            if (from.channels[c].idHash == a.channelHash)
            {
                oldProcessor = from.channels[c].processor.get();
                oldIndex = (int) c;
            }

        int newIndex = -1;
        for (size_t c = 0; c < to.channels.size(); ++c)
            if (to.channels[c].idHash == a.channelHash)
                newIndex = (int) c;

        bool keep = false;
        if (newIndex >= 0 && to.channels[(size_t) newIndex].processor.get() == oldProcessor)
        {
            for (size_t e = seq.lowerBound (a.onTick); e < seq.events.size() && seq.events[e].tick == a.onTick && !keep; ++e)
            {
                const auto& ev = seq.events[e];
                keep = ev.isNoteOn() && ev.channel == newIndex && ev.key == a.key && (ev.status & 0x0f) == a.midiChannel0 &&
                       ev.stretch == a.stretch && (ev.length == a.length || (double) (ev.tick + ev.length) > playPos);
                if (keep)
                {
                    a.length = ev.length;
                    a.stretch = ev.stretch;
                }
            }
        }

        if (keep)
        {
            ++i;
            continue;
        }
        if (newIndex >= 0)
        {
            const juce::uint8 off[] = {(juce::uint8) (0x80 | a.midiChannel0), a.key, 0};
            const SeqEvent* moved = playing.load() ? findReplacement (from, to, oldIndex, newIndex, i) : nullptr;
            const bool samePlace =
                moved != nullptr && moved->tick == a.onTick && (moved->status & 0x0f) == a.midiChannel0 && moved->stretch == a.stretch;
            if (samePlace && to.channels[(size_t) newIndex].startsInsideNotes)
            {
                const juce::uint8 continues[] = {(juce::uint8) (0xb0 | a.midiChannel0), (juce::uint8) kNoteContinuesController, a.key};
                const juce::uint8 on[] = {moved->status, moved->key, moved->velocity};
                to.channels[(size_t) newIndex].midi.addEvent (continues, 3, 0);
                sendNoteStretch (to.channels[(size_t) newIndex], *moved, 0);
                to.channels[(size_t) newIndex].midi.addEvent (on, 3, 0);
                a = {a.channelHash, moved->key, a.midiChannel0, moved->tick, moved->length, moved->stretch};
                ++i;
                continue;
            }
            if (moved != nullptr && moved->key == a.key && (moved->status & 0x0f) == a.midiChannel0 &&
                !to.channels[(size_t) newIndex].startsInsideNotes)
            {
                a.onTick = moved->tick;
                a.length = moved->length;
                ++i;
                continue;
            }
            if (moved != nullptr)
            {
                to.channels[(size_t) newIndex].midi.addEvent (off, 3, 0);
                continueAt (to, *moved);
                a = {a.channelHash, moved->key, (juce::uint8) (moved->status & 0x0f), moved->tick, moved->length, moved->stretch};
                ++i;
                continue;
            }
            to.channels[(size_t) newIndex].midi.addEvent (off, 3, 0);
        }
        activeNotes[(size_t) i] = activeNotes[(size_t) --numActiveNotes];
    }
}

void Renderer::swapInPendingSnapshot() noexcept
{
    auto* next = pending.exchange (nullptr, std::memory_order_acq_rel);
    if (next == nullptr)
        return;

    if (current != nullptr)
    {
        if (!retired.hasSpace())
        {
            // Garbage queue full (message thread not collecting): keep the current snapshot and retry next block.
            // If an even newer snapshot arrived meanwhile, `next` is dropped (leaks; never expected).
            RenderSnapshot* expected = nullptr;
            pending.compare_exchange_strong (expected, next);
            return;
        }
        carryOverState (*current, *next);
        if (numActiveNotes > 0)
            releaseChangedNotes (*current, *next);
        if (next->resumesNotes && playing.load())
            startNotesInside (current, *next, false);
        retired.push (current); // after this the message thread may delete it
    }

    current = next;
    bpm.store (current->bpm);
}

void Renderer::process (float* const* output, int numOutputChannels, int numSamples) noexcept
{
    process (nullptr, 0, output, numOutputChannels, numSamples);
}

void Renderer::process (const float* const* input, int numInputChannels, float* const* output, int numOutputChannels,
                        int numSamples) noexcept
{
    inProcess.store (true);
    for (int c = kMaxInputChannels; c < numOutputChannels; ++c) // more outputs than we drive: keep them silent
        if (output[c] != nullptr)
            juce::FloatVectorOperations::clear (output[c], numSamples);
    numInputChannels = input != nullptr ? juce::jmin (numInputChannels, kMaxInputChannels) : 0;
    for (int done = 0; done < numSamples;)
    {
        const int n = juce::jmin (numSamples - done, kInputBlock);
        // copy first: the device may hand us the same memory for input and output
        numInputs = numInputChannels;
        for (int c = 0; c < numInputChannels; ++c)
        {
            if (input[c] != nullptr)
                inputCopy.copyFrom (c, 0, input[c] + done, n);
            else
                inputCopy.clear (c, 0, n);
        }
        float* out[kMaxInputChannels]{};
        const int outs = juce::jmin (numOutputChannels, kMaxInputChannels);
        for (int c = 0; c < outs; ++c)
            out[c] = output[c] != nullptr ? output[c] + done : nullptr;

        endedInBlock = false;
        processBlock (out, outs, n);

        auto* rec = recorder.load();
        if (rec != nullptr && numInputs > 0 && (playing.load() || endedInBlock) && recordArmed.load() && mode.load() == 1)
            rec->write (inputCopy.getArrayOfReadPointers(), numInputs, n, blockStartTick);
        done += n;
    }
    inProcess.store (false);
}

void Renderer::attachRecorder (AudioRecorder* r) noexcept { recorder.store (r); }

void Renderer::detachRecorder() noexcept
{
    recorder.store (nullptr);
    // the audio thread may be inside a block that loaded the old pointer; such a block is short
    for (int i = 0; i < 2000 && inProcess.load(); ++i)
        juce::Thread::sleep (1);
}

void Renderer::processBlock (float* const* output, int numOutputChannels, int numSamples) noexcept
{
    swapInPendingSnapshot();

    EngineCommand c;
    while (commands.pop (c))
        handleCommand (c);
    handleLiveMidi();
    blockStartTick = playPos; // after transport commands: where this block starts

    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (output[ch] != nullptr)
            juce::FloatVectorOperations::clear (output[ch], numSamples);

    const bool ready =
        current != nullptr && current->sampleRate == deviceSampleRate.load() && numOutputChannels > 0 && !current->inserts.empty();
    outputActive.store (ready);
    if (!ready)
        return;

    // with automation the chunks are short so values update every kAutomationBlockSize samples
    const int chunk =
        juce::jmax (1, current->automations.empty() ? current->maxBlockSize : juce::jmin (current->maxBlockSize, kAutomationBlockSize));
    for (int offset = 0; offset < numSamples; offset += chunk)
        processChunk (output, numOutputChannels, offset, juce::jmin (chunk, numSamples - offset));

    mixPreview (output, numOutputChannels, numSamples);
}

void Renderer::updatePlayHead() noexcept
{
    juce::AudioPlayHead::PositionInfo p;
    p.setBpm (current->bpm);
    const auto section = current->sectionAt (playPos, mode.load() == 1);
    p.setTimeSignature (juce::AudioPlayHead::TimeSignature{section.numerator, section.denominator});

    p.setIsPlaying (playing.load());
    p.setIsRecording (playing.load() && recordArmed.load());
    const double ppq = playPos / kPpq;
    p.setPpqPosition (ppq);
    const double barTicks = (double) section.barTicks();
    const double barStart = (double) section.startTick + std::floor ((playPos - (double) section.startTick) / barTicks) * barTicks;
    p.setPpqPositionOfLastBarStart (barStart / kPpq);
    p.setTimeInSeconds (ppq * 60.0 / current->bpm);
    p.setTimeInSamples (samplePosition);
    p.setIsLooping (loopEnd.load() > loopStart.load());
    if (loopEnd.load() > loopStart.load())
        p.setLoopPoints (juce::AudioPlayHead::LoopPoints{(double) loopStart.load() / kPpq, (double) loopEnd.load() / kPpq});
    playHead.info = p;
}

void Renderer::processSlots (RenderSnapshot::InsertRender& ins, int numSamples) noexcept
{
    for (auto& slot : ins.slots)
    {
        auto* proc = slot.processor.get();
        const int channels =
            juce::jmin (slot.work.getNumChannels(), juce::jmax (proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels()));
        if (channels <= 0)
            continue;

        const bool mixDry = slot.mix < 0.999f;
        if (mixDry)
        {
            for (int c = 0; c < 2; ++c)
                slot.dry.copyFrom (c, 0, ins.buffer, c, 0, numSamples);
            slot.dryPdc.process (slot.dry, 2, numSamples); // keep dry and wet aligned
        }

        // the effect works in place on a view of its own buffer (channels 2-3 carry the sidechain input when the insert has sidechain
        // sources)
        juce::AudioBuffer<float> view (slot.work.getArrayOfWritePointers(), channels, numSamples);
        view.clear();
        for (int c = 0; c < juce::jmin (2, channels); ++c)
            view.copyFrom (c, 0, ins.buffer, c, 0, numSamples);
        if (channels >= 4 && !ins.sidechainSources.empty()) // sidechain input bus = channels 2-3
            for (int c = 0; c < 2; ++c)
                view.copyFrom (2 + c, 0, ins.sidechain, c, 0, numSamples);
        {
            const ProcessorMeter::Scope timing (slot.meter.get(), numSamples);
            if (slot.thirdParty)
            {
                SYNTRA_RTSAN_UNCHECKED_SCOPE;
                proc->processBlock (view, slot.midi);
            }
            else
                proc->processBlock (view, slot.midi);
        }
        slot.midi.clear();

        const int outChannels = juce::jmax (1, juce::jmin (channels, proc->getTotalNumOutputChannels()));
        for (int c = 0; c < 2; ++c)
            ins.buffer.copyFrom (c, 0, view, juce::jmin (c, outChannels - 1), 0, numSamples);

        if (mixDry)
            for (int c = 0; c < 2; ++c)
            {
                ins.buffer.applyGain (c, 0, numSamples, slot.mix);
                ins.buffer.addFrom (c, 0, slot.dry, c, 0, numSamples, 1.0f - slot.mix);
            }
    }
}

namespace
{
    void panGains (float volume, float pan, float& l, float& r) noexcept
    {
        const float g = faderToGain (volume);
        l = g * juce::jmin (1.0f, 1.0f - pan);
        r = g * juce::jmin (1.0f, 1.0f + pan);
    }
} // namespace

void Renderer::applyAutomation() noexcept
{
    using Kind = RenderSnapshot::AutomationRender::Kind;
    for (auto& a : current->automations)
    {
        float v = 0.0f;
        if (!a.lane.valueAt (playPos, v))
            continue;
        switch (a.kind)
        {
        case Kind::ChannelVolume:
        case Kind::ChannelPan:
        {
            auto& ch = current->channels[(size_t) a.index];
            (a.kind == Kind::ChannelVolume ? ch.volume : ch.pan) = a.kind == Kind::ChannelVolume ? v : v * 2.0f - 1.0f;
            panGains (ch.volume, ch.pan, ch.gainL, ch.gainR);
            break;
        }
        case Kind::InsertVolume:
        case Kind::InsertPan:
        {
            auto& ins = current->inserts[(size_t) a.index];
            (a.kind == Kind::InsertVolume ? ins.volume : ins.pan) = a.kind == Kind::InsertVolume ? v : v * 2.0f - 1.0f;
            panGains (ins.volume, ins.pan, ins.gainL, ins.gainR);
            break;
        }
        case Kind::MasterVolume:
            current->mainGain = faderToGain (v);
            break;
        case Kind::Tempo:
            current->bpm = automationToBpm (v);
            bpm.store (current->bpm);
            break;
        case Kind::Param:
            a.param.setFromAutomation (v);
            break;
        }
    }
}

void Renderer::processChunk (float* const* output, int numOutputChannels, int offset, int numSamples) noexcept
{
    if (playing.load() && mode.load() == 1 && !current->automations.empty())
        applyAutomation();
    updatePlayHead();
    if (playing.load())
        scheduleSequence (numSamples);
    if (playing.load())
    {
        heard.advance (numSamples);
        heardTick.store ((juce::int64) heard.getHeardTick (current->outputLatency, playPos));
    }
    else
    {
        heard.reset();
    }

    for (auto& ins : current->inserts)
        ins.buffer.clear (0, numSamples);

    // Channels -> inserts
    for (auto& ch : current->channels)
    {
        auto* proc = ch.processor.get();
        const int procChannels =
            juce::jmin (ch.scratch.getNumChannels(), juce::jmax (proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels()));
        if (procChannels <= 0)
        {
            ch.midi.clear();
            continue;
        }

        juce::AudioBuffer<float> view (ch.scratch.getArrayOfWritePointers(), procChannels, numSamples);
        view.clear();
        for (const std::shared_ptr<juce::AudioProcessor>& effect : ch.midiEffects)
        {
            effect->processBlock (view, ch.midi);
        }
        const bool hasClipLevels = !ch.clipLevels.empty() || ch.clipLevel != 1.0f;
        bool startsNotes = false;
        if (hasClipLevels)
        {
            for (const juce::MidiMessageMetadata message : ch.midi)
            {
                startsNotes = startsNotes || (message.numBytes == 3 && (message.data[0] & 0xf0) == 0x90 && message.data[2] > 0);
            }
        }
        {
            const ProcessorMeter::Scope timing (ch.meter.get(), numSamples);
            if (ch.thirdParty)
            {
                SYNTRA_RTSAN_UNCHECKED_SCOPE;
                proc->processBlock (view, ch.midi);
            }
            else
                proc->processBlock (view, ch.midi);
        }
        ch.midi.clear();
        if (hasClipLevels)
        {
            applyClipLevels (ch, view, startsNotes);
        }
        ch.pdc.process (view, procChannels, numSamples);

        const float toL = ch.muted ? 0.0f : ch.gainL, toR = ch.muted ? 0.0f : ch.gainR;
        const float fromL = ch.rampL < 0.0f ? toL : ch.rampL, fromR = ch.rampR < 0.0f ? toR : ch.rampR;
        ch.rampL = toL;
        ch.rampR = toR;
        if (fromL == 0.0f && toL == 0.0f && fromR == 0.0f && toR == 0.0f)
            continue;

        auto& target = current->inserts[(size_t) ch.insertPos].buffer;
        target.addFromWithRamp (0, 0, view.getReadPointer (0), numSamples, fromL, toL);
        target.addFromWithRamp (1, 0, view.getReadPointer (procChannels > 1 ? 1 : 0), numSamples, fromR, toR);
    }

    // armed inserts hear the device input
    for (auto& ins : current->inserts)
        if (ins.inputLeft >= 0 && ins.inputLeft < numInputs)
        {
            const int right = ins.inputRight >= 0 && ins.inputRight < numInputs ? ins.inputRight : ins.inputLeft;
            ins.buffer.addFrom (0, 0, inputCopy, ins.inputLeft, offset, numSamples);
            ins.buffer.addFrom (1, 0, inputCopy, right, offset, numSamples);
        }

    for (auto& ins : current->inserts)
        if (ins.clipPdc.isActive())
            ins.clipInput.clear (0, numSamples);
    renderAudioClips (current->bpm / 60.0 * kPpq / current->sampleRate);
    for (auto& ins : current->inserts)
        if (ins.clipPdc.isActive())
        {
            ins.clipPdc.process (ins.clipInput, 2, numSamples);
            for (int c = 0; c < 2; ++c)
                ins.buffer.addFrom (c, 0, ins.clipInput, c, 0, numSamples);
        }

    // Inserts in dependency order; the master comes last and goes to the output
    for (int pos : current->insertOrder)
    {
        auto& ins = current->inserts[(size_t) pos];
        if (!ins.sidechainSources.empty())
        {
            ins.sidechain.clear (0, numSamples);
            for (size_t i = 0; i < ins.sidechainSources.size(); ++i) // sources were processed earlier (dependency order)
            {
                const auto [source, gain] = ins.sidechainSources[i];
                const juce::AudioBuffer<float>* from = &current->inserts[(size_t) source].buffer;
                if (i < ins.sidechainPdc.size() && ins.sidechainPdc[i].isActive())
                {
                    ins.sidechainPdc[i].processInto (*from, ins.delayed, numSamples);
                    from = &ins.delayed;
                }
                for (int c = 0; c < 2; ++c)
                    ins.sidechain.addFrom (c, 0, *from, c, 0, numSamples, gain);
            }
        }
        processSlots (ins, numSamples); // effects are pre-fader
        const float toL = ins.muted ? 0.0f : ins.gainL, toR = ins.muted ? 0.0f : ins.gainR;
        const float fromL = ins.rampL < 0.0f ? toL : ins.rampL, fromR = ins.rampR < 0.0f ? toR : ins.rampR;
        ins.rampL = toL;
        ins.rampR = toR;
        ins.buffer.applyGainRamp (0, 0, numSamples, fromL, toL);
        ins.buffer.applyGainRamp (1, 0, numSamples, fromR, toR);
        updateMeter (ins.index, ins.buffer.getReadPointer (0), ins.buffer.getReadPointer (1), numSamples);

        if (pos == 0)
            continue;
        for (size_t i = 0; i < ins.sends.size(); ++i)
        {
            const auto [targetPos, gain] = ins.sends[i];
            const juce::AudioBuffer<float>* from = &ins.buffer;
            if (i < ins.sendPdc.size() && ins.sendPdc[i].isActive())
            {
                ins.sendPdc[i].processInto (ins.buffer, ins.delayed, numSamples);
                from = &ins.delayed;
            }
            // glide to a changed send level within the block (no zipper noise)
            float fromGain = gain;
            if (i < ins.sendRamps.size())
            {
                fromGain = ins.sendRamps[i] < 0.0f ? gain : ins.sendRamps[i];
                ins.sendRamps[i] = gain;
            }
            for (int chn = 0; chn < 2; ++chn)
                current->inserts[(size_t) targetPos].buffer.addFromWithRamp (chn, 0, from->getReadPointer (chn), numSamples, fromGain,
                                                                             gain);
        }
    }

    const auto& master = current->inserts[0].buffer;
    float* outL = output[0] + offset;
    float* outR = (numOutputChannels > 1 && output[1] != nullptr ? output[1] : output[0]) + offset;
    const float fromMain = lastMainGain < 0.0f ? current->mainGain : lastMainGain;
    lastMainGain = current->mainGain;
    for (int chn = 0; chn < (outR != outL ? 2 : 1); ++chn)
    {
        float* out = chn == 0 ? outL : outR;
        const float* in = master.getReadPointer (chn);
        if (fromMain == current->mainGain)
        {
            juce::FloatVectorOperations::copyWithMultiply (out, in, current->mainGain, numSamples);
        }
        else
        {
            const float step = (current->mainGain - fromMain) / (float) numSamples;
            for (int i = 0; i < numSamples; ++i)
                out[i] = in[i] * (fromMain + step * (float) i);
        }
    }

    if (numClicks > 0 || clickRemaining > 0)
        renderClicks (output, numOutputChannels, offset, numSamples);

    if (playing.load())
        samplePosition += numSamples;
}
} // namespace syntra
