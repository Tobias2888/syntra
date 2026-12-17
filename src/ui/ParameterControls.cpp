#include "ui/ParameterControls.h"

#include "ui/AutomationTargets.h"
#include "ui/ProcessorEdit.h"

namespace syntra
{
namespace
{
    constexpr int kCellWidth = 46;
    constexpr int kControlHeight = 64;
    constexpr int kTitleHeight = 20;
    constexpr int kSectionPadding = 6;
    constexpr int kSectionGap = 5;

    juce::Path createWavePath (const juce::String& name, juce::Rectangle<float> area)
    {
        constexpr int numPoints = 48;
        const std::array<float, 6> steps{0.3f, -0.7f, 0.9f, -0.2f, 0.5f, -0.9f};
        juce::Path path;
        for (int i = 0; i <= numPoints; ++i)
        {
            const float phase = static_cast<float> (i) / static_cast<float> (numPoints);
            float value = std::sin (phase * juce::MathConstants<float>::twoPi);
            if (name == "Saw")
            {
                value = i == numPoints ? -1.0f : 2.0f * phase - 1.0f;
            }
            if (name == "Square")
            {
                value = phase < 0.5f ? 1.0f : -1.0f;
            }
            if (name == "Triangle")
            {
                value = phase < 0.25f ? phase * 4.0f : (phase < 0.75f ? 2.0f - phase * 4.0f : phase * 4.0f - 4.0f);
            }
            if (name == "Random")
            {
                value = steps[static_cast<size_t> (juce::jmin (5, i * 6 / numPoints))];
            }

            const juce::Point<float> point (area.getX() + phase * area.getWidth(), area.getCentreY() - value * area.getHeight() * 0.5f);
            if (i == 0)
            {
                path.startNewSubPath (point);
            }
            else
            {
                path.lineTo (point);
            }
        }

        return path;
    }
} // namespace

std::vector<SectionSpec> createGenericSections (const BuiltinProcessor& processor)
{
    SectionSpec generic{"Parameters", {}};
    for (juce::AudioProcessorParameter* parameter : processor.getParameters())
    {
        const juce::RangedAudioParameter* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
        if (ranged != nullptr)
        {
            generic.controls.push_back ({ranged->getParameterID(), ranged->getName (64), {}});
        }
    }

    return {generic};
}

class ParameterSections::Control : public juce::Component
{
public:
    Control (ParameterSections& p, const ControlSpec& spec, juce::RangedAudioParameter& parameter)
        : panel (p)
        , parameterId (parameter.getParameterID())
        , parameterName (juce::translate (parameter.getName (64)))
        , label (juce::translate (spec.label))
        , hint (spec.hint.isEmpty() ? juce::String() : juce::translate (spec.hint))
    {
        setComponentID (parameterId);
    }

    virtual void showValue (const juce::RangedAudioParameter& parameter) = 0;
    virtual int getNumCells() const { return 1; }
    virtual void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) = 0;

    void refresh()
    {
        const juce::RangedAudioParameter* parameter = findParameter();
        if (parameter != nullptr)
        {
            showValue (*parameter);
        }
    }

    const juce::String& getParameterId() const { return parameterId; }

    void paint (juce::Graphics& g) override
    {
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText (label, getLocalBounds().removeFromBottom (15), juce::Justification::centred, 1, 0.75f);
    }

protected:
    juce::RangedAudioParameter* findParameter() const
    {
        BuiltinProcessor* processor = panel.host.getProcessor();
        return processor != nullptr ? processor->getParameterState().getParameter (parameterId) : nullptr;
    }

    void set (float normalised)
    {
        juce::RangedAudioParameter* parameter = findParameter();
        if (parameter != nullptr)
        {
            parameter->setValueNotifyingHost (normalised);
        }
    }

    void setOnce (float normalised)
    {
        panel.host.beginChange (parameterName, false);
        set (normalised);
        panel.host.commitChange();
    }

    juce::String getHint() const { return hint.isEmpty() ? parameterName : label + ": " + hint; }
    juce::Rectangle<int> getControlArea() const { return getLocalBounds().withTrimmedBottom (16); }

    ParameterSections& panel;
    juce::String parameterId;
    juce::String parameterName;
    juce::String label;
    juce::String hint;
};

class ParameterSections::KnobControl final : public Control
{
public:
    KnobControl (ParameterSections& p, const ControlSpec& spec, juce::RangedAudioParameter& parameter)
        : Control (p, spec, parameter), knob (p.context, getHint(), {0.0, 1.0}, static_cast<double> (parameter.getDefaultValue()))
    {
        knob.textFromValueFunction = [this] (double value)
        {
            const juce::RangedAudioParameter* current = findParameter();
            return current != nullptr ? formatParameter (*current, static_cast<float> (value)) : juce::String();
        };
        knob.setEditsImmediately (true);
        attachTarget (p.context, knob, [this]
                      {
                          const juce::String owner = panel.host.getTargetOwner();
                          return owner.isEmpty() ? juce::String() : owner + "/param:" + parameterId;
                      });
        knob.onDragStart = [this]
        {
            dragging = true;
            panel.host.beginChange (parameterName, false);
        };
        knob.onDragEnd = [this]
        {
            dragging = false;
            panel.host.commitChange();
        };
        knob.onEdit = [this] (float value, juce::UndoManager*)
        {
            if (dragging)
            {
                set (value);
            }
            else
            {
                setOnce (value);
            }
        };
        addAndMakeVisible (knob);
    }

    void showValue (const juce::RangedAudioParameter& parameter) override { knob.showValue (static_cast<double> (parameter.getValue())); }
    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) override
    {
        targets.push_back (makeKeyTarget (owner, knob));
    }
    void resized() override { knob.setBounds (getControlArea().withSizeKeepingCentre (38, 38)); }

private:
    Knob knob;
    bool dragging = false;
};

class ParameterSections::WaveControl final : public Control, public juce::SettableTooltipClient
{
public:
    WaveControl (ParameterSections& p, const ControlSpec& spec, juce::AudioParameterChoice& parameter)
        : Control (p, spec, parameter), choices (parameter.choices)
    {
        setTooltip (getHint());
        setRepaintsOnMouseActivity (true);
    }

    int getNumCells() const override { return 2; }

    void showValue (const juce::RangedAudioParameter& parameter) override
    {
        const int index = juce::roundToInt (parameter.convertFrom0to1 (parameter.getValue()));
        if (std::exchange (selected, index) != index)
        {
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        Control::paint (g);
        for (int i = 0; i < choices.size(); ++i)
        {
            const juce::Rectangle<float> area = getButtonArea (i).toFloat();
            const bool hovered = area.contains (getMouseXYRelative().toFloat()) && isMouseOver();
            const juce::Colour accent = findColour (themeAccent);
            g.setColour (i == selected ? accent.withAlpha (0.22f) : findColour (themeControl).brighter (hovered ? 0.12f : 0.0f));
            g.fillRoundedRectangle (area, 3.0f);
            g.setColour (i == selected ? accent : findColour (themeTextDim));
            g.strokePath (createWavePath (choices[i], area.reduced (4.0f, 8.0f)), juce::PathStrokeType (1.5f));
        }
    }

    void mouseMove (const juce::MouseEvent&) override { repaint(); }

    void mouseDown (const juce::MouseEvent& event) override
    {
        for (int i = 0; i < choices.size(); ++i)
        {
            if (getButtonArea (i).contains (event.getPosition()))
            {
                choose (i);
            }
        }
    }

    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) override
    {
        for (int i = 0; i < choices.size(); ++i)
        {
            targets.push_back ({this, owner.getLocalArea (this, getButtonArea (i)), [this, i] { choose (i); }, {}, {}});
        }
    }

private:
    void choose (int index)
    {
        const juce::RangedAudioParameter* parameter = findParameter();
        if (parameter == nullptr)
            return;

        setOnce (parameter->convertTo0to1 (static_cast<float> (index)));
        refresh();
    }

    juce::Rectangle<int> getButtonArea (int index) const
    {
        const juce::Rectangle<int> area = getControlArea().reduced (3, 0).withSizeKeepingCentre (getWidth() - 6, 28);
        const int left = area.getWidth() * index / choices.size();
        const int right = area.getWidth() * (index + 1) / choices.size();
        return {area.getX() + left, area.getY(), right - left - 2, area.getHeight()};
    }

    juce::StringArray choices;
    int selected = -1;
};

class ParameterSections::ChoiceControl final : public Control
{
public:
    ChoiceControl (ParameterSections& p, const ControlSpec& spec, juce::AudioParameterChoice& parameter) : Control (p, spec, parameter)
    {
        int id = 1;
        for (const juce::String& choice : parameter.choices)
        {
            box.addItem (juce::translate (choice), id++);
        }
        box.setTooltip (getHint());
        box.setWantsKeyboardFocus (false);
        box.onChange = [this]
        {
            const juce::RangedAudioParameter* current = findParameter();
            if (current != nullptr && box.getSelectedItemIndex() >= 0)
            {
                setOnce (current->convertTo0to1 (static_cast<float> (box.getSelectedItemIndex())));
            }
        };
        addAndMakeVisible (box);
    }

    int getNumCells() const override { return 2; }

    void showValue (const juce::RangedAudioParameter& parameter) override
    {
        box.setSelectedItemIndex (juce::roundToInt (parameter.convertFrom0to1 (parameter.getValue())), juce::dontSendNotification);
    }

    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) override
    {
        targets.push_back (makeKeyTarget (owner, box));
    }
    void resized() override { box.setBounds (getControlArea().withSizeKeepingCentre (getWidth() - 6, 26)); }

private:
    juce::ComboBox box;
};

class ParameterSections::ToggleControl final : public Control
{
public:
    ToggleControl (ParameterSections& p, const ControlSpec& spec, juce::RangedAudioParameter& parameter)
        : Control (p, spec, parameter), button (getHint(), themeAccent)
    {
        button.onPress = [this] (bool)
        {
            const juce::RangedAudioParameter* current = findParameter();
            if (current != nullptr)
            {
                setOnce (current->getValue() > 0.5f ? 0.0f : 1.0f);
                refresh();
            }
        };
        addAndMakeVisible (button);
    }

    void showValue (const juce::RangedAudioParameter& parameter) override
    {
        button.setToggleState (parameter.getValue() > 0.5f, juce::dontSendNotification);
    }

    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) override
    {
        targets.push_back (makeKeyTarget (owner, button));
    }
    void resized() override { button.setBounds (getControlArea().withSizeKeepingCentre (22, 22)); }

private:
    LedButton button;
};

class ParameterSections::EnvelopeView final : public juce::Component
{
public:
    void show (const std::array<float, 4>& newValues)
    {
        if (std::exchange (values, newValues) != newValues)
        {
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const juce::Rectangle<float> frame = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (findColour (themeCanvas));
        g.fillRoundedRectangle (frame, 3.0f);

        const juce::Rectangle<float> area = frame.reduced (5.0f, 6.0f);
        const float stage = area.getWidth() / 4.0f;
        const float sustainY = area.getBottom() - values[2] * area.getHeight();
        const float attackX = area.getX() + values[0] * stage + 1.0f;
        const float decayX = attackX + values[1] * stage + 1.0f;
        const float holdX = decayX + stage * 0.8f;
        const float releaseX = holdX + values[3] * stage + 1.0f;

        juce::Path curve;
        curve.startNewSubPath (area.getX(), area.getBottom());
        curve.lineTo (attackX, area.getY());
        curve.quadraticTo (attackX + (decayX - attackX) * 0.25f, sustainY, decayX, sustainY);
        curve.lineTo (holdX, sustainY);
        curve.quadraticTo (holdX + (releaseX - holdX) * 0.25f, area.getBottom(), releaseX, area.getBottom());

        g.setColour (findColour (themeAccent).withAlpha (0.18f));
        g.fillPath (curve);
        g.setColour (findColour (themeAccent));
        g.strokePath (curve, juce::PathStrokeType (1.5f));
    }

private:
    std::array<float, 4> values{};
};

class ParameterSections::Section final : public juce::Component
{
public:
    Section (const juce::String& sectionTitle, bool showEnvelope) : title (sectionTitle)
    {
        if (showEnvelope)
        {
            envelope = std::make_unique<EnvelopeView>();
            addAndMakeVisible (*envelope);
        }
    }

    void add (std::unique_ptr<Control> control)
    {
        addAndMakeVisible (*control);
        controls.push_back (std::move (control));
    }

    void refresh (BuiltinProcessor& processor)
    {
        for (const std::unique_ptr<Control>& control : controls)
        {
            control->refresh();
        }
        if (envelope == nullptr || controls.size() != 4)
            return;

        std::array<float, 4> values{};
        for (size_t i = 0; i < values.size(); ++i)
        {
            const juce::RangedAudioParameter* parameter = processor.getParameterState().getParameter (controls[i]->getParameterId());
            values[i] = parameter != nullptr ? parameter->getValue() : 0.0f;
        }
        envelope->show (values);
    }

    int getPreferredWidth() const
    {
        int cells = envelope != nullptr ? 2 : 0;
        for (const std::unique_ptr<Control>& control : controls)
        {
            cells += control->getNumCells();
        }

        return cells * kCellWidth + kSectionPadding * 2;
    }

    int arrange (int width, bool apply)
    {
        const int available = width - kSectionPadding * 2;
        std::vector<std::pair<juce::Component*, int>> items;
        if (envelope != nullptr)
        {
            items.push_back ({envelope.get(), 2});
        }
        for (const std::unique_ptr<Control>& control : controls)
        {
            items.push_back ({control.get(), control->getNumCells()});
        }

        int y = kTitleHeight;
        for (size_t first = 0; first < items.size();)
        {
            size_t last = first;
            int cells = 0;
            while (last < items.size() && (last == first || (cells + items[last].second) * kCellWidth <= available))
            {
                cells += items[last].second;
                ++last;
            }

            int used = 0;
            for (size_t i = first; i < last && apply; ++i)
            {
                const int left = available * used / cells;
                used += items[i].second;
                const int right = available * used / cells;
                const int bottomSpace = items[i].first == envelope.get() ? 14 : 0;
                items[i].first->setBounds (kSectionPadding + left, y, right - left, kControlHeight - bottomSpace);
            }
            y += kControlHeight;
            first = last;
        }

        return y + kSectionPadding - 2;
    }

    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets)
    {
        for (const std::unique_ptr<Control>& control : controls)
        {
            control->addKeyTargets (owner, targets);
        }
    }

    Control* find (const juce::String& parameterId) const
    {
        for (const std::unique_ptr<Control>& control : controls)
        {
            if (control->getParameterId() == parameterId)
                return control.get();
        }

        return nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        const juce::Rectangle<float> area = getLocalBounds().toFloat();
        g.setColour (findColour (themePanelHeader));
        g.fillRoundedRectangle (area, 5.0f);
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (title, getLocalBounds().removeFromTop (kTitleHeight).reduced (9, 0), juce::Justification::centredLeft);
    }

private:
    juce::String title;
    std::unique_ptr<EnvelopeView> envelope;
    std::vector<std::unique_ptr<Control>> controls;
};

ParameterSections::ParameterSections (UiContext& c, ParameterHost& h) : context (c), host (h) {}

ParameterSections::~ParameterSections() = default;

bool ParameterSections::isEmpty() const { return sections.empty(); }

void ParameterSections::clear() { sections.clear(); }

void ParameterSections::build (BuiltinProcessor& processor, const std::vector<SectionSpec>& specs)
{
    sections.clear();
    for (const SectionSpec& spec : specs)
    {
        std::unique_ptr<Section> section = std::make_unique<Section> (juce::translate (spec.title), spec.isEnvelope);
        for (const ControlSpec& control : spec.controls)
        {
            juce::RangedAudioParameter* parameter = processor.getParameterState().getParameter (control.id);
            juce::AudioParameterChoice* choice = dynamic_cast<juce::AudioParameterChoice*> (parameter);
            if (parameter == nullptr)
                continue;

            if (choice != nullptr && parameter->getParameterID().endsWith ("_wave"))
            {
                section->add (std::make_unique<WaveControl> (*this, control, *choice));
            }
            else if (choice != nullptr)
            {
                section->add (std::make_unique<ChoiceControl> (*this, control, *choice));
            }
            else if (dynamic_cast<juce::AudioParameterBool*> (parameter) != nullptr)
            {
                section->add (std::make_unique<ToggleControl> (*this, control, *parameter));
            }
            else
            {
                section->add (std::make_unique<KnobControl> (*this, control, *parameter));
            }
        }
        addAndMakeVisible (*section);
        sections.push_back (std::move (section));
    }

    refresh();
}

void ParameterSections::refresh()
{
    BuiltinProcessor* processor = host.getProcessor();
    if (processor == nullptr)
        return;

    for (const std::unique_ptr<Section>& section : sections)
    {
        section->refresh (*processor);
    }
}

void ParameterSections::addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets)
{
    for (const std::unique_ptr<Section>& section : sections)
    {
        section->addKeyTargets (owner, targets);
    }
}

juce::Component* ParameterSections::findControl (const juce::String& parameterId) const
{
    for (const std::unique_ptr<Section>& section : sections)
    {
        Control* control = section->find (parameterId);
        if (control != nullptr)
            return control;
    }

    return nullptr;
}

int ParameterSections::arrange (int availableWidth)
{
    const int width = juce::jmax (kCellWidth * 3, availableWidth);
    int y = 0;
    for (size_t first = 0; first < sections.size();)
    {
        size_t last = first;
        int preferred = 0;
        while (last < sections.size() && (last == first || preferred + kSectionGap + sections[last]->getPreferredWidth() <= width))
        {
            preferred += sections[last]->getPreferredWidth() + (last > first ? kSectionGap : 0);
            ++last;
        }

        const int gaps = static_cast<int> (last - first - 1) * kSectionGap;
        const int content = juce::jmax (1, preferred - gaps);
        int used = 0;
        int height = 0;
        std::vector<juce::Rectangle<int>> areas;
        for (size_t i = first; i < last; ++i)
        {
            const int left = (width - gaps) * used / content;
            used += sections[i]->getPreferredWidth();
            const int right = (width - gaps) * used / content;
            areas.emplace_back (left + static_cast<int> (i - first) * kSectionGap, y, right - left, 0);
            height = juce::jmax (height, sections[i]->arrange (right - left, false));
        }
        for (size_t i = first; i < last; ++i)
        {
            sections[i]->setBounds (areas[i - first].withHeight (height));
            sections[i]->arrange (sections[i]->getWidth(), true);
        }
        y += height + kSectionGap;
        first = last;
    }

    setSize (width, y);
    return y;
}
} // namespace syntra
