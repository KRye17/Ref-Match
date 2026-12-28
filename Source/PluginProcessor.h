#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "core/Chain.h"
#include "core/Scope.h"
#include "core/Monitor.h"

struct Reference
{
    juce::String name;
    mc::AnalysisResult analysis;
    mc::ReferenceShape shape;
    juce::AudioBuffer<float> playback;   // the whole file, at the host sample rate
    std::vector<float> overview;         // peaks for the little waveform
};

class MixCheckProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    static constexpr double secondsNeeded = 10.0;   // shortest recording MATCH can use
    static constexpr double secondsMax = 600.0;
    enum RecordState { idle, preparing, armed, recording, stopping };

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
    void restartMeasurement() { resetRequested = true; }   // the live loudness and peak meter
    void toggleRecord();                            // start listening to the song, or stop
    RecordState getRecordState() const { return (RecordState) recordState.load(); }
    double getRecordedSeconds() const { return recordedSeconds; }   // of the recording in progress
    double getTakeSeconds() const { return takeSeconds; }           // of the finished one, 0 = none
    bool match();                                   // false until a reference and a recording
    bool isMatching() const { return matching; }
    bool hasMatch() const { return matched; }
    void seekReference (double proportion) { seekRequest = juce::jlimit (0.0, 1.0, proportion); }
    void followTimeline() { followRequest = true; }
    double getReferencePosition() const { return refProgress; }     // 0..1
    bool isWidthGuarded() const { return widthGuarded; }
    void setSoloBand (int band) { soloBand = band; }        // -1 = all, for listening only
    int getSoloBand() const { return soloBand; }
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
    void record (const juce::AudioBuffer<float>&, bool playing);
    void playReference (juce::AudioBuffer<float>&, bool playing, juce::int64 timeline);
    void finishTake (double sampleRate);
    void setError (const juce::String&);
    void setCorrection (const mc::Correction&);
    mc::Settings readSettings() const;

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

    Fifo inFifo, outFifo, takeFifo;
    mc::Analyzer mixAnalyzer, takeAnalyzer;          // worker thread only
    mc::Excerpts excerpts;                           // worker thread only
    std::vector<float> takeLeft, takeRight;          // worker thread only
    mc::AnalysisResult takeResult;                   // guarded by resultLock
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
                      matchRequested { false }, matching { false }, matched { false },
                      followRequest { false }, widthGuarded { false };
    std::atomic<int> recordState { idle }, soloBand { -1 };
    mc::Monitor monitor;                             // audio thread only
    double refMix = 0;                               // 0 = your mix, 1 = reference (audio thread)
    std::atomic<double> hostRate { 48000.0 }, mixLufsForAudio { -100.0 }, recordedSeconds { 0.0 }, takeSeconds { 0.0 },
                        seekRequest { -1.0 }, refProgress { 0.0 };
    std::atomic<float> gainReduction { 0.0f }, bandGain[mc::kDynBands] {};
    std::vector<std::atomic<float>*> rawValues;
    std::vector<float> appliedValues;
    juce::int64 refOffset = 0, freeRun = 0;          // audio thread only
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckProcessor)
};
