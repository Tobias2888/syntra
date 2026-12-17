#pragma once

#include "ui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
class SyntraLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    explicit SyntraLookAndFeel (const Theme& theme = Theme::createDark());

    void applyTheme (const Theme& theme);

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& font) override;
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle, float endAngle,
                           juce::Slider& slider) override;
    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour, bool highlighted, bool down) override;
    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float minimum, float maximum,
                           juce::Slider::SliderStyle style, juce::Slider& slider) override;
    void drawComboBox (juce::Graphics& g, int width, int height, bool down, int buttonX, int buttonY, int buttonWidth, int buttonHeight,
                       juce::ComboBox& box) override;
    void drawScrollbar (juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int width, int height, bool vertical, int thumbStart,
                        int thumbSize, bool over, bool down) override;
    void drawMenuBarBackground (juce::Graphics& g, int width, int height, bool active, juce::MenuBarComponent& menuBar) override;
    juce::Font getMenuBarFont (juce::MenuBarComponent& menuBar, int index, const juce::String& text) override;
    void drawTreeviewPlusMinusBox (juce::Graphics& g, const juce::Rectangle<float>& area, juce::Colour background, bool open,
                                   bool over) override;
    juce::Font getPopupMenuFont() override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardHeight, int& idealWidth,
                                    int& idealHeight) override;
    void getIdealPopupMenuSectionHeaderSizeWithOptions (const juce::String& text, int standardHeight, int& idealWidth, int& idealHeight,
                                                        const juce::PopupMenu::Options& options) override;
    void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override;
    void drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name) override;
    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcut,
                            const juce::Drawable* icon, const juce::Colour* textColour) override;
    int getPopupMenuBorderSize() override { return 6; }
    void drawResizableFrame (juce::Graphics& g, int width, int height, const juce::BorderSize<int>& border) override;
    void drawCallOutBoxBackground (juce::CallOutBox& box, juce::Graphics& g, const juce::Path& path, juce::Image& cache) override;
    juce::Font getComboBoxFont (juce::ComboBox& box) override;
    juce::Font getTextButtonFont (juce::TextButton& button, int height) override;
    int getDefaultScrollbarWidth() override;
    std::unique_ptr<juce::AlertWindow> createAlertWindowForOptions (const juce::MessageBoxOptions& options) override;

private:
    struct DialogKeys final : public juce::KeyListener
    {
        bool keyPressed (const juce::KeyPress& key, juce::Component* source) override;
    };

    DialogKeys dialogKeys;
    juce::Typeface::Ptr regular;
    juce::Typeface::Ptr semiBold;
};
} // namespace syntra
