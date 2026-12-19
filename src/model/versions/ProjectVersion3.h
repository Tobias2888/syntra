#pragma once

#include "model/FileFormat.h"

namespace syntra
{
class ProjectVersion3 final : public FileVersion
{
public:
    int getNumber() const override { return 3; }

    juce::Result upgrade (juce::ValueTree& project) const override
    {
        juce::ValueTree uiState = project.getChildWithName ("UI_STATE");
        const bool hadSolo = uiState["channelSolo"].toString().isNotEmpty();
        const juce::StringArray muted = juce::StringArray::fromTokens (uiState["channelSoloMuted"].toString(), " ", "");
        uiState.removeProperty ("channelSolo", nullptr);
        uiState.removeProperty ("channelSoloMuted", nullptr);
        if (!hadSolo)
            return juce::Result::ok();

        for (juce::ValueTree channel : project.getChildWithName ("CHANNELS"))
        {
            channel.setProperty ("mute", muted.contains (channel["id"].toString()), nullptr);
        }
        return juce::Result::ok();
    }
};
} // namespace syntra
