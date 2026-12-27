#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "core/Matcher.h"

struct Reference
{
    juce::String name;
    mc::AnalysisResult analysis;
    juce::AudioBuffer<float> playback;   // measured section, at the host sample rate
};

class MixCheckProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    MixCheckProcessor();
    ~MixCheckProcessor() override;

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // message thread
    void loadReference (const juce::File&);
    void restartMeasurement() { resetRequested = true; }
    bool match();                                   // false if either side is not measured yet
    bool isMatching() const { return matching; }
    static juce::File presetFolder();
    bool savePreset (const juce::File&);
    bool loadPreset (const juce::File&);             // knobs, match result and reference path
    mc::AnalysisResult getMix() const;
    mc::AnalysisResult getOutput() const;
    std::shared_ptr<const Reference> getReference() const;
    juce::String getStatus() const;

    double getCpuPercent() const { return loadMeter.getLoadAsPercentage(); }

    juce::AudioProcessorValueTreeState params;

private:
    void run() override;
    void loadNow (const juce::File&);
    void setStatus (const juce::String&);
    void setCorrection (const mc::Correction&);
    float value (const char* id) const { return params.getRawParameterValue (id)->load(); }

    /** The last 12 seconds of audible input, used to calibrate the match. Worker thread only. */
    struct Capture
    {
        std::vector<float> l, r;
        size_t pos = 0, filled = 0;
        void prepare (double sr) { l.assign ((size_t) (sr * 12), 0.0f); r = l; pos = filled = 0; }
        void add (const float* a, const float* b, int n)
        {
            if (l.empty()) return;
            float peak = 0;
            for (int i = 0; i < n; ++i) peak = juce::jmax (peak, std::abs (a[i]), std::abs (b[i]));
            if (peak < 0.0005f) return;              // transport stopped
            for (int i = 0; i < n; ++i)
            {
                l[pos] = a[i]; r[pos] = b[i];
                pos = (pos + 1) % l.size();
                filled = juce::jmin (filled + 1, l.size());
            }
        }
        void copy (std::vector<float>& a, std::vector<float>& b) const
        {
            const size_t start = filled < l.size() ? 0 : pos;
            for (size_t i = 0; i < filled; ++i) { a.push_back (l[(start + i) % l.size()]); b.push_back (r[(start + i) % l.size()]); }
        }
    };

    struct Fifo
    {
        static constexpr int size = 1 << 18;
        juce::AbstractFifo index { size };
        juce::AudioBuffer<float> data { 2, size };
        void push (const juce::AudioBuffer<float>&);
        void drain (mc::Analyzer&, Capture*);
    };

    Fifo inFifo, outFifo;
    Capture capture;
    mc::Analyzer mixAnalyzer, outAnalyzer;          // worker thread only
    mc::MatchProcessor processor;                   // audio thread only
    mc::Correction correction, audioCorrection;
    juce::SpinLock correctionLock, refLock;
    mutable juce::CriticalSection resultLock;
    mc::AnalysisResult mixResult, outResult;
    std::shared_ptr<const Reference> reference;
    juce::File pendingFile, currentFile;
    juce::String status;
    std::atomic<bool> resetRequested { true }, correctionDirty { true }, reloadRef { false }, resetOutput { false }, matchRequested { false }, matching { false };
    std::atomic<double> hostRate { 48000.0 }, mixLufsForAudio { -100.0 };
    int refPosition = 0;
    juce::AudioProcessLoadMeasurer loadMeter;
    juce::SmoothedValue<float> outputGain { 1.0f };
    float appliedAmounts[7] {};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckProcessor)
};
