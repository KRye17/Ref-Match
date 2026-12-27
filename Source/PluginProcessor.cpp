#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::String th (const char* s) { return juce::String::fromUTF8 (s); }

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto number = [&] (const juce::String& id, const juce::String& name, float lo, float hi, float step, float def, float centre = 0)
    {
        juce::NormalisableRange<float> range (lo, hi, step);
        if (centre > 0) range.setSkewForCentre (centre);
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 3 }, name, range, def));
    };
    const auto toggle = [&] (const juce::String& id, const juce::String& name, bool def)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 3 }, name, def));
    };
    number ("tone", "Tonal match", 0, 200, 1, 100);
    number ("loudness", "Loudness match", 0, 200, 1, 100);
    toggle ("bypassTone", "Bypass Tonal", false);
    toggle ("bypassLoudness", "Bypass Loudness", false);
    toggle ("bypassClean", "Bypass Clean", true);
    toggle ("bypassClarity", "Bypass Clarity", false);
    toggle ("bypassStereo", "Bypass Stereo", false);
    toggle ("bypassDynamics", "Bypass Dynamics", false);
    const float freqs[] = { 280, 520, 3200 };
    for (int i = 0; i < mc::kDynBands; ++i)
    {
        const auto n = juce::String (i + 1);
        number ("c" + n + "f", "Clarity " + n + " frequency", 20, 20000, 1, freqs[i], 1000);
        number ("c" + n + "r", "Clarity " + n + " range", -18, 6, 0.1f, 0);
        number ("c" + n + "s", "Clarity " + n + " sensitivity", 0, 1, 0.01f, 0.5f);
        number ("c" + n + "q", "Clarity " + n + " Q", 0.3f, 8, 0.01f, 2, 2);
    }
    number ("width", "Stereo width", 0, 200, 1, 100);
    number ("glue", "Glue", 0, 100, 1, 0);
    number ("punch", "Punch", 0, 100, 1, 0);
    number ("outGain", "Output gain", -12, 12, 0.1f, 0);
    toggle ("matchOn", "Match on", false);
    toggle ("listenRef", "Listen to reference", false);
    toggle ("loudest", "Loudest 30 s of reference", true);
    toggle ("levelMatch", "Auto level match", true);
    toggle ("power", "Power", true);
    return layout;
}

MixCheckProcessor::MixCheckProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("MixCheck analyser"),
      params (*this, nullptr, "MIXCHECK", makeLayout())
{
    mixAnalyzer.prepare (48000);
    scope.prepare (48000);
    for (auto* p : getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
            rawValues.push_back (params.getRawParameterValue (withId->paramID));
    appliedValues.assign (rawValues.size(), -1.0e9f);
    startThread();
}

MixCheckProcessor::~MixCheckProcessor() { stopThread (10000); }

bool MixCheckProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MixCheckProcessor::prepareToPlay (double sampleRate, int)
{
    if (std::abs (sampleRate - hostRate.load()) > 1.0)
    {
        hostRate = sampleRate;
        restartMeasurement();
        reloadRef = true;          // playback buffer must be resampled
    }
    chain.prepare (sampleRate);
    setLatencySamples (chain.latency());
    outputGain.reset (sampleRate, 0.02);
    std::fill (appliedValues.begin(), appliedValues.end(), -1.0e9f);
    refPosition = 0;
}

mc::Settings MixCheckProcessor::readSettings() const
{
    mc::Settings s;
    const bool powered = value ("power") > 0.5f;
    s.match = audioCorrection;
    if (! powered) return s;
    const bool on = value ("matchOn") > 0.5f;
    s.tone = on && value ("bypassTone") < 0.5f ? value ("tone") / 100.0 : 0.0;
    s.loudness = on && value ("bypassLoudness") < 0.5f ? value ("loudness") / 100.0 : 0.0;
    s.clean = value ("bypassClean") < 0.5f;
    s.clarity = value ("bypassClarity") < 0.5f;
    static const char* ids[mc::kDynBands][4] = { { "c1f", "c1r", "c1s", "c1q" }, { "c2f", "c2r", "c2s", "c2q" }, { "c3f", "c3r", "c3s", "c3q" } };
    for (int i = 0; i < mc::kDynBands; ++i)
        s.band[(size_t) i] = { params.getRawParameterValue (ids[i][0])->load(), params.getRawParameterValue (ids[i][1])->load(),
                               params.getRawParameterValue (ids[i][2])->load(), params.getRawParameterValue (ids[i][3])->load() };
    s.width = value ("bypassStereo") < 0.5f ? value ("width") / 100.0 : 1.0;
    const bool dynamics = value ("bypassDynamics") < 0.5f;
    s.glue = dynamics ? value ("glue") / 100.0 : 0.0;
    s.punch = dynamics ? value ("punch") / 100.0 : 0.0;
    s.frameCrestDb = frameCrest.load();
    return s;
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

void MixCheckProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (buffer.getNumChannels() < 2) return;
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
    for (size_t i = 0; i < rawValues.size(); ++i)
    {
        const float now = rawValues[i]->load();
        if (! juce::exactlyEqual (now, appliedValues[i])) { appliedValues[i] = now; changed = true; }
    }
    if (! juce::exactlyEqual (appliedCrest, frameCrest.load())) { appliedCrest = frameCrest.load(); changed = true; }
    if (changed) chain.set (readSettings());

    chain.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
    gainReduction = (float) chain.gainReductionDb();
    for (int i = 0; i < mc::kDynBands; ++i) bandGain[i] = (float) chain.bandGainDb (i);

    outputGain.setTargetValue (value ("power") > 0.5f ? juce::Decibels::decibelsToGain (value ("outGain")) : 1.0f);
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
            }
            mixAnalyzer.reset();
            capture.prepare (analyserRate);
            scope.prepare (analyserRate);
            mixLufsForAudio = -100.0;
            heardSeconds = 0;
            const juce::ScopedLock sl (resultLock);
            mixResult = {};
        }

        inFifo.drain ([this] (const float* l, const float* r, int n) { mixAnalyzer.process (l, r, n); capture.add (l, r, n); });
        outFifo.drain ([this] (const float* l, const float* r, int n) { scope.process (l, r, n); });
        heardSeconds = (double) capture.filled / analyserRate;

        if (matchRequested.exchange (false))
        {
            if (const auto ref = getReference())
            {
                std::vector<float> l, r;
                capture.copy (l, r);
                setCorrection (mc::calibrate (l, r, analyserRate, ref->analysis));
                matched = true;
            }
            matching = false;
        }

        {
            const juce::ScopedLock sl (resultLock);
            scopeResult = scope.get();
        }
        if (++ticks >= 10)
        {
            ticks = 0;
            auto in = mixAnalyzer.result();
            mixLufsForAudio = in.lufs;
            const juce::ScopedLock sl (resultLock);
            if (! resetRequested.load()) mixResult = std::move (in);
        }
        wait (40);
    }
}

void MixCheckProcessor::loadReference (const juce::File& f)
{
    const juce::ScopedLock sl (resultLock);
    pendingFile = f;
    error.clear();
    notify();
}

void MixCheckProcessor::loadNow (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
    {
        setError (th ("อ่านไฟล์ไม่ได้: ") + file.getFileName() + th (" (รองรับ WAV AIFF FLAC MP3 OGG)"));
        return;
    }
    const double rate = reader->sampleRate;
    const int length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (rate * 15 * 60));
    juce::AudioBuffer<float> audio (2, length);
    if (! reader->read (&audio, 0, length, 0, true, true))
    {
        setError (th ("อ่านไฟล์ไม่สำเร็จ: ") + file.getFileName());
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
    ref->shape = mc::shapeOf (audio.getReadPointer (0, start), audio.getReadPointer (1, start), count, rate);
    if (! ref->analysis.valid)
    {
        setError (th ("ไฟล์สั้นหรือเบาเกินไปจนวัดไม่ได้"));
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

    frameCrest = ref->analysis.crestDb;
    std::shared_ptr<const Reference> old;
    {
        const juce::SpinLock::ScopedLockType lock (refLock);
        old = std::move (reference);
        reference = std::move (ref);
    }
    const juce::ScopedLock sl (resultLock);
    currentFile = file;
    error.clear();
}

bool MixCheckProcessor::match()
{
    const auto ref = getReference();
    if (ref == nullptr || matching || heardSeconds.load() < secondsNeeded) return false;
    matching = true;
    matchRequested = true;
    setValue ("matchOn", 1.0f);
    notify();
    return true;
}

void MixCheckProcessor::setValue (const juce::String& id, float plainValue)
{
    if (auto* p = params.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
        p->endChangeGesture();
    }
}

void MixCheckProcessor::autoDetect()
{
    const auto mix = getMix();
    if (! mix.valid) return;
    const auto found = mc::findTrouble (mix.spectrum, mix.sampleRate);
    for (int i = 0; i < mc::kDynBands; ++i)
    {
        const auto n = juce::String (i + 1);
        setValue ("c" + n + "f", (float) found[(size_t) i].freq);
        setValue ("c" + n + "r", (float) -juce::jlimit (2.0, 10.0, found[(size_t) i].excessDb * 1.2));
        setValue ("c" + n + "q", i == 2 ? 3.0f : 2.0f);
        setValue ("c" + n + "s", 0.6f);
    }
    setValue ("bypassClarity", 0.0f);
}

void MixCheckProcessor::setCorrection (const mc::Correction& c)
{
    const juce::SpinLock::ScopedLockType lock (correctionLock);
    correction = c;
    correctionDirty = true;
}

mc::AnalysisResult MixCheckProcessor::getMix() const { const juce::ScopedLock sl (resultLock); return mixResult; }
mc::ScopeData MixCheckProcessor::getScope() const    { const juce::ScopedLock sl (resultLock); return scopeResult; }
juce::String MixCheckProcessor::getError() const     { const juce::ScopedLock sl (resultLock); return error; }
void MixCheckProcessor::setError (const juce::String& s) { const juce::ScopedLock sl (resultLock); error = s; }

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
    f.push_back (&c.loudnessDb);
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
    state.setProperty ("matched", matched.load(), nullptr);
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
    matched = (bool) state.getProperty ("matched", false);

    const juce::String path = state.getProperty ("refPath").toString();
    if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile()) loadReference (juce::File (path));
}

juce::AudioProcessorEditor* MixCheckProcessor::createEditor() { return new MixCheckEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MixCheckProcessor(); }
