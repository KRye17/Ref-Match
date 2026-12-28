#include "Overlays.h"

namespace ui
{
namespace
{
// all three windows are 1288 x 408
const juce::Rectangle<float> plot (40, 72, 1208, 248);
constexpr double fLo = 20, fHi = 20000, dbTop = 9, dbBottom = -21;

float xOf (double f) { return plot.getX() + (float) (std::log (f / fLo) / std::log (fHi / fLo)) * plot.getWidth(); }
double freqAt (float x) { return fLo * std::pow (fHi / fLo, juce::jlimit (0.0, 1.0, (double) ((x - plot.getX()) / plot.getWidth()))); }
float yOf (double db) { return plot.getY() + (float) ((dbTop - db) / (dbTop - dbBottom)) * plot.getHeight(); }
double dbAt (float y) { return dbTop - (y - plot.getY()) / plot.getHeight() * (dbTop - dbBottom); }

juce::String hz (double f) { return f >= 1000 ? juce::String (f / 1000.0, 1) + "kHz" : juce::String (juce::roundToInt (f)) + "Hz"; }
void knobStyle (juce::Slider& s)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
}
}

ModuleOverlay::ModuleOverlay (MixCheckProcessor& p, const juce::String& t, const juce::String& c, const char* bypassId)
    : proc (p), title (t), chip (c), bypass (Icon::power, th ("Module on / off"), true)
{
    bypass.setClickingTogglesState (true);
    addAndMakeVisible (close);
    addAndMakeVisible (bypass);
    bypassLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.params, bypassId, bypass);
    close.onClick = [this] { if (onClose != nullptr) onClose(); };
}

void ModuleOverlay::attach (juce::Slider& s, const juce::String& id)
{
    addAndMakeVisible (s);
    links.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, id, s));
    if (auto* p = proc.params.getParameter (id))
        s.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void ModuleOverlay::resized()
{
    close.setBounds (getWidth() - 50, 12, 34, 34);
    bypass.setBounds (getWidth() - 92, 12, 34, 34);
}

void ModuleOverlay::paint (juce::Graphics& g)
{
    drawCard (g, getLocalBounds().toFloat(), 14);
    g.setColour (border);
    g.fillRect (1, 57, getWidth() - 2, 1);
    g.setFont (font (20, true));
    const int titleWidth = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (20, true), title));
    write (g, title, { 24, 16, titleWidth + 6, 28 }, 20, ink, true, juce::Justification::centredLeft);
    const juce::Rectangle<int> box (24 + titleWidth + 18, 19, 150, 22);
    g.setColour (pill);
    g.fillRoundedRectangle (box.toFloat(), 5);
    write (g, chip, box, 13, ink);
}

void ModuleOverlay::update (const mc::ScopeData& s, const std::shared_ptr<const Reference>& r)
{
    scope = s;
    ref = r;
    repaint();
}

//==============================================================================
ClarityOverlay::ClarityOverlay (MixCheckProcessor& p) : ModuleOverlay (p, "CLARITY", "3-Band Dynamic EQ", "bypassClarity")
{
    for (int i = 0; i < mc::kDynBands; ++i)
    {
        sens[i].setSliderStyle (juce::Slider::LinearHorizontal);
        sens[i].setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        sens[i].setTooltip (th ("Sensitivity of this band: right = cuts sooner"));
        attach (sens[i], "c" + juce::String (i + 1) + "s");
    }
    addAndMakeVisible (detect);
    detect.onClick = [this] { proc.autoDetect(); };
}

void ClarityOverlay::resized()
{
    ModuleOverlay::resized();
    for (int i = 0; i < mc::kDynBands; ++i) sens[i].setBounds (430 + i * 130, 348, 100, 22);
    detect.setBounds (840, 350, 42, 42);
}

juce::Point<float> ClarityOverlay::node (int i) const
{
    const auto n = juce::String (i + 1);
    return { xOf (proc.value ("c" + n + "f")), yOf (proc.value ("c" + n + "r")) };
}

int ClarityOverlay::nodeAt (juce::Point<float> pos) const
{
    int best = -1;
    float distance = 22.0f;
    for (int i = 0; i < mc::kDynBands; ++i)
        if (node (i).getDistanceFrom (pos) < distance) { distance = node (i).getDistanceFrom (pos); best = i; }
    return best;
}

void ClarityOverlay::mouseDown (const juce::MouseEvent& e)
{
    dragging = nodeAt (e.position);
    if (dragging < 0) return;
    const auto n = juce::String (dragging + 1);
    for (const char* k : { "f", "r" }) proc.params.getParameter ("c" + n + k)->beginChangeGesture();
}

void ClarityOverlay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0) return;
    const auto n = juce::String (dragging + 1);
    const auto set = [this] (const juce::String& id, double v)
    {
        auto* p = proc.params.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 ((float) v));
    };
    set ("c" + n + "f", freqAt (e.position.x));
    set ("c" + n + "r", juce::jlimit (-18.0, 6.0, dbAt (e.position.y)));
    repaint();
}

void ClarityOverlay::mouseUp (const juce::MouseEvent&)
{
    if (dragging < 0) return;
    const auto n = juce::String (dragging + 1);
    for (const char* k : { "f", "r" }) proc.params.getParameter ("c" + n + k)->endChangeGesture();
    dragging = -1;
}

void ClarityOverlay::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = nodeAt (e.position);
    if (i >= 0) proc.setValue ("c" + juce::String (i + 1) + "r", 0.0f);
}

void ClarityOverlay::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int i = nodeAt (e.position);
    if (i < 0) return;
    const auto id = "c" + juce::String (i + 1) + "q";
    proc.setValue (id, juce::jlimit (0.3f, 8.0f, proc.value (id) * std::pow (2.0f, wheel.deltaY)));
}

void ClarityOverlay::paint (juce::Graphics& g)
{
    ModuleOverlay::paint (g);
    g.setColour (border);
    for (double f : { 100.0, 1000.0, 10000.0 }) g.fillRect (xOf (f), plot.getY(), 1.0f, plot.getHeight());
    g.fillRect (plot.getX(), yOf (0), plot.getWidth(), 1.0f);
    for (double f = 20; f <= 20000; f *= 1.259) g.fillRect (xOf (f), plot.getBottom() + 4, 1.0f, 7.0f);
    write (g, "20Hz", { 30, 334, 60, 18 }, 13, grey);
    write (g, "20kHz", { 1198, 334, 60, 18 }, 13, grey);

    // live signal in the background, tilted so that a balanced mix looks level
    if (! scope.spectrum.empty())
    {
        double total = 0;
        for (double v : scope.spectrum) total += v;
        if (total > 0)
        {
            const double binHz = scope.sampleRate / mc::kFftSize;
            juce::Path area;
            area.startNewSubPath (plot.getX(), plot.getBottom());
            for (int i = 0; i <= 150; ++i)
            {
                const double f = fLo * std::pow (fHi / fLo, i / 150.0);
                const auto a = (size_t) juce::jlimit (1, (int) scope.spectrum.size() - 2, (int) (f / 1.06 / binHz));
                const auto b = (size_t) juce::jlimit ((int) a, (int) scope.spectrum.size() - 1, (int) (f * 1.06 / binHz));
                double sum = 0;
                for (size_t k = a; k <= b; ++k) sum += scope.spectrum[k];
                const double db = mc::powerToDb (sum / double (b - a + 1) / total) + 10.0 * std::log10 (f / 1000.0);
                area.lineTo (xOf (f), juce::jlimit (plot.getY(), plot.getBottom(), yOf (db + 27.0)));
            }
            area.lineTo (plot.getRight(), plot.getBottom());
            g.setColour (ink.withAlpha (0.07f));
            g.fillPath (area);
        }
    }

    // coral: the most each node may cut. Black: what is being cut right now
    mc::Biquad set[mc::kDynBands], live[mc::kDynBands];
    for (int i = 0; i < mc::kDynBands; ++i)
    {
        const auto n = juce::String (i + 1);
        set[i].peak (48000, proc.value ("c" + n + "f"), proc.value ("c" + n + "q"), proc.value ("c" + n + "r"));
        live[i].peak (48000, proc.value ("c" + n + "f"), proc.value ("c" + n + "q"), proc.getBandGain (i));
    }
    const auto curve = [] (const mc::Biquad* f)
    {
        juce::Path path;
        for (int i = 0; i <= 300; ++i)
        {
            const double hzNow = fLo * std::pow (fHi / fLo, i / 300.0);
            double power = 1;
            for (int b = 0; b < mc::kDynBands; ++b) power *= f[b].powerAt (48000, hzNow);
            const juce::Point<float> pt (xOf (hzNow), juce::jlimit (plot.getY(), plot.getBottom(), yOf (mc::powerToDb (power))));
            if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
        }
        return path;
    };
    const auto wanted = curve (set);
    auto fill = wanted;
    fill.lineTo (plot.getRight(), yOf (0));
    fill.lineTo (plot.getX(), yOf (0));
    g.setColour (coral.withAlpha (0.18f));
    g.fillPath (fill);
    g.setColour (coral);
    g.strokePath (wanted, juce::PathStrokeType (2.2f));
    g.setColour (ink);
    g.strokePath (curve (live), juce::PathStrokeType (2.2f));

    for (int i = 0; i < mc::kDynBands; ++i)
    {
        const auto at = node (i);
        g.setColour (face);
        g.fillEllipse (at.x - 8, at.y - 8, 16, 16);
        g.setColour (coral);
        g.drawEllipse (at.x - 8, at.y - 8, 16, 16, 2.4f);
        write (g, hz (proc.value ("c" + juce::String (i + 1) + "f")), { 430 + i * 130, 372, 100, 18 }, 14, ink);
    }
}

//==============================================================================
StereoOverlay::StereoOverlay (MixCheckProcessor& p) : ModuleOverlay (p, "STEREO & PHASE", "Vectorscope", "bypassStereo")
{
    knobStyle (width);
    attach (width, "width");
    width.setTooltip (th ("Widens above 150 Hz only (double-click = original)"));
    monoBass.setClickingTogglesState (true);
    addAndMakeVisible (monoBass);
    monoLink = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.params, "monoBass", monoBass);
}

void StereoOverlay::resized()
{
    ModuleOverlay::resized();
    width.setBounds (1110, 170, 110, 110);
    monoBass.setBounds (1144, 322, 42, 42);
}

void StereoOverlay::paint (juce::Graphics& g)
{
    ModuleOverlay::paint (g);
    const juce::Point<float> c (360, 376);
    constexpr float radius = 282, half = juce::MathConstants<float>::halfPi;
    g.setColour (border.darker (0.1f));
    for (float r : { 0.25f, 0.5f, 0.75f, 1.0f })
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, radius * r, radius * r, 0, -half, half, true);
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }
    for (int i = -2; i <= 2; ++i)
        g.drawLine ({ c, c.getPointOnCircumference (radius, (float) i * half / 2) }, 1.0f);
    write (g, "M", { 345, 70, 30, 20 }, 15, grey);
    write (g, "L", { 130, 140, 30, 20 }, 15, grey);
    write (g, "R", { 560, 140, 30, 20 }, 15, grey);
    write (g, "L", { 48, 366, 24, 20 }, 15, grey);
    write (g, "R", { 648, 366, 24, 20 }, 15, grey);

    const auto blob = [&] (const std::array<double, mc::kAngleBins>& a, juce::Colour colour)
    {
        double top = 0;
        for (double v : a) top = std::max (top, v);
        if (top <= 0) return;
        juce::Path p;
        p.startNewSubPath (c);
        for (int i = 0; i < mc::kAngleBins; ++i)
        {
            const auto at = [&a] (int k) { return a[(size_t) juce::jlimit (0, mc::kAngleBins - 1, k)]; };
            const double v = (at (i - 2) + 2 * at (i - 1) + 3 * at (i) + 2 * at (i + 1) + at (i + 2)) / 9.0;
            const float angle = -half + (float) i / (mc::kAngleBins - 1) * 2 * half;
            p.lineTo (c.getPointOnCircumference (radius * (float) std::sqrt (v / top), angle));
        }
        p.closeSubPath();
        g.setColour (colour.withAlpha (0.3f));
        g.fillPath (p);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
    };
    if (ref != nullptr) blob (ref->shape.angle, coral);
    blob (scope.angle, ink);

    const juce::Rectangle<float> bar (720, 218, 340, 20);
    g.setColour (pill);
    g.fillRoundedRectangle (bar, 10);
    const float x = bar.getX() + 10 + (float) (scope.correlation + 1) / 2 * (bar.getWidth() - 20);
    const auto colour = scope.correlation >= 0 ? green : warn;
    g.setColour (colour.withAlpha (0.3f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (x, bar.getCentreX()), bar.getY() + 2,
                                                            juce::jmax (x, bar.getCentreX()), bar.getBottom() - 2));
    g.setColour (colour);
    g.fillRect (bar.getCentreX(), bar.getY(), 1.5f, bar.getHeight());
    g.fillEllipse (x - 9, bar.getCentreY() - 9, 18, 18);
    g.fillRoundedRectangle (x - 27, 182, 54, 22, 4);
    write (g, (scope.correlation >= 0 ? "+" : "") + juce::String (scope.correlation, 2), { (int) x - 27, 182, 54, 22 }, 14, juce::Colours::white, true);
    write (g, "-1", { 712, 246, 30, 18 }, 13, grey);
    write (g, "+1", { 1038, 246, 30, 18 }, 13, grey);
    const bool guard = proc.isWidthGuarded();
    write (g, guard ? "PHASE LIMIT" : "WIDTH", { 1095, 286, 140, 20 }, 15, guard ? warn : ink);
    write (g, "MONO BASS", { 1095, 368, 140, 18 }, 13, grey);
}

//==============================================================================
DynamicsOverlay::DynamicsOverlay (MixCheckProcessor& p) : ModuleOverlay (p, "DYNAMICS", "Transient Scope", "bypassDynamics")
{
    knobStyle (glue);
    knobStyle (punch);
    attach (glue, "glue");
    attach (punch, "punch");
}

void DynamicsOverlay::resized()
{
    ModuleOverlay::resized();
    glue.setBounds (500, 302, 80, 80);
    punch.setBounds (650, 302, 80, 80);
}

void DynamicsOverlay::paint (juce::Graphics& g)
{
    ModuleOverlay::paint (g);
    const juce::Rectangle<float> view (40, 72, 1208, 218);
    const float mid = view.getCentreY();
    const float body = ref != nullptr ? (float) ref->shape.bodyLevel : 0.0f, top = ref != nullptr ? (float) ref->shape.peakLevel : 0.0f;
    const float scale = view.getHeight() / 2 / juce::jmax (8.0f, top * 1.8f);

    if (ref != nullptr)        // the reference's frame: typical level and highest hits
    {
        g.setColour (coral.withAlpha (0.14f));
        g.fillRect (view.getX(), mid - top * scale, view.getWidth(), 2 * top * scale);
        g.setColour (coral.withAlpha (0.22f));
        g.fillRect (view.getX(), mid - body * scale, view.getWidth(), 2 * body * scale);
    }
    juce::Path wave;
    const float step = view.getWidth() / (float) (mc::kColumns - 1);
    const auto clampY = [&] (float v) { return juce::jlimit (view.getY(), view.getBottom(), mid - v * scale); };
    wave.startNewSubPath (view.getX(), mid);
    for (int i = 0; i < mc::kColumns; ++i) wave.lineTo (view.getX() + (float) i * step, clampY (scope.hi[(size_t) i]));
    for (int i = mc::kColumns - 1; i >= 0; --i) wave.lineTo (view.getX() + (float) i * step, clampY (scope.lo[(size_t) i]));
    wave.closeSubPath();
    g.setColour (ink.withAlpha (0.4f));
    g.fillPath (wave);
    g.setColour (ink.withAlpha (0.8f));
    g.strokePath (wave, juce::PathStrokeType (1.0f));

    write (g, "GLUE", { 500, 380, 80, 18 }, 14, ink);
    write (g, "PUNCH", { 650, 380, 80, 18 }, 14, ink);
    const juce::Rectangle<float> meter (800, 336, 150, 12);
    g.setColour (pill);
    g.fillRoundedRectangle (meter, 6);
    g.setColour (ink);
    g.fillRoundedRectangle (meter.reduced (2).withWidth (juce::jlimit (0.0f, 146.0f, proc.getGainReduction() / 6.0f * 146.0f)), 4);
    write (g, "GR", { 800, 380, 150, 18 }, 14, ink);
}
}
