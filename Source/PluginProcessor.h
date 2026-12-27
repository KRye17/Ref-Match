#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "core/Chain.h"
#include "core/Scope.h"

struct Reference
{
    juce::String name;
    mc::AnalysisResult analysis;
    mc::ReferenceShape shape;
    juce::AudioBuffer<float> playback;   // measured section, at the host sample rate
};

class MixCheckProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    static constexpr double secondsNeeded = 10.0;   // of the mix, before MATCH is allowed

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
    void restartMeasurement() { heardSeconds = 0; resetRequested = true; }
    bool match();                                   // false until a reference and 10 s of mix
    bool isMatching() const { return matching; }
    bool hasMatch() const { return matched; }
    double getHeardSeconds() const { return heardSeconds; }
    void autoDetect();                              // sets the three clarity bands from the mix
    static juce::File presetFolder();
    bool savePreset (const juce::File&);
    bool loadPreset (const juce::File&);
    mc::AnalysisResult getMix() const;
    mc::ScopeData getScope() const;
    std::shared_ptr<const Reference> getReference() const;
    juce::String getError() const;
    float getGainReduction() const { return gainReduction; }
    float getBandGain (int i) const { return bandGain[i]; }
    float value (const juce::String& id) const { return params.getRawParameterValue (id)->load(); }
    void setValue (const juce::String& id, float plainValue);

    juce::AudioProcessorValueTreeState params;

private:
    void run() override;
    void loadNow (const juce::File&);
    void setError (const juce::String&);
    void setCorrection (const mc::Correction&);
    mc::Settings readSettings() const;

    /** The last 12 seconds of audible input, used to calibrate the match. Worker thread only. */
    struct Capture
    {
        std::vector<float> l, r;
        size_t pos = 0, filled = 0;
        void prepare (double sr) { l.assign ((size_t) (sr * 12), 0.0f); r = l; pos = filled = 0; }
        void add (const float* a, const float* b, int n)
        {
            if (l.empty()) return;
            for (int start = 0; start < n; start += 512)
            {
                const int count = juce::jmin (512, n - start);
                float peak = 0;
                for (int i = start; i < start + count; ++i) peak = juce::jmax (peak, std::abs (a[i]), std::abs (b[i]));
                if (peak < 0.0005f) continue;            // transport stopped
                for (int i = start; i < start + count; ++i)
                {
                    l[pos] = a[i]; r[pos] = b[i];
                    pos = (pos + 1) % l.size();
                    filled = juce::jmin (filled + 1, l.size());
                }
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
        template <typename Fn> void drain (Fn fn)
        {
            const auto scope = index.read (index.getNumReady());
            if (scope.blockSize1 > 0) fn (data.getReadPointer (0, scope.startIndex1), data.getReadPointer (1, scope.startIndex1), scope.blockSize1);
            if (scope.blockSize2 > 0) fn (data.getReadPointer (0, scope.startIndex2), data.getReadPointer (1, scope.startIndex2), scope.blockSize2);
        }
    };

    Fifo inFifo, outFifo;
    Capture capture;
    mc::Analyzer mixAnalyzer;                        // worker thread only
    mc::Scope scope;                                 // worker thread only
    mc::Chain chain;                                 // audio thread only
    mc::Correction correction, audioCorrection;
    juce::SpinLock correctionLock, refLock;
    mutable juce::CriticalSection resultLock;
    mc::AnalysisResult mixResult;
    mc::ScopeData scopeResult;
    std::shared_ptr<const Reference> reference;
    juce::File pendingFile, currentFile;
    juce::String error;
    std::atomic<bool> resetRequested { true }, correctionDirty { true }, reloadRef { false },
                      matchRequested { false }, matching { false }, matched { false };
    std::atomic<double> hostRate { 48000.0 }, mixLufsForAudio { -100.0 }, heardSeconds { 0.0 }, frameCrest { 12.0 };
    std::atomic<float> gainReduction { 0.0f }, bandGain[mc::kDynBands] {};
    std::vector<std::atomic<float>*> rawValues;
    std::vector<float> appliedValues;
    double appliedCrest = 0;
    int refPosition = 0;
    juce::SmoothedValue<float> outputGain { 1.0f };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckProcessor)
};
