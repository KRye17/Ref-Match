#include "PluginEditor.h"

using namespace ui;

namespace
{
constexpr int kW = 1344, kH = 756;
const juce::Rectangle<int> graphCard (28, 112, 1288, 408);
juce::Rectangle<int> knobCard (int i) { return { 28 + i * 284, 536, 268, 196 }; }
juce::Rectangle<int> moduleTile (int i) { return { 884, 536 + i * 68, 432, 60 }; }
const juce::Rectangle<int> matchArea (1156, 126, 140, 42);
const juce::Rectangle<int> recordArea (1096, 124, 46, 46);
const juce::Rectangle<int> stripArea (112, 124, 892, 46);
constexpr float plotLeft = 56, plotRight = 1288, plotTop = 186, plotBottom = 484;
constexpr double plotLow = 25.0, plotHigh = 19000.0;
float plotX (double f) { return plotLeft + (float) (std::log (f / plotLow) / std::log (plotHigh / plotLow)) * (plotRight - plotLeft); }
juce::Rectangle<float> zoneArea (int i)
{
    const float a = i == 0 ? plotLeft : plotX (mc::kZoneEdges[i]);
    const float b = i == mc::kZones - 1 ? plotRight : plotX (mc::kZoneEdges[i + 1]);
    return { a, 176.0f, b - a, plotBottom - 176.0f };
}
juce::String clockText (double seconds)
{
    const int s = juce::jmax (0, (int) seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}
}

//==============================================================================
ui::Look::Look() { applyColours(); }

static juce::TextLayout tooltipLayout (const juce::String& text)
{
    juce::AttributedString s;
    s.setJustification (juce::Justification::centred);
    s.append (text, ui::font (15, ui::hasThai (text)), ui::onInk);
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (s, 420.0f);
    return layout;
}
juce::Rectangle<int> ui::Look::getTooltipBounds (const juce::String& text, juce::Point<int> at, juce::Rectangle<int> parent)
{
    const auto layout = tooltipLayout (text);
    const int w = (int) layout.getWidth() + 22, h = (int) layout.getHeight() + 12;
    return juce::Rectangle<int> (at.x > parent.getCentreX() ? at.x - (w + 12) : at.x + 24,
                                 at.y > parent.getCentreY() ? at.y - (h + 6) : at.y + 6, w, h).constrainedWithin (parent);
}
void ui::Look::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    g.setColour (ui::ink);
    g.fillRoundedRectangle (0, 0, (float) w, (float) h, 8);
    tooltipLayout (text).draw (g, { 0, 0, (float) w, (float) h });
}

void ui::Look::applyColours()
{
    setColour (juce::Slider::backgroundColourId, track);
    setColour (juce::Slider::trackColourId, ink);
    setColour (juce::Slider::thumbColourId, ink);
    setColour (juce::TooltipWindow::backgroundColourId, ink);
    setColour (juce::TooltipWindow::textColourId, onInk);
    setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::buttonOnColourId, ink);
    setColour (juce::TextButton::textColourOffId, grey);
    setColour (juce::TextButton::textColourOnId, onInk);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::BubbleComponent::backgroundColourId, card);
    setColour (juce::BubbleComponent::outlineColourId, border);
    setColour (juce::Slider::textBoxTextColourId, ink);
}

void ui::Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider& s)
{
    const bool big = s.getName() == "main", tiny = w < 60;
    const float size = (float) juce::jmin (w, h), stroke = big ? 7.0f : 3.0f;
    const auto centre = juce::Rectangle<int> (x, y, w, h).toFloat().getCentre();
    const float radius = size / 2 - (big ? stroke : 6.0f);
    const float start = juce::MathConstants<float>::pi * 1.28f, end = juce::MathConstants<float>::pi * 2.72f;
    const float angle = start + pos * (end - start);
    const bool off = (bool) s.getProperties()["off"];

    if (big)
    {
        const auto arc = [&] (float to, juce::Colour c)
        {
            juce::Path p;
            p.addCentredArc (centre.x, centre.y, radius, radius, 0, start, to, true);
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        arc (end, track);
        if (! off && pos > 0.001f) arc (angle, coral);
    }
    else if (! tiny)
    {
        g.setColour (grey.withAlpha (0.6f));
        for (int i = 0; i <= 10; ++i)
        {
            const float a = start + (float) i / 10 * (end - start);
            g.drawLine ({ centre.getPointOnCircumference (radius + 1, a), centre.getPointOnCircumference (radius + 6, a) }, 1.2f);
        }
    }

    const auto dial = juce::Rectangle<float> (2 * radius, 2 * radius).withCentre (centre).reduced (big ? stroke + 2 : 3.0f);
    juce::Path disc;
    disc.addEllipse (dial);
    juce::DropShadow (juce::Colour (0x30000000), big ? 10 : 6, { 0, big ? 4 : 2 }).drawForPath (g, disc);
    g.setGradientFill (juce::ColourGradient (ui::face, centre.x, dial.getY(), faceLow, centre.x, dial.getBottom(), false));
    g.fillPath (disc);

    if (big)
    {
        if (off) drawIcon (g, Icon::power, dial.withSizeKeepingCentre (34, 34), grey);
        else     write (g, juce::String (juce::roundToInt (s.getValue())) + "%", dial.toNearestInt(), 30, ink, true);
        return;
    }
    g.setColour (ink);
    g.drawLine ({ centre.getPointOnCircumference (dial.getWidth() * 0.15f, angle), centre.getPointOnCircumference (dial.getWidth() / 2 - 3, angle) }, 2.4f);
}

//==============================================================================
MixCheckView::MixCheckView (MixCheckProcessor& p)
    : proc (p),
      load (Icon::open, th ("Load reference (or drop a file here)")),
      savePreset (Icon::save, th ("Save preset")),
      loadPreset (Icon::load, th ("Load preset")),
      levelMatch (Icon::level, th ("Play the reference at your song's loudness")),
      power (Icon::power, th ("Plugin on / off"), false),
      clean (Icon::clean, th ("Clean: remove DC and everything under 20 Hz"), true),
      moduleOn { { Icon::power, "Clarity on/off", true }, { Icon::power, "Stereo on/off", true }, { Icon::power, "Dynamics on/off", true } }
{
    theme = loadTheme();
    applyTheme (theme);
    look.applyColours();
    setLookAndFeel (&look);
    addAndMakeVisible (logo);
    logo.onClick = [this]
    {
        theme = (theme + 1) % kThemes;
        saveTheme (theme);
        applyTheme (theme);
        look.applyColours();
        sendLookAndFeelChange();
        repaint();
    };
    for (auto* b : { &levelMatch, &power, &clean, &moduleOn[0], &moduleOn[1], &moduleOn[2] })
        b->setClickingTogglesState (true);
    for (auto* b : std::initializer_list<juce::Component*> { &load, &savePreset, &loadPreset, &levelMatch, &power,
                                                             &clean, &moduleOn[0], &moduleOn[1], &moduleOn[2], &mixButton, &refButton })
        addAndMakeVisible (b);

    load.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Reference", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) proc.loadReference (fc.getResult()); });
    };
    savePreset.onClick = [this]
    {
        MixCheckProcessor::presetFolder().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Save Preset", MixCheckProcessor::presetFolder().getChildFile ("My preset.eruler"), "*.eruler");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult() != juce::File()) proc.savePreset (fc.getResult().withFileExtension ("eruler"));
                              });
    };
    loadPreset.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load Preset", MixCheckProcessor::presetFolder(), "*.eruler;*.refmatch");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) proc.loadPreset (fc.getResult()); });
    };
    mixButton.onClick = [this] { proc.setValue ("listenRef", 0.0f); refresh(); };
    refButton.onClick = [this] { proc.setValue ("listenRef", 1.0f); refresh(); };

    const auto button = [this] (const char* id, juce::Button& b)
    {
        buttonLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.params, id, b));
    };
    button ("levelMatch", levelMatch);
    button ("power", power);
    button ("bypassClean", clean);
    button ("bypassClarity", moduleOn[0]);
    button ("bypassStereo", moduleOn[1]);
    button ("bypassDynamics", moduleOn[2]);

    tone.setName ("main");
    tone.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    tone.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    tone.setTooltip (th ("How much of the match to use (100% = like the reference), click for on / off"));
    addAndMakeVisible (tone);
    sliderLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, "tone", tone));
    tone.setDoubleClickReturnValue (false, 0);
    tone.onTap = [this] { proc.setValue ("bypassTone", proc.value ("bypassTone") > 0.5f ? 0.0f : 1.0f); refresh(); };

    outGain.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    outGain.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    outGain.setTooltip (th ("Output level (double-click = 0 dB)"));
    addAndMakeVisible (outGain);
    sliderLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, "outGain", outGain));
    outGain.setDoubleClickReturnValue (true, 0.0);

    overlays[0] = std::make_unique<ui::ClarityOverlay> (proc);
    overlays[1] = std::make_unique<ui::StereoOverlay> (proc);
    overlays[2] = std::make_unique<ui::DynamicsOverlay> (proc);
    for (auto& o : overlays)
    {
        addChildComponent (*o);
        o->onClose = [this] { showModule (-1); };
    }

    setSize (kW, kH);
    timerCallback();
    startTimerHz (25);
}

MixCheckView::~MixCheckView()
{
    proc.setSoloBand (-1);              // never leave a band soloed with no way to see it
    setLookAndFeel (nullptr);
}

void MixCheckView::showModule (int index)
{
    module = index;
    if (index >= 0) proc.setSoloBand (-1);
    for (int i = 0; i < 3; ++i) overlays[i]->setVisible (i == index);
    refresh();
}

void MixCheckView::resized()
{
    logo.setBounds (28, 18, 42, 58);
    load.setBounds (228, 26, 40, 40);
    savePreset.setBounds (600, 26, 40, 40);
    loadPreset.setBounds (648, 26, 40, 40);
    levelMatch.setBounds (984, 28, 36, 36);
    mixButton.setBounds (1040, 30, 70, 32);
    refButton.setBounds (1108, 30, 70, 32);
    outGain.setBounds (1200, 20, 52, 52);
    power.setBounds (1276, 26, 40, 40);
    tone.setBounds (knobCard (0).getCentreX() - 70, 542, 140, 140);
    clean.setBounds (knobCard (2).getCentreX() - 48, 564, 96, 96);
    for (int i = 0; i < 3; ++i)
    {
        moduleOn[i].setBounds (moduleTile (i).getRight() - 52, moduleTile (i).getCentreY() - 18, 36, 36);
        overlays[i]->setBounds (graphCard);
    }
}

void MixCheckView::mouseUp (const juce::MouseEvent& e)
{
    const auto at = e.getPosition();
    for (int i = 0; i < 3; ++i)
        if (moduleTile (i).contains (at))
            showModule (module == i ? -1 : i);
    if (knobCard (1).contains (at))
        proc.restartMeasurement();
    if (module >= 0) return;
    if (matchArea.contains (at) && proc.match()) repaint();
    if (recordArea.contains (at)) { proc.toggleRecord(); repaint(); }
    for (int i = 0; i < mc::kZones; ++i)
        if (zoneArea (i).contains (e.position) && zoneArea (i).contains (e.mouseDownPosition))
        {
            proc.setSoloBand (proc.getSoloBand() == i ? -1 : i);
            repaint();
        }
}

void MixCheckView::mouseDown (const juce::MouseEvent& e)
{
    if (module < 0 && ref != nullptr && stripArea.contains (e.getPosition()))
        proc.seekReference ((double) (e.x - stripArea.getX()) / stripArea.getWidth());
}

void MixCheckView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (module < 0 && stripArea.contains (e.getPosition()))
        proc.followTimeline();
}

void MixCheckView::timerCallback()
{
    scope = proc.getScope();
    ref = proc.getReference();
    const bool listening = proc.value ("listenRef") > 0.5f;
    mixButton.setToggleState (! listening, juce::dontSendNotification);
    refButton.setToggleState (listening, juce::dontSendNotification);
    tone.getProperties().set ("off", proc.value ("bypassTone") > 0.5f);
    tone.setAlpha (proc.hasMatch() ? 1.0f : 0.5f);        // nothing to apply before MATCH
    tone.repaint();
    mix = proc.getMix();
    updateBalance();
    if (module >= 0) overlays[module]->update (scope, ref);
    repaint();
}

void MixCheckView::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    write (g, "-RULER", { 74, 20, 150, 42 }, 39, ink, true, juce::Justification::centredLeft);
    write (g, "By KRye17", { 90, 60, 120, 16 }, 13, grey.withAlpha (0.8f), true, juce::Justification::centredLeft);
    if (ref != nullptr)
    {
        g.setColour (pill);
        g.fillRoundedRectangle (276, 30, 310, 32, 16);
    }
    const auto error = proc.getError();
    write (g, error.isNotEmpty() ? error : ref != nullptr ? ref->name : juce::String(), { 288, 34, 288, 24 }, 14,
           error.isNotEmpty() ? warn : grey, false, juce::Justification::centredLeft);
    g.setColour (pill);
    g.fillRoundedRectangle (1036, 27, 146, 38, 19);
    g.setColour (border);
    g.fillRect (0, 92, kW, 1);

    if (module < 0)
    {
        drawCard (g, graphCard.toFloat(), 14);
        paintSpectrum (g);
        paintZones (g);
        paintMatchButton (g);
        paintRecordButton (g);
        paintStrip (g);
    }

    const char* names[3] = { "TONAL", "LOUDNESS", "CLEAN" };
    for (int i = 0; i < 3; ++i)
    {
        drawCard (g, knobCard (i).toFloat(), 14);
        write (g, names[i], knobCard (i).withTop (688).withHeight (26), 17, ink, true);
    }
    paintMeter (g);
    const char* modules[3] = { "CLARITY", "STEREO", "DYNAMICS" };
    const Icon icons[3] = { Icon::clarity, Icon::stereo, Icon::dynamics };
    for (int i = 0; i < 3; ++i)
    {
        const auto r = moduleTile (i);
        drawCard (g, r.toFloat(), 14);
        if (module == i)
        {
            g.setColour (coral);
            g.drawRoundedRectangle (r.toFloat(), 14, 2);
        }
        drawIcon (g, icons[i], { (float) r.getX() + 20, (float) r.getCentreY() - 17, 34, 34 }, module == i ? coral : ink);
        write (g, modules[i], r.withTrimmedLeft (72).withTrimmedRight (60), 16, ink, true, juce::Justification::centredLeft);
    }
}

void MixCheckView::paintMatchButton (juce::Graphics& g)
{
    const auto r = matchArea.toFloat();
    const bool ready = ref != nullptr && proc.getTakeSeconds() > 0 && proc.getRecordState() == MixCheckProcessor::idle && ! proc.isMatching();
    g.setColour (ready ? coral : track);
    g.fillRoundedRectangle (r, r.getHeight() / 2);
    const juce::String dot = juce::String::charToString (0x2022);
    write (g, proc.isMatching() ? dot + dot + dot : juce::String ("MATCH"), matchArea, 19,
           ready ? juce::Colour (0xff17181b) : grey, true);
}

/** A record circle: it blinks while waiting for Play and becomes a stop square while recording. */
void MixCheckView::paintRecordButton (juce::Graphics& g)
{
    const auto r = recordArea.toFloat().reduced (1.5f);
    const auto state = proc.getRecordState();
    const bool running = state == MixCheckProcessor::recording || state == MixCheckProcessor::stopping;
    const bool waiting = state == MixCheckProcessor::armed || state == MixCheckProcessor::preparing;
    g.setColour (face);
    g.fillEllipse (r);
    g.setColour (running || waiting ? warn : ink.withAlpha (0.7f));
    g.drawEllipse (r, 2.5f);

    g.setColour (warn.withAlpha (waiting && juce::Time::getMillisecondCounter() / 500 % 2 == 0 ? 0.3f : 1.0f));
    if (running) g.fillRoundedRectangle (r.withSizeKeepingCentre (16, 16), 3);
    else         g.fillEllipse (r.withSizeKeepingCentre (24, 24));

    if (running)
        write (g, clockText (proc.getRecordedSeconds()), { 1014, 136, 74, 22 }, 17, ink, true, juce::Justification::centredRight);
}

juce::String MixCheckView::getTooltip()
{
    if (module >= 0) return {};
    const auto at = getMouseXYRelative();
    if (recordArea.contains (at))
        return proc.getRecordState() == MixCheckProcessor::idle ? "Record the song: click, then press Play. Stops with the transport"
                                                                : "Stop recording";
    if (ref != nullptr && stripArea.contains (at))
        return "Click to jump, double-click to follow the timeline";
    for (int i = 0; i < mc::kZones; ++i)
        if (zoneArea (i).contains (at.toFloat()))
            return proc.getSoloBand() == i ? "Click to hear everything again"
                                           : "Click to hear only this band (MIX and REF). Ruler: your mix against the reference";
    return {};
}

/** The reference as a small waveform: click to jump, double-click to follow the timeline again. */
void MixCheckView::paintStrip (juce::Graphics& g)
{
    if (ref == nullptr || ref->overview.empty()) return;
    const auto r = stripArea.toFloat();
    g.setColour (pill);
    g.fillRoundedRectangle (r, 8);
    const float position = (float) proc.getReferencePosition();
    const float step = (r.getWidth() - 8) / (float) ref->overview.size();
    for (size_t i = 0; i < ref->overview.size(); ++i)
    {
        const float h = juce::jmax (1.5f, juce::jmin (1.0f, ref->overview[i]) * (r.getHeight() - 8));
        const float x = r.getX() + 4 + (float) i * step;
        g.setColour (coral.withAlpha ((float) i / (float) ref->overview.size() < position ? 1.0f : 0.45f));
        g.fillRect (x, r.getCentreY() - h / 2, juce::jmax (1.0f, step - 0.6f), h);
    }
    g.setColour (ink);
    g.fillRect (r.getX() + 4 + position * (r.getWidth() - 8), r.getY() + 3, 2.0f, r.getHeight() - 6);
}

/** Loudness of your song next to the reference. It only reads; the sound is not touched. */
void MixCheckView::paintMeter (juce::Graphics& g)
{
    const auto card = knobCard (1);
    const bool haveMix = mix.valid && mix.lufs > -70.0, haveRef = ref != nullptr;
    const auto row = [&] (int y, const juce::String& name, bool have, double lufs, juce::Colour colour)
    {
        write (g, name, { card.getX() + 16, y, 40, 22 }, 14, grey, true, juce::Justification::centredLeft);
        const juce::Rectangle<float> bar ((float) card.getX() + 58, (float) y + 6, 130, 10);
        g.setColour (track);
        g.fillRoundedRectangle (bar, 5);
        if (have)
        {
            g.setColour (colour);
            g.fillRoundedRectangle (bar.withWidth (juce::jlimit (6.0f, bar.getWidth(), (float) (lufs + 30.0) / 25.0f * bar.getWidth())), 5);
        }
        write (g, have ? juce::String (lufs, 1) : juce::String ("--"), { card.getX() + 194, y, 58, 22 }, 16, ink, true, juce::Justification::centredRight);
    };
    row (card.getY() + 16, "MIX", haveMix, mix.lufs, ink);
    row (card.getY() + 44, "REF", haveRef, haveRef ? ref->analysis.lufs : 0.0, coral);

    const double difference = haveMix && haveRef ? mix.lufs - ref->analysis.lufs : 0.0;
    write (g, haveMix && haveRef ? (difference > 0.05 ? "+" : "") + juce::String (difference, 1) + " LU" : juce::String ("--"),
           { card.getX() + 16, card.getY() + 76, 150, 46 }, 32,
           haveMix && haveRef && std::abs (difference) <= 1.0 ? green : ink, true, juce::Justification::centredLeft);

    // lights up when the incoming mix peaks above -1 dBTP
    const bool over = mix.valid && mix.truePeakDb > -1.0;
    const juce::Point<float> lamp ((float) card.getRight() - 42, (float) card.getY() + 92);
    g.setColour (over ? warn : track);
    g.fillEllipse (lamp.x - 11, lamp.y - 11, 22, 22);
    write (g, "PEAK", { (int) lamp.x - 30, (int) lamp.y + 14, 60, 18 }, 13, over ? warn : grey, true);
}

/** Energy of low, mid and high in your mix minus the same in the reference, each against its
    own total, so loudness does not matter. */
void MixCheckView::updateBalance()
{
    hasBalance = false;
    if (ref == nullptr || scope.spectrum.empty()) return;
    const double mine = mc::bandPower (scope.spectrum, scope.sampleRate, 20, 20000);
    const double theirs = mc::bandPower (ref->analysis.spectrum, ref->analysis.sampleRate, 20, 20000);
    if (mine <= 1.0e-12 || theirs <= 1.0e-12) return;
    for (int i = 0; i < mc::kZones; ++i)
    {
        const double now = mc::powerToDb (mc::bandPower (scope.spectrum, scope.sampleRate, mc::kZoneEdges[i], mc::kZoneEdges[i + 1]) / mine)
                         - mc::powerToDb (mc::bandPower (ref->analysis.spectrum, ref->analysis.sampleRate, mc::kZoneEdges[i], mc::kZoneEdges[i + 1]) / theirs);
        balance[i] += 0.15 * (juce::jlimit (-30.0, 30.0, now) - balance[i]);      // steady enough to read
    }
    hasBalance = true;
}

/** Three little rulers over the graph. The pointer shows too much (+) or too little (-). */
void MixCheckView::paintZones (juce::Graphics& g)
{
    const char* names[mc::kZones] = { "LOW", "MID", "HIGH" };
    const int solo = proc.getSoloBand();
    const float dashes[] = { 3, 5 };
    for (int i = 0; i < mc::kZones; ++i)
    {
        const auto zone = zoneArea (i);
        if (solo == i)
        {
            g.setColour (coral.withAlpha (0.12f));
            g.fillRoundedRectangle (zone.reduced (2, 0), 8);
            g.setColour (coral);
            g.drawRoundedRectangle (zone.reduced (2, 0), 8, 1.6f);
        }
        else if (solo >= 0)
        {
            g.setColour (card.withAlpha (0.6f));
            g.fillRect (zone);
        }
        if (i > 0)
        {
            g.setColour (grey.withAlpha (0.5f));
            g.drawDashedLine ({ zone.getX(), zone.getY(), zone.getX(), zone.getBottom() }, dashes, 2);
        }

        const float cx = zone.getCentreX(), half = 100.0f, y = 214.0f;
        const double d = hasBalance ? balance[i] : 0.0;
        const auto colour = ! hasBalance ? grey : std::abs (d) <= 1.5 ? green : coral;
        write (g, juce::String (names[i]) + (solo == i ? "  SOLO" : ""), { (int) (cx - half), 180, 110, 18 }, 14,
               solo == i ? coral : grey, true, juce::Justification::centredLeft);
        write (g, hasBalance ? (d > 0.05 ? "+" : "") + juce::String (d, 1) + " dB" : juce::String ("--"),
               { (int) (cx - 10), 178, 110, 22 }, 18, hasBalance ? (std::abs (d) <= 1.5 ? green : ink) : grey, true,
               juce::Justification::centredRight);

        g.setColour (grey.withAlpha (0.8f));
        g.fillRect (cx - half, y, 2 * half, 1.2f);
        for (int db = -12; db <= 12; ++db)
        {
            const float x = cx + half * (float) db / 12.0f, tick = db % 6 == 0 ? 9.0f : db % 3 == 0 ? 6.0f : 3.5f;
            g.fillRect (x, y - tick, 1.0f, tick);
        }
        for (int db : { -12, -6, 0, 6, 12 })
            write (g, (db > 0 ? "+" : "") + juce::String (db), { (int) (cx + half * (float) db / 12.0f) - 16, 216, 32, 14 }, 11, grey);
        if (hasBalance)
        {
            const float x = cx + half * (float) juce::jlimit (-12.0, 12.0, d) / 12.0f;
            juce::Path pointer;
            pointer.addTriangle (x - 6, y - 15, x + 6, y - 15, x, y - 3);
            g.setColour (colour);
            g.fillPath (pointer);
        }
    }
}

void MixCheckView::paintSpectrum (juce::Graphics& g)
{
    // the curves start below the rulers
    const float left = plotLeft, right = plotRight, top = 236, bottom = plotBottom;
    const double lo = plotLow, hi = plotHigh;
    const auto xOf = [&] (double f) { return left + (float) (std::log (f / lo) / std::log (hi / lo)) * (right - left); };
    g.setColour (border);
    const float dashes[] = { 4, 4 };
    for (int i = 0; i < 4; ++i) g.drawDashedLine ({ left, top + (float) i * 62, right, top + (float) i * 62 }, dashes, 2);
    g.fillRect (left, bottom, right - left, 1.2f);
    g.setColour (coral.withAlpha (0.55f));
    for (int i = 0; i <= 200; ++i)
    {
        const float x = left + (float) i / 200.0f * (right - left), tick = i % 10 == 0 ? 9.0f : 4.0f;
        g.fillRect (x, bottom - tick, 1.0f, tick);
    }
    for (const auto& t : { std::pair<double, const char*> { 100, "100" }, { 1000, "1k" }, { 10000, "10k" } })
        write (g, t.second, { (int) xOf (t.first) - 30, 492, 60, 18 }, 12, grey);

    // the two curve colours double as the legend on the MIX / REF switch
    g.setColour (ink);
    g.fillEllipse (58, 140, 11, 11);
    g.setColour (coral);
    g.fillEllipse (80, 140, 11, 11);


    const auto curve = [&] (const std::vector<double>& spectrum, double rate, juce::Colour colour)
    {
        double total = 0;
        for (double v : spectrum) total += v;
        if (total <= 0) return;
        const double binHz = rate / mc::kFftSize;
        juce::Path path;
        juce::Point<float> previous;
        for (int i = 0; i < 90; ++i)
        {
            const double f = lo * std::pow (hi / lo, i / 89.0);
            const auto a = (size_t) juce::jlimit (1, (int) spectrum.size() - 2, (int) (f / 1.122 / binHz));
            const auto b = (size_t) juce::jlimit ((int) a, (int) spectrum.size() - 1, (int) (f * 1.122 / binHz));
            double sum = 0;
            for (size_t k = a; k <= b; ++k) sum += spectrum[k];
            const double db = mc::powerToDb (sum / double (b - a + 1) / total) + 10.0 * std::log10 (f / 1000.0);
            const juce::Point<float> point (xOf (f), juce::jlimit (top, bottom, (float) (top + (-18.0 - db) * (bottom - top) / 36.0)));
            if (i == 0) path.startNewSubPath (point);
            else        path.quadraticTo (previous, (previous + point) / 2.0f);
            previous = point;
        }
        path.lineTo (previous);
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    if (ref != nullptr) curve (ref->analysis.spectrum, ref->analysis.sampleRate, coral);
    curve (scope.spectrum, scope.sampleRate, ink);

    // empty state as a picture: add a reference first
    if (ref == nullptr)
        drawIcon (g, Icon::open, { 642, 270, 60, 60 }, coral.withAlpha (0.7f));
}

//==============================================================================
MixCheckEditor::MixCheckEditor (MixCheckProcessor& p) : AudioProcessorEditor (p), proc (p), view (p)
{
    addAndMakeVisible (view);
    setResizable (true, true);
    setResizeLimits (896, 504, 2016, 1134);
    getConstrainer()->setFixedAspectRatio ((double) kW / kH);
    setSize (1120, 630);
}

void MixCheckEditor::resized()
{
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kW));
}

void MixCheckEditor::filesDropped (const juce::StringArray& files, int, int)
{
    if (! files.isEmpty()) proc.loadReference (juce::File (files[0]));
}
