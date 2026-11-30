#pragma once
#include <JuceHeader.h>
#include <array>
#include <memory>
#include "ModuleBase.h"
#include "RoutingGraph.h"
#include "ProcessContext.h"
#include "../Modulation/ParameterRegistry.h"

namespace acna
{
/** Owns the five processing modules and executes the hybrid graph.

    The graph is a serial main chain plus two parallel branches, all fed from the
    same input. Every path is latency compensated before summing. Feedback is an
    explicit, bounded delay edge from the graph output back to the graph input,
    which makes cycles impossible by construction.
*/
class ModuleManager
{
public:
    ModuleManager();
    ~ModuleManager() = default;

    void prepare (double sampleRate, int maxBlockSize, int channels);
    void reset();

    /** Message thread: cache parameter indices and let modules bind. */
    void bindParameters (ParameterRegistry& registry);

    /** Message thread / prepareToPlay: build and publish a new graph revision.
        Returns the total latency the host should be told about. */
    int refreshRouting (const juce::ValueTree& routingState, double sampleRate, int maxBlockSize);

    int getLatencySamples() const noexcept { return active.totalLatencySamples; }

    void process (juce::AudioBuffer<float>& buffer, const ProcessContext& context);

    ModuleBase* getModule (int slot) noexcept;

private:
    int processChain (juce::AudioBuffer<float>& io, const int* slots, int count,
                      const ProcessContext& context);
    void applyFeedback (juce::AudioBuffer<float>& io, int numSamples, const ProcessContext& context);
    void writeFeedback (const juce::AudioBuffer<float>& output, int numSamples);
    static void delayBlock (juce::AudioBuffer<float>& io, int numSamples, int delaySamples,
                            juce::AudioBuffer<float>& line, int& writePos);
    static void applyGainPan (juce::AudioBuffer<float>& io, int numSamples, int channels,
                              float gain, float pan);

    static constexpr int maxCompensationSamples = 16384;
    static constexpr float maxFeedbackSeconds = 2.0f;

    std::array<std::unique_ptr<ModuleBase>, maxRoutingModules> modules;
    std::array<int, maxRoutingModules> moduleOnIndex {};

    RoutingMailbox mailbox;
    RoutingSnapshot active;
    int feedbackGainIndex = -1;

    double sr = 44100.0;
    int maxBlock = 512;
    int numChannels = 2;

    juce::AudioBuffer<float> inputBuffer, mainBuffer, branchBuffer;
    juce::AudioBuffer<float> feedbackRing;
    int feedbackWrite = 0;
    std::array<float, 2> feedbackLP {};

    juce::AudioBuffer<float> mainCompLine;
    std::array<juce::AudioBuffer<float>, maxRoutingBranches> branchCompLine;
    int mainCompWrite = 0;
    std::array<int, maxRoutingBranches> branchCompWrite {};

    // Keeps disabled latency-producing modules aligned with the reported graph latency.
    std::array<juce::AudioBuffer<float>, maxRoutingModules> bypassLine;
    std::array<int, maxRoutingModules> bypassWrite {};
};
}
