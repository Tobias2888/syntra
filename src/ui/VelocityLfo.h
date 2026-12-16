#pragma once

#include "ui/Controls.h"
#include "ui/NoteLane.h"

namespace syntra
{
struct LfoPoint
{
    double value = 0.7;
    double range = 0.5;
    double speed = 1.0;
};

struct LfoSettings
{
    enum class Shape
    {
        Sine,
        Triangle,
        Square,
        Saw
    };

    LfoPoint start;
    LfoPoint end;
    bool usesEnd = false;
    Shape shape = Shape::Sine;
    double phase = 0.0;

    double getValue (double position, double numBars) const;
};

class VelocityLfo final : public juce::Component
{
public:
    VelocityLfo (UiContext& context, const std::vector<Note>& notes, LfoSettings& settings, NoteLane lane = NoteLane::Velocity);
    ~VelocityLfo() override;

    std::function<void()> onClose;

    void accept();
    void cancel();
    void reset();
    void apply();

    juce::ToggleButton& getEndButton() { return endButton; }
    juce::ComboBox& getShapes() { return shapeBox; }
    ParameterSlider& getStartValue() { return *knobs[0]; }

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    struct Target
    {
        Note note;
        float velocity;
    };

    void showSettings();
    void restore();
    void setVelocities (juce::UndoManager* undo);
    double* getSetting (size_t index);

    UiContext& context;
    LfoSettings& settings;
    NoteLane lane;
    std::vector<Target> targets;
    juce::int64 firstTick = 0;
    juce::int64 lastTick = 0;
    std::array<std::unique_ptr<ParameterSlider>, 7> knobs;
    juce::ToggleButton endButton;
    juce::ComboBox shapeBox;
    juce::TextButton resetButton;
    juce::TextButton acceptButton;
    juce::Rectangle<int> curveArea;
    bool isPreviewing = true;
};
} // namespace syntra
