#pragma once

#include "ui/ParameterControls.h"
#include "ui/ProcessorEdit.h"

namespace syntra
{
class PlayHelperView final : public juce::Component, private ParameterHost
{
public:
    explicit PlayHelperView (UiContext& context);

    void setChannel (const juce::String& newChannelId);
    bool isActive() const;
    void toggle();
    bool refresh();
    int arrange (int width);
    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) { sections.addKeyTargets (owner, targets); }
    juce::Component* findControl (const juce::String& parameterId) const { return sections.findControl (parameterId); }

private:
    BuiltinProcessor* getProcessor() const override;
    void beginChange (const juce::String& editName, bool continuesEdit) override;
    void commitChange() override;
    juce::String getTargetOwner() const override { return {}; }

    UiContext& context;
    juce::String channelId;
    juce::String stateBefore;
    ParameterSections sections;
};
} // namespace syntra
