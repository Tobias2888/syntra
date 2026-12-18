#pragma once

#include "ui/GuideOverlay.h"

namespace syntra
{
class MainComponent;
class StartPage;

struct GuideActions
{
    std::function<void()> showStart;
    std::function<void()> showSong;
    std::function<MainComponent*()> findSong;
    bool spacePauses = true;
};

std::unique_ptr<GuideOverlay> createQuickGuide (juce::Component& window, StartPage& startPage, GuideActions actions);
} // namespace syntra
