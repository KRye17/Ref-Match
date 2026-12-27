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
    stream (8);
    expect ("MATCH refused after 8 s of mix", ! p.match());
    stream (4, 8);
    expect ("MATCH allowed after 10 s", p.match());
    for (int i = 0; i < 600 && p.isMatching(); ++i) juce::Thread::sleep (100);
    expect ("match finished", p.hasMatch() && ! p.isMatching());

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
    for (const char* id : { "c1f", "c1r", "c3q", "glue", "punch", "width", "bypassStereo", "bypassClean", "tone" })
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
    for (int i = 0; i < 3 && logo != nullptr; ++i)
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
