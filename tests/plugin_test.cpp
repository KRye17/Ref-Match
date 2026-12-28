// Headless end-to-end check: load a reference file, stream a mix, press MATCH, save a screenshot.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>
#include <random>

static juce::AudioBuffer<float> make (unsigned seed, float width, float tilt, int n)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> d (0, 0.08f);
    juce::AudioBuffer<float> b (2, n);
    float a = 0, s = 0;
    for (int i = 0; i < n; ++i)
    {
        a = tilt * a + (1 - tilt) * 2.5f * d (rng);
        s = tilt * s + (1 - tilt) * 2.5f * d (rng);
        b.setSample (0, i, a + width * s);
        b.setSample (1, i, a - width * s);
    }
    return b;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::String ("/tmp"));
    const double sr = 48000;
    const auto file = dir.getChildFile ("reference.wav");
    file.deleteFile();
    {
        auto ref = make (1, 0.5f, 0.7f, (int) sr * 45);
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100).withNumChannels (2).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (ref, 0, ref.getNumSamples());
    }

    MixCheckProcessor p;
    p.setPlayConfigDetails (2, 2, sr, 512);
    p.prepareToPlay (sr, 512);
    p.loadReference (file);
    for (int i = 0; i < 200 && p.getReference() == nullptr; ++i) juce::Thread::sleep (50);

    auto mix = make (2, 0.25f, 0.85f, (int) sr * 14);
    for (int i = 0; i < mix.getNumSamples(); ++i)        // drum-like hits for the dynamics scope
        if (i % 24000 < 1500)
            for (int c = 0; c < 2; ++c) mix.addSample (c, i, 0.5f * std::exp (-(float) (i % 24000) / 300.0f) * std::sin ((float) i * 0.05f));

    const auto stream = [&] (int seconds, int from = 0)
    {
        juce::MidiBuffer midi;
        for (int pos = from * (int) sr; pos + 512 <= (from + seconds) * (int) sr; pos += 512)
        {
            juce::AudioBuffer<float> block (2, 512);
            for (int c = 0; c < 2; ++c) block.copyFrom (c, 0, mix, c, pos, 512);
            p.processBlock (block, midi);
            if (pos % (512 * 40) == 0) juce::Thread::sleep (50);
        }
        juce::Thread::sleep (700);
    };
    int failures = 0;
    const auto expect = [&failures] (const char* what, bool ok)
    {
        std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
        if (! ok) ++failures;
    };

    expect ("reference loaded", p.getReference() != nullptr);

    struct Transport : juce::AudioPlayHead
    {
        bool playing = false;
        juce::int64 samples = 0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo i;
            i.setIsPlaying (playing);
            i.setTimeInSamples (samples);
            return i;
        }
    } transport;
    p.setPlayHead (&transport);
    const auto block = [&] (int pos)
    {
        juce::AudioBuffer<float> b (2, 512);
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, mix, c, pos, 512);
        juce::MidiBuffer midi;
        transport.samples = pos;
        p.processBlock (b, midi);
        return b;
    };
    const auto wait = [] (int ms) { juce::Thread::sleep (ms); };
    const auto take = [&] (int seconds)
    {
        p.toggleRecord();
        for (int i = 0; i < 100 && p.getRecordState() != MixCheckProcessor::armed; ++i) wait (20);
        transport.playing = true;
        stream (seconds);
        transport.playing = false;
        block (0);                       // the transport has stopped
        for (int i = 0; i < 100 && p.getRecordState() != MixCheckProcessor::idle; ++i) wait (20);
    };

    take (6);
    expect ("a 6 s recording is refused", p.getTakeSeconds() == 0 && ! p.match());
    take (12);
    expect ("recording stops with the transport", p.getRecordState() == MixCheckProcessor::idle && p.getTakeSeconds() > 11);
    const auto runMatch = [&]
    {
        const bool started = p.match();
        for (int i = 0; i < 600 && p.isMatching(); ++i) wait (100);
        juce::MemoryBlock m;
        p.getStateInformation (m);
        return started ? juce::AudioProcessor::getXmlFromBinary (m.getData(), (int) m.getSize())->getStringAttribute ("correction") : juce::String();
    };
    const auto first = runMatch();
    expect ("match finished", p.hasMatch() && ! p.isMatching() && first.isNotEmpty());
    std::printf ("      TONAL after MATCH: %.0f %%\n", p.value ("tone"));
    expect ("MATCH picks an amount between 50 and 90", p.value ("tone") >= 50 && p.value ("tone") <= 90);
    stream (3, 8);
    expect ("MATCH gives the same values again", runMatch() == first);

    // listening to the reference follows the transport
    p.setValue ("listenRef", 1);
    transport.playing = false;
    block (47488);                      // the crossfade from the mix
    block (47488);
    expect ("reference is silent while stopped", block (48000).getMagnitude (0, 512) == 0.0f);
    transport.playing = true;
    expect ("reference plays with the song", block (48000).getMagnitude (0, 512) > 0.001f);
    expect ("position follows the timeline", std::abs (p.getReferencePosition() - 1.0 / 45.0 * 44100.0 / 44100.0) < 0.002);
    p.seekReference (0.5);
    block (48512);
    block (49024);
    expect ("click jumps in the reference", std::abs (p.getReferencePosition() - 0.5) < 0.002);
    p.followTimeline();
    p.setValue ("listenRef", 1);
    block (48000);
    const float heardRef = block (48000).getRMSLevel (0, 0, 512);
    p.setSoloBand (2);
    block (48000);
    expect ("solo high removes most of the energy", block (48000).getRMSLevel (0, 0, 512) < heardRef * 0.6f);
    p.setNonRealtime (true);
    p.setSoloBand (-1);
    p.setValue ("listenRef", 0);
    block (48000);
    const auto plain = block (48000).getRMSLevel (0, 0, 512);
    p.setSoloBand (2);
    p.setValue ("listenRef", 1);
    block (48000);
    expect ("export ignores solo and REF", std::abs (block (48000).getRMSLevel (0, 0, 512) - plain) < plain * 0.1f);
    p.setSoloBand (-1);
    p.setNonRealtime (false);
    p.setValue ("listenRef", 0);
    transport.playing = true;

    p.autoDetect();
    expect ("auto-detect set a cut", p.value ("c1r") < -1.0f);
    p.setValue ("glue", 60);
    p.setValue ("punch", 40);
    p.setValue ("width", 130);
    p.setValue ("bypassStereo", 1);
    stream (8);

    // everything the DAW saves must come back
    juce::MemoryBlock state;
    p.getStateInformation (state);
    MixCheckProcessor restored;
    restored.setStateInformation (state.getData(), (int) state.getSize());
    bool same = restored.hasMatch();
    for (const char* id : { "c1f", "c1r", "c3q", "glue", "punch", "width", "monoBass", "bypassStereo", "bypassClean", "tone" })
        same = same && std::abs (restored.value (id) - p.value (id)) < 0.05f * (1.0f + std::abs (p.value (id)) * 0.02f);
    expect ("state round trip", same);
    p.setValue ("bypassStereo", 0);

    const auto preset = dir.getChildFile ("test.refmatch");
    preset.deleteFile();
    expect ("preset saved", p.savePreset (preset));
    p.setValue ("glue", 0);
    expect ("preset loaded", p.loadPreset (preset) && std::abs (p.value ("glue") - 60.0f) < 0.5f);
    for (int i = 0; i < 100 && p.getReference() == nullptr; ++i) juce::Thread::sleep (50);
    juce::Thread::sleep (500);
    stream (3);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* view = dynamic_cast<MixCheckEditor*> (editor.get());
    editor->setSize (1344, 756);
    const char* names[4] = { "main.png", "clarity.png", "stereo.png", "dynamics.png" };
    for (int i = 0; i < 4; ++i)
    {
        view->showModule (i - 1);
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        const auto png = dir.getChildFile (names[i]);
        png.deleteFile();
        juce::FileOutputStream os (png);
        juce::PNGImageFormat().writeImageToStream (image, os);
    }
    // each theme, switched by clicking the E
    view->showModule (-1);
    juce::Button* logo = nullptr;
    for (auto* child : view->getChildComponent (0)->getChildren())
        if (auto* b = dynamic_cast<juce::Button*> (child))
            if (b->getName() == "theme") logo = b;
    expect ("logo button exists", logo != nullptr);
    for (int i = 0; i < 4 && logo != nullptr; ++i)
    {
        logo->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        const auto png = dir.getChildFile ("theme" + juce::String (i) + ".png");
        png.deleteFile();
        juce::FileOutputStream os (png);
        juce::PNGImageFormat().writeImageToStream (image, os);
    }
    return failures == 0 ? 0 : 1;
}
