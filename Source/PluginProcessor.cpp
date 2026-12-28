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
    number ("tone", "Tonal match", 0, 100, 1, 50);
    toggle ("bypassTone", "Bypass Tonal", false);
    toggle ("bypassClean", "Bypass Clean", true);
    toggle ("bypassClarity", "Bypass Clarity", false);
    toggle ("bypassStereo", "Bypass Stereo", false);
    toggle ("monoBass", "Mono below 150 Hz", false);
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
        recordState = idle;
    }
    chain.prepare (sampleRate);
    setLatencySamples (chain.latency());
    std::fill (appliedValues.begin(), appliedValues.end(), -1.0e9f);
    refOffset = freeRun = 0;
    refMix = 0;
    monitor.prepare (sampleRate);
}

mc::Settings MixCheckProcessor::readSettings() const
{
    mc::Settings s;
    const bool powered = value ("power") > 0.5f;
    s.match = audioCorrection;
    if (! powered) return s;
    const bool on = value ("matchOn") > 0.5f;
    s.tone = on && value ("bypassTone") < 0.5f ? value ("tone") / 100.0 : 0.0;
    s.clean = value ("bypassClean") < 0.5f;
    s.clarity = value ("bypassClarity") < 0.5f;
    static const char* ids[mc::kDynBands][4] = { { "c1f", "c1r", "c1s", "c1q" }, { "c2f", "c2r", "c2s", "c2q" }, { "c3f", "c3r", "c3s", "c3q" } };
    for (int i = 0; i < mc::kDynBands; ++i)
        s.band[(size_t) i] = { params.getRawParameterValue (ids[i][0])->load(), params.getRawParameterValue (ids[i][1])->load(),
                               params.getRawParameterValue (ids[i][2])->load(), params.getRawParameterValue (ids[i][3])->load() };
    const bool stereo = value ("bypassStereo") < 0.5f;
    s.width = stereo ? value ("width") / 100.0 : 1.0;
    s.monoBass = stereo && value ("monoBass") > 0.5f;
    s.outputDb = value ("outGain");
    const bool dynamics = value ("bypassDynamics") < 0.5f;
    s.glue = dynamics ? value ("glue") / 100.0 : 0.0;
    s.punch = dynamics ? value ("punch") / 100.0 : 0.0;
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

    bool playing = true;                      // without a transport (standalone) time just runs
    juce::int64 timeline = freeRun;
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            playing = position->getIsPlaying() || position->getIsRecording();
            if (const auto samples = position->getTimeInSamples()) timeline = *samples;
        }

    inFifo.push (buffer);                     // always measure the untouched mix
    record (buffer, playing);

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
    if (changed) chain.set (readSettings());

    chain.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
    gainReduction = (float) chain.gainReductionDb();
    widthGuarded = chain.widthGuarded();
    for (int i = 0; i < mc::kDynBands; ++i) bandGain[i] = (float) chain.bandGainDb (i);
    outFifo.push (buffer);

    playReference (buffer, playing, timeline);
    // an export must always be the song itself, whatever is being listened to
    monitor.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples(),
                     isNonRealtime() || value ("power") < 0.5f ? -1 : soloBand.load());
    freeRun += buffer.getNumSamples();
}

/** Recording starts when the song plays and ends by itself when the transport stops. */
void MixCheckProcessor::record (const juce::AudioBuffer<float>& buffer, bool playing)
{
    int state = recordState.load();
    if (state == armed && playing && recordState.compare_exchange_strong (state, recording)) state = recording;
    if (state != recording) return;
    if (playing) takeFifo.push (buffer);
    else recordState.compare_exchange_strong (state, stopping);
}

/** The reference follows the project timeline, so it starts, stops and jumps with the song. */
void MixCheckProcessor::playReference (juce::AudioBuffer<float>& buffer, bool playing, juce::int64 timeline)
{
    const juce::SpinLock::ScopedTryLockType lock (refLock);
    if (! lock.isLocked() || reference == nullptr) return;
    const juce::int64 length = reference->playback.getNumSamples();
    if (length <= 0) return;

    if (followRequest.exchange (false)) refOffset = 0;
    const double seek = seekRequest.load();
    juce::int64 position = timeline + refOffset - getLatencySamples();
    if (seek >= 0)
    {
        position = (juce::int64) (seek * (double) length);
        if (playing)                          // while stopped the jump waits for Play
        {
            refOffset = position - timeline + getLatencySamples();
            seekRequest = -1.0;
        }
    }
    refProgress = juce::jlimit (0.0, 1.0, (double) position / (double) length);

    const bool listening = value ("power") > 0.5f && value ("listenRef") > 0.5f && ! isNonRealtime();
    if (isNonRealtime()) refMix = 0;
    const double target = listening ? 1.0 : 0.0;
    if (target <= 0 && refMix <= 0) return;

    float gain = 1.0f;
    const double mixLufs = mixLufsForAudio.load();
    if (value ("levelMatch") > 0.5f && mixLufs > -70.0)
    {
        const double headroom = juce::jmax (0.0, -1.0 - reference->analysis.truePeakDb);
        gain = juce::Decibels::decibelsToGain ((float) juce::jlimit (-24.0, headroom, mixLufs - reference->analysis.lufs));
    }
    const double step = 1.0 / juce::jmax (1.0, getSampleRate() * 0.012);     // 12 ms crossfade, no gap
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        refMix += juce::jlimit (-step, step, target - refMix);
        const auto at = position + i;
        const bool there = playing && at >= 0 && at < length;
        for (int c = 0; c < 2; ++c)
        {
            const float ref = there ? gain * reference->playback.getSample (c, (int) at) : 0.0f;
            buffer.setSample (c, i, (float) (buffer.getSample (c, i) * (1.0 - refMix) + ref * refMix));
        }
    }
}

void MixCheckProcessor::toggleRecord()
{
    int state = recordState.load();
    if (state == idle) { recordedSeconds = 0; recordState = preparing; notify(); }
    else if (state == recording) recordState.compare_exchange_strong (state, stopping);
    else if (state != stopping) recordState = idle;
}

void MixCheckProcessor::finishTake (double sampleRate)
{
    auto result = takeAnalyzer.result();
    if (result.valid && result.seconds >= secondsNeeded)
    {
        excerpts.copy (takeLeft, takeRight);
        takeSeconds = result.seconds;
        const juce::ScopedLock sl (resultLock);
        takeResult = std::move (result);
        error.clear();
    }
    else setError (th ("Recording too short or quiet (needs 10 s of audio)"));
    excerpts.prepare (sampleRate);          // frees the memory
    recordState = idle;
}

void MixCheckProcessor::run()
{
    double analyserRate = 48000;
    double recordRate = 48000;
    juce::int64 recordedSamples = 0;
    int ticks = 0;
    while (! threadShouldExit())
    {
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
            analyserRate = hostRate.load();
            mixAnalyzer.prepare (analyserRate);
            scope.prepare (analyserRate);
            mixLufsForAudio = -100.0;
            const juce::ScopedLock sl (resultLock);
            mixResult = {};
        }

        if (recordState.load() == preparing)
        {
            recordRate = hostRate.load();
            takeAnalyzer.prepare (recordRate);
            excerpts.prepare (recordRate);
            takeFifo.drain ([] (const float*, const float*, int) {});
            recordedSamples = 0;
            int expected = preparing;
            recordState.compare_exchange_strong (expected, armed);
        }

        // read the state before draining, so nothing pushed before a stop is lost
        const int state = recordState.load();
        if (state == recording || state == stopping)
        {
            takeFifo.drain ([&] (const float* l, const float* r, int n)
            {
                takeAnalyzer.process (l, r, n);
                excerpts.add (l, r, n);
                recordedSamples += n;
            });
            recordedSeconds = (double) recordedSamples / recordRate;
            if (state == stopping) finishTake (recordRate);
            else if (recordedSeconds.load() >= secondsMax) recordState = stopping;
        }

        inFifo.drain ([this] (const float* l, const float* r, int n) { mixAnalyzer.process (l, r, n); });
        outFifo.drain ([this] (const float* l, const float* r, int n) { scope.process (l, r, n); });

        if (matchRequested.exchange (false))
        {
            const auto ref = getReference();
            if (ref != nullptr && ! takeLeft.empty())
            {
                mc::AnalysisResult whole;
                { const juce::ScopedLock sl (resultLock); whole = takeResult; }
                const auto found = mc::calibrate (takeLeft, takeRight, whole.sampleRate, ref->analysis, &whole);
                setCorrection (found);
                setValue ("tone", (float) mc::suggestedAmount (found));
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
            const juce::ScopedLock sl (resultLock);
            if (! resetRequested.load()) mixResult = std::move (in);
            const auto& best = takeResult.valid ? takeResult : mixResult;
            mixLufsForAudio = best.valid ? best.lufs : -100.0;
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
        setError (th ("Cannot open: ") + file.getFileName() + th (" (WAV AIFF FLAC MP3 OGG)"));
        return;
    }
    const double rate = reader->sampleRate;
    const int length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (rate * 15 * 60));
    juce::AudioBuffer<float> audio (2, length);
    if (! reader->read (&audio, 0, length, 0, true, true))
    {
        setError (th ("Could not read: ") + file.getFileName());
        return;
    }
    if (reader->numChannels == 1) audio.copyFrom (1, 0, audio, 0, 0, length);

    const int start = 0, count = length;          // the whole file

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
        setError (th ("File too short or quiet to measure"));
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

    ref->overview.assign (420, 0.0f);
    for (int i = 0; i < 420; ++i)
    {
        const int from = (int) ((juce::int64) count * i / 420), to = (int) ((juce::int64) count * (i + 1) / 420);
        ref->overview[(size_t) i] = to > from ? audio.getMagnitude (from, to - from) : 0.0f;
    }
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
    if (getReference() == nullptr || matching || takeSeconds.load() < secondsNeeded || recordState.load() != idle) return false;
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
    mc::AnalysisResult mix;
    { const juce::ScopedLock sl (resultLock); mix = takeResult; }
    if (! mix.valid) mix = getMix();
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
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("E-Ruler Presets");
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
