#pragma once

#include "ui/PrimaryButton.h"

#include <functional>
#include <memory>
#include <vector>

namespace syntra
{
struct GuideStep
{
    struct Key
    {
        juce::String keys;
        juce::String label;
    };

    juce::String title;
    juce::String text;
    std::vector<Key> keys = {};
    juce::String task = {};
    bool allowsClicks = false;
    bool isPraised = true;
    std::function<juce::Rectangle<int>()> getArea = {};
    std::function<juce::Rectangle<int>()> getClickArea = {};
    std::function<juce::Rectangle<int>()> getFreeArea = {};
    std::function<void()> enter = {};
    std::function<void()> leave = {};
    std::function<bool()> isDone = {};
    std::function<bool()> hasOwnFrame = {};
    std::function<bool (const juce::KeyPress&)> tryKey = {};
};

class GuideOverlay final : public juce::Component, private juce::Timer
{
public:
    explicit GuideOverlay (std::vector<GuideStep> steps);
    ~GuideOverlay() override;

    std::function<void()> onFinished;

    void start();
    void next();
    void back();
    void finish();
    bool isWaitingForTask() const { return needsTask && doneAt == 0; }
    int getStepIndex() const { return index; }
    const GuideStep& getStep() const { return steps[static_cast<size_t> (index)]; }
    juce::Rectangle<int> getBubbleArea() const;
    void update();
    void skipAnimations();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool hitTest (int x, int y) override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    class Bubble;

    void timerCallback() override;
    void showStep (int newIndex);
    void leaveStep();
    void placeBubble();
    void moveSpotlight();
    void holdFocus();
    juce::Rectangle<float> getTargetArea() const;
    juce::Rectangle<int> getFreeArea() const;
    juce::Rectangle<float> getMarkerArea() const;
    void paintMarker (juce::Graphics& g) const;
    bool allowsClickAt (juce::Point<int> position) const;

    std::vector<GuideStep> steps;
    std::unique_ptr<Bubble> bubble;
    int index = -1;
    bool wasDone = false;
    bool needsTask = false;
    bool finished = false;
    juce::uint32 stepStart = 0;
    juce::uint32 doneAt = 0;
    juce::uint32 openedAt = 0;
    juce::Rectangle<float> origin;
    juce::Rectangle<float> target;
    juce::Rectangle<float> spotlight;
    float shade = 0.0f;
    float pulse = 1.0f;
    juce::Rectangle<float> marker;
    juce::Rectangle<int> freeArea;
    bool showsSpotlight = true;
};
} // namespace syntra
