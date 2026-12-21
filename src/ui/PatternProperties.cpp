#include "ui/PatternProperties.h"

#include "ui/ChannelActions.h"
#include "ui/NotesPanel.h"
#include "ui/ObjectActions.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr int kWidth = 320;
    constexpr int kMargin = 12;
    constexpr int kButtonHeight = 26;
    constexpr int kGap = 8;

    void placePair (juce::Rectangle<int> row, juce::Component& left, juce::Component& right)
    {
        left.setBounds (row.removeFromLeft ((row.getWidth() - kGap) / 2));
        row.removeFromLeft (kGap);
        right.setBounds (row);
    }
} // namespace

PatternHeader::PatternHeader (UiContext& c) : context (c), rackButton (TRANS ("Channel rack")), pianoButton (TRANS ("Piano roll"))
{
    name.setEditable (true);
    name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    name.setTooltip (TRANS ("Click to rename the pattern"));
    name.onTextChange = [this]
    {
        const juce::String text = name.getText().trim();
        if (text.isEmpty())
        {
            name.setText (pattern.getName(), juce::dontSendNotification);
            return;
        }
        if (text != pattern.getName())
        {
            pattern.setName (text, context.beginEdit (TRANS ("Rename pattern")));
        }
    };
    colourButton.setTooltip (TRANS ("Colour"));
    colourButton.onClick = [this] { showColours(); };
    rackButton.setTooltip (TRANS ("Open in the channel rack"));
    rackButton.onClick = [this] { open (PanelId::ChannelRack); };
    pianoButton.onClick = [this] { open (PanelId::PianoRoll); };
    addAndMakeVisible (name);
    for (juce::TextButton* button : {&colourButton, &rackButton, &pianoButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }
}

void PatternHeader::setPattern (const Pattern& newPattern)
{
    pattern = newPattern;
    pianoButton.setButtonText (NotesPanel::getTitle (pattern));
    pianoButton.setTooltip (pattern.isSheetMusic() ? TRANS ("Open as sheet music") : TRANS ("Open in the piano roll"));
    if (!name.isBeingEdited())
    {
        name.setText (pattern.getName(), juce::dontSendNotification);
    }
    colourButton.setColour (juce::TextButton::buttonColourId, pattern.getColourValue());
}

void PatternHeader::open (PanelId panel)
{
    UiContext& target = context;
    target.selectPattern (pattern.getId());
    juce::NullCheckedInvocation::invoke (onClose);
    juce::NullCheckedInvocation::invoke (target.showPanel, panel);
}

void PatternHeader::showColours()
{
    const juce::Component::SafePointer<PatternHeader> self (this);
    const std::vector<juce::uint32> colours (kPatternColours.begin(), kPatternColours.end());
    createColourMenu (colours,
                      [self] (juce::Colour colour)
                      {
                          if (self != nullptr)
                          {
                              self->pattern.setColour (colour, self->context.beginEdit (TRANS ("Change colour")));
                          }
                      })
        .showMenuAsync (juce::PopupMenu::Options().withTargetComponent (colourButton));
}

void PatternHeader::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> title = area.removeFromTop (kButtonHeight);
    colourButton.setBounds (title.removeFromRight (30).reduced (0, 3));
    name.setBounds (title.withTrimmedRight (kGap));
    placePair (area.removeFromBottom (kButtonHeight), rackButton, pianoButton);
}

PatternProperties::PatternProperties (UiContext& c, const Pattern& newPattern)
    : ModelView (c), pattern (newPattern), header (c), cloneButton (TRANS ("Clone pattern")), deleteButton (TRANS ("Delete pattern"))
{
    header.onClose = [this] { juce::NullCheckedInvocation::invoke (onClose); };
    cloneButton.onClick = [this]
    {
        context.selectPattern (clonePattern (context.project, pattern, context.beginEdit (TRANS ("Clone pattern"))).getId());
        juce::NullCheckedInvocation::invoke (onClose);
    };
    deleteButton.onClick = [this]
    {
        juce::NullCheckedInvocation::invoke (onClose);
        juce::NullCheckedInvocation::invoke (onDelete);
    };
    addAndMakeVisible (header);
    for (juce::TextButton* button : {&cloneButton, &deleteButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }
    setSize (kWidth, kMargin * 2 + PatternHeader::kHeight + kGap + kButtonHeight);
    modelChanged();
}

PatternProperties::~PatternProperties() = default;

void PatternProperties::modelChanged()
{
    if (!pattern.getTree().getParent().isValid())
    {
        juce::NullCheckedInvocation::invoke (onClose);
        return;
    }

    header.setPattern (pattern);
}

void PatternProperties::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    header.setBounds (area.removeFromTop (PatternHeader::kHeight));
    placePair (area.removeFromBottom (kButtonHeight), cloneButton, deleteButton);
}
} // namespace syntra
