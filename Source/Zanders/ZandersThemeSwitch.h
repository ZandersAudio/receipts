#pragma once

#include "ZandersDraw.h"

#include <array>

namespace Zanders
{
    /**
        The three-position switch in a plug-in's header that picks the theme:
        Auto (follow the computer), Light or Dark. Designed 41 x 16 px; draws
        at whatever size it is given.
    */
    class ThemeSwitch final : public juce::Component,
                              public juce::TooltipClient,
                              private ThemeManager::Listener
    {
    public:
        ThemeSwitch()
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setWantsKeyboardFocus (false);
            setTitle ("Theme");
            ThemeManager::get().addListener (this);
        }

        ~ThemeSwitch() override
        {
            if (auto* manager = ThemeManager::getInstanceWithoutCreating())
                manager->removeListener (this);
        }

        void paint (juce::Graphics& g) override
        {
            const auto& t = theme();
            const float s = (float) getWidth() / 41.0f;
            const auto tray = getLocalBounds().toFloat().withTrimmedBottom (juce::jmax (1.0f, s));
            Draw::recess (g, tray, 2.0f * s, t.cut.window, t, s);

            const auto selected = (int) ThemeManager::get().getMode();
            for (int i = 0; i < 3; ++i)
            {
                const auto seg = segment (i, tray, s);
                const bool on = i == selected;
                if (on)
                {
                    g.setGradientFill (juce::ColourGradient::vertical (t.key.top, seg.getY(), t.key.bottom, seg.getBottom()));
                    g.fillRoundedRectangle (seg, 1.5f * s);
                    g.setColour (juce::Colours::white.withAlpha (0.14f));
                    g.fillRect (seg.reduced (1.5f * s, 0.0f).withHeight (juce::jmax (1.0f, 0.75f * s)));
                }

                juce::Path icon = iconFor (i, seg.getCentre(), 9.0f * s);
                if (on)
                    juce::DropShadow (t.led.amber.withAlpha (0.7f), juce::jmax (1, juce::roundToInt (2.0f * s)), {})
                        .drawForPath (g, icon);
                g.setColour (on ? t.led.amber : t.cut.idle);
                g.fillPath (icon);
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mouseWasClicked() || ! getLocalBounds().contains (e.getPosition()))
                return;
            ThemeManager::get().setMode (modes[(size_t) segmentAt (e.position.x)]);
        }

        juce::String getTooltip() override
        {
            static const std::array<const char*, 3> tips { "Follow the computer's appearance", "Always light", "Always dark" };
            return tips[(size_t) segmentAt ((float) getMouseXYRelative().x)];
        }

    private:
        static constexpr std::array<ThemeMode, 3> modes { ThemeMode::automatic, ThemeMode::light, ThemeMode::dark };

        void themeChanged() override { repaint(); }

        int segmentAt (float x) const
        {
            return juce::jlimit (0, 2, (int) (x / juce::jmax (1.0f, (float) getWidth()) * 3.0f));
        }

        static juce::Rectangle<float> segment (int i, juce::Rectangle<float> tray, float s)
        {
            const auto inner = tray.reduced (1.0f * s);
            const float gap  = 1.0f * s;
            const float w    = (inner.getWidth() - 2.0f * gap) / 3.0f;
            return { inner.getX() + (float) i * (w + gap), inner.getY(), w, inner.getHeight() };
        }

        /** Auto: a half-filled circle. Light: a sun. Dark: a crescent. */
        static juce::Path iconFor (int i, juce::Point<float> c, float size)
        {
            juce::Path p;
            const float r = size * 0.5f;
            if (i == 0)
            {
                p.addEllipse (juce::Rectangle (size, size).withCentre (c));
                p.addEllipse (juce::Rectangle (size, size).withCentre (c).reduced (size * 0.12f));
                p.setUsingNonZeroWinding (false);
                juce::Path half;
                half.addPieSegment (juce::Rectangle (size, size).withCentre (c).reduced (size * 0.12f),
                                    juce::MathConstants<float>::pi, juce::MathConstants<float>::twoPi, 0.0f);
                p.addPath (half);
            }
            else if (i == 1)
            {
                p.addEllipse (juce::Rectangle (size * 0.44f, size * 0.44f).withCentre (c));
                for (int ray = 0; ray < 8; ++ray)
                {
                    juce::Path line;
                    line.addRoundedRectangle (-size * 0.05f, -r, size * 0.1f, size * 0.2f, size * 0.05f);
                    p.addPath (line, juce::AffineTransform::rotation ((float) ray * juce::MathConstants<float>::pi / 4.0f)
                                         .translated (c));
                }
            }
            else
            {
                // A crescent: the moon's outer arc, then the bite's arc back
                // through the moon, between the two circles' crossing points.
                const float moonR = size * 0.46f;
                const float biteR = size * 0.38f;
                const auto  bite  = c.translated (size * 0.28f, -size * 0.2f);
                const float d     = c.getDistanceFrom (bite);
                const float along = (moonR * moonR - biteR * biteR + d * d) / (2.0f * d);
                const float h     = std::sqrt (juce::jmax (0.0f, moonR * moonR - along * along));
                const auto  dir   = (bite - c) / d;
                const juce::Point perp (-dir.y, dir.x);
                const auto  base  = c + dir * along;
                const auto  p1    = base + perp * h;
                const auto  p2    = base - perp * h;

                p.startNewSubPath (p1);
                p.addCentredArc (c.x, c.y, moonR, moonR, 0.0f, angleOf (c, p1),
                                 arcEnd (angleOf (c, p1), angleOf (c, p2), angleOf (c, bite), false));
                p.addCentredArc (bite.x, bite.y, biteR, biteR, 0.0f, angleOf (bite, p2),
                                 arcEnd (angleOf (bite, p2), angleOf (bite, p1), angleOf (bite, c), true));
                p.closeSubPath();
            }
            return p;
        }

        /** The angle of `p` round `centre`, clockwise from 12 o'clock as juce::Path wants. */
        static float angleOf (juce::Point<float> centre, juce::Point<float> p)
        {
            return std::atan2 (p.x - centre.x, centre.y - p.y);
        }

        /** Where an arc from `from` to `to` ends so that it passes through
            `via` (or, with `through` false, avoids it). */
        static float arcEnd (float from, float to, float via, bool through)
        {
            const float clockwise = wrapAngle (to - from);
            const bool  viaOnClockwise = wrapAngle (via - from) < clockwise;
            return from + (viaOnClockwise == through ? clockwise : clockwise - juce::MathConstants<float>::twoPi);
        }

        /** `a` brought into 0 to 2 pi. */
        static float wrapAngle (float a)
        {
            constexpr float twoPi = juce::MathConstants<float>::twoPi;
            return a - twoPi * std::floor (a / twoPi);
        }

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThemeSwitch)
    };
}
