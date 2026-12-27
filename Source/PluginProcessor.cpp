#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::String th (const char* s) { return juce::String::fromUTF8 (s); }

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto amount = [&] (const char* id, const char* name, float def)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 2 }, name,
                    juce::NormalisableRange<float> (0.0f, 200.0f, 1.0f), def));
    };
    const auto toggle = [&] (const char* id, const char* name, bool def)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
    };
    amount ("tone", "Tonal match", 100);
    amount ("dynamics", "Dynamics match", 100);
    amount ("stereo", "Stereo match", 100);
    amount ("clarity", "Clarity match", 100);
    amount ("loudness", "Loudness match", 100);
    toggle ("clean", "Clean low end and DC", true);
    toggle ("matchOn", "Match on", false);
    toggle ("listenRef", "Listen to reference", false);
    toggle ("loudest", "Loudest 30 s of reference", true);
    toggle ("levelMatch", "Auto level match", true);
    toggle ("power", "Power", true);
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "outGain", 1 }, "Output gain",
                juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f));
    return layout;
}

MixCheckProcessor::MixCheckProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("MixCheck analyser"),
      params (*this, nullptr, "MIXCHECK", makeLayout())
{
    mixAnalyzer.prepare (48000);
    outAnalyzer.prepare (48000);
    startThread();
}

MixCheckProcessor::~MixCheckProcessor() { stopThread (10000); }

bool MixCheckProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MixCheckProcessor::prepareToPlay (double sampleRate, int maxBlock)
{
    if (std::abs (sampleRate - hostRate.load()) > 1.0)
    {
        hostRate = sampleRate;
        resetRequested = true;
        reloadRef = true;          // playback buffer must be resampled
    }
    processor.prepare (sampleRate);
    setLatencySamples (processor.latency());
    loadMeter.reset (sampleRate, maxBlock);
    outputGain.reset (sampleRate, 0.02);
    refPosition = 0;
}

void MixCheckProcessor::Fifo::push (const juce::AudioBuffer<float>& b)
{
    // if the worker falls behind (offline render) samples are dropped, never blocked
    const auto scope = index.write (juce::jmin (b.getNumSamples(), index.getFreeSpace()));
    for (int c = 0; c < 2; ++c)
    {
        if (scope.blockSize1 > 0) data.copyFrom (c, scope.startIndex1, b, c, 0, scope.blockSize1);
        if (scope.blockSize2 > 0) data.copyFrom (c, scope.startIndex2, b, c, scope.blockSize1, scope.blockSize2);
    }
}

void MixCheckProcessor::Fifo::drain (mc::Analyzer& a, Capture* capture)
{
    const auto scope = index.read (index.getNumReady());
    if (capture != nullptr)
    {
        if (scope.blockSize1 > 0) capture->add (data.getReadPointer (0, scope.startIndex1), data.getReadPointer (1, scope.startIndex1), scope.blockSize1);
        if (scope.blockSize2 > 0) capture->add (data.getReadPointer (0, scope.startIndex2), data.getReadPointer (1, scope.startIndex2), scope.blockSize2);
    }
    if (scope.blockSize1 > 0) a.process (data.getReadPointer (0, scope.startIndex1), data.getReadPointer (1, scope.startIndex1), scope.blockSize1);
    if (scope.blockSize2 > 0) a.process (data.getReadPointer (0, scope.startIndex2), data.getReadPointer (1, scope.startIndex2), scope.blockSize2);
}

void MixCheckProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (buffer.getNumChannels() < 2) return;
    juce::AudioProcessLoadMeasurer::ScopedTimer timer (loadMeter, buffer.getNumSamples());
    inFifo.push (buffer);                     // always measure the untouched mix

    const bool powered = value ("power") > 0.5f;
    if (powered && value ("listenRef") > 0.5f)
    {
        const juce::SpinLock::ScopedTryLockType lock (refLock);
        if (lock.isLocked() && reference != nullptr && reference->playback.getNumSamples() > 0)
        {
            const auto mixLufs = mixLufsForAudio.load();
            const float gain = value ("levelMatch") > 0.5f && mixLufs > -70.0 ? juce::Decibels::decibelsToGain ((float) juce::jlimit (-24.0, 6.0, mixLufs - reference->analysis.lufs)) : 1.0f;
            const int len = reference->playback.getNumSamples();
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                if (refPosition >= len) refPosition = 0;
                for (int c = 0; c < 2; ++c)
                    buffer.setSample (c, i, gain * reference->playback.getSample (c, refPosition));
                ++refPosition;
            }
            return;
        }
    }
    else refPosition = 0;

    bool changed = false;
    if (correctionDirty.load())
    {
        const juce::SpinLock::ScopedTryLockType lock (correctionLock);
        if (lock.isLocked()) { audioCorrection = correction; correctionDirty = false; changed = true; }
    }
    const float now[7] = { value ("tone"), value ("dynamics"), value ("stereo"), value ("clarity"),
                           value ("loudness"), value ("clean"), value ("matchOn") * (powered ? 1.0f : 0.0f) };
    for (int i = 0; i < 7; ++i)
        if (! juce::exactlyEqual (now[i], appliedAmounts[i])) { appliedAmounts[i] = now[i]; changed = true; }
    if (changed)
    {
        mc::Amounts a { now[0] / 100.0, now[1] / 100.0, now[2] / 100.0, now[3] / 100.0, now[4] / 100.0, now[5] > 0.5f };
        processor.update (audioCorrection, a, now[6] > 0.5f);
    }
    processor.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
    outputGain.setTargetValue (powered ? juce::Decibels::decibelsToGain (value ("outGain")) : 1.0f);
    outputGain.applyGain (buffer, buffer.getNumSamples());
    outFifo.push (buffer);
}

void MixCheckProcessor::run()
{
    double analyserRate = 0;
    int ticks = 0;
    bool wasLoudest = true;
    while (! threadShouldExit())
    {
        const bool loudestNow = value ("loudest") > 0.5f;
        if (loudestNow != wasLoudest) { wasLoudest = loudestNow; reloadRef = true; }
        juce::File toLoad;
        {
            const juce::ScopedLock sl (resultLock);
            toLoad = pendingFile;
            pendingFile = juce::File();
            if (reloadRef.exchange (false) && toLoad == juce::File()) toLoad = currentFile;
        }
        if (toLoad != juce::File()) loadNow (toLoad);

        if (resetRequested.exchange (false))
        {
            if (std::abs (analyserRate - hostRate.load()) > 1.0)
            {
                analyserRate = hostRate.load();
                mixAnalyzer.prepare (analyserRate);
                outAnalyzer.prepare (analyserRate);
            }
            mixAnalyzer.reset();
            outAnalyzer.reset();
            capture.prepare (analyserRate);
            mixLufsForAudio = -100.0;
            const juce::ScopedLock sl (resultLock);
            mixResult = {};
            outResult = {};
        }

        if (resetOutput.exchange (false))
        {
            outAnalyzer.reset();
            const juce::ScopedLock sl (resultLock);
            outResult = {};
        }

        inFifo.drain (mixAnalyzer, &capture);
        outFifo.drain (outAnalyzer, nullptr);

        if (matchRequested.exchange (false))
        {
            if (const auto ref = getReference())
            {
                std::vector<float> l, r;
                capture.copy (l, r);
                setCorrection (mc::calibrate (l, r, analyserRate, ref->analysis, value ("clean") > 0.5f));
                resetOutput = true;                 // "after" must only contain matched audio
                matching = false;
            }
            matching = false;
        }

        if (++ticks >= 10)
        {
            ticks = 0;
            auto in = mixAnalyzer.result();
            auto out = outAnalyzer.result();
            mixLufsForAudio = in.lufs;
            const juce::ScopedLock sl (resultLock);
            if (! resetRequested.load()) { mixResult = std::move (in); outResult = std::move (out); }
        }
        wait (40);
    }
}

void MixCheckProcessor::loadReference (const juce::File& f)
{
    const juce::ScopedLock sl (resultLock);
    pendingFile = f;
    status = th ("กำลังวิเคราะห์ ") + f.getFileName() + " ...";
    notify();
}

void MixCheckProcessor::loadNow (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
    {
        setStatus (th ("อ่านไฟล์ไม่ได้: ") + file.getFileName() + th (" (รองรับ WAV AIFF FLAC MP3 OGG)"));
        return;
    }
    const double rate = reader->sampleRate;
    const int length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (rate * 15 * 60));
    juce::AudioBuffer<float> audio (2, length);
    if (! reader->read (&audio, 0, length, 0, true, true))
    {
        setStatus (th ("อ่านไฟล์ไม่สำเร็จ: ") + file.getFileName());
        return;
    }
    if (reader->numChannels == 1) audio.copyFrom (1, 0, audio, 0, 0, length);

    // choose the loudest 30 seconds (usually the chorus), or the whole file
    int start = 0, count = length;
    const int second = (int) rate, window = 30;
    if (value ("loudest") > 0.5f && length > second * window)
    {
        std::vector<double> energy;
        for (int s = 0; s + second <= length; s += second)
        {
            const double l = audio.getRMSLevel (0, s, second), r = audio.getRMSLevel (1, s, second);
            energy.push_back (l * l + r * r);
        }
        double sum = 0, best = -1;
        for (int i = 0; i < (int) energy.size(); ++i)
        {
            sum += energy[(size_t) i];
            if (i >= window) sum -= energy[(size_t) (i - window)];
            if (i >= window - 1 && sum > best) { best = sum; start = (i - window + 1) * second; }
        }
        count = second * window;
    }

    mc::Analyzer analyzer;
    analyzer.prepare (rate);
    for (int pos = 0; pos < count && ! threadShouldExit(); pos += 8192)
        analyzer.process (audio.getReadPointer (0, start + pos), audio.getReadPointer (1, start + pos), juce::jmin (8192, count - pos));

    auto ref = std::make_shared<Reference>();
    ref->name = file.getFileName();
    ref->analysis = analyzer.result();
    if (! ref->analysis.valid)
    {
        setStatus (th ("ไฟล์สั้นหรือเบาเกินไปจนวัดไม่ได้"));
        return;
    }

    const double ratio = rate / hostRate.load();
    const int outLength = (int) (count / ratio) - 8;
    ref->playback.setSize (2, juce::jmax (0, outLength));
    for (int c = 0; c < 2; ++c)
    {
        juce::WindowedSincInterpolator interpolator;
        interpolator.process (ratio, audio.getReadPointer (c, start), ref->playback.getWritePointer (c), ref->playback.getNumSamples(), count, 0);
    }

    std::shared_ptr<const Reference> old;
    {
        const juce::SpinLock::ScopedLockType lock (refLock);
        old = std::move (reference);
        reference = std::move (ref);
    }
    const juce::ScopedLock sl (resultLock);
    currentFile = file;
    status = file.getFileName() + (count < length ? th ("  (ท่อนที่ดังสุด 30 วินาที เริ่มที่ ") + juce::String (start / second) + th (" วิ)")
                                                  : th ("  (ทั้งไฟล์)"));
}

bool MixCheckProcessor::match()
{
    const auto ref = getReference();
    const auto mix = getMix();
    if (ref == nullptr || ! mix.valid || mix.seconds < 3.0) return false;
    matching = true;
    matchRequested = true;
    auto* on = params.getParameter ("matchOn");
    on->setValueNotifyingHost (1.0f);
    notify();
    return true;
}

void MixCheckProcessor::setCorrection (const mc::Correction& c)
{
    const juce::SpinLock::ScopedLockType lock (correctionLock);
    correction = c;
    correctionDirty = true;
}

mc::AnalysisResult MixCheckProcessor::getMix() const    { const juce::ScopedLock sl (resultLock); return mixResult; }
mc::AnalysisResult MixCheckProcessor::getOutput() const { const juce::ScopedLock sl (resultLock); return outResult; }
juce::String MixCheckProcessor::getStatus() const       { const juce::ScopedLock sl (resultLock); return status; }
void MixCheckProcessor::setStatus (const juce::String& s) { const juce::ScopedLock sl (resultLock); status = s; }

std::shared_ptr<const Reference> MixCheckProcessor::getReference() const
{
    const juce::SpinLock::ScopedLockType lock (refLock);
    return reference;
}

// The match result is saved with the Live set as a flat list of numbers
static std::vector<double*> fields (mc::Correction& c)
{
    std::vector<double*> f;
    for (auto& v : c.eqDb) f.push_back (&v);
    for (auto& r : c.res) { f.push_back (&r.freq); f.push_back (&r.excessDb); }
    f.push_back (&c.dynDb); f.push_back (&c.crestDb);
    for (auto& v : c.sideDb) f.push_back (&v);
    f.push_back (&c.widen); f.push_back (&c.monoBass); f.push_back (&c.loudnessDb);
    return f;
}

juce::File MixCheckProcessor::presetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("REF-MATCH Presets");
}

bool MixCheckProcessor::savePreset (const juce::File& file)
{
    juce::MemoryBlock state;
    getStateInformation (state);
    const auto xml = getXmlFromBinary (state.getData(), (int) state.getSize());
    return xml != nullptr && file.getParentDirectory().createDirectory().wasOk() && xml->writeTo (file);
}

bool MixCheckProcessor::loadPreset (const juce::File& file)
{
    const auto xml = juce::parseXML (file);
    if (xml == nullptr || ! xml->hasTagName (params.state.getType())) return false;
    juce::MemoryBlock state;
    copyXmlToBinary (*xml, state);
    setStateInformation (state.getData(), (int) state.getSize());
    return true;
}

void MixCheckProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = params.copyState();
    mc::Correction c;
    { const juce::SpinLock::ScopedLockType lock (correctionLock); c = correction; }
    juce::StringArray numbers;
    for (auto* v : fields (c)) numbers.add (juce::String (*v, 6));
    state.setProperty ("correction", numbers.joinIntoString (" "), nullptr);
    {
        const juce::ScopedLock sl (resultLock);
        state.setProperty ("refPath", currentFile.getFullPathName(), nullptr);
    }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void MixCheckProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (params.state.getType())) return;
    auto state = juce::ValueTree::fromXml (*xml);
    params.replaceState (state);
    if (auto* p = params.getParameter ("listenRef")) p->setValueNotifyingHost (0.0f);

    mc::Correction c;
    const auto numbers = juce::StringArray::fromTokens (state.getProperty ("correction").toString(), " ", "");
    const auto f = fields (c);
    if (numbers.size() == (int) f.size())
        for (size_t i = 0; i < f.size(); ++i) *f[i] = numbers[(int) i].getDoubleValue();
    setCorrection (c);

    const juce::String path = state.getProperty ("refPath").toString();
    if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile()) loadReference (juce::File (path));
}

juce::AudioProcessorEditor* MixCheckProcessor::createEditor() { return new MixCheckEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MixCheckProcessor(); }
