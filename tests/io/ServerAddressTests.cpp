#include "io/CrashReports.h"
#include "io/ServerAddress.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

TEST_CASE ("The server is the default one unless another is set", "[io][server]")
{
    CHECK (io::createServerAddress ({}) == "https://syntra.tobias.hofinga.at");
    CHECK (io::createServerAddress ("  ") == "https://syntra.tobias.hofinga.at");
    CHECK (io::createServerAddress ("music.example.org") == "https://music.example.org");
    CHECK (io::createServerAddress (" music.example.org:8443/ ") == "https://music.example.org:8443");
    CHECK (io::createServerAddress ("https://example.org/syntra/") == "https://example.org/syntra");
    CHECK (io::createServerAddress ("http://127.0.0.1:8080") == "http://127.0.0.1:8080");
}

TEST_CASE ("Crash reports go to the chosen server", "[io][server]")
{
    const juce::String variable = juce::SystemStats::getEnvironmentVariable (io::kServerVariable, {});
    CHECK (io::getServerAddress() == io::createServerAddress (variable));
    CHECK (io::CrashReports::getDefaultAddress() == io::getServerAddress() + "/v1/crash");

    const juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-no-reports");
    CHECK (io::CrashReports (folder, io::createServerAddress ("example.org") + "/v1/crash").hasAddress());
    CHECK_FALSE (io::CrashReports (folder, io::createServerAddress ("http://example.org") + "/v1/crash").hasAddress());
}
