#include "engine/AudioDevices.h"

namespace syntra
{
namespace
{
    constexpr int kFollowIntervalMs = 2000;
    constexpr int kNumChannels = 2;
    constexpr const char* kPortableName = "System default";
    constexpr const char* kOutputAttribute = "audioOutputDeviceName";
    constexpr const char* kInputAttribute = "audioInputDeviceName";

    juce::XmlElement renameDevices (const juce::XmlElement& state, const juce::String& from, const juce::String& to)
    {
        juce::XmlElement renamed (state);
        for (const char* attribute : {kOutputAttribute, kInputAttribute})
        {
            if (renamed.getStringAttribute (attribute) == from)
            {
                renamed.setAttribute (attribute, to);
            }
        }
        return renamed;
    }

    juce::XmlElement replaceHiddenDevices (juce::AudioDeviceManager& devices, const juce::XmlElement& saved)
    {
        juce::XmlElement state (saved);
        for (juce::AudioIODeviceType* type : devices.getAvailableDeviceTypes())
        {
            const SystemDefaultDeviceType* wrapper = dynamic_cast<const SystemDefaultDeviceType*> (type);
            if (wrapper == nullptr || type->getTypeName() != state.getStringAttribute ("deviceType"))
                continue;

            if (wrapper->isHidden (state.getStringAttribute (kOutputAttribute), false))
            {
                state.setAttribute (kOutputAttribute, SystemDefaultDeviceType::getDefaultName());
                if (state.getStringAttribute (kInputAttribute).isEmpty() && !type->getDeviceNames (true).isEmpty())
                {
                    state.setAttribute (kInputAttribute, SystemDefaultDeviceType::getDefaultName());
                }
            }
            if (wrapper->isHidden (state.getStringAttribute (kInputAttribute), true))
            {
                state.setAttribute (kInputAttribute, SystemDefaultDeviceType::getDefaultName());
            }
        }
        return state;
    }

    juce::String openWithoutInput (juce::AudioDeviceManager& devices, const juce::String& error)
    {
        juce::AudioIODeviceType* type = devices.getCurrentDeviceTypeObject();
        if (devices.getCurrentAudioDevice() != nullptr || type == nullptr)
            return error;

        const juce::StringArray names = type->getDeviceNames (false);
        if (names.isEmpty())
            return error;

        juce::AudioDeviceManager::AudioDeviceSetup setup;
        setup.outputDeviceName = names[juce::jmax (0, type->getDefaultDeviceIndex (false))];
        return devices.setAudioDeviceSetup (setup, false);
    }
} // namespace

SystemDefaultDeviceType::SystemDefaultDeviceType (std::unique_ptr<juce::AudioIODeviceType> type, bool hidesDefaultDevice)
    : AudioIODeviceType (type->getTypeName()), inner (std::move (type)), hidesDefault (hidesDefaultDevice)
{
    inner->addListener (this);
}

SystemDefaultDeviceType::~SystemDefaultDeviceType() { inner->removeListener (this); }

juce::String SystemDefaultDeviceType::getDefaultName()
{
    static const juce::String name = TRANS ("System default");
    return name;
}

juce::String SystemDefaultDeviceType::findDefaultDevice (bool isInput) const
{
    return inner->getDeviceNames (isInput)[inner->getDefaultDeviceIndex (isInput)];
}

bool SystemDefaultDeviceType::isHidden (const juce::String& deviceName, bool isInput) const
{
    return hidesDefault && deviceName.isNotEmpty() && deviceName == findDefaultDevice (isInput);
}

juce::StringArray SystemDefaultDeviceType::getDeviceNames (bool wantInputNames) const
{
    juce::StringArray names = inner->getDeviceNames (wantInputNames);
    if (names.isEmpty())
        return names;

    if (hidesDefault)
    {
        names.remove (inner->getDefaultDeviceIndex (wantInputNames));
    }
    names.insert (0, getDefaultName());
    return names;
}

int SystemDefaultDeviceType::getIndexOfDevice (juce::AudioIODevice* device, bool asInput) const
{
    const int index = inner->getIndexOfDevice (device, asInput);
    if (index < 0)
        return -1;

    return juce::jmax (0, getDeviceNames (asInput).indexOf (inner->getDeviceNames (asInput)[index]));
}

juce::String SystemDefaultDeviceType::resolve (const juce::String& deviceName, bool isInput) const
{
    return deviceName == getDefaultName() ? findDefaultDevice (isInput) : deviceName;
}

juce::AudioIODevice* SystemDefaultDeviceType::createDevice (const juce::String& outputDeviceName, const juce::String& inputDeviceName)
{
    return inner->createDevice (resolve (outputDeviceName, false), resolve (inputDeviceName, true));
}

void AudioDevices::createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& types)
{
    AudioDeviceManager::createAudioDeviceTypes (types);
    for (int i = 0; i < types.size(); ++i)
    {
        const juce::String name = types[i]->getTypeName();
        if (!types[i]->hasSeparateInputsAndOutputs() || name == "JACK")
            continue;

        std::unique_ptr<juce::AudioIODeviceType> type (types[i]);
        types.set (i, new SystemDefaultDeviceType (std::move (type), name == "ALSA"), false);
    }
    startTimer (kFollowIntervalMs);
}

void AudioDevices::followSystemDefault()
{
    const SystemDefaultDeviceType* type = dynamic_cast<const SystemDefaultDeviceType*> (getCurrentDeviceTypeObject());
    if (type == nullptr || getCurrentAudioDevice() == nullptr)
        return;

    const bool sameType = std::exchange (knownType, type->getTypeName()) == type->getTypeName();
    const juce::String output = type->findDefaultDevice (false);
    const juce::String input = type->findDefaultDevice (true);
    const bool outputChanged = std::exchange (knownOutput, output) != output;
    const bool inputChanged = std::exchange (knownInput, input) != input;
    const AudioDeviceSetup setup = getAudioDeviceSetup();
    const juce::String defaultName = SystemDefaultDeviceType::getDefaultName();
    const bool isAffected =
        (outputChanged && setup.outputDeviceName == defaultName) || (inputChanged && setup.inputDeviceName == defaultName);
    if (!sameType || !isAffected)
        return;

    closeAudioDevice();
    restartLastAudioDevice();
    openWithoutInput (*this, {});
}

juce::String openDefaultAudio (juce::AudioDeviceManager& devices)
{
    return openWithoutInput (devices, devices.initialiseWithDefaultDevices (kNumChannels, kNumChannels));
}

juce::String restoreAudio (juce::AudioDeviceManager& devices, const juce::XmlElement* saved)
{
    if (saved == nullptr)
        return openDefaultAudio (devices);

    const juce::XmlElement state = replaceHiddenDevices (devices, *saved);
    const bool hasDevice = state.getStringAttribute (kOutputAttribute).isNotEmpty() || state.getStringAttribute (kInputAttribute).isNotEmpty();
    const juce::String error = devices.initialise (kNumChannels, kNumChannels, &state, true);
    return hasDevice ? openWithoutInput (devices, error) : error;
}

juce::XmlElement toPortableAudioState (const juce::XmlElement& state)
{
    return renameDevices (state, SystemDefaultDeviceType::getDefaultName(), kPortableName);
}

juce::XmlElement fromPortableAudioState (const juce::XmlElement& state)
{
    return renameDevices (state, kPortableName, SystemDefaultDeviceType::getDefaultName());
}
} // namespace syntra
