#pragma once

#include "ui/Preferences.h"
#include "ui/PrimaryButton.h"
#include "ui/Theme.h"

#include <functional>
#include <memory>
#include <vector>

namespace syntra
{
class WelcomeView final : public juce::Component, private juce::Timer
{
public:
    enum class Page
    {
        Look,
        Keys,
        Reports,
        Guide
    };

    explicit WelcomeView (const Preferences& preferences, bool asksOnlyForReports = false);
    ~WelcomeView() override;

    std::function<void (const Preferences&, bool startsGuide)> onFinished;

    Page getPage() const { return page; }
    const Preferences& getPreferences() const { return preferences; }
    void chooseTheme (const juce::String& id);
    void chooseKeymap (Keymap keymap);
    void setSendsReports (bool shouldSend);
    void next();
    void back();
    void finish (bool startsGuide);
    void skipAnimations();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    class Choice;
    class PageView;

    void timerCallback() override;
    void showPage (Page newPage);
    void placePages();
    void refresh();
    void chooseOther();

    Preferences preferences;
    bool asksOnlyForReports = false;
    Page page = Page::Look;
    std::vector<std::unique_ptr<PageView>> pages;
    PrimaryButton nextButton;
    juce::TextButton backButton;
    juce::TextButton skipButton;
    juce::ToggleButton reportsSwitch;
    juce::Rectangle<int> dotsArea;
    juce::uint32 openedAt = juce::Time::getMillisecondCounter();
    juce::uint32 slideStart = 0;
    float slideFrom = 0.0f;
    float position = 0.0f;
    bool finished = false;
};
} // namespace syntra
