#pragma once

#include "ZandersDraw.h"

/**
    The Zanders rack look for JUCE's own controls:

      - TextButton: a black push key with a lamp. The lamp is lit while the
        button's toggle state is on; setLamp() picks a round status lamp or
        none instead. Keys come in two sizes: regular (designed 18 px tall)
        and compact (14 px, setCompactKey()); the key helpers give a key's
        legend font and the room its lamp and padding take (see KeyLegend), so
        a label can be fitted to it.
      - Rotary slider: a knurled knob with a spun-metal cap and a red pointer.
        setDial() makes it a plug-in's main knob: the engraved 0 to 10 scale,
        and under it the slider's name with its position as a percentage.
      - Linear slider: a fader in a groove.
      - Pop-up menus: a small plate with rounded corners, compact condensed
        items, engraved section headers and dividers, a lit LED by the
        ticked item and a black key behind the one under the mouse.
      - Tooltips, text fields and labels being edited, in the theme's colours.

    Set it on the editor so every child picks it up. It follows the theme by
    itself; the editor then calls sendLookAndFeelChange() and repaints.
*/
namespace Zanders
{
    /** A push key's legend: its font, and labels fitted to the room it leaves.
        Regular keys are designed 18 px tall, compact ones 14 px. */
    struct KeyLegend
    {
        /** A key's own scale: its height over the design's 18 px (14 px compact). */
        static float scale (bool compact, float heightPx)  { return heightPx / (compact ? 14.0f : 18.0f); }
        static juce::Font font (bool compact, float scale);
        /** The room a key's lamp, gap and padding take. */
        static float chrome (bool compact, float scale)    { return (compact ? 15.0f : 30.0f) * scale; }
        /** `label` shortened with an ellipsis until it fits a key `widthPx` wide. */
        static juce::String fit (const juce::String& label, bool compact, float widthPx, float scale);
    };

    class LookAndFeel final : public juce::LookAndFeel_V4,
                              private ThemeManager::Listener
    {
    public:
        enum class Lamp { toggle, status, none };

        static void setLamp (juce::Button& b, Lamp lamp)  { b.getProperties().set (lampKey, (int) lamp); }
        static Lamp getLamp (const juce::Button& b)       { return (Lamp) (int) b.getProperties().getWithDefault (lampKey, 0); }
        static void setDial (juce::Slider& s, bool dial)  { s.getProperties().set (dialKey, dial); }
        static bool hasDial (const juce::Slider& s)       { return s.getProperties()[dialKey]; }

        static void  setCompactKey (juce::Button& b)          { b.getProperties().set (compactKey, true); }
        static bool  isCompactKey (const juce::Button& b)     { return b.getProperties()[compactKey]; }

        /** Shows `menu` from `target`, drawn in the target's look: JUCE otherwise
            draws a pop-up menu in the app's default look, whatever opened it. */
        static void showMenu (juce::PopupMenu menu, juce::Component& target, std::function<void (int)> onChosen)
        {
            menu.setLookAndFeel (&target.getLookAndFeel());
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target), std::move (onChosen));
        }

        LookAndFeel();
        ~LookAndFeel() override;

        /** The face's scale, 1 to 2. */
        void  setUiScale (float newScale) noexcept { uiScale = juce::jmax (0.1f, newScale); }
        float getUiScale() const noexcept          { return uiScale; }

        /** Sets JUCE's colour IDs (menus, text fields, tooltips) from the theme showing now. */
        void applyTheme();

        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                                   bool highlighted, bool down) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;

        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position,
                               float startAngle, float endAngle, juce::Slider&) override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                               float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;

        void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
        juce::Font getPopupMenuFont() override;
        void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                                const juce::String& shortcutKeyText, const juce::Drawable* icon,
                                const juce::Colour* textColour) override;
        void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>& area, const juce::String& name) override;
        void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                        int& idealWidth, int& idealHeight) override;
        int  getPopupMenuBorderSize() override;
        void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
        juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                               juce::Rectangle<int> parentArea) override;
        void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
        void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
        void drawCornerResizer (juce::Graphics&, int w, int h, bool isMouseOver, bool isMouseDragging) override;

    private:
        void themeChanged() override { applyTheme(); }

        /** Draws a knob of `size` px centred on `centre`, pointing at `angle`. */
        void drawKnob (juce::Graphics&, juce::Point<float> centre, float size, float angle, bool dial);
        /** A main knob's name and value, side by side in its scale's open gap. */
        void drawDialReadout (juce::Graphics&, juce::Point<float> centre, float size,
                              const juce::String& name, float position) const;

        static constexpr const char* lampKey    = "zandersLamp";
        static constexpr const char* dialKey    = "zandersDial";
        static constexpr const char* compactKey = "zandersCompactKey";

        float uiScale = 1.0f;

        Draw::KnobCache knobCache;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LookAndFeel)
    };
}
