#pragma once

#include "ui/Controls.h"
#include "ui/Icons.h"
#include "ui/ProcessorEdit.h"

namespace syntra
{
inline const juce::String kTrackPresets{"Mixer tracks"};

void setPresetFolder (const juce::File& folder);
juce::File getPresetFolder();
juce::StringArray getUserPresets (const juce::String& kind);
juce::String findFreePresetName (const juce::String& kind, const juce::String& name);
bool saveUserPreset (const juce::String& kind, const juce::String& name, const juce::XmlElement& preset);
std::unique_ptr<juce::XmlElement> loadUserPreset (const juce::String& kind, const juce::String& name);
bool deleteUserPreset (const juce::String& kind, const juce::String& name);

std::unique_ptr<juce::XmlElement> captureProcessor (UiContext& context, const ProcessorPlace& place);
void applyProcessor (UiContext& context, const ProcessorPlace& place, const juce::XmlElement& preset);
std::unique_ptr<juce::XmlElement> captureTrack (UiContext& context, int insertIndex);
void applyTrack (UiContext& context, int insertIndex, const juce::XmlElement& preset);

class PresetMenu final
{
public:
    struct Source
    {
        std::function<juce::String()> getKind;
        std::function<juce::String()> getName;
        std::function<std::unique_ptr<juce::XmlElement>()> capture;
        std::function<void (const juce::XmlElement&)> apply;
        std::function<juce::Rectangle<int>()> getNameArea;
        bool opensOwnWindow = false;
    };

    PresetMenu (UiContext& context, juce::Component& owner, Source source);

    IconButton& getButton() { return button; }
    juce::PopupMenu createMenu();
    void askForName();
    void save (const juce::String& name);
    void load (const juce::String& name);
    void replace (const juce::String& name);

private:
    void show();
    void write (const juce::String& kind, const juce::String& name, const juce::XmlElement* preset);
    void remove (const juce::String& name);
    void confirm (const juce::String& title, const juce::String& message, const juce::String& action, std::function<void()> onConfirmed);

    UiContext& context;
    juce::Component& owner;
    Source source;
    IconButton button;
    NameEditor nameEditor;
};
} // namespace syntra
