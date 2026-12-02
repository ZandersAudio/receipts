#include "ZandersTheme.h"

namespace Zanders
{
    namespace
    {
        juce::Colour white (float alpha) { return juce::Colours::white.withAlpha (alpha); }
        juce::Colour black (float alpha) { return juce::Colours::black.withAlpha (alpha); }
        juce::Colour rgb (juce::uint32 argb) { return juce::Colour (argb); }

        // Brushed aluminium.
        Theme makeLight()
        {
            Theme t;
            t.isDark = false;
            t.plate = { rgb (0xffdcdfe3), rgb (0xffc6cacf), rgb (0xffb4b8be), rgb (0xff8f9399),
                        white (0.06f), black (0.035f), white (0.6f), black (0.18f), white (0.55f), 1.0f };
            t.ink   = { rgb (0xff1d1f23), rgb (0xff26292e), rgb (0xff3d4148), rgb (0xff6e4600), rgb (0xff9e2a18) };

            t.key.top    = rgb (0xff3d3f44);
            t.key.bottom = rgb (0xff1c1d20);
            t.key.edge   = rgb (0xff0d0e10);
            t.key.shine  = 0.14f;
            t.key.plateHighlight = 0.6f;
            t.key.drop     = 0.3f;
            t.key.dropBlur = 3.0f;

            t.cut.window      = rgb (0xff1b1c1f);
            t.cut.meterWindow = rgb (0xff131416);
            t.cut.groove      = rgb (0xff15161a);
            t.cut.inner       = 0.9f;
            t.cut.bevel       = 0.6f;
            t.cut.meterInner  = 0.85f;
            t.cut.meterBevel  = 0.65f;

            t.knob.knurlHi  = rgb (0xff2a2c30);
            t.knob.knurlLo  = rgb (0xff101113);
            t.knob.drop     = 0.45f;
            t.knob.dropBlur = 14.0f;
            t.knob.ring     = 0.0f;

            t.fader = { rgb (0xff26282c), rgb (0xff4a4d52), rgb (0xfff1ede0) };
            t.screw = { rgb (0xfff6f7f8), rgb (0xff9a9ea4), rgb (0xff63676c), rgb (0xff4b4e53) };
            t.led.socket = rgb (0xff2a2b2e);
            t.meter.lowOff  = rgb (0xff1f3322);
            t.meter.midOff  = rgb (0xff3a3120);
            t.meter.highOff = rgb (0xff3a2220);
            return t;
        }

        // Black anodised.
        Theme makeDark()
        {
            Theme t;
            t.isDark = true;
            t.plate = { rgb (0xff2e3034), rgb (0xff1f2124), rgb (0xff17181b), rgb (0xff0b0c0d),
                        white (0.025f), black (0.12f), white (0.07f), black (0.55f), black (0.6f), -1.0f };
            t.ink   = { rgb (0xffeef0f2), rgb (0xffd9dce0), rgb (0xff9aa0a8), rgb (0xffffb020), rgb (0xffff6a52) };

            t.key.top    = rgb (0xff4b4e54);
            t.key.bottom = rgb (0xff2a2c30);
            t.key.edge   = rgb (0xff060708);
            t.key.shine  = 0.18f;
            t.key.plateHighlight = 0.06f;
            t.key.drop     = 0.6f;
            t.key.dropBlur = 4.0f;

            t.cut.window      = rgb (0xff0c0d0e);
            t.cut.meterWindow = rgb (0xff0a0b0c);
            t.cut.groove      = rgb (0xff060708);
            t.cut.inner       = 0.95f;
            t.cut.bevel       = 0.08f;
            t.cut.meterInner  = 0.95f;
            t.cut.meterBevel  = 0.07f;

            t.knob.knurlHi  = rgb (0xff2e3034);
            t.knob.knurlLo  = rgb (0xff111214);
            t.knob.drop     = 0.7f;
            t.knob.dropBlur = 16.0f;
            t.knob.ring     = 0.07f;

            t.fader = { rgb (0xff8f9399), rgb (0xffe9ebee), rgb (0xff1b1c1f) };
            t.screw = { rgb (0xffa3a7ad), rgb (0xff55585d), rgb (0xff2a2c2f), rgb (0xff18191b) };
            t.led.socket = rgb (0xff0b0c0d);
            t.meter.lowOff  = rgb (0xff18261a);
            t.meter.midOff  = rgb (0xff2b2518);
            t.meter.highOff = rgb (0xff2b1a18);
            return t;
        }
    }

    const Theme& Theme::light()
    {
        static const Theme t = makeLight();
        return t;
    }

    const Theme& Theme::dark()
    {
        static const Theme t = makeDark();
        return t;
    }

    //==============================================================================
    ThemeManager& ThemeManager::get()
    {
        // The Desktop first, so that it is deleted at shutdown after us (we
        // stop listening to it then).
        juce::Desktop::getInstance();
        return *getInstance();
    }

    ThemeManager::ThemeManager()
    {
        // One file for every Zanders plug-in, e.g. on a Mac
        // ~/Library/Application Support/Zanders/Zanders.settings.
        juce::PropertiesFile::Options options;
        options.applicationName     = "Zanders";
        options.filenameSuffix      = "settings";
        options.folderName          = "Zanders";
        options.osxLibrarySubFolder = "Application Support";
        options.commonToAllUsers    = false;
        options.storageFormat       = juce::PropertiesFile::storeAsXML;
        settings = std::make_unique<juce::PropertiesFile> (options);

        mode = fromString (settings->getValue ("theme"));
        lastDark = isDark();
        juce::Desktop::getInstance().addDarkModeSettingListener (this);
    }

    ThemeManager::~ThemeManager()
    {
        juce::Desktop::getInstance().removeDarkModeSettingListener (this);
        clearSingletonInstance();
    }

    void ThemeManager::setMode (ThemeMode newMode)
    {
        settings->setValue ("theme", toString (newMode));
        settings->saveIfNeeded();

        if (newMode == mode)
            return;

        mode = newMode;
        notify();
    }

    void ThemeManager::reloadSavedMode()
    {
        settings->reload();
        if (const auto saved = fromString (settings->getValue ("theme")); saved != mode)
        {
            mode = saved;
            notify();
        }
    }

    bool ThemeManager::isDark() const noexcept
    {
        switch (mode)
        {
            case ThemeMode::light: return false;
            case ThemeMode::dark:  return true;
            case ThemeMode::automatic: break;
        }
        return juce::Desktop::getInstance().isDarkModeActive();
    }

    void ThemeManager::darkModeSettingChanged()
    {
        if (mode == ThemeMode::automatic && isDark() != lastDark)
            notify();
    }

    void ThemeManager::notify()
    {
        lastDark = isDark();
        listeners.call ([] (Listener& l) { l.themeChanged(); });
    }

    juce::String ThemeManager::toString (ThemeMode m)
    {
        switch (m)
        {
            case ThemeMode::light: return "light";
            case ThemeMode::dark:  return "dark";
            case ThemeMode::automatic: break;
        }
        return "auto";
    }

    ThemeMode ThemeManager::fromString (const juce::String& s)
    {
        if (s == "light") return ThemeMode::light;
        if (s == "dark")  return ThemeMode::dark;
        return ThemeMode::automatic;
    }
}
