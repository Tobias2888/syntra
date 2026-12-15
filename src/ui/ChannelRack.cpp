#include "ui/ChannelRack.h"

#include "engine/ProcessorRegistry.h"
#include "ui/ChannelActions.h"

namespace syntra
{
namespace
{
    constexpr int kHeaderHeight = 30;
    constexpr int kRowHeight = 26;
    constexpr int kFooterHeight = 30;
    constexpr int kStepsPerPage = 16;
    constexpr int kInfoWidth = 218;
    constexpr int kNameX = 104;
    constexpr int kStepsMargin = 6;
    constexpr float kMaximumStepWidth = 18.0f;
    constexpr float kGroupGap = 4.0f;
    constexpr int kNaturalPageWidth = 304;
    constexpr std::array<juce::uint32, 10> kChannelColours{0xff5fa8d3, 0xffe07a5f, 0xff81b29a, 0xfff2cc8f, 0xffb388eb,
                                                           0xff4ecdc4, 0xffff6b9d, 0xffc7d36f, 0xffff9f43, 0xff8a9ba8};

    int getNumPages (const Pattern& pattern)
    {
        if (!pattern.isValid())
            return 1;

        const juce::int64 pageTicks = kStepTicks * kStepsPerPage;
        return juce::jmax (1, static_cast<int> ((pattern.getLengthTicks() + pageTicks - 1) / pageTicks));
    }
} // namespace

class StepStrip final : public juce::Component, private juce::Timer
{
public:
    StepStrip (UiContext& c, const juce::String& id) : context (c), channelId (id) { startTimerHz (30); }

    void setPage (int newPage, int newNumPages)
    {
        page = newPage;
        numSteps = newNumPages * kStepsPerPage;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        Pattern pattern = context.getSelectedPattern();
        const juce::Colour colour = context.project.findChannel (channelId).getColourValue();
        const std::vector<Note> notes = getNotes (pattern);
        if (!usesSteps (notes))
        {
            paintNotes (g, notes, colour);
            return;
        }

        std::vector<float> velocities (static_cast<size_t> (numSteps), 0.0f);
        for (const Note& note : notes)
        {
            const juce::int64 step = note.getStart() / kStepTicks - page * kStepsPerPage;
            if (step >= 0 && step < numSteps)
            {
                velocities[static_cast<size_t> (step)] = note.getVelocity();
            }
        }

        for (int i = 0; i < numSteps; ++i)
        {
            paintStep (g, i, velocities[static_cast<size_t> (i)], colour);
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        Pattern pattern = context.getSelectedPattern();
        if (!pattern.isValid())
            return;

        context.selectChannel (channelId);
        editable = usesSteps (getNotes (pattern));
        if (!editable)
        {
            juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll);
            return;
        }

        const int step = getStepAt (event.position.x);
        painting = !event.mods.isRightButtonDown() && !findStep (pattern, step).isValid();
        context.beginEdit (TRANS ("Edit steps"));
        setStep (step, painting);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (editable)
        {
            setStep (getStepAt (event.position.x), painting);
        }
    }

private:
    std::vector<Note> getNotes (Pattern& pattern) const
    {
        const NoteList list = pattern.isValid() ? pattern.getNoteList (channelId, false, nullptr) : NoteList();
        return list.isValid() ? list.getNotes() : std::vector<Note>();
    }

    static bool usesSteps (const std::vector<Note>& notes)
    {
        return std::all_of (notes.begin(), notes.end(), [] (const Note& note)
                            { return note.getKey() == kStepKey && note.getLength() == kStepTicks && note.getStart() % kStepTicks == 0; });
    }

    Note findStep (Pattern& pattern, int step) const
    {
        for (const Note& note : getNotes (pattern))
        {
            if (note.getStart() / kStepTicks == step)
                return note;
        }

        return {};
    }

    int getStepAt (float x) const
    {
        const float groupWidth = getStepWidth() * 4.0f + kGroupGap;
        const int group = juce::jlimit (0, numSteps / 4 - 1, static_cast<int> (x / groupWidth));
        const int column = static_cast<int> ((x - static_cast<float> (group) * groupWidth) / getStepWidth());
        return page * kStepsPerPage + group * 4 + juce::jlimit (0, 3, column);
    }

    void setStep (int step, bool on)
    {
        Pattern pattern = context.getSelectedPattern();
        const Note existing = findStep (pattern, step);
        if (existing.isValid() == on || step * kStepTicks >= pattern.getLengthTicks())
            return;

        juce::UndoManager* undo = context.continueEdit();
        NoteList list = pattern.getNoteList (channelId, true, undo);
        if (on)
        {
            list.addNote (step * kStepTicks, kStepTicks, kStepKey, 0.78f, undo);
        }
        else
        {
            list.removeNote (existing, undo);
        }
    }

    float getStepWidth() const
    {
        const float gaps = static_cast<float> (numSteps / 4) * kGroupGap;
        return juce::jlimit (5.0f, kMaximumStepWidth, (static_cast<float> (getWidth()) - gaps) / static_cast<float> (numSteps));
    }

    juce::Rectangle<float> getStepBounds (int column) const
    {
        const float width = getStepWidth();
        const float x = static_cast<float> (column) * width + static_cast<float> (column / 4) * kGroupGap;
        return juce::Rectangle<float> (x, 3.0f, width, static_cast<float> (getHeight()) - 6.0f).reduced (1.0f, 0.0f);
    }

    void paintStep (juce::Graphics& g, int column, float velocity, juce::Colour colour) const
    {
        const juce::Rectangle<float> area = getStepBounds (column);
        const bool alternate = (column / 4) % 2 == 1;
        const juce::Colour off = findColour (themeControl).brighter (alternate ? 0.16f : 0.0f);
        const juce::Colour base = velocity > 0.0f ? colour.withMultipliedBrightness (0.65f + velocity * 0.45f) : off;

        if (velocity > 0.0f)
        {
            g.setColour (colour.withAlpha (0.22f));
            g.fillRoundedRectangle (area.expanded (1.0f), 3.5f);
        }

        g.setGradientFill (juce::ColourGradient::vertical (base.brighter (0.18f), area.getY(), base.darker (0.18f), area.getBottom()));
        g.fillRoundedRectangle (area, 2.5f);
        g.setColour (juce::Colours::white.withAlpha (velocity > 0.0f ? 0.3f : 0.06f));
        g.drawHorizontalLine (juce::roundToInt (area.getY()) + 1, area.getX() + 2.5f, area.getRight() - 2.5f);

        if (column == playingColumn)
        {
            g.setColour (findColour (themeText));
            g.drawRoundedRectangle (area.reduced (0.5f), 2.5f, 1.5f);
        }
    }

    void paintNotes (juce::Graphics& g, const std::vector<Note>& notes, juce::Colour colour) const
    {
        const juce::Rectangle<float> area = getStepBounds (0).getUnion (getStepBounds (numSteps - 1));
        g.setColour (findColour (themeCanvas));
        g.fillRoundedRectangle (area, 3.5f);

        int lowest = 127;
        int highest = 0;
        for (const Note& note : notes)
        {
            lowest = juce::jmin (lowest, note.getKey());
            highest = juce::jmax (highest, note.getKey());
        }

        const float pageTicks = static_cast<float> (kStepTicks * numSteps);
        const float pageStart = static_cast<float> (page * kStepsPerPage * kStepTicks);
        const float noteHeight = juce::jmin (4.0f, (area.getHeight() - 6.0f) / static_cast<float> (highest - lowest + 1));
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area.toNearestInt());
        g.setColour (colour);
        for (const Note& note : notes)
        {
            const float x = area.getX() + (static_cast<float> (note.getStart()) - pageStart) / pageTicks * area.getWidth();
            const float width = static_cast<float> (note.getLength()) / pageTicks * area.getWidth();
            const float range = static_cast<float> (juce::jmax (1, highest - lowest));
            const float proportion = static_cast<float> (highest - note.getKey()) / range;
            const float y = area.getY() + 3.0f + proportion * (area.getHeight() - 6.0f - noteHeight);
            g.fillRect (x, y, juce::jmax (2.0f, width - 1.0f), juce::jmax (1.5f, noteHeight - 0.5f));
        }
    }

    void timerCallback() override
    {
        int column = -1;
        const TransportState transport = context.engine.getTransportState();
        const Pattern pattern = context.getSelectedPattern();
        if (transport.playing && transport.mode == PlayMode::Pattern && pattern.isValid())
        {
            const juce::int64 step = transport.tick % pattern.getLengthTicks() / kStepTicks;
            column = static_cast<int> (step) - page * kStepsPerPage;
        }

        if (column == playingColumn)
            return;

        playingColumn = column;
        repaint();
    }

    UiContext& context;
    juce::String channelId;
    int page = 0;
    int numSteps = kStepsPerPage;
    int playingColumn = -1;
    bool painting = true;
    bool editable = true;
};

class ChannelRow final : public juce::Component
{
public:
    ChannelRow (UiContext& c, const juce::String& id)
        : context (c)
        , channelId (id)
        , mute (TRANS ("Channel on or off (Ctrl+click: solo)"), themeMeter)
        , pan (c, TRANS ("Channel panning"), {-1.0, 1.0}, 0.0)
        , volume (c, TRANS ("Channel volume"), {0.0, 1.0}, 0.8)
        , insert (c, TRANS ("Mixer insert"), {0.0, 32.0}, 1.0, 0.0)
        , steps (c, id)
    {
        mute.onPress = [this] (bool solo)
        {
            if (solo)
            {
                context.toggleChannelSolo (channelId);
                return;
            }

            Channel channel = getChannel();
            channel.setMuted (!channel.isMuted(), context.beginEdit (TRANS ("Mute channel")));
        };
        pan.textFromValueFunction = formatPan;
        pan.onEdit = [this] (float value, juce::UndoManager* undo) { getChannel().setPan (value, undo); };
        volume.textFromValueFunction = formatFader;
        volume.onEdit = [this] (float value, juce::UndoManager* undo) { getChannel().setVolume (value, undo); };
        insert.textFromValueFunction = [] (double value)
        { return value < 1.0 ? juce::String ("M") : juce::String (juce::roundToInt (value)); };
        insert.onEdit = [this] (float value, juce::UndoManager* undo) { getChannel().setMixerInsert (juce::roundToInt (value), undo); };

        name.setFont (juce::FontOptions (12.5f));
        name.setMinimumHorizontalScale (0.8f);
        name.setInterceptsMouseClicks (false, true);
        name.onTextChange = [this] { getChannel().setName (name.getText(), context.beginEdit (TRANS ("Rename channel"))); };

        for (juce::Component* child : std::initializer_list<juce::Component*>{&mute, &pan, &volume, &insert, &name, &steps})
        {
            addAndMakeVisible (child);
        }
    }

    const juce::String& getId() const { return channelId; }

    void rename() { name.showEditor(); }

    void refresh (int page, int numPages)
    {
        const Channel channel = getChannel();
        selected = context.getSelectedChannel() == channel;
        mute.setToggleState (!channel.isMuted(), juce::dontSendNotification);
        pan.showValue (channel.getPan());
        volume.showValue (channel.getVolume());
        insert.showValue (channel.getMixerInsert());
        if (!name.isBeingEdited())
        {
            name.setText (channel.getName(), juce::dontSendNotification);
        }
        name.setColour (juce::Label::textColourId, findColour (channel.isMuted() ? themeTextDim : themeText));
        steps.setPage (page, numPages);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const juce::Rectangle<float> area = getNameArea().toFloat();
        const juce::Colour colour = getChannel().getColourValue();
        const juce::Colour base = findColour (themeControl);
        g.setGradientFill (juce::ColourGradient::vertical (base.brighter (0.12f), area.getY(), base.darker (0.1f), area.getBottom()));
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (area.withWidth (5.0f), 2.0f);
        if (selected)
        {
            g.setColour (findColour (themeAccent));
            g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.2f);
        }
    }

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds();
        area.removeFromLeft (4);
        mute.setBounds (area.removeFromLeft (18));
        pan.setBounds (area.removeFromLeft (24).withSizeKeepingCentre (23, 23));
        volume.setBounds (area.removeFromLeft (24).withSizeKeepingCentre (23, 23));
        area.removeFromLeft (3);
        insert.setBounds (area.removeFromLeft (26).withSizeKeepingCentre (26, 18));
        name.setBounds (getNameArea().withTrimmedLeft (8));
        steps.setBounds (getLocalBounds().withTrimmedLeft (kInfoWidth).withTrimmedRight (kStepsMargin));
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (!getNameArea().contains (event.getPosition()))
            return;

        context.selectChannel (channelId);
        if (event.mods.isPopupMenu())
        {
            showMenu();
            return;
        }

        context.engine.previewNote (channelId, kStepKey, 0.8f, true);
        previewing = true;
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (!previewing)
            return;

        previewing = false;
        context.engine.previewNote (channelId, kStepKey, 0.0f, false);
    }

    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        if (getNameArea().contains (event.getPosition()))
        {
            juce::NullCheckedInvocation::invoke (context.showPanel, PanelId::PianoRoll);
        }
    }

private:
    Channel getChannel() const { return context.project.findChannel (channelId); }

    juce::Rectangle<int> getNameArea() const { return {kNameX, 2, kInfoWidth - kNameX - 8, getHeight() - 4}; }

    void addMenuItem (juce::PopupMenu& menu, const juce::String& text, std::function<void (ChannelRow&)> action, bool enabled = true)
    {
        const juce::Component::SafePointer<ChannelRow> self (this);
        menu.addItem (text, enabled, false,
                      [self, action = std::move (action)]
                      {
                          if (self != nullptr)
                          {
                              action (*self);
                          }
                      });
    }

    void editNotes (const juce::String& editName, const std::function<void (const Pattern&, juce::UndoManager*)>& edit)
    {
        edit (context.getSelectedPattern(), context.beginEdit (editName));
    }

    juce::PopupMenu createFillMenu()
    {
        struct Fill
        {
            juce::String name;
            int every;
            int offset;
        };

        const std::array<Fill, 6> fills{{{TRANS ("Every step"), 1, 0},
                                         {TRANS ("Every 2nd step"), 2, 0},
                                         {TRANS ("Every 4th step"), 4, 0},
                                         {TRANS ("Every 8th step"), 8, 0},
                                         {TRANS ("Off-beat (between the beats)"), 4, 2},
                                         {TRANS ("Backbeat (beats 2 and 4)"), 8, 4}}};
        juce::PopupMenu menu;
        for (const Fill& fill : fills)
        {
            addMenuItem (menu, fill.name,
                         [fill] (ChannelRow& row)
                         {
                             row.editNotes (TRANS ("Fill steps"), [&row, &fill] (const Pattern& pattern, juce::UndoManager* undo)
                                            { fillSteps (pattern, row.channelId, fill.every, fill.offset, undo); });
                         });
        }

        return menu;
    }

    juce::PopupMenu createColourMenu()
    {
        juce::PopupMenu menu;
        for (const juce::uint32 argb : kChannelColours)
        {
            const juce::Component::SafePointer<ChannelRow> self (this);
            juce::PopupMenu::Item item (" ");
            std::unique_ptr<juce::DrawableRectangle> swatch = std::make_unique<juce::DrawableRectangle>();
            swatch->setRectangle (juce::Rectangle<float> (40.0f, 16.0f));
            swatch->setCornerSize ({3.0f, 3.0f});
            swatch->setFill (juce::Colour (argb));
            item.setImage (std::move (swatch));
            item.setAction (
                [self, argb]
                {
                    if (self != nullptr)
                    {
                        self->getChannel().setColour (juce::Colour (argb), self->context.beginEdit (TRANS ("Change colour")));
                    }
                });
            menu.addItem (std::move (item));
        }

        return menu;
    }

    void addNoteItems (juce::PopupMenu& menu)
    {
        menu.addSubMenu (TRANS ("Fill"), createFillMenu());
        addMenuItem (menu, TRANS ("Randomise steps"),
                     [] (ChannelRow& row)
                     {
                         row.editNotes (TRANS ("Randomise steps"), [&row] (const Pattern& pattern, juce::UndoManager* undo)
                                        { randomiseSteps (pattern, row.channelId, juce::Random::getSystemRandom(), undo); });
                     });
        for (const int direction : {-1, 1})
        {
            addMenuItem (menu, direction < 0 ? TRANS ("Shift left by one step") : TRANS ("Shift right by one step"),
                         [direction] (ChannelRow& row)
                         {
                             row.editNotes (TRANS ("Shift steps"), [&row, direction] (const Pattern& pattern, juce::UndoManager* undo)
                                            { rotateNotes (pattern, row.channelId, direction * kStepTicks, undo); });
                         });
        }

        menu.addSeparator();
        const bool hasNotes = copyNotes (context.getSelectedPattern(), channelId).getNumChildren() > 0;
        addMenuItem (
            menu, TRANS ("Cut steps and notes"),
            [] (ChannelRow& row)
            {
                row.context.noteClipboard = copyNotes (row.context.getSelectedPattern(), row.channelId);
                row.clearNotes();
            },
            hasNotes);
        addMenuItem (
            menu, TRANS ("Copy steps and notes"),
            [] (ChannelRow& row) { row.context.noteClipboard = copyNotes (row.context.getSelectedPattern(), row.channelId); }, hasNotes);
        addMenuItem (
            menu, TRANS ("Paste steps and notes"),
            [] (ChannelRow& row)
            {
                row.editNotes (TRANS ("Paste steps and notes"), [&row] (const Pattern& pattern, juce::UndoManager* undo)
                               { pasteNotes (pattern, row.channelId, row.context.noteClipboard, undo); });
            },
            context.noteClipboard.isValid());
        addMenuItem (menu, TRANS ("Clear steps and notes"), [] (ChannelRow& row) { row.clearNotes(); }, hasNotes);
    }

    void addRoutingItems (juce::PopupMenu& menu)
    {
        const int selectedInsert = context.getSelectedInsert();
        const int freeInsert = findFreeInsert (context.project);
        addMenuItem (menu, TRANS ("Route to selected mixer insert") + " (" + juce::String (selectedInsert) + ")",
                     [selectedInsert] (ChannelRow& row)
                     { row.getChannel().setMixerInsert (selectedInsert, row.context.beginEdit (TRANS ("Route channel"))); });
        addMenuItem (
            menu, TRANS ("Route to free mixer insert") + (freeInsert > 0 ? " (" + juce::String (freeInsert) + ")" : juce::String()),
            [freeInsert] (ChannelRow& row)
            {
                juce::UndoManager* undo = row.context.beginEdit (TRANS ("Route channel"));
                Channel channel = row.getChannel();
                MixerInsert target = row.context.project.getInsert (freeInsert);
                channel.setMixerInsert (freeInsert, undo);
                target.setName (channel.getName(), undo);
                target.setColour (channel.getColourValue(), undo);
                row.context.selectInsert (freeInsert);
            },
            freeInsert > 0);
        addMenuItem (menu, TRANS ("Solo"), [] (ChannelRow& row) { row.context.toggleChannelSolo (row.channelId); });
    }

    void addChannelItems (juce::PopupMenu& menu)
    {
        const std::vector<Channel> channels = context.project.getChannels();
        addMenuItem (menu, TRANS ("Clone channel"),
                     [] (ChannelRow& row)
                     {
                         UiContext& target = row.context;
                         const Channel clone = cloneChannel (target.project, row.getChannel(), target.beginEdit (TRANS ("Clone channel")));
                         target.selectChannel (clone.getId());
                     });
        addMenuItem (
            menu, TRANS ("Move up"), [] (ChannelRow& row)
            { moveChannel (row.getChannel(), -1, row.context.beginEdit (TRANS ("Move channel"))); }, channels.front().getId() != channelId);
        addMenuItem (
            menu, TRANS ("Move down"), [] (ChannelRow& row)
            { moveChannel (row.getChannel(), 1, row.context.beginEdit (TRANS ("Move channel"))); }, channels.back().getId() != channelId);
        addMenuItem (menu, TRANS ("Delete channel"), [] (ChannelRow& row)
                     { row.context.project.removeChannel (row.channelId, row.context.beginEdit (TRANS ("Delete channel"))); });
    }

    void showMenu()
    {
        juce::PopupMenu menu;
        addMenuItem (menu, TRANS ("Open piano roll"),
                     [] (ChannelRow& row) { juce::NullCheckedInvocation::invoke (row.context.showPanel, PanelId::PianoRoll); });
        addMenuItem (menu, TRANS ("Rename"), [] (ChannelRow& row) { row.rename(); });
        menu.addSubMenu (TRANS ("Colour"), createColourMenu());
        menu.addSeparator();
        addNoteItems (menu);
        menu.addSeparator();
        addRoutingItems (menu);
        menu.addSeparator();
        addChannelItems (menu);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void clearNotes()
    {
        Pattern pattern = context.getSelectedPattern();
        NoteList list = pattern.isValid() ? pattern.getNoteList (channelId, false, nullptr) : NoteList();
        if (list.isValid())
        {
            list.clear (context.beginEdit (TRANS ("Clear steps and notes")));
        }
    }

    UiContext& context;
    juce::String channelId;
    LedButton mute;
    Knob pan;
    Knob volume;
    ValueBox insert;
    juce::Label name;
    StepStrip steps;
    bool selected = false;
    bool previewing = false;
};

ChannelRack::ChannelRack (UiContext& c)
    : ModelView (c)
    , addButton ("+  " + TRANS ("Add channel"))
    , swingKnob (c, TRANS ("Swing"), {0.0, 1.0}, 0.0)
    , previousPage (Icon::Previous, TRANS ("Previous bar"))
    , nextPage (Icon::Next, TRANS ("Next bar"))
{
    addButton.setWantsKeyboardFocus (false);
    addButton.onClick = [this] { showAddMenu(); };
    swingKnob.textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (value * 100.0)) + "%"; };
    swingKnob.onEdit = [this] (float value, juce::UndoManager* undo) { context.project.setSwing (value, undo); };
    previousPage.onClick = [this]
    {
        --page;
        modelChanged();
    };
    nextPage.onClick = [this]
    {
        ++page;
        modelChanged();
    };

    viewport.setViewedComponent (&rowContainer, false);
    viewport.setScrollBarsShown (true, false);
    for (juce::Component* child : std::initializer_list<juce::Component*>{&viewport, &addButton, &swingKnob, &previousPage, &nextPage})
    {
        addAndMakeVisible (child);
    }

    modelChanged();
}

ChannelRack::~ChannelRack() = default;

void ChannelRack::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    const Pattern pattern = context.getSelectedPattern();
    juce::Rectangle<int> header = getLocalBounds().removeFromTop (kHeaderHeight).reduced (10, 0);
    g.setColour (pattern.isValid() ? pattern.getColourValue() : findColour (themeOutline));
    g.fillRoundedRectangle (header.removeFromLeft (4).withSizeKeepingCentre (4, 16).toFloat(), 2.0f);
    header.removeFromLeft (8);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (pattern.getName(), header.removeFromLeft (150), juce::Justification::centredLeft);

    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    const juce::String bars =
        TRANS ("Bar") + " " +
        (visiblePages > 1 ? juce::String (page + 1) + "-" + juce::String (page + visiblePages) : juce::String (page + 1)) + " / " +
        juce::String (getNumPages (pattern));
    g.drawText (bars, previousPage.getRight(), 0, nextPage.getX() - previousPage.getRight(), kHeaderHeight, juce::Justification::centred);
    g.drawText (TRANS ("Swing"), swingKnob.getX() - 60, 0, 54, kHeaderHeight, juce::Justification::centredRight);

    if (rows.empty())
    {
        drawEmptyHint (g, viewport.getBounds(), TRANS ("Drag a sound or instrument here from the browser"), findColour (themeTextDim));
    }
}

void ChannelRack::renameSelectedChannel()
{
    const juce::String id = context.getSelectedChannel().getId();
    for (const std::unique_ptr<ChannelRow>& row : rows)
    {
        if (row->getId() == id)
        {
            viewport.setViewPosition (
                0, juce::jlimit (juce::jmax (0, row->getBottom() - viewport.getViewHeight()), row->getY(), viewport.getViewPositionY()));
            row->rename();
            return;
        }
    }
}

void ChannelRack::paintOverChildren (juce::Graphics& g)
{
    if (!dropArea.has_value())
        return;

    const juce::Rectangle<float> area = dropArea->toFloat().reduced (2.0f, 1.0f);
    g.setColour (findColour (themeAccent).withAlpha (0.2f));
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (findColour (themeAccent));
    g.drawRoundedRectangle (area, 4.0f, 1.5f);
}

bool ChannelRack::isInterestedInDragSource (const SourceDetails& details)
{
    const std::optional<Asset> asset = Asset::fromDescription (details.description);
    return asset.has_value() && asset->isPlayable();
}

void ChannelRack::itemDragMove (const SourceDetails& details)
{
    const ChannelRow* row = findRowAt (details.localPosition);
    dropArea = row != nullptr ? getLocalArea (row, row->getLocalBounds()).getIntersection (viewport.getBounds()) : viewport.getBounds();
    repaint();
}

void ChannelRack::itemDragExit (const SourceDetails&)
{
    dropArea.reset();
    repaint();
}

void ChannelRack::itemDropped (const SourceDetails& details)
{
    const ChannelRow* row = findRowAt (details.localPosition);
    const std::optional<Asset> asset = Asset::fromDescription (details.description);
    dropArea.reset();
    repaint();
    if (!asset.has_value())
        return;
    if (row == nullptr)
    {
        addAssetChannel (context, *asset, context.beginEdit (TRANS ("Add channel")));
        return;
    }

    replaceChannelAsset (context, context.project.findChannel (row->getId()), *asset, context.beginEdit (TRANS ("Replace instrument")));
}

const ChannelRow* ChannelRack::findRowAt (juce::Point<int> position) const
{
    if (!viewport.getBounds().contains (position))
        return nullptr;

    const int index = rowContainer.getLocalPoint (this, position).y / kRowHeight;
    return juce::isPositiveAndBelow (index, static_cast<int> (rows.size())) ? rows[static_cast<size_t> (index)].get() : nullptr;
}

void ChannelRack::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> header = area.removeFromTop (kHeaderHeight);
    header.removeFromRight (8);
    nextPage.setBounds (header.removeFromRight (24).withSizeKeepingCentre (24, 22));
    header.removeFromRight (84);
    previousPage.setBounds (header.removeFromRight (24).withSizeKeepingCentre (24, 22));
    header.removeFromRight (12);
    swingKnob.setBounds (header.removeFromRight (28).withSizeKeepingCentre (28, 28));

    addButton.setBounds (area.removeFromBottom (kFooterHeight).reduced (8, 4));
    viewport.setBounds (area);
    const int width = viewport.getMaximumVisibleWidth();
    const int pagesThatFit = juce::jmax (1, (width - kInfoWidth - kStepsMargin) / kNaturalPageWidth);
    if (pagesThatFit != fittingPages)
    {
        fittingPages = pagesThatFit;
        triggerRefresh();
    }
    rowContainer.setSize (width, static_cast<int> (rows.size()) * kRowHeight);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i]->setBounds (0, static_cast<int> (i) * kRowHeight, width, kRowHeight);
    }
}

void ChannelRack::modelChanged()
{
    const std::vector<Channel> channels = context.project.getChannels();
    const bool unchanged =
        std::equal (rows.begin(), rows.end(), channels.begin(), channels.end(),
                    [] (const std::unique_ptr<ChannelRow>& row, const Channel& channel) { return row->getId() == channel.getId(); });
    if (!unchanged)
    {
        rows.clear();
        for (const Channel& channel : channels)
        {
            rows.push_back (std::make_unique<ChannelRow> (context, channel.getId()));
            rowContainer.addAndMakeVisible (*rows.back());
        }
        resized();
    }

    triggerRefresh();
}

void ChannelRack::triggerRefresh()
{
    updatePage();
    swingKnob.showValue (context.project.getSwing());
    for (const std::unique_ptr<ChannelRow>& row : rows)
    {
        row->refresh (page, visiblePages);
    }

    repaint();
}

void ChannelRack::updatePage()
{
    const int pages = getNumPages (context.getSelectedPattern());
    visiblePages = juce::jmin (pages, fittingPages);
    page = juce::jlimit (0, pages - visiblePages, page);
    previousPage.setEnabled (page > 0);
    nextPage.setEnabled (page < pages - visiblePages);
}

void ChannelRack::showAddMenu()
{
    const juce::Component::SafePointer<ChannelRack> self (this);
    juce::PopupMenu menu;
    for (const BuiltinInfo& info : getBuiltins())
    {
        if (info.kind != ProcessorKind::Instrument)
            continue;

        menu.addItem (info.displayName,
                      [self, name = info.displayName, type = makeBuiltinProcessorType (info.typeId)]
                      {
                          if (self == nullptr)
                              return;

                          UiContext& target = self->context;
                          target.selectChannel (target.project.addChannel (name, type, target.beginEdit (TRANS ("Add channel"))).getId());
                      });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton));
}
} // namespace syntra
