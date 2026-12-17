// FakeEngine: an EngineFacade without audio, for UI development and UI tests (Session B).
// Transport time follows the wall clock; meters show a moving test signal while playing.

#include "engine/AudioDevices.h"
#include "engine/BuiltinProcessor.h"
#include "engine/EngineFacade.h"
#include "hosting/PluginManager.h"
#include "model/Model.h"

#include <map>

namespace syntra
{
namespace
{
    class FakeEngine final : public EngineFacade
    {
    public:
        explicit FakeEngine (juce::ValueTree p) : project (std::move (p)) {}

        void play() override
        {
            stopAtLoopEnd();
            if (playing)
                return;
            playing = true;
            recordingEnd = -1;
            startMs = juce::Time::getMillisecondCounterHiRes();
            startTick = tick;
        }

        void stop() override
        {
            tick = currentTick();
            playing = false;
        }

        void togglePlay() override { playing ? stop() : play(); }
        void setPlayMode (PlayMode m) override { mode = m; }

        void setPositionTicks (int64_t t) override
        {
            tick = juce::jmax ((int64_t) 0, t);
            startTick = tick;
            startMs = juce::Time::getMillisecondCounterHiRes();
        }

        void setLoop (int64_t s, int64_t e) override
        {
            loopStart = s;
            loopEnd = e;
        }

        void setLoopRestart (int64_t t) override { loopRestart = t; }
        void setRecordArmed (bool b) override { recordArmed = b; }
        void setMetronome (bool) override {}

        TransportState getTransportState() const override
        {
            stopAtLoopEnd();
            TransportState s;
            s.playing = playing;
            s.recording = playing && recordArmed;
            s.tick = currentTick();
            s.bpm = bpm();
            s.mode = mode;
            s.loopStart = loopStart;
            s.loopEnd = loopEnd;
            s.recordingEnd = recordingEnd;
            return s;
        }

        void previewNote (const juce::String& channelId, int key, float velocity, bool on) override
        {
            juce::ignoreUnused (channelId, key, velocity, on);
            DBG ("FakeEngine::previewNote " << channelId << " key " << key << " vel " << velocity << (on ? " on" : " off"));
        }

        void previewFile (const juce::File& f) override
        {
            juce::ignoreUnused (f);
            DBG ("FakeEngine::previewFile " << f.getFullPathName());
        }
        void stopPreview() override {}

        MeterReading getInsertMeter (int insert) const override
        {
            if (!playing)
                return {};
            const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
            const float v = 0.35f + 0.3f * (float) std::sin (t * 3.0 + insert);
            return {v, v * 0.9f, v * 0.6f, v * 0.55f};
        }

        float getCpuLoad() const override { return playing ? 0.12f : 0.02f; }

        juce::AudioProcessor* getChannelProcessor (const juce::String& channelId) override
        {
            Project view (project);
            auto ch = view.findChannel (channelId);
            if (!ch.isValid())
            {
                processors.erase (channelId);
                return nullptr;
            }

            auto& entry = processors[channelId];
            if (entry.processor == nullptr || entry.type != ch.getProcessorType())
            {
                entry.type = ch.getProcessorType();
                entry.processor = createProcessorForType (entry.type);
                if (entry.processor != nullptr)
                {
                    restoreProcessorState (*entry.processor, ch.getProcessorState());
                    entry.processor->prepareToPlay (48000.0, 512);
                }
            }
            return entry.processor.get();
        }

        juce::AudioProcessor* getSlotProcessor (int, int) override { return nullptr; }
        juce::AudioDeviceManager& getDeviceManager() override { return deviceManager; }
        PluginManager& getPluginManager() override { return PluginManager::getInstance(); }
        void startMidiLearn (const juce::String& target) override
        {
            juce::ignoreUnused (target);
            DBG ("FakeEngine::startMidiLearn " << target);
        }

    private:
        double bpm() const { return Project (project).getBpm(); }

        int64_t unloopedTick() const
        {
            const double elapsedSec = (juce::Time::getMillisecondCounterHiRes() - startMs) * 0.001;
            return startTick + (int64_t) (elapsedSec * bpm() / 60.0 * kPpq);
        }

        void stopAtLoopEnd() const
        {
            if (!playing || !recordArmed || loopEnd <= loopStart || unloopedTick() < loopEnd)
                return;

            playing = false;
            recordingEnd = loopEnd;
            tick = loopStart;
        }

        int64_t currentTick() const
        {
            if (!playing)
                return tick;
            int64_t t = unloopedTick();
            if (loopEnd > loopStart && t >= loopEnd)
            {
                const int64_t restart = loopRestart > loopStart && loopRestart < loopEnd ? loopRestart : loopStart;
                t = restart + (t - loopEnd) % (loopEnd - restart);
            }
            return t;
        }

        struct Entry
        {
            juce::String type;
            std::unique_ptr<juce::AudioProcessor> processor;
        };

        juce::ValueTree project;
        AudioDevices deviceManager;
        std::map<juce::String, Entry> processors;
        mutable bool playing = false;
        bool recordArmed = false;
        PlayMode mode = PlayMode::Pattern;
        mutable int64_t tick = 0;
        mutable int64_t recordingEnd = -1;
        int64_t startTick = 0, loopStart = 0, loopEnd = 0, loopRestart = 0;
        double startMs = 0.0;
    };
} // namespace

std::unique_ptr<EngineFacade> createFakeEngine (juce::ValueTree project) { return std::make_unique<FakeEngine> (std::move (project)); }
} // namespace syntra
