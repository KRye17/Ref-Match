#pragma once
#include "../PluginProcessor.h"

namespace ui
{
inline juce::String th (const char* s) { return juce::String::fromUTF8 (s); }

const juce::Colour bg (0xfff1f2f4), card (0xfffafbfc), border (0xffd6d8dc), ink (0xff1b1d22), grey (0xff8a8e97),
                   coral (0xffee6c57), track (0xffd9dbe0), pill (0xffe4e6ea), green (0xff4a9d72);

inline juce::Font font (float h, bool bold = false)
{
    return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
}
inline void write (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> area, float size, juce::Colour c,
                   bool bold = false, juce::Justification j = juce::Justification::centred)
{
    g.setFont (font (size, bold));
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
        g.setColour ((filled ? ink : juce::Colours::white).contrasting (down ? 0.12f : over ? 0.06f : 0.0f));
        g.fillPath (p);
        g.setColour (border);
        g.strokePath (p, juce::PathStrokeType (1.0f));
        drawIcon (g, icon, r.reduced (r.getWidth() * 0.22f), filled ? juce::Colours::white : ink);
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

struct Look : juce::LookAndFeel_V4
{
    Look();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
};
}
