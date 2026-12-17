#include "engine/AudioDevices.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
class FakeDeviceType final : public juce::AudioIODeviceType
{
public:
    FakeDeviceType() : AudioIODeviceType ("Fake") {}

    void scanForDevices() override {}
    juce::StringArray getDeviceNames (bool isInput) const override { return isInput ? inputs : outputs; }
    int getDefaultDeviceIndex (bool isInput) const override { return isInput ? 0 : defaultOutput; }
    int getIndexOfDevice (juce::AudioIODevice*, bool) const override { return 1; }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    juce::AudioIODevice* createDevice (const juce::String& output, const juce::String& input) override
    {
        opened = {output, input};
        return nullptr;
    }

    juce::StringArray outputs{"Speakers", "Headphones"};
    juce::StringArray inputs{"Microphone"};
    juce::StringArray opened;
    int defaultOutput = 1;
};
} // namespace

TEST_CASE ("System default is the first device and opens the system's device", "[engine][audiodevices]")
{
    std::unique_ptr<FakeDeviceType> owned = std::make_unique<FakeDeviceType>();
    FakeDeviceType& fake = *owned;
    const juce::String name = SystemDefaultDeviceType::getDefaultName();
    SystemDefaultDeviceType type (std::move (owned), false);

    CHECK (type.getDeviceNames (false) == juce::StringArray{name, "Speakers", "Headphones"});
    CHECK (type.getDeviceNames (true) == juce::StringArray{name, "Microphone"});
    CHECK (type.getDefaultDeviceIndex (false) == 0);
    CHECK (type.getIndexOfDevice (nullptr, false) == 2);

    type.createDevice (name, name);
    CHECK (fake.opened == juce::StringArray{"Headphones", "Microphone"});
    fake.defaultOutput = 0;
    type.createDevice (name, {});
    CHECK (fake.opened == juce::StringArray{"Speakers", ""});
    type.createDevice ("Headphones", {});
    CHECK (fake.opened == juce::StringArray{"Headphones", ""});

    fake.inputs.clear();
    CHECK (type.getDeviceNames (true).isEmpty());
}

TEST_CASE ("A driver entry that only means the default is not listed twice", "[engine][audiodevices]")
{
    const SystemDefaultDeviceType type (std::make_unique<FakeDeviceType>(), true);
    CHECK (type.getDeviceNames (false) == juce::StringArray{SystemDefaultDeviceType::getDefaultName(), "Speakers"});
    CHECK (type.isHidden ("Headphones", false));
    CHECK_FALSE (type.isHidden ("Speakers", false));
    CHECK_FALSE (type.isHidden ({}, true));
}

TEST_CASE ("The saved audio state does not depend on the language", "[engine][audiodevices]")
{
    juce::XmlElement state ("DEVICESETUP");
    state.setAttribute ("audioOutputDeviceName", SystemDefaultDeviceType::getDefaultName());
    state.setAttribute ("audioInputDeviceName", "Microphone");
    const juce::XmlElement saved = toPortableAudioState (state);
    CHECK (saved.getStringAttribute ("audioOutputDeviceName") == "System default");
    CHECK (saved.getStringAttribute ("audioInputDeviceName") == "Microphone");
    CHECK (fromPortableAudioState (saved).isEquivalentTo (&state, true));
}

TEST_CASE ("The real devices open with the system default", "[.][audiohardware]")
{
    AudioDevices devices;
    juce::XmlElement old ("DEVICESETUP");
    old.setAttribute ("deviceType", "ALSA");
    old.setAttribute ("audioOutputDeviceName", "Playback/recording through the PulseAudio sound server");
    old.setAttribute ("audioInputDeviceName", "");
    old.setAttribute ("audioDeviceRate", 44100.0);
    old.setAttribute ("audioDeviceBufferSize", 1024);
    CHECK (restoreAudio (devices, &old).isEmpty());
    REQUIRE (devices.getCurrentAudioDevice() != nullptr);
    const juce::AudioDeviceManager::AudioDeviceSetup setup = devices.getAudioDeviceSetup();
    CHECK (setup.outputDeviceName == SystemDefaultDeviceType::getDefaultName());
    CHECK (setup.inputDeviceName == SystemDefaultDeviceType::getDefaultName());
    CHECK (setup.bufferSize == 1024);
    for (const bool isInput : {false, true})
    {
        UNSCOPED_INFO (devices.getCurrentDeviceTypeObject()->getDeviceNames (isInput).joinIntoString (" | "));
    }
    CHECK (devices.getCurrentDeviceTypeObject()->getDeviceNames (false)[0] == SystemDefaultDeviceType::getDefaultName());
}
