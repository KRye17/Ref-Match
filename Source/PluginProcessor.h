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

    struct Fifo
    {
        static constexpr int size = 1 << 18;
        juce::AbstractFifo index { size };
        juce::AudioBuffer<float> data { 2, size };
        void push (const juce::AudioBuffer<float>&);
        void drain (mc::Analyzer&);
    };

    Fifo inFifo, outFifo;
    mc::Analyzer mixAnalyzer, outAnalyzer;          // worker thread only
    mc::MatchProcessor processor;                   // audio thread only
    mc::Correction correction, audioCorrection;
    juce::SpinLock correctionLock, refLock;
    mutable juce::CriticalSection resultLock;
    mc::AnalysisResult mixResult, outResult;
    std::shared_ptr<const Reference> reference;
    juce::File pendingFile, currentFile;
    juce::String status;
    std::atomic<bool> resetRequested { true }, correctionDirty { true }, reloadRef { false }, resetOutput { false };
    std::atomic<double> hostRate { 48000.0 }, mixLufsForAudio { -100.0 };
    int refPosition = 0;
    juce::AudioProcessLoadMeasurer loadMeter;
    juce::SmoothedValue<float> outputGain { 1.0f };
    float appliedAmounts[7] {};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckProcessor)
};
