#include "ui/SyntraLookAndFeel.h"

#include "SyntraResources.h"

namespace syntra
{
namespace
{
    constexpr float kCornerSize = 4.0f;
} // namespace

SyntraLookAndFeel::SyntraLookAndFeel (const Theme& theme)
    : regular (juce::Typeface::createSystemTypefaceFor (syntraResources::InterRegular_ttf, syntraResources::InterRegular_ttfSize))
    , semiBold (juce::Typeface::createSystemTypefaceFor (syntraResources::InterSemiBold_ttf, syntraResources::InterSemiBold_ttfSize))
{
    applyTheme (theme);
}

void SyntraLookAndFeel::applyTheme (const Theme& theme)
{
    const juce::Colour background = theme.get (themeBackground);
    const juce::Colour panel = theme.get (themePanel);
    const juce::Colour control = theme.get (themeControl);
    const juce::Colour outline = theme.get (themeOutline);
    const juce::Colour text = theme.get (themeText);
    const juce::Colour accent = theme.get (themeAccent);
    const juce::Colour accentText = theme.get (themeAccentText);
    setColourScheme ({background, control, panel, outline, text, accent, accentText, accent, text});

    for (int id = themeBackground; id < themeColourEnd; ++id)
    {
        setColour (id, theme.get (static_cast<ThemeColour> (id)));
    }

    setColour (juce::Slider::rotarySliderFillColourId, accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, outline);
    setColour (juce::Slider::thumbColourId, text);
    setColour (juce::Slider::trackColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ScrollBar::thumbColourId, outline);
    setColour (juce::ComboBox::backgroundColourId, control);
    setColour (juce::ComboBox::outlineColourId, outline);
    setColour (juce::TreeView::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TreeView::linesColourId, outline);
    setColour (juce::TreeView::selectedItemBackgroundColourId, theme.get (themeControl));
    setColour (juce::TextEditor::backgroundColourId, theme.get (themeCanvas));
    setColour (juce::TextEditor::outlineColourId, outline);
    setColour (juce::PopupMenu::backgroundColourId, theme.get (themePanelHeader));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::highlightedTextColourId, accentText);
    setColour (juce::TooltipWindow::backgroundColourId, theme.get (themePanelHeader));
    setColour (juce::TooltipWindow::outlineColourId, outline);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::BubbleComponent::backgroundColourId, theme.get (themePanelHeader));
    setColour (juce::BubbleComponent::outlineColourId, outline);
    setColour (juce::TextButton::buttonColourId, control);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, accentText);
}

juce::Typeface::Ptr SyntraLookAndFeel::getTypefaceForFont (const juce::Font& font)
{
    if (font.getTypefaceName() != juce::Font::getDefaultSansSerifFontName())
        return LookAndFeel_V4::getTypefaceForFont (font);

    return font.isBold() ? semiBold : regular;
}

void SyntraLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                                          float endAngle, juce::Slider& slider)
{
    const juce::Rectangle<float> area = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
    const float diameter = juce::jmin (area.getWidth(), area.getHeight());
    if (diameter <= 0.0f)
        return;

    const juce::Point<float> centre = area.getCentre();
    const float alpha = slider.isEnabled() ? 1.0f : 0.4f;
    const float thickness = juce::jmax (2.0f, diameter * 0.08f);
    const float radius = (diameter - thickness) * 0.5f;
    const float angle = startAngle + position * (endAngle - startAngle);
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float origin = bipolar ? static_cast<float> (slider.valueToProportionOfLength (0.0)) : 0.0f;
    const float originAngle = startAngle + origin * (endAngle - startAngle);
    const juce::PathStrokeType stroke (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
    g.setColour (slider.findColour (juce::Slider::rotarySliderOutlineColourId).withMultipliedAlpha (alpha));
    g.strokePath (track, stroke);

    juce::Path value;
    value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, originAngle, angle, true);
    g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId).withMultipliedAlpha (alpha));
    g.strokePath (value, stroke);

    const float knobRadius = juce::jmax (1.0f, radius - thickness * 1.5f);
    g.setColour (findColour (themeControl).withMultipliedAlpha (alpha));
    g.fillEllipse (juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre));

    const juce::Line<float> pointer (centre.getPointOnCircumference (knobRadius * 0.4f, angle),
                                     centre.getPointOnCircumference (knobRadius * 0.9f, angle));
    g.setColour (slider.findColour (juce::Slider::thumbColourId).withMultipliedAlpha (alpha));
    g.drawLine (pointer, juce::jmax (1.5f, thickness * 0.6f));
}

void SyntraLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour, bool highlighted,
                                              bool down)
{
    const juce::Rectangle<float> area = button.getLocalBounds().toFloat().reduced (0.5f);
    const float brightness = down ? 0.2f : (highlighted ? 0.1f : 0.0f);
    const float alpha = button.isEnabled() ? 1.0f : 0.4f;

    g.setColour (colour.brighter (brightness).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (area, kCornerSize);

    g.setColour (findColour (button.hasKeyboardFocus (false) ? themeAccent : themeOutline).withMultipliedAlpha (alpha));
    g.drawRoundedRectangle (area, kCornerSize, 1.0f);
}

void SyntraLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float minimum,
                                          float maximum, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearVertical)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, position, minimum, maximum, style, slider);
        return;
    }

    const juce::Rectangle<float> area = juce::Rectangle<int> (x, y, width, height).toFloat();
    const juce::Rectangle<float> groove = area.withSizeKeepingCentre (4.0f, area.getHeight());
    g.setColour (findColour (themeBackground));
    g.fillRoundedRectangle (groove, 2.0f);

    const float capHeight = 22.0f;
    const float capWidth = juce::jmin (area.getWidth(), 24.0f);
    const juce::Rectangle<float> cap = juce::Rectangle<float> (capWidth, capHeight).withCentre ({area.getCentreX(), position});
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (cap.translated (0.0f, 2.0f), 3.0f);

    const juce::Colour face = findColour (themeOutline).brighter (slider.isMouseOverOrDragging() ? 0.35f : 0.2f);
    g.setGradientFill (juce::ColourGradient::vertical (face.brighter (0.15f), cap.getY(), face.darker (0.35f), cap.getBottom()));
    g.fillRoundedRectangle (cap, 3.0f);
    g.setColour (findColour (themeAccent));
    g.fillRect (cap.withSizeKeepingCentre (capWidth - 6.0f, 2.0f));
}

void SyntraLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const juce::Rectangle<float> area = juce::Rectangle<int> (width, height).toFloat().reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).brighter (box.isMouseOver (true) ? 0.08f : 0.0f));
    g.fillRoundedRectangle (area, kCornerSize);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (area, kCornerSize, 1.0f);

    const juce::Point<float> centre (static_cast<float> (width) - 12.0f, static_cast<float> (height) * 0.5f);
    juce::Path arrow;
    arrow.startNewSubPath (centre.translated (-3.5f, -1.5f));
    arrow.lineTo (centre.translated (0.0f, 2.0f));
    arrow.lineTo (centre.translated (3.5f, -1.5f));
    g.setColour (findColour (themeTextDim));
    g.strokePath (arrow, juce::PathStrokeType (1.5f));
}

void SyntraLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int width, int height, bool vertical,
                                       int thumbStart, int thumbSize, bool over, bool down)
{
    if (thumbSize <= 0)
        return;

    const juce::Rectangle<int> thumb =
        vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize) : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
    const juce::Rectangle<float> shape = thumb.toFloat().reduced (2.0f);
    g.setColour (bar.findColour (juce::ScrollBar::thumbColourId).brighter (over || down ? 0.3f : 0.0f));
    g.fillRoundedRectangle (shape, juce::jmin (shape.getWidth(), shape.getHeight()) * 0.5f);
}

void SyntraLookAndFeel::drawMenuBarBackground (juce::Graphics& g, int, int, bool, juce::MenuBarComponent&)
{
    g.fillAll (findColour (themePanel));
}

void SyntraLookAndFeel::drawTreeviewPlusMinusBox (juce::Graphics& g, const juce::Rectangle<float>& area, juce::Colour, bool open, bool over)
{
    juce::Path arrow;
    arrow.startNewSubPath (-2.0f, -3.5f);
    arrow.lineTo (1.5f, 0.0f);
    arrow.lineTo (-2.0f, 3.5f);
    const juce::AffineTransform rotation = juce::AffineTransform::rotation (open ? juce::MathConstants<float>::halfPi : 0.0f);
    g.setColour (findColour (over ? themeText : themeTextDim));
    g.strokePath (arrow, juce::PathStrokeType (1.5f), rotation.translated (area.getCentre()));
}

juce::Font SyntraLookAndFeel::getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&) { return juce::FontOptions (14.0f); }

void SyntraLookAndFeel::drawCallOutBoxBackground (juce::CallOutBox& box, juce::Graphics& g, const juce::Path& path, juce::Image&)
{
    juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 10, {0, 3}).drawForPath (g, path);
    g.setColour (box.findColour (themePanel));
    g.fillPath (path);
    g.setColour (box.findColour (themeAccent).withAlpha (0.6f));
    g.strokePath (path, juce::PathStrokeType (1.2f));
}

juce::Font SyntraLookAndFeel::getPopupMenuFont() { return juce::FontOptions (14.0f); }

juce::Font SyntraLookAndFeel::getComboBoxFont (juce::ComboBox&) { return juce::FontOptions (13.0f); }

juce::Font SyntraLookAndFeel::getTextButtonFont (juce::TextButton&, int) { return juce::FontOptions (13.0f); }

int SyntraLookAndFeel::getDefaultScrollbarWidth() { return 10; }

std::unique_ptr<juce::AlertWindow> SyntraLookAndFeel::createAlertWindowForOptions (const juce::MessageBoxOptions& options)
{
    std::unique_ptr<juce::AlertWindow> window = LookAndFeel_V4::createAlertWindowForOptions (options);
    window->addKeyListener (&dialogKeys);
    return window;
}

bool SyntraLookAndFeel::DialogKeys::keyPressed (const juce::KeyPress& key, juce::Component* source)
{
    const juce::AlertWindow* window = dynamic_cast<juce::AlertWindow*> (source);
    const bool isTab = key.isKeyCode (juce::KeyPress::tabKey);
    const bool forward =
        key.isKeyCode (juce::KeyPress::rightKey) || key.isKeyCode (juce::KeyPress::downKey) || (isTab && !key.getModifiers().isShiftDown());
    const bool backward = key.isKeyCode (juce::KeyPress::leftKey) || key.isKeyCode (juce::KeyPress::upKey) || (isTab && !forward);
    if (window == nullptr || (!forward && !backward) || window->getNumButtons() == 0)
        return false;

    const int count = window->getNumButtons();
    int target = 0;
    for (int i = 0; i < count; ++i)
    {
        if (window->getButton (i)->hasKeyboardFocus (true))
        {
            target = (i + (forward ? 1 : count - 1)) % count;
        }
    }
    window->getButton (target)->grabKeyboardFocus();
    return true;
}
} // namespace syntra
