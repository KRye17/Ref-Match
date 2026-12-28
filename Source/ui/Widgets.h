#pragma once
#include "../PluginProcessor.h"
#include <BinaryData.h>

namespace ui
{
inline juce::String th (const char* s) { return juce::String::fromUTF8 (s); }

struct Theme
{
    juce::uint32 bg, card, border, ink, grey, accent, track, pill, face, faceLow, onInk;
};
constexpr int kThemes = 4;
inline const Theme themes[kThemes] = {
    // Blueprint and yellow ruler
    { 0xff142a4a, 0xff1c365c, 0xff35527c, 0xfff4f7fc, 0xff93a8c8, 0xfff9ca10, 0xff2c4770, 0xff24406a, 0xff254066, 0xff1a3054, 0xff142a4a },
    // Clean studio daylight
    { 0xfff1f2f4, 0xfffafbfc, 0xffd6d8dc, 0xff1b1d22, 0xff8a8e97, 0xffe5604c, 0xffd9dbe0, 0xffe4e6ea, 0xffffffff, 0xffe9ebee, 0xffffffff },
    // Midnight dark studio
    { 0xff17181b, 0xff212327, 0xff3a3d43, 0xfff2f3f5, 0xff8b8f98, 0xff2ed3ad, 0xff363940, 0xff2b2e33, 0xff303339, 0xff232529, 0xff17181b },
    // Sakura: cream, pink and butter yellow
    { 0xfffcefd9, 0xfffdf4e2, 0xfff3c878, 0xff4a3036, 0xff8f7073, 0xffe5638a, 0xfffbe5b4, 0xfffbdfe0, 0xfffde6e4, 0xfffbd7da, 0xfffdf2df },
};

// the colours in use; applyTheme() swaps them all (message thread only)
inline juce::Colour bg, card, border, ink, grey, coral, track, pill, face, faceLow, onInk;
const juce::Colour green (0xff4a9d72), warn (0xffe5604c);

inline void applyTheme (int index)
{
    const auto& t = themes[juce::jlimit (0, kThemes - 1, index)];
    bg = juce::Colour (t.bg); card = juce::Colour (t.card); border = juce::Colour (t.border); ink = juce::Colour (t.ink);
    grey = juce::Colour (t.grey); coral = juce::Colour (t.accent); track = juce::Colour (t.track); pill = juce::Colour (t.pill);
    face = juce::Colour (t.face); faceLow = juce::Colour (t.faceLow); onInk = juce::Colour (t.onInk);
}

/** The chosen theme is a user preference, shared by every project. */
inline juce::File themeFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("E-Ruler").getChildFile ("theme.txt");
}
inline int loadTheme() { return themeFile().existsAsFile() ? juce::jlimit (0, kThemes - 1, themeFile().loadFileAsString().getIntValue()) : 0; }
inline void saveTheme (int index)
{
    if (themeFile().getParentDirectory().createDirectory().wasOk()) themeFile().replaceWithText (juce::String (index));
}

// rounded, bold fonts carried inside the plugin: Nunito for Latin, Mitr for text with Thai in it
inline bool hasThai (const juce::String& s)
{
    for (auto c = s.getCharPointer(); ! c.isEmpty(); ++c)
        if (*c >= 0x0e00 && *c <= 0x0e7f) return true;
    return false;
}
inline juce::Typeface::Ptr typeface (bool thai)
{
    static const auto latin = juce::Typeface::createSystemTypefaceFor (BinaryData::NunitoExtraBold_ttf, BinaryData::NunitoExtraBold_ttfSize);
    static const auto other = juce::Typeface::createSystemTypefaceFor (BinaryData::MitrSemiBold_ttf, BinaryData::MitrSemiBold_ttfSize);
    return thai ? other : latin;
}
inline juce::Font font (float h, bool thai = false)
{
    return juce::Font (juce::FontOptions (typeface (thai)).withHeight (thai ? h * 1.15f : h));
}
inline void write (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> area, float size, juce::Colour c,
                   bool = false, juce::Justification j = juce::Justification::centred)
{
    g.setFont (font (size, hasThai (s)));
    g.setColour (c);
    g.drawFittedText (s, area, j, 1, 0.8f);
}
inline void drawCard (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    juce::Path p;
    p.addRoundedRectangle (r, radius);
    juce::DropShadow (juce::Colour (0x18000000), 8, { 0, 3 }).drawForPath (g, p);
    g.setColour (card);
    g.fillPath (p);
    g.setColour (border);
    g.strokePath (p, juce::PathStrokeType (1.2f));
}

enum class Icon { open, save, load, level, power, redo, seconds, wand, close, clarity, stereo, dynamics, clean };

/** Line icons, drawn inside a 24 x 24 box. */
inline void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour)
{
    juce::Path p;
    const auto line = [&p] (float x1, float y1, float x2, float y2) { p.startNewSubPath (x1, y1); p.lineTo (x2, y2); };
    switch (icon)
    {
        case Icon::open:      // waveform with a plus
            for (auto [x, h] : { std::pair<float, float> { 2, 4 }, { 6, 12 }, { 10, 18 }, { 14, 8 } }) line (x, 12 - h / 2, x, 12 + h / 2);
            line (19, 8, 19, 16); line (15.5f, 12, 22.5f, 12); break;
        case Icon::save:
            p.addRoundedRectangle (3, 3, 18, 18, 2); p.addRectangle (7, 3, 9, 6); p.addRectangle (7, 13, 10, 8); break;
        case Icon::load:      // folder
            p.startNewSubPath (2, 19); p.lineTo (2, 5); p.lineTo (9, 5); p.lineTo (12, 8); p.lineTo (22, 8); p.lineTo (22, 19); p.closeSubPath(); break;
        case Icon::level:     // two equal bars
            line (4, 9, 20, 9); line (4, 15, 20, 15); line (8, 6, 8, 12); line (16, 12, 16, 18); break;
        case Icon::power:
            p.addCentredArc (12, 13, 8, 8, 0, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true); line (12, 2, 12, 11); break;
        case Icon::redo:
            p.addCentredArc (12, 12, 8, 8, 0, 0.9f, 5.9f, true); line (15, 3, 16, 7.5f); line (16, 7.5f, 11.5f, 9); break;
        case Icon::seconds:   // stopwatch
            p.addEllipse (4, 6, 16, 16); line (12, 14, 12, 9); line (9, 2, 15, 2); line (12, 2, 12, 6); break;
        case Icon::wand:
            line (4, 20, 15, 9); line (17, 3, 17, 7); line (15, 5, 19, 5); line (20, 10, 20, 14); line (18, 12, 22, 12); line (9, 3, 9, 6); line (7.5f, 4.5f, 10.5f, 4.5f); break;
        case Icon::close:     line (6, 6, 18, 18); line (18, 6, 6, 18); break;
        case Icon::clarity:   // EQ curve with a node
            p.startNewSubPath (2, 10); p.cubicTo (6, 10, 7, 18, 10, 18); p.cubicTo (13, 18, 13, 6, 17, 6); p.cubicTo (19, 6, 20, 10, 22, 10);
            p.addEllipse (8, 16, 4, 4); break;
        case Icon::stereo:    p.addEllipse (2, 5, 14, 14); p.addEllipse (8, 5, 14, 14); break;
        case Icon::dynamics:
            p.startNewSubPath (1, 12); p.lineTo (5, 12); p.lineTo (7, 4); p.lineTo (10, 20); p.lineTo (13, 7); p.lineTo (15, 16); p.lineTo (17, 12); p.lineTo (23, 12); break;
        case Icon::clean:     // sparkles
            p.startNewSubPath (10, 3); p.quadraticTo (11, 11, 19, 12); p.quadraticTo (11, 13, 10, 21); p.quadraticTo (9, 13, 1, 12); p.quadraticTo (9, 11, 10, 3);
            line (19, 2, 19, 8); line (16, 5, 22, 5); line (20, 17, 20, 21); line (18, 19, 22, 19); break;
    }
    const auto t = juce::RectanglePlacement (juce::RectanglePlacement::centred).getTransformToFit ({ 0, 0, 24, 24 }, area);
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (juce::jmax (1.6f, area.getWidth() / 13.0f), juce::PathStrokeType::curved,
                                           juce::PathStrokeType::rounded), t);
}

/** A round button that shows an icon. With invert set, the toggle state means "bypassed". */
class IconButton : public juce::Button
{
public:
    IconButton (Icon i, const juce::String& tip, bool invertState = false) : juce::Button (tip), icon (i), invert (invertState)
    {
        setTooltip (tip);
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (2);
        const bool lit = invert ? ! getToggleState() : getToggleState();
        const bool filled = lit && getClickingTogglesState();
        juce::Path p;
        p.addEllipse (r);
        juce::DropShadow (juce::Colour (0x18000000), 4, { 0, 2 }).drawForPath (g, p);
        g.setColour ((filled ? ink : face).contrasting (down ? 0.12f : over ? 0.06f : 0.0f));
        g.fillPath (p);
        g.setColour (border);
        g.strokePath (p, juce::PathStrokeType (1.0f));
        drawIcon (g, icon, r.reduced (r.getWidth() * 0.22f), filled ? onInk : ink);
    }
private:
    Icon icon;
    bool invert;
};

/** A knob that a plain click (no drag) switches on or off. */
class TapKnob : public juce::Slider
{
public:
    std::function<void()> onTap;
    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::Slider::mouseUp (e);
        if (onTap != nullptr && e.getDistanceFromDragStart() < 4) onTap();
    }
};

/** The "E" of the logo, drawn as a piece of ruler. Clicking it changes the theme. */
class LogoButton : public juce::Button
{
public:
    LogoButton() : juce::Button ("theme") { setTooltip (th ("Change colour theme")); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        // drawn on a 188 x 258 grid
        const auto toArea = juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                .getTransformToFit ({ 0, 0, 188, 258 }, getLocalBounds().toFloat());
        juce::Path body;
        body.addRoundedRectangle (0.0f, 0.0f, 188.0f, 258.0f, 34.0f);
        g.setColour (coral.contrasting (down ? 0.2f : over ? 0.1f : 0.0f));
        g.fillPath (body, toArea);

        g.setColour (onInk);
        juce::Path ticks;
        for (int i = 0; i < 6; ++i)
            ticks.addRoundedRectangle (-4.0f, 52.0f + (float) i * 29.2f, 37.0f, 9.0f, 4.5f);
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (body, toArea);
        g.fillPath (ticks, toArea);

        juce::Path e;
        e.startNewSubPath (54, 52);
        for (auto [x, y] : { std::pair<float, float> { 153, 52 }, { 153, 86 }, { 91, 86 }, { 91, 112 }, { 143, 112 }, { 143, 145 },
                             { 91, 145 }, { 91, 174 }, { 153, 174 }, { 153, 208 }, { 54, 208 } })
            e.lineTo (x, y);
        e.closeSubPath();
        g.fillPath (e.createPathWithRoundedCorners (10.0f), toArea);
    }
};

struct Look : juce::LookAndFeel_V4
{
    Look();
    void applyColours();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override { return typeface (false); }
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
};
}
