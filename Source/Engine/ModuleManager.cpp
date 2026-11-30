#include "ModuleManager.h"
#include "../Modules/UtilityModules.h"
#include <cmath>

namespace acna
{
ModuleManager::ModuleManager()
{
    modules[0] = std::make_unique<SpectralDelayStarter>();
    modules[1] = std::make_unique<TimeStopModule>();
    modules[2] = std::make_unique<PitchShiftStarter>();
    modules[3] = std::make_unique<FrequencyShiftStarter>();
    modules[4] = std::make_unique<BeatRepeaterModule>();

    for (int i = 0; i < maxRoutingModules; ++i)
    {
        active.mainSlots[i] = i;
        moduleOnIndex[(size_t) i] = -1;
    }
    active.numMainNodes = maxRoutingModules;
}

ModuleBase* ModuleManager::getModule (int slot) noexcept
{
    if (slot < 0 || slot >= maxRoutingModules) return nullptr;
    return modules[(size_t) slot].get();
}

void ModuleManager::prepare (double sampleRate, int maxBlockSize, int channels)
{
    sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    maxBlock = juce::jmax (1, maxBlockSize);
    numChannels = juce::jmax (1, channels);

    inputBuffer.setSize (numChannels, maxBlock, false, true, true);
    mainBuffer.setSize (numChannels, maxBlock, false, true, true);
    branchBuffer.setSize (numChannels, maxBlock, false, true, true);

    const int ringSize = (int) (sr * (double) maxFeedbackSeconds) + maxBlock;
    feedbackRing.setSize (numChannels, ringSize, false, true, true);
    feedbackWrite = 0;
    feedbackLP.fill (0.0f);

    const int compSize = maxCompensationSamples + maxBlock;
    mainCompLine.setSize (numChannels, compSize, false, true, true);
    mainCompWrite = 0;
    for (auto& line : branchCompLine)
    {
        line.setSize (numChannels, compSize, false, true, true);
    }
    branchCompWrite.fill (0);

    for (auto& line : bypassLine)
    {
        line.setSize (numChannels, compSize, false, true, true);
        line.clear();
    }
    bypassWrite.fill (0);

    for (auto& m : modules)
        m->prepare (sr, maxBlock, numChannels);
}

void ModuleManager::reset()
{
    inputBuffer.clear();
    mainBuffer.clear();
    branchBuffer.clear();
    feedbackRing.clear();
    feedbackWrite = 0;
    feedbackLP.fill (0.0f);
    mainCompLine.clear();
    mainCompWrite = 0;
    for (auto& line : branchCompLine) line.clear();
    branchCompWrite.fill (0);

    for (auto& line : bypassLine) line.clear();
    bypassWrite.fill (0);

    for (auto& m : modules)
        m->reset();
}

void ModuleManager::bindParameters (ParameterRegistry& registry)
{
    for (int i = 0; i < maxRoutingModules; ++i)
    {
        moduleOnIndex[(size_t) i] = registry.indexFor ("mod" + juce::String (i) + "_on");
        modules[(size_t) i]->bind (registry, i);
    }
    feedbackGainIndex = registry.indexFor ("global_feedback");
}

int ModuleManager::refreshRouting (const juce::ValueTree& routingState, double sampleRate, int maxBlockSize)
{
    if (sampleRate > 0.0)
        sr = sampleRate;
    maxBlock = juce::jmax (1, maxBlockSize);

    int latencies[maxRoutingModules] {};
    for (int i = 0; i < maxRoutingModules; ++i)
        latencies[i] = modules[(size_t) i]->getLatencySamples();

    const auto snapshot = buildRoutingSnapshot (routingState, latencies, sr, maxBlock);
    mailbox.publish (snapshot);
    return snapshot.totalLatencySamples;
}

int ModuleManager::processChain (juce::AudioBuffer<float>& io, const int* slots, int count,
                                 const ProcessContext& context)
{
    int processed = 0;
    for (int i = 0; i < count; ++i)
    {
        const int slot = slots[i];
        if (slot < 0 || slot >= maxRoutingModules)
            continue;

        if (context.param (moduleOnIndex[(size_t) slot], 1.0f) > 0.5f)
        {
            modules[(size_t) slot]->process (io, context);
            ++processed;
        }
        else if (const int latency = modules[(size_t) slot]->getLatencySamples(); latency > 0)
        {
            // A bypassed latency-producing module must still occupy its
            // reported latency so host compensation stays correct.
            delayBlock (io, io.getNumSamples(), latency, bypassLine[(size_t) slot],
                        bypassWrite[(size_t) slot]);
            ++processed;
        }
    }
    return processed;
}

void ModuleManager::applyFeedback (juce::AudioBuffer<float>& io, int numSamples, const ProcessContext& context)
{
    if (! active.feedbackEnabled)
        return;

    const float gain = juce::jlimit (0.0f, 0.98f, context.param (feedbackGainIndex, 0.0f));
    if (gain <= 0.0001f)
        return;

    const int size = feedbackRing.getNumSamples();
    const int delay = juce::jlimit (maxBlock, juce::jmax (maxBlock, size - maxBlock), active.feedbackDelaySamples);
    const float damping = juce::jlimit (0.02f, 1.0f, 1.0f - active.feedbackDamping);

    const int channels = juce::jmin (io.getNumChannels(), feedbackRing.getNumChannels());

    for (int c = 0; c < channels; ++c)
    {
        auto* x = io.getWritePointer (c);
        auto* ring = feedbackRing.getWritePointer (c);
        float lp = feedbackLP[(size_t) juce::jmin (c, 1)];

        for (int i = 0; i < numSamples; ++i)
        {
            const int r = (feedbackWrite + i - delay + size * 2) % size;
            const float tap = ring[r];
            lp += damping * (tap - lp);
            x[i] += std::tanh (lp * gain);
        }

        feedbackLP[(size_t) juce::jmin (c, 1)] = lp;
    }
}

void ModuleManager::writeFeedback (const juce::AudioBuffer<float>& output, int numSamples)
{
    const int size = feedbackRing.getNumSamples();
    if (size <= 0)
        return;

    const int channels = juce::jmin (output.getNumChannels(), feedbackRing.getNumChannels());
    for (int c = 0; c < channels; ++c)
    {
        auto* ring = feedbackRing.getWritePointer (c);
        const auto* x = output.getReadPointer (c);
        for (int i = 0; i < numSamples; ++i)
            ring[(feedbackWrite + i) % size] = x[i];
    }

    feedbackWrite = (feedbackWrite + numSamples) % size;
}

void ModuleManager::delayBlock (juce::AudioBuffer<float>& io, int numSamples, int delaySamples,
                                juce::AudioBuffer<float>& line, int& writePos)
{
    if (delaySamples <= 0)
        return;

    const int size = line.getNumSamples();
    if (size <= 0 || delaySamples >= size - numSamples)
        return;

    const int channels = juce::jmin (io.getNumChannels(), line.getNumChannels());
    for (int c = 0; c < channels; ++c)
    {
        auto* x = io.getWritePointer (c);
        auto* l = line.getWritePointer (c);
        for (int i = 0; i < numSamples; ++i)
        {
            const int w = (writePos + i) % size;
            const int r = (w - delaySamples + size) % size;
            const float delayed = l[r];
            l[w] = x[i];
            x[i] = delayed;
        }
    }

    writePos = (writePos + numSamples) % size;
}

void ModuleManager::applyGainPan (juce::AudioBuffer<float>& io, int numSamples, int channels,
                                  float gain, float pan)
{
    const float angle = (juce::jlimit (-1.0f, 1.0f, pan) * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi;
    const float norm = juce::MathConstants<float>::sqrt2;
    const float leftGain = std::cos (angle) * norm * gain;
    const float rightGain = std::sin (angle) * norm * gain;

    if (channels == 1)
    {
        io.applyGain (0, 0, numSamples, gain);
        return;
    }

    io.applyGain (0, 0, numSamples, leftGain);
    io.applyGain (1, 0, numSamples, rightGain);
}

void ModuleManager::process (juce::AudioBuffer<float>& buffer, const ProcessContext& context)
{
    const int n = buffer.getNumSamples();
    const int channels = juce::jmin (buffer.getNumChannels(), numChannels);
    if (n <= 0 || channels <= 0 || n > maxBlock)
        return;

    RoutingSnapshot incoming;
    if (mailbox.consume (incoming))
        active = incoming;

    juce::AudioBuffer<float> inputView (inputBuffer.getArrayOfWritePointers(), channels, n);
    juce::AudioBuffer<float> mainView (mainBuffer.getArrayOfWritePointers(), channels, n);
    juce::AudioBuffer<float> branchView (branchBuffer.getArrayOfWritePointers(), channels, n);

    for (int c = 0; c < channels; ++c)
        inputView.copyFrom (c, 0, buffer, c, 0, n);

    applyFeedback (inputView, n, context);

    for (int c = 0; c < channels; ++c)
        mainView.copyFrom (c, 0, inputView, c, 0, n);

    processChain (mainView, active.mainSlots, active.numMainNodes, context);
    delayBlock (mainView, n, active.mainCompSamples, mainCompLine, mainCompWrite);

    for (int b = 0; b < maxRoutingBranches; ++b)
    {
        const auto& branch = active.branches[b];
        if (branch.numNodes <= 0)
            continue;

        for (int c = 0; c < channels; ++c)
            branchView.copyFrom (c, 0, inputView, c, 0, n);

        if (processChain (branchView, branch.slots, branch.numNodes, context) == 0)
            continue;

        delayBlock (branchView, n, active.branchCompSamples[b], branchCompLine[(size_t) b],
                    branchCompWrite[(size_t) b]);
        applyGainPan (branchView, n, channels, branch.gain, branch.pan);

        for (int c = 0; c < channels; ++c)
            mainView.addFrom (c, 0, branchView, c, 0, n);
    }

    for (int c = 0; c < channels; ++c)
        buffer.copyFrom (c, 0, mainView, c, 0, n);

    writeFeedback (mainView, n);
}
}
