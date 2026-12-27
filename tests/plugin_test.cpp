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

    auto mix = make (2, 0.25f, 0.85f, (int) sr * 8);
    const auto stream = [&]
    {
        juce::MidiBuffer midi;
        for (int pos = 0; pos + 512 <= mix.getNumSamples(); pos += 512)
        {
            juce::AudioBuffer<float> block (2, 512);
            for (int c = 0; c < 2; ++c) block.copyFrom (c, 0, mix, c, pos, 512);
            p.processBlock (block, midi);
            if (pos % (512 * 40) == 0) juce::Thread::sleep (50);
        }
        juce::Thread::sleep (1500);
    };
    stream();
    const bool matched = p.match();
    for (int i = 0; i < 600 && p.isMatching(); ++i) juce::Thread::sleep (100);
    juce::Thread::sleep (200);
    stream();

    const auto preset = dir.getChildFile ("test.refmatch");
    preset.deleteFile();
    p.params.getParameter ("tone")->setValueNotifyingHost (0.75f);      // 150 %
    const bool saved = p.savePreset (preset);
    p.params.getParameter ("tone")->setValueNotifyingHost (0.5f);
    const bool loaded = p.loadPreset (preset);
    const float tone = p.params.getRawParameterValue ("tone")->load();
    std::printf ("preset saved=%d loaded=%d tone=%.0f\n", (int) saved, (int) loaded, tone);
    if (! saved || ! loaded || std::abs (tone - 150.0f) > 1.0f) return 1;
    p.params.getParameter ("tone")->setValueNotifyingHost (0.5f);

    juce::MemoryBlock state;
    p.getStateInformation (state);
    MixCheckProcessor restored;
    restored.setStateInformation (state.getData(), (int) state.getSize());
    juce::MemoryBlock again;
    restored.getStateInformation (again);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setSize (1344, 756);
    dynamic_cast<MixCheckEditor*> (editor.get())->refresh();
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
    {
        dynamic_cast<MixCheckEditor*> (editor.get())->showDetails (0);
        const auto second = editor->createComponentSnapshot (editor->getLocalBounds());
        const auto file2 = dir.getChildFile ("details.png");
        file2.deleteFile();
        juce::FileOutputStream os2 (file2);
        juce::PNGImageFormat().writeImageToStream (second, os2);
    }
    const auto png = dir.getChildFile ("screenshot.png");
    png.deleteFile();
    juce::FileOutputStream os (png);
    juce::PNGImageFormat().writeImageToStream (image, os);

    const auto m = p.getMix(), o = p.getOutput();
    const bool hasRef = p.getReference() != nullptr;
    std::printf ("ref=%d matched=%d mix=%d out=%d\n", (int) hasRef, (int) matched, (int) m.valid, (int) o.valid);
    if (hasRef && m.valid && o.valid)
        for (size_t b = 0; b < 5; ++b)
        {
            const double r = mc::relativeBands (p.getReference()->analysis)[b];
            std::printf ("band %d  before %6.2f  after %6.2f\n", (int) b, mc::relativeBands (m)[b] - r, mc::relativeBands (o)[b] - r);
        }
    return hasRef && matched && m.valid && o.valid ? 0 : 1;
}
