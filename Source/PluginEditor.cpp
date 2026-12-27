#include "PluginEditor.h"

static juce::String th (const char* s) { return juce::String::fromUTF8 (s); }

namespace
{
constexpr int kW = 1344, kH = 756;
const juce::Colour bg (0xfff1f2f4), card (0xfffafbfc), border (0xffd6d8dc), ink (0xff1b1d22), grey (0xff6b6f78),
                   coral (0xffc6705a), track (0xffd9dbe0), pill (0xffe4e6ea);
const juce::Rectangle<int> graphCard (28, 112, 1288, 325);
juce::Rectangle<int> topicCard (int i) { return { 28 + i * 217, 455, 201, 227 }; }
const char* topicNames[6] = { "TONAL BALANCE", "DYNAMICS", "STEREO WIDTH", "CLARITY", "LOUDNESS", "CLEANLINESS" };
const char* bandNames[5] = { "Sub", "Bass", "Low-Mid", "High-Mid", "Air" };

juce::Font font (float h, bool bold = false)
{
    return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
}
void write (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> area, float size, juce::Colour c,
            bool bold = false, juce::Justification j = juce::Justification::centredLeft)
{
    g.setFont (font (size, bold));
    g.setColour (c);
    g.drawFittedText (s, area, j, 1, 0.8f);
}
void drawCard (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    juce::Path p;
    p.addRoundedRectangle (r, radius);
    juce::DropShadow (juce::Colour (0x18000000), 8, { 0, 3 }).drawForPath (g, p);
    g.setColour (card);
    g.fillPath (p);
    g.setColour (border);
    g.strokePath (p, juce::PathStrokeType (1.2f));
}
juce::String signedNum (double v, int places) { return (v >= 0 ? "+" : "") + juce::String (v, places); }
}

//==============================================================================
MixCheckView::Look::Look()
{
   #if JUCE_WINDOWS
    setDefaultSansSerifTypefaceName ("Segoe UI");
   #endif
}

void MixCheckView::Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider& s)
{
    const bool small = w < 60;
    const float size = (float) juce::jmin (w, h), stroke = small ? 3.0f : 6.0f;
    const auto centre = juce::Rectangle<int> (x, y, w, h).toFloat().getCentre();
    const float radius = size / 2 - stroke, start = juce::MathConstants<float>::pi * 1.28f, end = juce::MathConstants<float>::pi * 2.72f;
    const float angle = start + pos * (end - start);
    const auto arc = [&] (float to, juce::Colour c)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, radius, radius, 0, start, to, true);
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc (end, track);
    if (pos > 0.001f) arc (angle, small ? ink : s.getValue() > 100.0 ? coral.darker (0.35f) : coral);
    if (! small && s.getName() != "clean")     // mark 100 %: exact match
    {
        const float mid = (start + end) / 2;
        g.setColour (ink);
        g.drawLine ({ centre.getPointOnCircumference (radius - 5, mid), centre.getPointOnCircumference (radius + 5, mid) }, 2.0f);
    }

    const auto face = juce::Rectangle<float> (2 * radius, 2 * radius).withCentre (centre).reduced (stroke + (small ? 0.0f : 2.0f));
    juce::Path disc;
    disc.addEllipse (face);
    juce::DropShadow (juce::Colour (0x30000000), small ? 4 : 10, { 0, small ? 1 : 4 }).drawForPath (g, disc);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white, centre.x, face.getY(), juce::Colour (0xffe9ebee), centre.x, face.getBottom(), false));
    g.fillPath (disc);

    if (small)
    {
        g.setColour (ink);
        g.drawLine ({ centre, centre.getPointOnCircumference (face.getWidth() / 2 - 2, angle) }, 2.0f);
        return;
    }
    const auto label = s.getName() == "clean" ? juce::String (s.getValue() > 0.5 ? "ON" : "OFF")
                                              : juce::String (juce::roundToInt (s.getValue())) + "%";
    write (g, label, face.toNearestInt(), 25, ink, true, juce::Justification::centred);
}

void MixCheckView::Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (2);
    const auto name = b.getButtonText();
    const bool segment = name == "MIX" || name == "REF";
    const bool dark = name == "MATCH" || (segment && b.getToggleState());
    if (segment && ! dark) return;
    juce::Path p;
    p.addRoundedRectangle (r, r.getHeight() / 2);
    juce::DropShadow (juce::Colour (0x18000000), 5, { 0, 2 }).drawForPath (g, p);
    g.setColour ((dark ? ink : juce::Colours::white).contrasting (down ? 0.12f : over ? 0.05f : 0.0f));
    g.fillPath (p);
    g.setColour (dark ? ink : border);
    g.strokePath (p, juce::PathStrokeType (1.2f));
}

void MixCheckView::Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const auto name = b.getButtonText();
    auto area = b.getLocalBounds();
    if (name == "power")
    {
        const auto c = area.toFloat().getCentre();
        juce::Path p;
        p.addCentredArc (c.x, c.y, 7, 7, 0, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
        p.startNewSubPath (c.x, c.y - 10);
        p.lineTo (c.x, c.y - 2);
        g.setColour (b.getToggleState() ? ink : track.darker (0.2f));
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
    if (name == "Load Reference")
    {
        const float heights[] = { 6, 12, 18, 10, 14, 6 };
        g.setColour (ink);
        for (int i = 0; i < 6; ++i)
            g.fillRoundedRectangle (16.0f + (float) i * 3.2f, (float) area.getCentreY() - heights[i] / 2, 1.8f, heights[i], 0.9f);
        area.removeFromLeft (26);
    }
    const bool white = name == "MATCH" || ((name == "MIX" || name == "REF") && b.getToggleState());
    write (g, name, area, 15, white ? juce::Colours::white : name == "REF" ? grey : ink, true, juce::Justification::centred);
}

void MixCheckView::Look::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    auto area = b.getLocalBounds();
    const auto sw = area.removeFromLeft (38).toFloat().withSizeKeepingCentre (36, 20);
    g.setColour (b.getToggleState() ? ink : track);
    g.fillRoundedRectangle (sw, 10);
    g.setColour (juce::Colours::white);
    g.fillEllipse (b.getToggleState() ? sw.getRight() - 18 : sw.getX() + 2, sw.getY() + 2, 16, 16);
    area.removeFromLeft (8);
    write (g, b.getButtonText(), area, 14, ink);
}

//==============================================================================
MixCheckView::MixCheckView (MixCheckProcessor& p) : proc (p)
{
    setLookAndFeel (&look);
    load.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load Reference", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) proc.loadReference (fc.getResult()); });
    };
    remeasure.onClick = [this] { proc.restartMeasurement(); };
    matchButton.onClick = [this]
    {
        say (proc.match() ? th ("คำนวณการปรับตาม Ref (รอสักครู่) แล้วกด Play เพื่อฟังผล")
                          : th ("ต้องโหลด Ref และกด Play อย่างน้อย 3 วินาทีก่อน"));
        details = -1;
    };
    mixButton.onClick = [this] { setParam ("listenRef", 0.0f); refresh(); };
    refButton.onClick = [this] { setParam ("listenRef", 1.0f); refresh(); };
    power.setClickingTogglesState (true);

    savePresetButton.onClick = [this]
    {
        MixCheckProcessor::presetFolder().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Save Preset", MixCheckProcessor::presetFolder().getChildFile ("My preset.refmatch"), "*.refmatch");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult() == juce::File()) return;
                                  const auto file = fc.getResult().withFileExtension ("refmatch");
                                  say (proc.savePreset (file) ? th ("เซฟพรีเซ็ตแล้ว: ") + file.getFileNameWithoutExtension() : th ("เซฟพรีเซ็ตไม่สำเร็จ"));
                              });
    };
    loadPresetButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load Preset", MixCheckProcessor::presetFolder(), "*.refmatch");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto file = fc.getResult();
                                  if (! file.existsAsFile()) return;
                                  say (proc.loadPreset (file) ? th ("โหลดพรีเซ็ต: ") + file.getFileNameWithoutExtension() : th ("ไฟล์นี้ไม่ใช่พรีเซ็ต REF-MATCH"));
                              });
    };

    for (auto* c : std::initializer_list<juce::Component*> { &savePresetButton, &loadPresetButton, &load, &mixButton, &refButton, &power, &matchButton, &remeasure,
                                                             &levelMatch, &matchOn, &loudest, &outGain })
        addAndMakeVisible (c);

    const char* ids[6] = { "tone", "dynamics", "stereo", "clarity", "loudness", "clean" };
    for (int i = 0; i < 6; ++i)
    {
        knobs[i].setName (ids[i]);
        knobs[i].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knobs[i].setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        addAndMakeVisible (knobs[i]);
        if (i < 5)
            sliderLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, ids[i], knobs[i]));
    }
    // cleanliness is a filter that is either in or out: click the knob to toggle it
    knobs[5].setRange (0, 1, 1);
    knobs[5].setValue (flag ("clean") ? 1 : 0, juce::dontSendNotification);
    knobs[5].setInterceptsMouseClicks (false, false);

    outGain.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    outGain.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    sliderLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, "outGain", outGain));
    outGain.setDoubleClickReturnValue (true, 0.0);

    const std::pair<const char*, juce::Button*> links[] = { { "levelMatch", &levelMatch }, { "matchOn", &matchOn },
                                                            { "loudest", &loudest }, { "power", &power } };
    for (const auto& l : links)
        buttonLinks.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.params, l.first, *l.second));

    setSize (kW, kH);
    timerCallback();
    startTimerHz (8);
}

MixCheckView::~MixCheckView() { setLookAndFeel (nullptr); }

void MixCheckView::say (const juce::String& message)
{
    notice = message;
    noticeTicks = 40;
    repaint();
}

void MixCheckView::setParam (const char* id, float v)
{
    auto* p = proc.params.getParameter (id);
    p->beginChangeGesture();
    p->setValueNotifyingHost (v);
    p->endChangeGesture();
}

void MixCheckView::resized()
{
    load.setBounds (290, 25, 152, 40);
    levelMatch.setBounds (795, 34, 172, 22);
    mixButton.setBounds (1046, 29, 62, 32);
    refButton.setBounds (1106, 29, 60, 32);
    outGain.setBounds (1183, 23, 44, 44);
    power.setBounds (1284, 28, 34, 34);
    loudest.setBounds (790, 127, 140, 22);
    matchOn.setBounds (945, 127, 118, 22);
    savePresetButton.setBounds (520, 122, 124, 34);
    loadPresetButton.setBounds (648, 122, 124, 34);
    remeasure.setBounds (1068, 122, 112, 34);
    matchButton.setBounds (1188, 122, 108, 34);
    for (int i = 0; i < 6; ++i)
        knobs[i].setBounds (topicCard (i).getCentreX() - 62, 500, 124, 116);
}

void MixCheckView::mouseUp (const juce::MouseEvent& e)
{
    for (int i = 0; i < 6; ++i)
    {
        if (! topicCard (i).contains (e.getPosition())) continue;
        if (i == 5 && knobs[5].getBounds().contains (e.getPosition()))
            setParam ("clean", flag ("clean") ? 0.0f : 1.0f);
        else
            details = details == i ? -1 : i;
        refresh();
    }
}

void MixCheckView::timerCallback()
{
    if (noticeTicks > 0 && --noticeTicks == 0) notice.clear();
    mix = proc.getMix();
    out = proc.getOutput();
    ref = proc.getReference();
    const bool listening = flag ("listenRef");
    mixButton.setToggleState (! listening, juce::dontSendNotification);
    refButton.setToggleState (listening, juce::dontSendNotification);
    knobs[5].setValue (flag ("clean") ? 1 : 0, juce::dontSendNotification);
    matchButton.setEnabled (! proc.isMatching());
    matchButton.setAlpha (proc.isMatching() ? 0.5f : 1.0f);
    repaint();
}

void MixCheckView::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    // header
    write (g, "REF-MATCH", { 28, 26, 165, 40 }, 31, ink, true);
    g.setColour (pill);
    g.fillRoundedRectangle (195, 35, 74, 21, 6);
    write (g, th ("v1.2 • VST3"), { 195, 35, 74, 21 }, 12, grey, false, juce::Justification::centred);
    const auto status = proc.getStatus();
    write (g, ref != nullptr ? "Reference: " + ref->name : status.isNotEmpty() ? status : th ("ลากไฟล์ Ref มาวางที่นี่"),
           { 451, 34, 320, 22 }, 13, grey);
    drawCard (g, { 783, 27, 244, 36 }, 18);
    write (g, ref != nullptr ? juce::String (ref->analysis.lufs, 1) + " LUFS" : "-- LUFS", { 945, 34, 72, 22 }, 13, grey, false,
           juce::Justification::centredRight);
    g.setColour (pill);
    g.fillRoundedRectangle (1044, 27, 124, 36, 18);
    write (g, juce::String (outGain.getValue(), 1) + " dB", { 1230, 34, 52, 22 }, 13, ink);
    g.setColour (border);
    g.fillRect (0, 90, kW, 1);

    drawCard (g, graphCard.toFloat(), 14);
    if (details < 0) paintSpectrum (g);
    else             paintDetails (g);

    // topic cards
    const bool matched = flag ("matchOn") && out.valid;
    const auto& now = matched ? out : mix;
    const bool scored = now.valid && ref != nullptr;
    mc::Scores s;
    if (scored) s = mc::computeScores (now, ref->analysis);
    const double values[6] = { s.tonal, s.dynamics, s.stereo, s.clarity, s.loudness, s.clean };
    juce::String info[6];
    if (now.valid)
    {
        info[0] = scored ? signedNum (s.worstBandDb, 1) + " dB " + bandNames[s.worstBand] : juce::String ("--");
        info[1] = "CF " + juce::String (now.crestDb, 1) + " dB";
        info[2] = "Phase " + signedNum (now.correlation, 2);
        info[3] = now.resonances.empty() ? juce::String ("No peaks") : "Peak " + juce::String (juce::roundToInt (now.resonances[0].freq)) + "Hz";
        info[4] = juce::String (now.lufs, 1) + " LUFS";
        info[5] = now.dcOffset <= 0.001 && now.subRumbleDb <= -40 ? "DC/Sub OK" : "Check DC/Sub";
    }
    for (int i = 0; i < 6; ++i)
    {
        const auto r = topicCard (i);
        drawCard (g, r.toFloat(), 14);
        if (details == i)
        {
            g.setColour (coral);
            g.drawRoundedRectangle (r.toFloat(), 14, 2);
        }
        write (g, topicNames[i], { r.getX(), r.getY() + 17, r.getWidth(), 22 }, 16, ink, true, juce::Justification::centred);
        write (g, "Match Level", { r.getX(), 614, r.getWidth(), 20 }, 14, ink, false, juce::Justification::centred);
        const juce::Rectangle<int> chip (r.getX() + 10, 643, r.getWidth() - 20, 22);
        g.setColour (pill);
        g.fillRoundedRectangle (chip.toFloat(), 6);
        const auto line = scored ? juce::String (juce::roundToInt (values[i])) + th ("% Match • ") + info[i]
                                 : now.valid ? info[i] : juce::String (ref == nullptr ? "Load a reference" : "Press play");
        write (g, line, chip.reduced (5, 0), 12, ink, false, juce::Justification::centred);
    }

    // status bar
    drawCard (g, { 28, 699, 1288, 40 }, 14);
    g.setColour (coral);
    g.fillEllipse (43, 713, 11, 11);
    write (g, "MATCH STATUS:", { 62, 708, 130, 22 }, 15, ink, true);
    juce::String message = notice;
    if (message.isEmpty())
    {
        if (! scored) message = ref == nullptr ? "Load a reference file to begin" : "Press play so the plugin can hear your mix";
        else
        {
            juce::StringArray off;
            const char* names[6] = { "tonal balance", "dynamics", "stereo", "clarity", "loudness", "cleanliness" };
            for (int i = 0; i < 6; ++i)
                if (i != 4 && values[i] < 80) off.add (names[i]);
            message = (off.isEmpty() ? juce::String ("Close to the reference") : "Check " + off.joinIntoString (", "))
                    + th ("  •  Overall Match: ") + juce::String (s.overall(), 1) + "%";
        }
    }
    write (g, message, { 196, 708, 750, 22 }, 14, ink);
    g.setColour (pill);
    g.fillRoundedRectangle (955, 709, 346, 21, 6);
    write (g, th ("Processing: Minimum Phase  •  CPU: ") + juce::String (proc.getCpuPercent(), 1) + th ("%  •  Latency: ") + juce::String (proc.getLatencySamples()) + " spls",
           { 960, 709, 336, 21 }, 12, grey, false, juce::Justification::centred);
}

void MixCheckView::paintSpectrum (juce::Graphics& g)
{
    write (g, "DUAL SPECTRUM ANALYZER", { 50, 130, 400, 22 }, 17, ink, true);
    write (g, "Current Mix vs Reference", { 50, 152, 160, 20 }, 13, grey);
    g.setColour (ink);
    g.fillEllipse (216, 158, 8, 8);
    write (g, "Mix", { 228, 152, 34, 20 }, 13, ink);
    g.setColour (coral);
    g.fillEllipse (268, 158, 8, 8);
    write (g, "Ref", { 280, 152, 34, 20 }, 13, grey);

    const float left = 50, right = 1294, top = 185, bottom = 395;
    const double lo = 25.0, hi = 19000.0;
    const auto xOf = [&] (double f) { return left + (float) (std::log (f / lo) / std::log (hi / lo)) * (right - left); };
    const float dashes[] = { 4, 4 };
    g.setColour (border);
    for (int i = 0; i < 4; ++i)
    {
        const float y = top + (float) i * 52.5f;
        g.drawDashedLine ({ left, y, right, y }, dashes, 2);
    }
    g.fillRect (left, bottom, right - left, 1.2f);
    const std::pair<double, const char*> ticks[] = { { 50, "50Hz" }, { 200, "200Hz" }, { 1000, "1kHz" }, { 5000, "5kHz" }, { 15000, "15kHz" } };
    for (const auto& t : ticks)
        write (g, t.second, { (int) xOf (t.first) - 30, 402, 60, 20 }, 13, grey, false, juce::Justification::centred);

    // third-octave smoothed, tilted 3 dB/octave and level matched so only the tonal shape differs
    const auto curve = [&] (const mc::AnalysisResult& a, juce::Colour colour)
    {
        if (! a.valid || a.spectrum.empty()) return;
        double total = 0;
        for (double v : a.spectrum) total += v;
        const double binHz = a.sampleRate / mc::kFftSize;
        constexpr int points = 90;
        juce::Path path;
        juce::Point<float> previous;
        for (int i = 0; i < points; ++i)
        {
            const double f = lo * std::pow (hi / lo, i / double (points - 1));
            const auto first = (size_t) juce::jlimit (1, (int) a.spectrum.size() - 2, (int) (f / 1.122 / binHz));
            const auto last = (size_t) juce::jlimit ((int) first, (int) a.spectrum.size() - 1, (int) (f * 1.122 / binHz));
            double sum = 0;
            for (size_t k = first; k <= last; ++k) sum += a.spectrum[k];
            const double db = mc::powerToDb (sum / double (last - first + 1) / total) + 10.0 * std::log10 (f / 1000.0);
            const juce::Point<float> point (xOf (f), juce::jlimit (top, bottom, (float) (top + (-18.0 - db) * (bottom - top) / 36.0)));
            if (i == 0) path.startNewSubPath (point);
            else        path.quadraticTo (previous, (previous + point) / 2.0f);
            previous = point;
        }
        path.lineTo (previous);
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    if (ref != nullptr) curve (ref->analysis, coral);
    curve (flag ("matchOn") && out.valid ? out : mix, ink);
    if (! mix.valid)
        write (g, th ("กด Play ใน Ableton เพื่อดูกราฟของเพลงคุณ"), { 50, 270, 1244, 30 }, 16, grey, false, juce::Justification::centred);
}

void MixCheckView::paintDetails (juce::Graphics& g)
{
    using R = const mc::AnalysisResult&;
    struct Item { juce::String name; std::function<double (R)> get; int places; };
    std::vector<Item> items;
    switch (details)
    {
        case 0:
            for (size_t b = 0; b < 5; ++b)
                items.push_back ({ juce::String (bandNames[b]) + " (dB)", [b] (R a) { return mc::relativeBands (a)[b]; }, 1 });
            break;
        case 1:
            items = { { "Crest factor (dB)", [] (R a) { return a.crestDb; }, 1 }, { "Loudness range (LU)", [] (R a) { return a.lra; }, 1 } };
            break;
        case 2:
            items = { { "Correlation", [] (R a) { return a.correlation; }, 2 }, { "Correlation < 120 Hz", [] (R a) { return a.lowCorrelation; }, 2 } };
            for (size_t b = 0; b < 3; ++b)
                items.push_back ({ juce::String (b == 0 ? "Low" : b == 1 ? "Mid" : "High") + " width, S/M (dB)",
                                   [b] (R a) { return a.sideMidDb[b]; }, 1 });
            break;
        case 3:
            items = { { "Mud 200-500 Hz (dB)", [] (R a) { return a.mudDb; }, 1 }, { "Harshness 2-4 kHz (dB)", [] (R a) { return a.harshDb; }, 1 },
                      { "Resonant peaks", [] (R a) { return (double) a.resonances.size(); }, 0 } };
            break;
        case 4:
            items = { { "Integrated (LUFS)", [] (R a) { return a.lufs; }, 1 }, { "Short-term max (LUFS)", [] (R a) { return a.shortTermMax; }, 1 },
                      { "True peak (dBTP)", [] (R a) { return a.truePeakDb; }, 1 } };
            break;
        default:
            items = { { "Sub-20 Hz (dBFS)", [] (R a) { return a.subRumbleDb; }, 1 }, { "DC offset", [] (R a) { return a.dcOffset; }, 4 } };
            break;
    }
    write (g, juce::String (topicNames[details]) + " - DETAILS", { 50, 130, 500, 22 }, 17, ink, true);
    write (g, th ("คลิกการ์ดเดิมอีกครั้งเพื่อกลับไปดูกราฟ"), { 50, 152, 500, 20 }, 13, grey);
    const char* heads[3] = { "Mix", "After match", "Ref" };
    for (int i = 0; i < 3; ++i)
        write (g, heads[i], { 420 + i * 180, 185, 160, 22 }, 14, grey, true, juce::Justification::centred);
    for (size_t n = 0; n < items.size(); ++n)
    {
        const int y = 213 + (int) n * 34;
        g.setColour (border);
        g.fillRect (50, y + 29, 1244, 1);
        write (g, items[n].name, { 50, y, 360, 26 }, 15, ink);
        const juce::String none ("--");
        const juce::String cells[3] = { mix.valid ? juce::String (items[n].get (mix), items[n].places) : none,
                                        flag ("matchOn") && out.valid ? juce::String (items[n].get (out), items[n].places) : none,
                                        ref != nullptr ? juce::String (items[n].get (ref->analysis), items[n].places) : none };
        for (int i = 0; i < 3; ++i)
            write (g, cells[i], { 420 + i * 180, y, 160, 26 }, 15, i == 2 ? coral : ink, false, juce::Justification::centred);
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
