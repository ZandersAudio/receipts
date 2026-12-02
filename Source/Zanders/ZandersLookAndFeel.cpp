#include "ZandersLookAndFeel.h"

namespace Zanders
{
    LookAndFeel::LookAndFeel()
    {
        applyTheme();
        ThemeManager::get().addListener (this);
    }

    LookAndFeel::~LookAndFeel()
    {
        if (auto* manager = ThemeManager::getInstanceWithoutCreating())
            manager->removeListener (this);
    }

    void LookAndFeel::applyTheme()
    {
        const auto& t = theme();

        setColour (juce::ResizableWindow::backgroundColourId, t.plate.mid);

        // Not quite opaque, so a menu's window can have rounded corners.
        setColour (juce::PopupMenu::backgroundColourId, t.plate.mid.withAlpha ((juce::uint8) 254));
        setColour (juce::PopupMenu::textColourId, t.ink.regular);
        setColour (juce::PopupMenu::headerTextColourId, t.ink.muted);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, t.key.top);
        setColour (juce::PopupMenu::highlightedTextColourId, t.key.legend);

        setColour (juce::TooltipWindow::backgroundColourId, t.cut.window);
        setColour (juce::TooltipWindow::textColourId, t.key.legend);
        setColour (juce::TooltipWindow::outlineColourId, t.key.edge);

        setColour (juce::TextEditor::backgroundColourId, t.cut.window);
        setColour (juce::TextEditor::textColourId, t.key.legend);
        setColour (juce::TextEditor::highlightColourId, t.led.amber.withAlpha (0.35f));
        setColour (juce::TextEditor::highlightedTextColourId, t.key.legend);
        setColour (juce::TextEditor::outlineColourId, t.key.edge);
        setColour (juce::TextEditor::focusedOutlineColourId, t.led.amber);
        setColour (juce::CaretComponent::caretColourId, t.key.legend);

        setColour (juce::Label::textColourId, t.ink.regular);
        setColour (juce::Label::textWhenEditingColourId, t.key.legend);
        setColour (juce::Label::backgroundWhenEditingColourId, t.cut.window);
        setColour (juce::Label::outlineWhenEditingColourId, t.led.amber);

        setColour (juce::TextButton::buttonColourId, t.key.bottom);
        setColour (juce::TextButton::textColourOffId, t.key.legend);
        setColour (juce::TextButton::textColourOnId, t.key.legend);

        setColour (juce::AlertWindow::backgroundColourId, t.plate.mid);
        setColour (juce::AlertWindow::textColourId, t.ink.regular);
        setColour (juce::AlertWindow::outlineColourId, t.plate.edge);

        setColour (juce::ScrollBar::thumbColourId, t.ink.muted);
    }

    juce::Font KeyLegend::font (bool compact, float scale)
    {
        return compact ? Fonts::legend (9.5f * scale, true, 0.06f)
                       : Fonts::legend (11.0f * scale, true, 0.14f);   // legend-key
    }

    juce::String KeyLegend::fit (const juce::String& label, bool compact, float widthPx, float scale)
    {
        if (widthPx <= 0.0f)
            return label;   // not laid out yet
        return Fonts::fitted (font (compact, scale), label, widthPx - chrome (compact, scale));
    }

    void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                            bool highlighted, bool down)
    {
        const auto& t = theme();
        const float s = uiScale;
        const auto r = button.getLocalBounds().toFloat().reduced (0.5f * s);
        Draw::key (g, r, down, t, s);

        if (highlighted && ! down)
        {
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.fillRoundedRectangle (r, 3.0f * s);
        }
    }

    void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
    {
        const auto& t = theme();
        const float s    = uiScale;
        const auto  area = button.getLocalBounds().toFloat();
        const float k    = area.getHeight() / 18.0f;   // the key's own scale
        const auto  lamp = getLamp (button);

        const bool  compact = isCompactKey (button);
        const auto  font = KeyLegend::font (compact, KeyLegend::scale (compact, area.getHeight()));
        const auto  text = button.getButtonText();
        const float tw   = Fonts::width (font, text);

        float lampW = 0.0f;
        if (lamp == Lamp::toggle)
            lampW = 8.0f * k;
        else if (lamp == Lamp::status)
            lampW = 5.0f * k;
        const float gap   = lamp == Lamp::none ? 0.0f : 6.0f * k;
        const float left  = area.getCentreX() - (lampW + gap + tw) * 0.5f;
        const float cy    = area.getCentreY();

        if (lamp == Lamp::toggle)
            Draw::keyLamp (g, { left, cy - 1.5f * k, lampW, 3.0f * k }, button.getToggleState(), t, s);
        else if (lamp == Lamp::status)
            Draw::statusLamp (g, { left + lampW * 0.5f, cy }, lampW, t.led.status, s);

        auto colour = button.isColourSpecified (juce::TextButton::textColourOffId)
                          ? button.findColour (juce::TextButton::textColourOffId) : t.key.legend;
        if (! button.isEnabled())
            colour = colour.withMultipliedAlpha (0.45f);

        g.setFont (font);
        g.setColour (colour);
        g.drawText (text, juce::Rectangle (left + lampW + gap, area.getY(), tw + 2.0f * s, area.getHeight()),
                    juce::Justification::centredLeft, false);
    }

    void LookAndFeel::drawKnob (juce::Graphics& g, juce::Point<float> centre, float size, float angle, bool dial)
    {
        const auto& t = theme();

        // A main knob follows the design (128 px skirt in a 172 px footprint,
        // the rest for the scale); a small one fills more of its square.
        const float skirt = dial ? size * 128.0f / 172.0f : size * 0.84f;
        const float cap   = skirt * 92.0f / 128.0f;

        if (dial)
            Draw::dialScale (g, centre, size / 172.0f, t, uiScale);

        knobCache.draw (g, centre, skirt, cap, t);
        Draw::knobPointer (g, centre, skirt, cap, angle, t);
    }

    void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                        float startAngle, float endAngle, juce::Slider& slider)
    {
        const auto  bounds = juce::Rectangle (x, y, width, height).toFloat();
        const float size   = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const float amount = juce::jlimit (0.0f, 1.0f, position);
        const bool  dial   = hasDial (slider);
        drawKnob (g, bounds.getCentre(), size, startAngle + (endAngle - startAngle) * amount, dial);
        if (dial && slider.getName().isNotEmpty())
            drawDialReadout (g, bounds.getCentre(), size, slider.getName().toUpperCase(), amount);
    }

    void LookAndFeel::drawDialReadout (juce::Graphics& g, juce::Point<float> centre, float size,
                                       const juce::String& name, float position) const
    {
        const auto& t = theme();
        const float k = size / 172.0f;
        const auto nameFont  = Fonts::legend (11.0f * k, true, 0.22f);
        const auto valueFont = Fonts::readout (10.0f * k);
        const auto value     = juce::String (juce::roundToInt (position * 100.0f)) + "%";
        const float gap      = 6.0f * k;
        const float nameW    = Fonts::width (nameFont, name);
        const float valueW   = Fonts::width (valueFont, value);
        const float left     = centre.x - (nameW + gap + valueW) * 0.5f;
        const float top      = centre.y - size * 0.5f + 154.0f * k;

        g.setFont (nameFont);
        Draw::engravedText (g, name, { left, top, nameW + 2.0f * k, 14.0f * k },
                            juce::Justification::centredLeft, t.ink.regular, t, uiScale);
        g.setFont (valueFont);
        Draw::engravedText (g, value, { left + nameW + gap, top, valueW + 2.0f * k, 14.0f * k },
                            juce::Justification::centredLeft, t.ink.muted, t, uiScale);
    }

    void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                        float, float, juce::Slider::SliderStyle, juce::Slider&)
    {
        Draw::fader (g, juce::Rectangle (x, y, width, height).toFloat(), sliderPos, theme(), uiScale);
    }

    // Pop-up menus: a small plate. Sizes are the design's, at the face's scale.
    namespace Menu
    {
        constexpr float border     = 4.0f;    // plate edge to the items
        constexpr float itemHeight = 20.0f;
        constexpr float headHeight = 18.0f;
        constexpr float ruleHeight = 9.0f;
        constexpr float gutter     = 20.0f;   // left of the text: the LED of a ticked item
        constexpr float padRight   = 14.0f;
        constexpr float radius     = 4.0f;
    }

    void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
    {
        const auto& t = theme();
        const float s = uiScale;
        const auto r = juce::Rectangle<int> (width, height).toFloat();
        g.setGradientFill (juce::ColourGradient::vertical (t.plate.top, 0.0f, t.plate.bottom, (float) height));
        g.fillRoundedRectangle (r, Menu::radius * s);
        // A bevel along the top edge, the plate's edge round it.
        g.setColour (t.plate.bevel);
        g.fillRect (r.reduced (Menu::radius * s, 0.0f).withHeight (Draw::hairline (s)).translated (0.0f, Draw::hairline (s)));
        g.setColour (t.plate.edge);
        g.drawRoundedRectangle (r.reduced (0.5f), Menu::radius * s, 1.0f);
    }

    int LookAndFeel::getPopupMenuBorderSize()
    {
        return juce::roundToInt (Menu::border * uiScale);
    }

    juce::Font LookAndFeel::getPopupMenuFont()
    {
        return Fonts::legend (13.0f * uiScale, false, 0.02f);
    }

    void LookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                                 int& idealWidth, int& idealHeight)
    {
        const float s = uiScale;
        if (standardMenuItemHeight < 0)
        {
            // A section header: JUCE adds half the height and a quarter of the width to this.
            idealHeight = juce::roundToInt (Menu::headHeight * s / 1.5f);
            idealWidth  = juce::roundToInt (juce::GlyphArrangement::getStringWidth (getPopupMenuFont(), text) + 8.0f * s);
            return;
        }
        if (isSeparator)
        {
            idealWidth  = juce::roundToInt (40.0f * s);
            idealHeight = juce::roundToInt (Menu::ruleHeight * s);
            return;
        }
        idealHeight = juce::roundToInt (Menu::itemHeight * s);
        idealWidth  = juce::roundToInt (juce::GlyphArrangement::getStringWidth (getPopupMenuFont(), text)
                                        + (Menu::gutter + Menu::padRight) * s);
    }

    void LookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                                         bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                         const juce::String& text, const juce::String& shortcutKeyText,
                                         const juce::Drawable* icon, const juce::Colour* textColour)
    {
        const auto& t = theme();
        const float s = uiScale;
        const auto r = area.toFloat();

        if (isSeparator)
        {
            Draw::engravedLineH (g, r.getX() + 6.0f * s, r.getRight() - 6.0f * s,
                                 std::floor (r.getCentreY() - Draw::hairline (s)), t, s);
            return;
        }

        const bool lit = isHighlighted && isActive;
        if (lit)
        {
            // The item under the mouse: a black key.
            const auto key = r.reduced (2.0f * s, 1.0f * s);
            g.setGradientFill (juce::ColourGradient::vertical (t.key.top, key.getY(), t.key.bottom, key.getBottom()));
            g.fillRoundedRectangle (key, 2.5f * s);
            g.setColour (t.key.edge);
            g.drawRoundedRectangle (key.reduced (0.5f), 2.5f * s, 1.0f);
        }

        auto ink = textColour != nullptr ? *textColour : t.ink.regular;
        if (lit)
            ink = t.key.legend;
        if (! isActive)
            ink = ink.withMultipliedAlpha (0.4f);

        auto row = r.withTrimmedRight (Menu::padRight * 0.5f * s);
        const auto gutter = row.removeFromLeft (Menu::gutter * s);
        if (icon != nullptr)
            icon->drawWithin (g, gutter.reduced (5.0f * s), juce::RectanglePlacement::centred, isActive ? 1.0f : 0.4f);
        else if (isTicked)
            Draw::led (g, gutter.getCentre().translated (1.0f * s, 0.0f), 6.0f * s, t.led.status, 1.0f, t, s);

        if (hasSubMenu)
        {
            const auto arrow = row.removeFromRight (10.0f * s);
            const auto c = arrow.getCentre();
            juce::Path chevron;
            chevron.startNewSubPath (c.x - 1.5f * s, c.y - 3.5f * s);
            chevron.lineTo (c.x + 2.0f * s, c.y);
            chevron.lineTo (c.x - 1.5f * s, c.y + 3.5f * s);
            g.setColour (ink);
            g.strokePath (chevron, juce::PathStrokeType (1.4f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const auto font = getPopupMenuFont();
        g.setFont (font);
        g.setColour (ink);
        if (shortcutKeyText.isNotEmpty())
        {
            g.setFont (Fonts::legend (11.0f * s, false, 0.04f));
            const auto shortcutInk = isActive ? t.ink.muted : t.ink.muted.withMultipliedAlpha (0.4f);
            g.setColour (lit ? ink : shortcutInk);
            g.drawText (shortcutKeyText, row, juce::Justification::centredRight, false);
            g.setFont (font);
            g.setColour (ink);
        }
        g.drawFittedText (text, row.toNearestInt(), juce::Justification::centredLeft, 1, 0.9f);
    }

    void LookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
    {
        // An engraved legend, as on the plate.
        const auto& t = theme();
        const float s = uiScale;
        g.setFont (Fonts::legend (10.0f * s, true, 0.16f));
        Draw::engravedText (g, name.toUpperCase(), area.toFloat().withTrimmedLeft (8.0f * s).withTrimmedTop (3.0f * s),
                            juce::Justification::centredLeft, t.ink.muted, t, s);
    }

    juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                                        juce::Rectangle<int> parentArea)
    {
        // A tooltip is plain text in a window: wrap it at a readable width.
        const auto font = Fonts::legend (14.0f, false, 0.02f);
        juce::TextLayout layout;
        juce::AttributedString text;
        text.append (tipText, font, juce::Colours::white);
        layout.createLayoutWithBalancedLineLengths (text, 260.0f);

        const int w = (int) std::ceil (layout.getWidth()) + 16;
        const int h = (int) std::ceil (layout.getHeight()) + 10;
        return juce::Rectangle (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6, w, h)
            .constrainedWithin (parentArea);
    }

    void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
    {
        const auto& t = theme();
        const auto r = juce::Rectangle (width, height).toFloat();
        g.setColour (t.cut.window);
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (t.key.edge);
        g.drawRoundedRectangle (r.reduced (0.5f), 2.0f, 1.0f);

        juce::AttributedString s;
        s.setJustification (juce::Justification::centredLeft);
        s.append (text, Fonts::legend (14.0f, false, 0.02f), t.key.legend);
        juce::TextLayout layout;
        layout.createLayoutWithBalancedLineLengths (s, (float) width - 16.0f);
        layout.draw (g, r.reduced (8.0f, 5.0f));
    }

    void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
    {
        Draw::recess (g, juce::Rectangle (width, height).toFloat().withTrimmedBottom (1.0f), 2.0f * uiScale,
                      editor.findColour (juce::TextEditor::backgroundColourId), theme(), uiScale, Draw::CutStyle::groove);
    }

    void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
    {
        if (! editor.isEnabled())
            return;
        const bool focused = editor.hasKeyboardFocus (true) && ! editor.isReadOnly();
        g.setColour (editor.findColour (focused ? juce::TextEditor::focusedOutlineColourId
                                                : juce::TextEditor::outlineColourId));
        g.drawRoundedRectangle (juce::Rectangle (width, height).toFloat().withTrimmedBottom (1.0f).reduced (0.5f),
                                2.0f * uiScale, focused ? 1.5f : 1.0f);
    }

    void LookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h, bool, bool)
    {
        const auto& t = theme();
        const auto size = (float) juce::jmin (w, h);
        for (int step = 1; step <= 3; ++step)
        {
            const float i = 0.3f * (float) step;
            g.setColour (t.plate.groove);
            g.drawLine ((float) w - size * i, (float) h, (float) w, (float) h - size * i, 1.0f);
            g.setColour (t.plate.bevel);
            g.drawLine ((float) w - size * i + 1.0f, (float) h, (float) w, (float) h - size * i + 1.0f, 1.0f);
        }
    }
}
