#pragma once
#include <JuceHeader.h>
#include <atomic>

namespace acna
{
/** Where a module sits in the hybrid graph. */
enum class RoutePath : int
{
    main = 0,      // serial main chain
    parallelA = 1, // parallel branch A
    parallelB = 2, // parallel branch B
    bypass = 3
};

constexpr int maxRoutingModules = 5;
constexpr int maxRoutingBranches = 2;

struct RoutingBranch
{
    int numNodes = 0;
    int slots[maxRoutingModules] {};
    float gain = 1.0f;
    float pan = 0.0f;   // -1 hard left, +1 hard right
};

/** Immutable, trivially copyable description of one graph revision. */
struct RoutingSnapshot
{
    int numMainNodes = 0;
    int mainSlots[maxRoutingModules] {};

    RoutingBranch branches[maxRoutingBranches]; // [0] = A, [1] = B
    int numBranches = maxRoutingBranches;

    bool feedbackEnabled = false;
    int feedbackDelaySamples = 0;
    float feedbackDamping = 0.0f; // 0 = bright, 1 = dark

    // Latency compensation. Each path is delayed up to totalLatencySamples so
    // that all summed paths stay phase aligned.
    int totalLatencySamples = 0;
    int mainCompSamples = 0;
    int branchCompSamples[maxRoutingBranches] {};
};

/** Lock-free, allocation-free single-writer/single-reader hand-off.

    The message thread publishes; the audio thread consumes at a block boundary
    and keeps its own local copy for the whole block. A sequence counter detects
    a torn read, in which case the previous graph is retained for one more block.
*/
class RoutingMailbox
{
public:
    void publish (const RoutingSnapshot& snapshot) noexcept
    {
        const int target = 1 - live.load (std::memory_order_acquire);
        sequence.fetch_add (1, std::memory_order_acq_rel);   // odd: writing
        buffers[target] = snapshot;
        live.store (target, std::memory_order_release);
        sequence.fetch_add (1, std::memory_order_acq_rel);   // even: stable
    }

    bool consume (RoutingSnapshot& destination) noexcept
    {
        const auto s1 = sequence.load (std::memory_order_acquire);
        if ((s1 & 1u) != 0u)
            return false;

        const RoutingSnapshot candidate = buffers[live.load (std::memory_order_acquire)];

        const auto s2 = sequence.load (std::memory_order_acquire);
        if (s1 != s2)
            return false;

        destination = candidate;
        return true;
    }

private:
    std::atomic<unsigned int> sequence { 0 };
    std::atomic<int> live { 0 };
    RoutingSnapshot buffers[2];
};

int moduleSlotFromId (const juce::String& id) noexcept;
juce::String moduleIdFromSlot (int slot);
juce::String moduleNameFromSlot (int slot);
juce::String pathToString (RoutePath path);
RoutePath pathFromString (const juce::String& text) noexcept;

/** Rebuilds a snapshot from the structural ROUTING ValueTree.
    `moduleLatencies` has maxRoutingModules entries, indexed by module slot.
    This runs on the message thread (or in prepareToPlay); never in the audio
    callback. */
RoutingSnapshot buildRoutingSnapshot (const juce::ValueTree& routingState,
                                      const int* moduleLatencies,
                                      double sampleRate,
                                      int maxBlockSize);

juce::ValueTree makeDefaultRoutingState();
}
