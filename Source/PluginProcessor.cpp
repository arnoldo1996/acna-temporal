#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <vector>

static std::unique_ptr<juce::AudioParameterFloat> makeFloat (const juce::String& id, const juce::String& name,
                                                              float lo, float hi, float def, float step = 0.0f)
{
    return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
        juce::NormalisableRange<float> (lo, hi, step), def);
}
static std::unique_ptr<juce::AudioParameterBool> makeBool (const juce::String& id, const juce::String& name, bool def)
{
    return std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def);
}
static std::unique_ptr<juce::AudioParameterChoice> makeChoice (const juce::String& id, const juce::String& name,
                                                               std::initializer_list<const char*> items, int def)
{
    juce::StringArray choices;
    for (auto* item : items)
        choices.add (item);
    return std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, choices, def);
}

juce::AudioProcessorValueTreeState::ParameterLayout ACNATemporalAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout p;
    p.add (makeFloat ("input_gain", "Input", -24.0f, 24.0f, 0.0f));
    p.add (makeFloat ("output_gain", "Output", -24.0f, 24.0f, 0.0f));
    p.add (makeFloat ("global_mix", "Mix", 0.0f, 1.0f, 1.0f));
    p.add (makeFloat ("global_feedback", "Feedback", 0.0f, 0.95f, 0.27f));
    p.add (makeFloat ("width", "Width", 0.0f, 2.0f, 1.2f));
    p.add (makeFloat ("limiter_ceiling", "Limiter Ceiling", -12.0f, 0.0f, -1.0f));
    p.add (makeBool ("limiter_on", "Limiter", true));
    p.add (makeBool ("freeze", "Freeze", false));
    p.add (makeFloat ("freeze_mix", "Freeze Mix", 0.0f, 1.0f, 0.5f));

    p.add (makeBool ("mod0_on", "Spectral Delay On", true));
    p.add (makeBool ("mod1_on", "Time Stop On", false));
    p.add (makeBool ("mod2_on", "Pitch Shifter On", false));
    p.add (makeBool ("mod3_on", "Frequency Shifter On", false));
    p.add (makeBool ("mod4_on", "Beat Repeater On", false));

    p.add (makeFloat ("spectral_time", "Spectral Delay Time", 1.0f, 1500.0f, 350.0f));
    p.add (makeFloat ("spectral_feedback", "Spectral Feedback", 0.0f, 0.95f, 0.25f));
    p.add (makeFloat ("spectral_mix", "Spectral Mix", 0.0f, 1.0f, 0.35f));
    p.add (makeFloat ("spectral_spread", "Spread", 0.0f, 2.0f, 1.30f));
    p.add (makeFloat ("spectral_diffusion", "Diffusion", 0.0f, 1.0f, 0.42f));
    p.add (makeFloat ("spectral_blur", "Blur", 0.0f, 1.0f, 0.24f));
    p.add (makeFloat ("spectral_shift", "Shift", -24.0f, 24.0f, 0.0f));
    p.add (makeFloat ("spectral_color", "Color", 0.0f, 1.0f, 0.68f));
    p.add (makeFloat ("spectral_bands", "Bands", 8.0f, 64.0f, 32.0f, 1.0f));
    p.add (makeChoice ("spectral_mode", "Spectral Mode", { "Spectral", "Bands", "Taps" }, 0));
    p.add (makeChoice ("spectral_fft", "FFT Size", { "1024", "2048", "4096" }, 2));
    p.add (makeChoice ("spectral_stereo", "Stereo Mode", { "Stereo", "Mid", "Side" }, 0));
    p.add (makeBool ("spectral_freeze", "Spectral Freeze", false));

    p.add (makeFloat ("pitch_semitones", "Pitch", -12.0f, 12.0f, 0.0f));
    p.add (makeFloat ("pitch_cents", "Cents", -100.0f, 100.0f, 0.0f));
    p.add (makeFloat ("pitch_formant", "Formant", -12.0f, 12.0f, 0.0f));
    p.add (makeFloat ("pitch_mix", "Pitch Mix", 0.0f, 1.0f, 0.5f));
    p.add (makeChoice ("pitch_mode", "Pitch Mode", { "Formant", "Transient" }, 0));

    p.add (makeFloat ("frequency_hz", "Frequency Shift", -2000.0f, 2000.0f, 80.0f));
    p.add (makeFloat ("frequency_feedback", "Frequency Feedback", 0.0f, 0.9f, 0.0f));
    p.add (makeFloat ("frequency_mix", "Frequency Mix", 0.0f, 1.0f, 0.5f));
    p.add (makeChoice ("frequency_mode", "Frequency Mode", { "Ring", "SSB" }, 0));

    p.add (makeFloat ("timestop_buffer", "Buffer", 0.05f, 1.0f, 0.5f));
    p.add (makeFloat ("timestop_grain", "Grain", 10.0f, 500.0f, 80.0f));
    p.add (makeFloat ("timestop_decay", "Decay", 0.0f, 1.0f, 0.0f));
    p.add (makeChoice ("timestop_mode", "Time Stop Mode", { "Freeze", "Buffer", "Grain", "Reverse" }, 0));

    p.add (makeFloat ("repeat_division", "Repeat Division", 1.0f, 64.0f, 4.0f, 1.0f));
    p.add (makeFloat ("repeat_swing", "Swing", 0.0f, 0.75f, 0.0f));
    p.add (makeFloat ("repeat_probability", "Repeat Probability", 0.0f, 1.0f, 1.0f));
    p.add (makeBool ("repeat_transient", "Transient Trigger", false));
    p.add (makeFloat ("repeat_mix", "Repeat Mix", 0.0f, 1.0f, 0.0f));
    p.add (makeChoice ("repeat_stutter", "Stutter", { "1/2", "1/4", "1/8", "1/16", "Gate" }, 3));
    p.add (makeBool ("repeat_reverse", "Reverse", false));

    p.add (makeFloat ("limiter_attack", "Limiter Attack", 0.1f, 50.0f, 5.0f));
    p.add (makeFloat ("limiter_release", "Limiter Release", 10.0f, 1000.0f, 120.0f));

    return p;
}

ACNATemporalAudioProcessor::ACNATemporalAudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "TEMPORAL_STATE", createParameterLayout())
{
    for (auto& bin : spectrumBins) bin.store (0.0f);
    for (auto& meter : outputMeters) meter.store (0.0f);
    spectrumSmooth.fill (0.0f);

    parameterRegistry.registerFrom (parameters);
    cacheParameterIndices();
    moduleManager.bindParameters (parameterRegistry);
    ensureStructuralState();
    rebuildStructure();
}

void ACNATemporalAudioProcessor::cacheParameterIndices()
{
    indexInputGain = parameterRegistry.indexFor ("input_gain");
    indexOutputGain = parameterRegistry.indexFor ("output_gain");
    indexMix = parameterRegistry.indexFor ("global_mix");
    indexLimiterOn = parameterRegistry.indexFor ("limiter_on");
    indexLimiterCeiling = parameterRegistry.indexFor ("limiter_ceiling");
    indexWidth = parameterRegistry.indexFor ("width");
}

void ACNATemporalAudioProcessor::ensureStructuralState()
{
    if (! parameters.state.getChildWithName ("ROUTING").isValid())
        parameters.state.addChild (acna::makeDefaultRoutingState(), -1, nullptr);

    if (! parameters.state.getChildWithName ("MODULATION").isValid())
        parameters.state.addChild (acna::makeDefaultModulationState(), -1, nullptr);
}

void ACNATemporalAudioProcessor::rebuildStructure()
{
    ensureStructuralState();

    const auto routing = parameters.state.getChildWithName ("ROUTING");
    const int latency = moduleManager.refreshRouting (routing, currentSampleRate, hostBlockSize);
    setLatencySamples (latency + oversamplerLatency);

    const auto modState = parameters.state.getChildWithName ("MODULATION");
    modulation.publishConfig (acna::buildSourceConfigSnapshot (modState));
    modulation.publishMatrix (acna::buildMatrixSnapshot (modState, parameterRegistry));
}

juce::ValueTree ACNATemporalAudioProcessor::getRoutingState() const
{
    return parameters.state.getChildWithName ("ROUTING");
}

juce::ValueTree ACNATemporalAudioProcessor::getModulationState() const
{
    return parameters.state.getChildWithName ("MODULATION");
}

int ACNATemporalAudioProcessor::getModuleOrderIndex (int slot) const
{
    const auto id = acna::moduleIdFromSlot (slot);
    int index = 0;
    for (const auto child : getRoutingState())
    {
        if (! child.hasType ("MODULE"))
            continue;
        if (child.getProperty ("id").toString() == id)
            return index;
        ++index;
    }
    return -1;
}

void ACNATemporalAudioProcessor::setModulePath (int slot, acna::RoutePath path)
{
    auto routing = getRoutingState();
    if (! routing.isValid())
        return;

    const auto id = acna::moduleIdFromSlot (slot);
    for (auto child : routing)
    {
        if (child.hasType ("MODULE") && child.getProperty ("id").toString() == id)
        {
            child.setProperty ("path", acna::pathToString (path), nullptr);
            rebuildStructure();
            return;
        }
    }
}

void ACNATemporalAudioProcessor::moveModuleToIndex (int slot, int targetIndex)
{
    auto routing = getRoutingState();
    if (! routing.isValid())
        return;

    std::vector<int> moduleIndices;
    int current = -1;
    const auto id = acna::moduleIdFromSlot (slot);

    for (int i = 0; i < routing.getNumChildren(); ++i)
    {
        const auto child = routing.getChild (i);
        if (! child.hasType ("MODULE"))
            continue;
        if (child.getProperty ("id").toString() == id)
            current = (int) moduleIndices.size();
        moduleIndices.push_back (i);
    }

    if (current < 0 || moduleIndices.empty())
        return;

    const int target = juce::jlimit (0, (int) moduleIndices.size() - 1, targetIndex);
    if (target == current)
        return;

    routing.moveChild (moduleIndices[(size_t) current], moduleIndices[(size_t) target], nullptr);
    rebuildStructure();
}

void ACNATemporalAudioProcessor::addModulationRoute (int source, const juce::String& dest, float depth)
{
    auto modulation = getModulationState();
    if (! modulation.isValid() || dest.isEmpty() || source < 0 || source >= acna::numModSources)
        return;

    for (auto child : modulation)
    {
        if (! child.hasType ("ROUTE"))
            continue;

        if (acna::modSourceFromId (child.getProperty ("source").toString()) == source
            && child.getProperty ("dest").toString() == dest)
        {
            child.setProperty ("depth", (double) juce::jlimit (-1.0f, 1.0f, depth), nullptr);
            child.setProperty ("enabled", 1, nullptr);
            rebuildStructure();
            return;
        }
    }

    juce::ValueTree route ("ROUTE");
    route.setProperty ("source", acna::modSourceToString (source), nullptr);
    route.setProperty ("dest", dest, nullptr);
    route.setProperty ("depth", (double) juce::jlimit (-1.0f, 1.0f, depth), nullptr);
    route.setProperty ("enabled", 1, nullptr);
    modulation.addChild (route, -1, nullptr);
    rebuildStructure();
}

bool ACNATemporalAudioProcessor::hasModulationRoute (int source, const juce::String& dest) const
{
    for (const auto child : getModulationState())
        if (child.hasType ("ROUTE")
            && acna::modSourceFromId (child.getProperty ("source").toString()) == source
            && child.getProperty ("dest").toString() == dest)
            return true;

    return false;
}

void ACNATemporalAudioProcessor::removeModulationRoute (int source, const juce::String& dest)
{
    auto modulation = getModulationState();
    std::vector<juce::ValueTree> remove;
    for (const auto child : modulation)
        if (child.hasType ("ROUTE")
            && acna::modSourceFromId (child.getProperty ("source").toString()) == source
            && child.getProperty ("dest").toString() == dest)
            remove.push_back (child);

    for (const auto& route : remove)
        modulation.removeChild (route, nullptr);

    if (! remove.empty())
        rebuildStructure();
}

void ACNATemporalAudioProcessor::clearModulationRoutes (const juce::String& dest)
{
    auto modulation = getModulationState();
    std::vector<juce::ValueTree> remove;
    for (const auto child : modulation)
        if (child.hasType ("ROUTE") && child.getProperty ("dest").toString() == dest)
            remove.push_back (child);

    for (const auto& route : remove)
        modulation.removeChild (route, nullptr);

    if (! remove.empty())
        rebuildStructure();
}

void ACNATemporalAudioProcessor::toggleModulationRoute (int source, const juce::String& dest, float depth)
{
    if (hasModulationRoute (source, dest))
        removeModulationRoute (source, dest);
    else
        addModulationRoute (source, dest, depth);
}

juce::String ACNATemporalAudioProcessor::getModulationSummary (const juce::String& dest) const
{
    int count = 0;
    juce::String sourceName;
    float depth = 0.0f;

    for (const auto child : getModulationState())
    {
        if (! child.hasType ("ROUTE")
            || child.getProperty ("dest").toString() != dest
            || (int) child.getProperty ("enabled", 1) == 0)
            continue;

        ++count;
        sourceName = acna::modSourceName (acna::modSourceFromId (child.getProperty ("source").toString()));
        depth += (float) (double) child.getProperty ("depth", 0.0);
    }

    if (count == 0)
        return {};

    if (count == 1)
    {
        const int percent = juce::roundToInt (juce::jlimit (-1.0f, 1.0f, depth) * 100.0f);
        return sourceName + " " + (percent >= 0 ? "+" : "") + juce::String (percent) + "%";
    }

    return juce::String (count) + " SOURCES";
}

float ACNATemporalAudioProcessor::getModulationDepth (const juce::String& dest) const
{
    float depth = 0.0f;
    for (const auto child : getModulationState())
        if (child.hasType ("ROUTE")
            && child.getProperty ("dest").toString() == dest
            && (int) child.getProperty ("enabled", 1) != 0)
            depth += (float) (double) child.getProperty ("depth", 0.0);
    return juce::jlimit (-1.0f, 1.0f, depth);
}

float ACNATemporalAudioProcessor::getSpectrumBin (int index) const noexcept
{
    if (index < 0 || index >= numSpectrumBins) return 0.0f;
    return spectrumBins[(size_t) index].load (std::memory_order_relaxed);
}

float ACNATemporalAudioProcessor::getOutputMeter (int channel) const noexcept
{
    if (channel < 0 || channel >= 2) return 0.0f;
    return outputMeters[(size_t) channel].load (std::memory_order_relaxed);
}

void ACNATemporalAudioProcessor::analyseBlock (const juce::AudioBuffer<float>& buffer, int numSamples, int channels)
{
    // Output meters (decaying peak).
    for (int c = 0; c < 2; ++c)
    {
        float peak = 0.0f;
        if (c < channels)
        {
            const auto* x = buffer.getReadPointer (c);
            for (int i = 0; i < numSamples; ++i)
                peak = juce::jmax (peak, std::abs (x[i]));
        }
        const float previous = outputMeters[(size_t) c].load (std::memory_order_relaxed);
        outputMeters[(size_t) c].store (juce::jmax (peak, previous * 0.90f), std::memory_order_relaxed);
    }

    // Mono downmix into the analysis ring.
    const int ringSize = (int) analyserRing.size();
    for (int i = 0; i < numSamples; ++i)
    {
        float mono = 0.0f;
        for (int c = 0; c < channels; ++c)
            mono += buffer.getReadPointer (c)[i];
        analyserRing[(size_t) analyserWrite] = mono / (float) juce::jmax (1, channels);
        analyserWrite = (analyserWrite + 1) % ringSize;
    }

    analyserCountdown += numSamples;
    if (analyserCountdown < 1024)
        return;
    analyserCountdown = 0;

    constexpr int fftSize = 2048;
    for (int i = 0; i < fftSize; ++i)
    {
        const int index = (analyserWrite - fftSize + i + ringSize) % ringSize;
        const float window = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi
                                                     * (float) i / (float) (fftSize - 1));
        analyserData[(size_t) i] = analyserRing[(size_t) index] * window;
    }
    for (int i = fftSize; i < (int) analyserData.size(); ++i)
        analyserData[(size_t) i] = 0.0f;

    analyserFft.performFrequencyOnlyForwardTransform (analyserData.data(), true);

    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
    for (int b = 0; b < numSpectrumBins; ++b)
    {
        const double f0 = 20.0 * std::pow (1000.0, (double) b / (double) numSpectrumBins);
        const double f1 = 20.0 * std::pow (1000.0, (double) (b + 1) / (double) numSpectrumBins);
        const int bin0 = juce::jlimit (1, fftSize / 2, (int) (f0 * fftSize / sr));
        const int bin1 = juce::jlimit (bin0 + 1, fftSize / 2, (int) (f1 * fftSize / sr));

        float magnitude = 0.0f;
        for (int k = bin0; k <= bin1; ++k)
            magnitude = juce::jmax (magnitude, analyserData[(size_t) k]);

        const float db = juce::Decibels::gainToDecibels (magnitude * 4.0f, -100.0f);
        const float normalised = juce::jlimit (0.0f, 1.0f, (db + 90.0f) / 90.0f);
        spectrumSmooth[(size_t) b] = juce::jmax (normalised, spectrumSmooth[(size_t) b] * 0.88f);
        spectrumBins[(size_t) b].store (spectrumSmooth[(size_t) b], std::memory_order_relaxed);
    }
}

void ACNATemporalAudioProcessor::prepareToPlay (double sr, int block)
{
    currentSampleRate = sr > 0.0 ? sr : 44100.0;
    hostBlockSize = juce::jmax (1, block);

    const int channels = juce::jmax (1, getTotalNumOutputChannels());
    dryBuffer.setSize (channels, hostBlockSize, false, true, true);
    dryDelay.setSize (channels, maxDryDelaySamples + hostBlockSize, false, true, true);
    dryDelay.clear();
    dryDelayWrite = 0;

    parameterRegistry.prepare (currentSampleRate);
    moduleManager.prepare (currentSampleRate, hostBlockSize, channels);
    modulation.prepare (currentSampleRate);

    oversampler.initProcessing ((size_t) hostBlockSize);
    oversampler.reset();
    oversamplerLatency = juce::roundToInt (oversampler.getLatencyInSamples());
    oversamplingBuffer.setSize (2, hostBlockSize, false, true, true);

    rebuildStructure();

    limiter.prepare ({ currentSampleRate * 2.0, (juce::uint32) (hostBlockSize * 2), 2u });
    limiter.setThreshold (-1.0f);
    limiter.setRelease (120.0f);

    inputGain.reset (currentSampleRate, 0.02);
    outputGain.reset (currentSampleRate, 0.02);
    wetMix.reset (currentSampleRate, 0.02);
    inputGain.setCurrentAndTargetValue (1.0f);
    outputGain.setCurrentAndTargetValue (1.0f);
    wetMix.setCurrentAndTargetValue (1.0f);

    analyserWrite = 0;
    analyserCountdown = 0;
    analyserRing.fill (0.0f);
    analyserData.fill (0.0f);
    spectrumSmooth.fill (0.0f);
    for (auto& bin : spectrumBins) bin.store (0.0f);
    for (auto& meter : outputMeters) meter.store (0.0f);
}

void ACNATemporalAudioProcessor::releaseResources()
{
    moduleManager.reset();
    dryDelay.clear();
    dryDelayWrite = 0;
    oversampler.reset();
    limiter.reset();
}

bool ACNATemporalAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void ACNATemporalAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused (midi);

    const int n = buffer.getNumSamples();
    const int channels = buffer.getNumChannels();
    jassert (dryBuffer.getNumChannels() >= channels && dryBuffer.getNumSamples() >= n);

    acna::HostContext host;
    host.sampleRate = currentSampleRate;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            host.transportValid = true;
            if (auto t = pos->getBpm()) host.bpm = *t;
            if (auto p = pos->getPpqPosition()) host.ppqPosition = *p;
            host.transportPlaying = pos->getIsPlaying();
        }
    }

    inputGain.setTargetValue (juce::Decibels::decibelsToGain (parameterRegistry.value (indexInputGain)));
    for (int i = 0; i < n; ++i)
    {
        const float g = inputGain.getNextValue();
        for (int c = 0; c < channels; ++c)
            buffer.getWritePointer (c)[i] *= g;
    }

    // Dry signal keeps the input gain so dry/wet is level-consistent, and is
    // delayed by the graph latency so the global mix stays phase-aligned.
    for (int c = 0; c < channels; ++c)
        dryBuffer.copyFrom (c, 0, buffer, c, 0, n);

    {
        const int latency = juce::jlimit (0, maxDryDelaySamples, moduleManager.getLatencySamples());
        const int size = dryDelay.getNumSamples();
        for (int i = 0; i < n; ++i)
        {
            const int writeIndex = (dryDelayWrite + i) % size;
            const int readIndex = (writeIndex - latency + size) % size;
            for (int c = 0; c < channels; ++c)
            {
                dryDelay.getWritePointer (c)[writeIndex] = dryBuffer.getReadPointer (c)[i];
                dryBuffer.getWritePointer (c)[i] = dryDelay.getReadPointer (c)[readIndex];
            }
        }
        dryDelayWrite = (dryDelayWrite + n) % size;
    }

    // Modulation: measure, generate, distribute, then commit into the registry.
    modulation.processInput (buffer, n, channels);
    parameterRegistry.readBaseValues();
    modulation.render (n, host, parameterRegistry);
    parameterRegistry.commitBlock (n);

    acna::ProcessContext context;
    context.host = host;
    context.params = &parameterRegistry;
    context.blockSize = n;

    moduleManager.process (buffer, context);

    // Stereo width (master stage, wet signal only).
    const float width = juce::jlimit (0.0f, 2.0f, parameterRegistry.value (indexWidth));
    if (channels >= 2 && std::abs (width - 1.0f) > 1.0e-4f)
    {
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float mid = (l[i] + r[i]) * 0.5f;
            const float side = (l[i] - r[i]) * 0.5f * width;
            l[i] = mid + side;
            r[i] = mid - side;
        }
    }

    const float mix = juce::jlimit (0.0f, 1.0f, parameterRegistry.value (indexMix));
    const float outGain = juce::Decibels::decibelsToGain (parameterRegistry.value (indexOutputGain));
    outputGain.setTargetValue (outGain);
    wetMix.setTargetValue (mix);

    for (int i = 0; i < n; ++i)
    {
        const float g = outputGain.getNextValue();
        const float m = wetMix.getNextValue();
        for (int c = 0; c < channels; ++c)
        {
            auto* x = buffer.getWritePointer (c);
            const float dry = dryBuffer.getReadPointer (c)[i];
            x[i] = (dry * (1.0f - m) + x[i] * m) * g;
        }
    }

    const bool limiterOn = parameterRegistry.value (indexLimiterOn) > 0.5f;
    const int oversampledChannels = juce::jmin (channels, 2);
    for (int c = 0; c < oversampledChannels; ++c)
        oversamplingBuffer.copyFrom (c, 0, buffer, c, 0, n);
    if (oversampledChannels == 1)
        oversamplingBuffer.copyFrom (1, 0, buffer, 0, 0, n);

    auto oversampledBase = juce::dsp::AudioBlock<float> (oversamplingBuffer)
                               .getSubBlock (0, (size_t) n);
    auto oversampled = oversampler.processSamplesUp (oversampledBase);

    if (limiterOn)
    {
        limiter.setThreshold (parameterRegistry.value (indexLimiterCeiling));
        juce::dsp::ProcessContextReplacing<float> context (oversampled);
        limiter.process (context);
    }

    oversampler.processSamplesDown (oversampledBase);

    for (int c = 0; c < oversampledChannels; ++c)
        buffer.copyFrom (c, 0, oversamplingBuffer, c, 0, n);

    analyseBlock (buffer, n, channels);
}

void ACNATemporalAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void ACNATemporalAudioProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        if (xml->hasTagName (parameters.state.getType()))
        {
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
            rebuildStructure();
        }
    }
}

juce::AudioProcessorEditor* ACNATemporalAudioProcessor::createEditor()
{
    return new ACNATemporalAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ACNATemporalAudioProcessor();
}
