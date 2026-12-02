#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_data_structures/juce_data_structures.h>

#include <map>
#include <tuple>

/**
    Zanders Plugins Designs: the rack-hardware look every Zanders plug-in shares.

    This folder is plug-in neutral (nothing in it knows about PreDrop), so the
    next plug-in can copy or share it as it is. It holds:

      - Theme: the design system's colour tokens, one set for the light theme
        (brushed aluminium) and one for the dark theme (black anodised).
      - ThemeManager: which theme is showing. Auto (the default) follows the
        computer's dark-mode setting; Light and Dark pin it. The choice is saved
        once per user in a shared "Zanders" settings file, so every Zanders
        plug-in uses the same one.
      - Fonts: the legend (condensed sans) and readout (mono) faces.

    Token names follow the design system: plate-top is plateTop, and so on.
*/
namespace Zanders
{
    struct Theme
    {
        /** The brushed plate and what's engraved in it. */
        struct Plate
        {
            juce::Colour top;
            juce::Colour mid;
            juce::Colour bottom;
            juce::Colour edge;
            juce::Colour brushLight;
            juce::Colour brushDark;
            juce::Colour bevel;          // the highlight under anything cut into the plate
            juce::Colour groove;         // an engraved line's dark half
            juce::Colour engrave;        // an engraved legend's shadow
            float engraveOffset = 1.0f;  // +1 px down (light) or -1 px up (dark)
        };

        /** Ink on the plate. */
        struct Ink
        {
            juce::Colour strong;    // the house half of the wordmark
            juce::Colour regular;   // legends, dial numbers, ticks
            juce::Colour muted;     // readouts
            juce::Colour warn;      // a warning on the plate
            juce::Colour brand;     // the plug-in half of the wordmark
        };

        /** Black push keys (black in both themes; only their shadows change). */
        struct Key
        {
            juce::Colour top;
            juce::Colour bottom;
            juce::Colour edge;
            juce::Colour legend  { 0xffefe9d6 };
            juce::Colour lampOff { 0xff4a2620 };
            float shine = 0.0f;              // alpha of the white top-edge shine
            float plateHighlight = 0.0f;     // alpha of the white line on the plate under a key
            float drop = 0.0f;               // alpha of the black drop shadow
            float dropBlur = 0.0f;
        };

        /** Things cut into the plate: windows, grooves, the switch tray. */
        struct Cut
        {
            juce::Colour window;
            juce::Colour meterWindow;
            juce::Colour groove;
            juce::Colour idle { 0xff8a9098 };   // unselected icons and quiet text in a window
            float inner = 0.0f;                 // alpha of the inner shadow
            float bevel = 0.0f;                 // alpha of the plate's highlight under the cut
            float meterInner = 0.0f;
            float meterBevel = 0.0f;
        };

        struct Knob
        {
            juce::Colour knurlHi;
            juce::Colour knurlLo;
            juce::Colour capHi   { 0xfff1f2f4 };
            juce::Colour capLo   { 0xff9a9ea4 };
            juce::Colour capRim  { 0xff6f7379 };
            juce::Colour pointer { 0xffc8321e };
            float drop = 0.0f;
            float dropBlur = 0.0f;
            float ring = 0.0f;   // alpha of the faint ring round a skirt on the dark plate
        };

        struct Fader
        {
            juce::Colour edge;
            juce::Colour face;
            juce::Colour line;
        };

        struct Screw
        {
            juce::Colour hi;
            juce::Colour mid;
            juce::Colour lo;
            juce::Colour slot;
        };

        struct Led
        {
            juce::Colour socket;
            juce::Colour green  { 0xff39d353 };
            juce::Colour blue   { 0xff3fa9ff };
            juce::Colour red    { 0xffff4a3a };
            juce::Colour amber  { 0xffffb020 };
            juce::Colour status { 0xff5cff6e };
        };

        struct Meter
        {
            juce::Colour low  { 0xff46e05a };
            juce::Colour mid  { 0xffffbf2e };
            juce::Colour high { 0xffff4936 };
            juce::Colour lowOff;
            juce::Colour midOff;
            juce::Colour highOff;
        };

        bool  isDark = false;
        Plate plate;
        Ink   ink;
        Key   key;
        Cut   cut;
        Knob  knob;
        Fader fader;
        Screw screw;
        Led   led;
        Meter meter;

        static const Theme& light();
        static const Theme& dark();
    };

    enum class ThemeMode { automatic, light, dark };

    /** Which theme is showing, and the user's saved choice. Message thread only. */
    class ThemeManager final : public juce::DeletedAtShutdown,
                               private juce::DarkModeSettingListener
    {
    public:
        struct Listener
        {
            virtual ~Listener() = default;
            virtual void themeChanged() = 0;
        };

        static ThemeManager& get();

        ThemeMode getMode() const noexcept { return mode; }

        /** Saves the choice for every Zanders plug-in and repaints the open ones. */
        void setMode (ThemeMode newMode);

        /** Reads the saved choice again, in case another plug-in changed it. */
        void reloadSavedMode();

        bool isDark() const noexcept;
        const Theme& current() const noexcept { return isDark() ? Theme::dark() : Theme::light(); }

        void addListener (Listener* l)    { listeners.add (l); }
        void removeListener (Listener* l) { listeners.remove (l); }

        ~ThemeManager() override;

        JUCE_DECLARE_SINGLETON_SINGLETHREADED_MINIMAL_INLINE (ThemeManager)

    private:
        ThemeManager();
        void darkModeSettingChanged() override;
        void notify();

        static juce::String toString (ThemeMode);
        static ThemeMode fromString (const juce::String&);

        std::unique_ptr<juce::PropertiesFile> settings;
        ThemeMode mode = ThemeMode::automatic;
        bool lastDark = false;
        juce::ListenerList<Listener> listeners;

        JUCE_DECLARE_NON_COPYABLE (ThemeManager)
    };

    /** The theme showing now. */
    inline const Theme& theme() { return ThemeManager::get().current(); }

    /**
        Legend and readout faces: Barlow Condensed and IBM Plex Mono when they're
        installed, else the closest the computer has (Arial Narrow, then the
        default sans; the default mono). Letter spacing is in em.
    */
    namespace Fonts
    {
        inline juce::Font legend (float height, bool bold = true, float letterSpacingEm = 0.0f)
        {
            // The first condensed face the computer has (macOS ships Arial
            // Narrow, Windows Bahnschrift, Linux often Liberation Sans Narrow
            // or DejaVu Sans Condensed). Layouts assume a condensed face, so
            // without one the default sans is narrowed to about the same width.
            static const juce::String family = []
            {
                const auto names = juce::Font::findAllTypefaceNames();
                for (const auto* name : { "Barlow Condensed", "Arial Narrow", "Liberation Sans Narrow", "Roboto Condensed",
                                          "DejaVu Sans Condensed", "Bahnschrift SemiCondensed" })
                    if (names.contains (name))
                        return juce::String (name);
                return juce::String();
            }();

            auto options = juce::FontOptions().withHeight (height);
            if (family.isNotEmpty())
                options = options.withName (family);
            else
                options = options.withHorizontalScale (0.72f);
            if (bold)
                options = options.withStyle ("Bold");

            juce::Font f (options);
            if (std::abs (letterSpacingEm) > 1.0e-6f)
                f.setExtraKerningFactor (letterSpacingEm);
            return f;
        }

        inline juce::Font readout (float height, float letterSpacingEm = 0.0f)
        {
            static const juce::String family = juce::Font::findAllTypefaceNames().contains ("IBM Plex Mono")
                                                   ? juce::String ("IBM Plex Mono")
                                                   : juce::Font::getDefaultMonospacedFontName();

            juce::Font f (juce::FontOptions().withName (family).withHeight (height));
            if (std::abs (letterSpacingEm) > 1.0e-6f)
                f.setExtraKerningFactor (letterSpacingEm);
            return f;
        }

        /** How wide `text` is in `font`, in px. Message thread only.

            Shaping a line (HarfBuzz / CoreText) is slow next to everything else
            a key paints, and the same legends are measured on every repaint, so
            the widths are remembered (a few hundred at most). */
        inline float width (const juce::Font& font, const juce::String& text)
        {
            using Key = std::tuple<juce::String, juce::String, float, float, float, juce::String>;
            static std::map<Key, float> widths;

            Key key { font.getTypefaceName(), font.getTypefaceStyle(), font.getHeight(),
                      font.getExtraKerningFactor(), font.getHorizontalScale(), text };
            if (const auto known = widths.find (key); known != widths.end())
                return known->second;

            juce::GlyphArrangement arrangement;
            arrangement.addLineOfText (font, text, 0.0f, 0.0f);
            const float w = arrangement.getBoundingBox (0, -1, true).getWidth();

            if (widths.size() >= 256)
                widths.clear();
            widths.emplace (std::move (key), w);
            return w;
        }

        /** `text` cut with an ellipsis until it fits `room` px (never wrapped or shrunk). */
        inline juce::String fitted (const juce::Font& font, const juce::String& text, float room)
        {
            // From the code point: a "\u2026" literal isn't UTF-8 under MSVC's default code page.
            const auto ellipsis = juce::String::charToString ((juce::juce_wchar) 0x2026);
            auto result = text;
            for (auto kept = text; kept.isNotEmpty() && width (font, result) > room;)
            {
                kept = kept.dropLastCharacters (1).trimEnd();
                result = kept + ellipsis;
            }
            return result;
        }
    }
}
