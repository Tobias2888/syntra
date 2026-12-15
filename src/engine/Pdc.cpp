#include "engine/Renderer.h"

namespace syntra
{
void computeDelayCompensation (RenderSnapshot& snap)
{
    const size_t n = snap.inserts.size();
    std::vector<int> outLatency (n, 0);
    std::vector<int> inLatency (n, 0);

    for (auto& ins : snap.inserts)
    {
        ins.latency = 0;
        for (auto& slot : ins.slots)
            ins.latency += slot.latency;
    }
    for (auto& ch : snap.channels)
        inLatency[(size_t) ch.insertPos] = juce::jmax (inLatency[(size_t) ch.insertPos], ch.latency);

    // insertOrder has sources before targets (master last), so a source's output latency is final before
    // any target looks at it
    for (int pos : snap.insertOrder)
    {
        auto& ins = snap.inserts[(size_t) pos];
        for (auto& [source, gain] : ins.sidechainSources)
            inLatency[(size_t) pos] = juce::jmax (inLatency[(size_t) pos], outLatency[(size_t) source]);
        ins.inputLatency = inLatency[(size_t) pos];
        outLatency[(size_t) pos] = ins.inputLatency + ins.latency;
        for (auto& [target, gain] : ins.sends)
            inLatency[(size_t) target] = juce::jmax (inLatency[(size_t) target], outLatency[(size_t) pos]);
    }

    for (auto& ch : snap.channels)
        ch.pdc.prepare (snap.inserts[(size_t) ch.insertPos].inputLatency - ch.latency);

    for (size_t pos = 0; pos < n; ++pos)
    {
        auto& ins = snap.inserts[pos];
        ins.sendPdc.resize (ins.sends.size());
        for (size_t i = 0; i < ins.sends.size(); ++i)
        {
            ins.sendPdc[i].prepare (snap.inserts[(size_t) ins.sends[i].first].inputLatency - outLatency[pos]);
            if (ins.sendPdc[i].isActive() && ins.delayed.getNumSamples() == 0)
                ins.delayed.setSize (2, snap.maxBlockSize);
        }
        ins.sidechainPdc.resize (ins.sidechainSources.size());
        for (size_t i = 0; i < ins.sidechainSources.size(); ++i)
        {
            ins.sidechainPdc[i].prepare (ins.inputLatency - outLatency[(size_t) ins.sidechainSources[i].first]);
            if (ins.sidechainPdc[i].isActive() && ins.delayed.getNumSamples() == 0)
                ins.delayed.setSize (2, snap.maxBlockSize);
        }
        ins.clipPdc.prepare (ins.inputLatency);
        if (ins.clipPdc.isActive())
            ins.clipInput.setSize (2, snap.maxBlockSize);
        for (auto& slot : ins.slots)
            slot.dryPdc.prepare (slot.mix < 0.999f ? slot.latency : 0);
    }
    snap.outputLatency = outLatency.empty() ? 0 : outLatency[0];
}
} // namespace syntra
