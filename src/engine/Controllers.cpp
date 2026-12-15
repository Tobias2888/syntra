// MIDI learn and controller mappings (CONTROLLER_MAPPINGS). Controller movements arrive on MIDI threads,
// are queued and applied on the message thread like a UI knob turn: model values (volume, pan, tempo...) are set
// without undo, processor parameters through setValueNotifyingHost, so editors follow and armed recording
// writes automation.
#include "engine/Engine.h"

namespace syntra
{
void Engine::startMidiLearn (const juce::String& target)
{
    learnTarget = target.trim();
    learning.store (learnTarget.isNotEmpty());
    if (!learning.load())
    {
        // cancelled: drop what is still queued
        ControllerEvent e;
        while (controllerEvents.pop (e))
        {
        }
    }
}

void Engine::updateMappedControllers()
{
    std::array<bool, 16 * 128> mapped{};
    for (auto& m : Project (project).getControllerMappings())
    {
        const int cc = m.getCc();
        if (cc < 0 || cc > 127)
            continue;
        for (int ch = 1; ch <= 16; ++ch)
            if (m.getMidiChannel() == 0 || m.getMidiChannel() == ch)
                mapped[(size_t) ((ch - 1) * 128 + cc)] = true;
    }
    for (size_t i = 0; i < mapped.size(); ++i)
        controllerMapped[i].store (mapped[i]);
}

void Engine::consumeControllers()
{
    ControllerEvent e;
    std::vector<ControllerEvent> events;
    while (controllerEvents.pop (e))
        events.push_back (e);
    if (events.empty())
        return;

    Project view (project);
    if (learning.load())
    {
        const auto& first = events.front();
        undoManager.beginNewTransaction ("MIDI learn");
        view.addControllerMapping (first.device, first.channel, first.cc, learnTarget, &undoManager);
        undoManager.beginNewTransaction();
        learning.store (false);
        learnTarget.clear();
        updateMappedControllers();
        // the rest of this batch is the same knob still moving; it controls the target from the next tick on
        return;
    }

    // last value per mapping (a knob sends many values between two timer ticks)
    const auto mappings = view.getControllerMappings();
    std::vector<int> latest (mappings.size(), -1);
    for (auto& ev : events)
        for (size_t i = 0; i < mappings.size(); ++i)
        {
            const auto& m = mappings[i];
            if (m.getCc() == ev.cc && (m.getMidiChannel() == 0 || m.getMidiChannel() == ev.channel) &&
                (m.getDeviceName().isEmpty() || m.getDeviceName() == ev.device))
                latest[i] = ev.value;
        }

    for (size_t i = 0; i < mappings.size(); ++i)
        if (latest[i] >= 0)
        {
            const float v = (float) latest[i] / 127.0f;
            applyController (mappings[i].getTarget(), juce::jmap (v, mappings[i].getMin(), mappings[i].getMax()));
        }
}

void Engine::applyController (const juce::String& target, float v)
{
    Project view (project);
    auto setParam = [v] (juce::AudioProcessor* proc, const juce::String& id)
    {
        if (proc == nullptr)
            return;
        for (auto* p : proc->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            {
                if (ranged->getValue() != v)
                    ranged->setValueNotifyingHost (v);
                return;
            }
    };

    if (target == "tempo")
        view.setBpm (automationToBpm (v), nullptr);
    else if (target == "master/volume")
        view.setMasterVolume (v, nullptr);
    else if (target.startsWith ("channel:"))
    {
        const auto rest = target.fromFirstOccurrenceOf ("channel:", false, false);
        const auto id = rest.upToFirstOccurrenceOf ("/", false, false);
        const auto what = rest.fromFirstOccurrenceOf ("/", false, false);
        auto ch = view.findChannel (id);
        if (!ch.isValid())
            return;
        if (what == "volume")
            ch.setVolume (v, nullptr);
        else if (what == "pan")
            ch.setPan (v * 2.0f - 1.0f, nullptr);
        else if (what == "pitch")
            ch.setPitch (std::round ((v * 2.0f - 1.0f) * 12.0f), nullptr); // whole semitones, -12..12
        else if (what.startsWith ("param:"))
            setParam (getChannelProcessor (id), what.fromFirstOccurrenceOf ("param:", false, false));
    }
    else if (target.startsWith ("insert:"))
    {
        const auto rest = target.fromFirstOccurrenceOf ("insert:", false, false);
        const int index = rest.upToFirstOccurrenceOf ("/", false, false).getIntValue();
        const auto what = rest.fromFirstOccurrenceOf ("/", false, false);
        auto ins = view.getInsert (index);
        if (what == "volume" && ins.isValid())
            ins.setVolume (v, nullptr);
        else if (what == "pan" && ins.isValid())
            ins.setPan (v * 2.0f - 1.0f, nullptr);
        else if (what.startsWith ("slot:") && what.contains ("/param:"))
            setParam (getSlotProcessor (index, what.fromFirstOccurrenceOf ("slot:", false, false).getIntValue()),
                      what.fromFirstOccurrenceOf ("/param:", false, false));
    }
}
} // namespace syntra
