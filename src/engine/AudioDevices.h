#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

namespace syntra
{
class SystemDefaultDeviceType final : public juce::AudioIODeviceType, private juce::AudioIODeviceType::Listener
{
public:
    SystemDefaultDeviceType (std::unique_ptr<juce::AudioIODeviceType> type, bool hidesDefaultDevice);
    ~SystemDefaultDeviceType() override;

    static juce::String getDefaultName();

    juce::String findDefaultDevice (bool isInput) const;
    bool isHidden (const juce::String& deviceName, bool isInput) const;

    void scanForDevices() override { inner->scanForDevices(); }
    juce::StringArray getDeviceNames (bool wantInputNames) const override;
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* device, bool asInput) const override;
    bool hasSeparateInputsAndOutputs() const override { return inner->hasSeparateInputsAndOutputs(); }
    juce::AudioIODevice* createDevice (const juce::String& outputDeviceName, const juce::String& inputDeviceName) override;

private:
    void audioDeviceListChanged() override { callDeviceChangeListeners(); }
    juce::String resolve (const juce::String& deviceName, bool isInput) const;

    std::unique_ptr<juce::AudioIODeviceType> inner;
    bool hidesDefault;
};

class AudioDevices final : public juce::AudioDeviceManager, private juce::Timer
{
public:
    void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& types) override;
    void followSystemDefault();

private:
    void timerCallback() override { followSystemDefault(); }

    juce::String knownType;
    juce::String knownOutput;
    juce::String knownInput;
};

juce::String openDefaultAudio (juce::AudioDeviceManager& devices);
juce::String restoreAudio (juce::AudioDeviceManager& devices, const juce::XmlElement* saved);
juce::XmlElement toPortableAudioState (const juce::XmlElement& state);
juce::XmlElement fromPortableAudioState (const juce::XmlElement& state);
} // namespace syntra
