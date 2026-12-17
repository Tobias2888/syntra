#include "ui/PluginView.h"

#include "engine/BuiltinProcessor.h"
#include "ui/PluginLibrary.h"

namespace syntra
{
namespace
{
    constexpr int kHeaderHeight = 38;
    constexpr int kMargin = 8;
    constexpr int kRefreshRate = 10;
    constexpr int kAttemptsUntilMissing = 8;
    constexpr juce::uint32 kSettleMs = 400;
    constexpr int kMessageWidth = 460;
    constexpr int kMessageHeight = 150;
    constexpr int kSmallestSide = 120;
} // namespace

PluginView::PluginView (UiContext& c, const ProcessorPlace& p)
    : ProcessorView (c, p)
    , state (c.project.getState())
    , power (TRANS ("Effect on or off"), themeMeter)
    , mix (c, TRANS ("Effect mix"), {0.0, 1.0}, 1.0)
    , ownPresets (
          c, *this,
          {[this] { return type; }, [this] { return getProcessorName (type); }, [this] { return captureProcessor (context, place); },
           [this] (const juce::XmlElement& preset)
           {
               storeChanges();
               applyProcessor (context, place, preset);
               storedState = processor != nullptr ? encodeProcessorState (*processor) : juce::String();
               changed = false;
           },
           [this] { return juce::Rectangle<int> (kMargin + 60, 6, juce::jmin (230, getWidth() - kMargin * 2 - 152), kHeaderHeight - 12); },
           true})
{
    if (isEffect())
    {
        owner = findSlot().getTree();
        type = findSlot().getProcessorType();
    }
    else
    {
        owner = context.project.findChannel (place.channelId).getTree();
        type = context.project.findChannel (place.channelId).getProcessorType();
    }
    power.onPress = [this] (bool)
    {
        Slot slot = findSlot();
        slot.setBypassed (!slot.isBypassed(), context.beginEdit (TRANS ("Bypass effect")));
    };
    mix.textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (value * 100.0)) + "%"; };
    mix.onEdit = [this] (float value, juce::UndoManager* undo) { findSlot().setMix (value, undo); };
    mixLabel.setText (TRANS ("Mix"), juce::dontSendNotification);
    mixLabel.setFont (juce::FontOptions (12.0f));
    mixLabel.setJustificationType (juce::Justification::centredRight);
    for (juce::Component* child : std::initializer_list<juce::Component*>{&power, &mix, &mixLabel})
    {
        addChildComponent (child);
        child->setVisible (isEffect());
    }

    ownPresets.getButton().setVisible (isEffect());
    state.addListener (&watcher);
    attach();
    modelChanged();
    startTimerHz (kRefreshRate);
}

PluginView::~PluginView()
{
    stopTimer();
    state.removeListener (&watcher);
    detach();
}

Slot PluginView::findSlot() const
{
    const MixerInsert insert = context.project.getInsert (place.insert);
    return insert.isValid() ? insert.getSlot (place.slot) : Slot();
}

bool PluginView::stillExists() const { return owner.isValid() && owner.getRoot() == state && owner[ids::processorType].toString() == type; }

juce::AudioProcessor* PluginView::findProcessor() const
{
    juce::AudioProcessor* found =
        isEffect() ? context.engine.getSlotProcessor (place.insert, place.slot) : context.engine.getChannelProcessor (place.channelId);
    const juce::AudioPluginInstance* plugin = dynamic_cast<juce::AudioPluginInstance*> (found);
    return plugin != nullptr ? found : nullptr;
}

void PluginView::attach()
{
    processor = stillExists() ? findProcessor() : nullptr;
    if (processor == nullptr)
        return;

    editor.reset (processor->createEditorAndMakeActive());
    if (editor == nullptr)
    {
        editor = std::make_unique<juce::GenericAudioProcessorEditor> (*processor);
    }
    storedState = encodeProcessorState (*processor);
    changed = false;
    processor->addListener (this);
    editor->addComponentListener (this);
    addAndMakeVisible (*editor);
    resized();
}

void PluginView::detach()
{
    if (editor != nullptr)
    {
        editor->removeComponentListener (this);
    }
    if (processor != nullptr)
    {
        processor->removeListener (this);
    }
    editor = nullptr;
    processor = nullptr;
}

void PluginView::audioProcessorParameterChanged (juce::AudioProcessor*, int, float)
{
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        changedAt = juce::Time::getMillisecondCounter();
        changed = true;
    }
}

void PluginView::audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details)
{
    changed = changed || details.nonParameterStateChanged || details.programChanged;
}

void PluginView::storeChanges()
{
    if (!changed.exchange (false) || processor == nullptr || !stillExists())
        return;

    const juce::String before = std::exchange (storedState, encodeProcessorState (*processor));
    if (storedState != before && storedState != owner[ids::processorState].toString())
    {
        changeProcessorState (context, place, before, storedState, context.beginEdit (TRANS ("Change plugin settings")));
    }
}

void PluginView::RemovalWatcher::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& property)
{
    if (property == ids::processorType)
    {
        view.detachIfGone();
    }
}

void PluginView::detachIfGone()
{
    if (!stillExists())
    {
        detach();
    }
}

void PluginView::timerCallback()
{
    if (processor == nullptr && stillExists())
    {
        ++numAttempts;
        attach();
        if (processor != nullptr)
        {
            juce::NullCheckedInvocation::invoke (onSizeNeeded);
        }
        repaint();
        return;
    }
    if (changed && !juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown() &&
        juce::Time::getMillisecondCounter() - changedAt > kSettleMs)
    {
        storeChanges();
    }
}

void PluginView::modelChanged()
{
    if (!stillExists())
    {
        detach();
        juce::NullCheckedInvocation::invoke (onRemoved);
        return;
    }

    juce::NullCheckedInvocation::invoke (onTitleChanged);
    if (isEffect())
    {
        power.setToggleState (!findSlot().isBypassed(), juce::dontSendNotification);
        mix.showValue (findSlot().getMix());
    }
}

juce::String PluginView::getTitle() const
{
    const MixerInsert insert = isEffect() ? context.project.getInsert (place.insert) : MixerInsert();
    const Channel channel = isEffect() ? Channel() : context.project.findChannel (place.channelId);
    const juce::String name = getProcessorName (type);
    const juce::String where = insert.isValid() ? insert.getName() : (channel.isValid() ? channel.getName() : juce::String());
    return where.isEmpty() || where == name ? name : name + " - " + where;
}

bool PluginView::isResizable() const { return editor != nullptr && editor->isResizable(); }

juce::Rectangle<int> PluginView::getEditorArea() const { return getLocalBounds().withTrimmedTop (isEffect() ? kHeaderHeight : 0); }

juce::Rectangle<int> PluginView::getPreferredSize()
{
    const int header = isEffect() ? kHeaderHeight : 0;
    if (editor == nullptr)
        return {kMessageWidth, kMessageHeight + header};

    return {juce::jmax (kSmallestSide, editor->getWidth()), juce::jmax (kSmallestSide, editor->getHeight()) + header};
}

juce::Rectangle<int> PluginView::getSmallestSize()
{
    if (!isResizable() || editor->getConstrainer() == nullptr)
        return getPreferredSize();

    const juce::ComponentBoundsConstrainer& limits = *editor->getConstrainer();
    return {juce::jmax (kSmallestSide, limits.getMinimumWidth()),
            juce::jmax (kSmallestSide, limits.getMinimumHeight()) + (isEffect() ? kHeaderHeight : 0)};
}

void PluginView::componentMovedOrResized (juce::Component&, bool, bool wasResized)
{
    if (wasResized && !layingOut)
    {
        juce::NullCheckedInvocation::invoke (onSizeNeeded);
    }
}

void PluginView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    if (editor != nullptr)
        return;

    const bool isMissing = numAttempts >= kAttemptsUntilMissing;
    juce::Rectangle<int> area = getEditorArea().reduced (kMargin * 2);
    g.setColour (findColour (isMissing ? themeWarning : themeText));
    g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    g.drawFittedText (isMissing ? getProcessorName (type) + ": " + TRANS ("Plugin not found") : TRANS ("Loading the plugin..."),
                      area.removeFromTop (34), juce::Justification::centredLeft, 1);
    if (isMissing)
    {
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (13.0f));
        g.drawFittedText (TRANS ("It could not be loaded on this computer. Its settings stay in the song, so it works again as soon as you "
                                 "install it and open the song once more."),
                          area, juce::Justification::topLeft, 5);
    }
}

void PluginView::resized()
{
    if (isEffect())
    {
        juce::Rectangle<int> header = getLocalBounds().withHeight (kHeaderHeight).reduced (kMargin, 0);
        power.setBounds (header.removeFromLeft (24).withSizeKeepingCentre (20, 20));
        header.removeFromLeft (6);
        ownPresets.getButton().setBounds (header.removeFromLeft (24).withSizeKeepingCentre (24, 26));
        mix.setBounds (header.removeFromRight (32).withSizeKeepingCentre (32, 32));
        mixLabel.setBounds (header.removeFromRight (60));
    }
    if (editor == nullptr)
        return;

    const juce::ScopedValueSetter<bool> scope (layingOut, true);
    const juce::Rectangle<int> area = getEditorArea();
    if (isResizable() && !area.isEmpty())
    {
        editor->setBounds (area);
        return;
    }

    editor->setTopLeftPosition (area.getTopLeft());
}
} // namespace syntra
