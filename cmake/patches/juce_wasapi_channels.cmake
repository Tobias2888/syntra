# Run in the JUCE folder after its download (see Dependencies.cmake, Windows only).
#
# To find out how many channels an audio device has, JUCE asks the driver about every number of channels from 36 down, in
# seven sample formats. Some drivers (e.g. "THX Spatial Audio") need about 50 ms for each answer, so opening the default
# devices took 15 to 25 seconds, and the window did not react until then. In the shared modes Windows mixes to the channels
# of the device's own format and that is always the answer, so only the exclusive mode has to ask.
set(file modules/juce_audio_devices/native/juce_WASAPI_windows.cpp)
set(original "        if (fallbackNumChannels >= maxNumChannelsToQuery)\n")
set(patched "        if (! isExclusiveMode (deviceMode) || fallbackNumChannels >= maxNumChannelsToQuery)\n")

file(READ ${file} text)
string(REPLACE "\r\n" "\n" text "${text}")
string(FIND "${text}" "${patched}" done)
if(NOT done EQUAL -1)
    return()
endif()
string(FIND "${text}" "${original}" position)
if(position EQUAL -1)
    message(FATAL_ERROR "${file} has changed: check whether JUCE still asks for every number of channels in "
        "queryMaxNumChannels(), then update or remove cmake/patches/juce_wasapi_channels.cmake")
endif()
string(REPLACE "${original}" "${patched}" text "${text}")
file(WRITE ${file} "${text}")
