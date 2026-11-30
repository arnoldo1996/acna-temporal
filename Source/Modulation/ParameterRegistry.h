#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

namespace acna
{
/** Shared parameter registry.

    Every parameter owned by the plugin is registered here once, on the message
    thread. Modules resolve the indices they care about during bind(). On the
    audio thread nothing is allocated, no strings are compared and no locks are
    taken: modules simply read the smoothed, modulated value for an index.

    This is the mechanism that lets a future ACNA module participate in the same
    modulation ecosystem by registering its own parameters rather than by being
    wired to specific sources.
*/
class ParameterRegistry
{
public:
    static constexpr int maxDestinations = 256;

    ParameterRegistry() = default;

    /** Scans every parameter owned by the state object and registers it.
        Float parameters are modulatable; bool / choice / int parameters are
        exposed as pass-through values. Call once, before anything is bound. */
    void registerFrom (juce::AudioProcessorValueTreeState& state);

    /** Message thread: allocates the smoothing state. */
    void prepare (double sampleRate);

    int size() const noexcept { return numDest; }

    /** Message thread / bind time only: linear scan. Returns -1 if unknown. */
    int indexFor (const juce::String& id) const noexcept;

    const juce::String& idFor (int index) const noexcept;
    const juce::String& nameFor (int index) const noexcept;
    bool isModulatable (int index) const noexcept;
    float rangeMin (int index) const noexcept;
    float rangeMax (int index) const noexcept;

    // ---- audio thread ----

    /** Snaps the base values and clears the modulation accumulator. */
    void readBaseValues() noexcept;

    /** Adds a normalised modulation amount in [-1, +1] to a destination.
        The registry scales it by the destination's range. Non-modulatable
        destinations ignore the call. */
    void addModulation (int index, float normalisedAmount) noexcept;

    /** Commits the block: base + modulation, clamped and smoothed. */
    void commitBlock (int numSamples) noexcept;

    /** The value modules should use for this block. */
    float value (int index) const noexcept;
    float base (int index) const noexcept;

private:
    struct Entry
    {
        juce::String id;
        juce::String name;
        bool modulatable = false;
        std::atomic<float>* raw = nullptr;
        float lo = 0.0f, hi = 1.0f;
    };

    std::vector<Entry> entries;
    int numDest = 0;

    std::array<float, maxDestinations> baseValues {};
    std::array<float, maxDestinations> accum {};
    std::array<float, maxDestinations> currentValues {};
    std::array<juce::LinearSmoothedValue<float>, maxDestinations> smoothers;
    std::array<bool, maxDestinations> smoothed {};
};
}
