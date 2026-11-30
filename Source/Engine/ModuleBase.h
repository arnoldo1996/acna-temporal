#pragma once
#include <JuceHeader.h>
#include "ProcessContext.h"

namespace acna
{
class ParameterRegistry;

enum class ModuleType : int
{
    spectralDelay = 0,
    timeStop,
    pitchShifter,
    frequencyShifter,
    beatRepeater,
    count
};

class ModuleBase
{
public:
    explicit ModuleBase (ModuleType t) : type (t) {}
    virtual ~ModuleBase() = default;

    /** Message thread: resolve and cache the registry indices this module uses. */
    virtual void bind (ParameterRegistry& registry, int slotIndex) { juce::ignoreUnused (registry, slotIndex); }

    virtual void prepare (double sampleRate, int maxBlockSize, int channels);
    virtual void reset();
    virtual void process (juce::AudioBuffer<float>& buffer, const ProcessContext& context) = 0;

    /** Latency introduced by this module, used for the graph's PDC. */
    virtual int getLatencySamples() const noexcept { return 0; }

    ModuleType getType() const noexcept { return type; }

protected:
    float p (const ProcessContext& context, int index, float fallback = 0.0f) const noexcept
    {
        return context.param (index, fallback);
    }

    ModuleType type;
    double sr = 44100.0;
    int maxBlock = 512;
    int numChannels = 2;
    juce::AudioBuffer<float> workBuffer;
};
}
