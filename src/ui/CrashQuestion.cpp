#include "ui/CrashQuestion.h"

namespace syntra
{
namespace
{
    constexpr int kWidth = 480;
    constexpr int kHeight = 250;
    constexpr int kMargin = 22;
    constexpr int kButtonHeight = 34;
    constexpr int kButtonWidth = 130;
    constexpr int kBoxHeight = 28;

    class QuestionWindow final : public juce::DialogWindow
    {
    public:
        QuestionWindow (juce::Component& centre, std::unique_ptr<CrashQuestion> question)
            : DialogWindow (TRANS ("Send crash report?"), centre.findColour (themePanel), true, true)
        {
            setContentOwned (question.release(), true);
            setUsingNativeTitleBar (true);
            setAssociatedComponent (&centre);
            centreAroundComponent (&centre, getWidth(), getHeight());
        }

        void closeButtonPressed() override { static_cast<CrashQuestion*> (getContentComponent())->answer (false); }

        bool escapeKeyPressed() override
        {
            closeButtonPressed();
            return true;
        }
    };
} // namespace

CrashQuestion::CrashQuestion (std::function<void (const Answer&)> newOnAnswer)
    : onAnswer (std::move (newOnAnswer))
    , alwaysBox (TRANS ("Always send crash reports when SYNTRA crashes"))
    , neverBox (TRANS ("Don't show this again"))
    , refuseButton (TRANS ("Don't send"))
    , sendButton (TRANS ("Send"))
{
    setOpaque (true);
    for (juce::Component* child : std::initializer_list<juce::Component*>{&alwaysBox, &neverBox, &refuseButton, &sendButton})
    {
        addAndMakeVisible (child);
    }
    alwaysBox.onClick = [this] { refresh(); };
    sendButton.onClick = [this] { answer (true); };
    refuseButton.onClick = [this] { answer (false); };
    setSize (kWidth, kHeight);
}

std::unique_ptr<juce::DialogWindow> CrashQuestion::createWindow (juce::Component& centre, std::function<void (const Answer&)> onAnswer)
{
    return std::make_unique<QuestionWindow> (centre, std::make_unique<CrashQuestion> (std::move (onAnswer)));
}

juce::DialogWindow* CrashQuestion::launch (juce::Component& centre, std::function<void (const Answer&)> onAnswer)
{
    juce::DialogWindow* window = createWindow (centre, std::move (onAnswer)).release();
    const juce::Displays::Display* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (centre.getScreenBounds());
    if (display != nullptr)
    {
        window->setCentrePosition (display->userBounds.toNearestInt().getCentre());
    }
    window->setVisible (true);
    window->enterModalState (true, nullptr, true);
    return window;
}

void CrashQuestion::refresh()
{
    const bool isAlways = alwaysBox.getToggleState();
    if (isAlways)
    {
        neverBox.setToggleState (false, juce::dontSendNotification);
    }
    neverBox.setEnabled (!isAlways);
    refuseButton.setEnabled (!isAlways);
}

void CrashQuestion::answer (bool sends)
{
    const std::function<void (const Answer&)> callback = std::exchange (onAnswer, nullptr);
    if (callback == nullptr)
        return;

    callback ({sends, sends && alwaysBox.getToggleState(), !neverBox.getToggleState()});
    juce::DialogWindow* window = findParentComponentOfClass<juce::DialogWindow>();
    if (window != nullptr)
    {
        window->exitModalState (0);
    }
}

void CrashQuestion::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText (TRANS ("SYNTRA crashed last time"), area.removeFromTop (26), juce::Justification::centredLeft);
    area.removeFromTop (4);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (14.0f));
    g.drawFittedText (
        TRANS ("Do you want to send us a short technical report so we can fix the problem? Your songs and sounds are never part "
               "of it."),
        area.removeFromTop (54), juce::Justification::topLeft, 3, 1.0f);
}

void CrashQuestion::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    juce::Rectangle<int> buttons = area.removeFromBottom (kButtonHeight);
    sendButton.setBounds (buttons.removeFromRight (kButtonWidth));
    buttons.removeFromRight (10);
    refuseButton.setBounds (buttons.removeFromRight (kButtonWidth));
    area.removeFromTop (90);
    alwaysBox.setBounds (area.removeFromTop (kBoxHeight));
    neverBox.setBounds (area.removeFromTop (kBoxHeight));
}
} // namespace syntra
