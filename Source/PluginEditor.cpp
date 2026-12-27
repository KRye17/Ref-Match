#include "PluginEditor.h"

using namespace ui;

namespace
{
constexpr int kW = 1344, kH = 756;
const juce::Rectangle<int> graphCard (28, 112, 1288, 408);
juce::Rectangle<int> knobCard (int i) { return { 28 + i * 284, 536, 268, 196 }; }
juce::Rectangle<int> moduleTile (int i) { return { 884, 536 + i * 68, 432, 60 }; }
const juce::Rectangle<int> matchArea (1156, 126, 140, 42);
}

//==============================================================================
ui::Look::Look()
{
   #if JUCE_WINDOWS
    setDefaultSansSerifTypefaceName ("Segoe UI");
   #endif
    applyColours();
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
        if (! off && pos > 0.001f) arc (angle, s.getValue() > 100.0 ? coral.darker (0.35f) : coral);
        g.setColour (ink);             // 100 % = exactly the reference
        g.drawLine ({ centre.getPointOnCircumference (radius - 6, (start + end) / 2), centre.getPointOnCircumference (radius + 6, (start + end) / 2) }, 2.0f);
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
        else     write (g, juce::String (juce::roundToInt (s.getValue())) + "%", dial.toNearestInt(), 26, ink, true);
        return;
    }
    g.setColour (ink);
    g.drawLine ({ centre.getPointOnCircumference (dial.getWidth() * 0.15f, angle), centre.getPointOnCircumference (dial.getWidth() / 2 - 3, angle) }, 2.4f);
}

//==============================================================================
MixCheckView::MixCheckView (MixCheckProcessor& p)
    : proc (p),
      load (Icon::open, th ("โหลดเพลง Reference (หรือลากไฟล์มาวาง)")),
      savePreset (Icon::save, th ("เซฟพรีเซ็ต")),
      loadPreset (Icon::load, th ("โหลดพรีเซ็ต")),
      levelMatch (Icon::level, th ("ฟัง Ref ที่ความดังเท่าเพลงคุณ")),
      power (Icon::power, th ("เปิด/ปิดปลั๊กอิน"), false),
      remeasure (Icon::redo, th ("วัดเพลงใหม่")),
      loudest (Icon::seconds, th ("ใช้เฉพาะท่อนดังสุด 30 วินาทีของ Ref")),
      clean (Icon::clean, th ("Clean: ตัดเสียงต่ำกว่า 20Hz และ DC"), true),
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
    for (auto* b : { &levelMatch, &power, &loudest, &clean, &moduleOn[0], &moduleOn[1], &moduleOn[2] })
        b->setClickingTogglesState (true);
    for (auto* b : std::initializer_list<juce::Component*> { &load, &savePreset, &loadPreset, &levelMatch, &power, &remeasure, &loudest,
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
    remeasure.onClick = [this] { proc.restartMeasurement(); };
    mixButton.onClick = [this] { proc.setValue ("listenRef", 0.0f); refresh(); };
    refButton.onClick = [this] { proc.setValue ("listenRef", 1.0f); refresh(); };

    const auto button = [this] (const char* id, juce::Button& b)
    {
        buttonLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.params, id, b));
    };
    button ("levelMatch", levelMatch);
    button ("power", power);
    button ("loudest", loudest);
    button ("bypassClean", clean);
    button ("bypassClarity", moduleOn[0]);
    button ("bypassStereo", moduleOn[1]);
    button ("bypassDynamics", moduleOn[2]);

    const std::pair<ui::TapKnob*, std::pair<const char*, const char*>> knobs[] = { { &tone, { "tone", "bypassTone" } },
                                                                                   { &loudness, { "loudness", "bypassLoudness" } } };
    for (const auto& k : knobs)
    {
        auto& knob = *k.first;
        knob.setName ("main");
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        knob.setTooltip (th ("ลากเพื่อปรับ (100% = ตาม Ref) คลิกเพื่อเปิด/ปิด"));
        addAndMakeVisible (knob);
        sliderLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, k.second.first, knob));
        knob.setDoubleClickReturnValue (false, 0);
        const char* bypass = k.second.second;
        knob.onTap = [this, bypass] { proc.setValue (bypass, proc.value (bypass) > 0.5f ? 0.0f : 1.0f); refresh(); };
    }

    outGain.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    outGain.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    outGain.setPopupDisplayEnabled (true, false, nullptr);
    outGain.setTextValueSuffix (" dB");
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

MixCheckView::~MixCheckView() { setLookAndFeel (nullptr); }

void MixCheckView::showModule (int index)
{
    module = index;
    for (int i = 0; i < 3; ++i) overlays[i]->setVisible (i == index);
    refresh();
}

void MixCheckView::resized()
{
    logo.setBounds (28, 24, 44, 44);
    load.setBounds (212, 26, 40, 40);
    savePreset.setBounds (600, 26, 40, 40);
    loadPreset.setBounds (648, 26, 40, 40);
    levelMatch.setBounds (984, 28, 36, 36);
    mixButton.setBounds (1040, 30, 70, 32);
    refButton.setBounds (1108, 30, 70, 32);
    outGain.setBounds (1200, 20, 52, 52);
    power.setBounds (1276, 26, 40, 40);
    loudest.setBounds (1046, 128, 38, 38);
    remeasure.setBounds (1098, 128, 38, 38);
    tone.setBounds (knobCard (0).getCentreX() - 70, 542, 140, 140);
    loudness.setBounds (knobCard (1).getCentreX() - 70, 542, 140, 140);
    clean.setBounds (knobCard (2).getCentreX() - 48, 564, 96, 96);
    for (int i = 0; i < 3; ++i)
    {
        moduleOn[i].setBounds (moduleTile (i).getRight() - 52, moduleTile (i).getCentreY() - 18, 36, 36);
        overlays[i]->setBounds (graphCard);
    }
}

void MixCheckView::mouseUp (const juce::MouseEvent& e)
{
    for (int i = 0; i < 3; ++i)
        if (moduleTile (i).contains (e.getPosition()))
            showModule (module == i ? -1 : i);
    if (module < 0 && matchArea.contains (e.getPosition()) && proc.match())
        repaint();
}

void MixCheckView::timerCallback()
{
    scope = proc.getScope();
    ref = proc.getReference();
    const bool listening = proc.value ("listenRef") > 0.5f;
    mixButton.setToggleState (! listening, juce::dontSendNotification);
    refButton.setToggleState (listening, juce::dontSendNotification);
    tone.getProperties().set ("off", proc.value ("bypassTone") > 0.5f);
    loudness.getProperties().set ("off", proc.value ("bypassLoudness") > 0.5f);
    for (auto* k : { &tone, &loudness })
    {
        k->setAlpha (proc.hasMatch() ? 1.0f : 0.5f);      // nothing to apply before MATCH
        k->repaint();
    }
    const bool main = module < 0;
    loudest.setVisible (main);
    remeasure.setVisible (main);
    if (! main) overlays[module]->update (scope, ref);
    repaint();
}

void MixCheckView::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    write (g, "-RULER", { 74, 26, 134, 40 }, 30, ink, true, juce::Justification::centredLeft);
    if (ref != nullptr)
    {
        g.setColour (pill);
        g.fillRoundedRectangle (260, 30, 326, 32, 16);
    }
    const auto error = proc.getError();
    write (g, error.isNotEmpty() ? error : ref != nullptr ? ref->name : juce::String(), { 272, 34, 304, 24 }, 14,
           error.isNotEmpty() ? warn : grey, false, juce::Justification::centredLeft);
    g.setColour (pill);
    g.fillRoundedRectangle (1036, 27, 146, 38, 19);
    g.setColour (border);
    g.fillRect (0, 92, kW, 1);

    if (module < 0)
    {
        drawCard (g, graphCard.toFloat(), 14);
        paintSpectrum (g);
        paintMatchButton (g);
    }

    const char* names[3] = { "TONAL", "LOUDNESS", "CLEAN" };
    for (int i = 0; i < 3; ++i)
    {
        drawCard (g, knobCard (i).toFloat(), 14);
        write (g, names[i], knobCard (i).withTop (688).withHeight (26), 16, ink, true);
    }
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
    const double progress = juce::jlimit (0.0, 1.0, proc.getHeardSeconds() / MixCheckProcessor::secondsNeeded);
    const bool ready = progress >= 1.0 && ref != nullptr && ! proc.isMatching();
    juce::Path shape;
    shape.addRoundedRectangle (r, r.getHeight() / 2);
    g.setColour (ready ? face : track);
    g.fillPath (shape);
    if (! ready)                  // fills up while the plugin listens for 10 seconds
    {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (shape);
        g.setColour (grey.withAlpha (0.45f));
        g.fillRect (r.withWidth (r.getWidth() * (float) progress));
    }
    juce::String label = "MATCH";
    if (proc.isMatching()) label = juce::String::charToString (0x2022) + juce::String::charToString (0x2022) + juce::String::charToString (0x2022);
    else if (progress > 0 && progress < 1) label = juce::String ((int) std::ceil (MixCheckProcessor::secondsNeeded * (1 - progress))) + "s";
    if (ready)
    {
        g.setColour (coral);
        g.strokePath (shape, juce::PathStrokeType (2.0f));
    }
    write (g, label, matchArea, 17, ink, true);
}

void MixCheckView::paintSpectrum (juce::Graphics& g)
{
    const float left = 56, right = 1288, top = 186, bottom = 484;
    const double lo = 25.0, hi = 19000.0;
    const auto xOf = [&] (double f) { return left + (float) (std::log (f / lo) / std::log (hi / lo)) * (right - left); };
    g.setColour (border);
    const float dashes[] = { 4, 4 };
    for (int i = 0; i < 4; ++i) g.drawDashedLine ({ left, top + (float) i * 75, right, top + (float) i * 75 }, dashes, 2);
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

    // empty states as pictures: add a reference, then press play
    if (ref == nullptr)
        drawIcon (g, Icon::open, { 642, 270, 60, 60 }, coral.withAlpha (0.7f));
    else if (proc.getHeardSeconds() <= 0)
    {
        juce::Path play;
        play.addTriangle (655, 270, 655, 330, 705, 300);
        g.setColour (grey.withAlpha (0.6f));
        g.fillPath (play);
    }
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
