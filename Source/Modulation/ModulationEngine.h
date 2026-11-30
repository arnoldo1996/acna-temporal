#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include "ParameterRegistry.h"
#include "../Engine/ProcessContext.h"

namespace acna
{
enum class LfoShape : int
{
    sine = 0,
    triangle,
    square,
    sawUp,
    sawDown,
    sampleHold,
    smoothRandom,
    count
};

constexpr int numLfos = 4;
constexpr int numMsegs = 4;
constexpr int maxMsegPoints = 16;
constexpr int maxModRoutes = 64;

/** Stable source ids used by the matrix and by presets. */
enum ModSourceId : int
{
    sourceLfo1 = 0,
    sourceLfo2 = 1,
    sourceLfo3 = 2,
    sourceLfo4 = 3,
    sourceMseg1 = 4,
    sourceMseg2 = 5,
    sourceMseg3 = 6,
    sourceMseg4 = 7,
    sourceEnv = 8,
    sourceRandom = 9,
    numModSources = 10
};

struct LfoConfig
{
    int shape = (int) LfoShape::sine;
    float rateHz = 0.25f;
    bool sync = false;
    float divisionBeats = 4.0f;
    float phaseOffset = 0.0f;
    float depth = 1.0f;
    bool enabled = true;
};

struct MsegPoint
{
    float x = 0.0f;     // 0..1
    float y = -1.0f;    // -1..+1
    float curve = 0.0f; // -1..+1 segment bend
};

struct MsegConfig
{
    int numPoints = 0;
    MsegPoint points[maxMsegPoints];
    bool loop = true;
    bool sync = true;
    float lengthBeats = 4.0f;
    bool sustain = false;
    float depth = 1.0f;
    bool enabled = true;
};

struct ModRoute
{
    int source = 0;   // ModSourceId
    int dest = -1;    // ParameterRegistry index
    float depth = 0.0f;
    bool enabled = true;
};

struct MatrixSnapshot
{
    int numRoutes = 0;
    ModRoute routes[maxModRoutes];
};

struct SourceConfigSnapshot
{
    LfoConfig lfos[numLfos];
    MsegConfig msegs[numMsegs];
};

template <typename T>
class ModMailbox
{
public:
    void publish (const T& snapshot) noexcept
    {
        const int target = 1 - live.load (std::memory_order_acquire);
        sequence.fetch_add (1, std::memory_order_acq_rel);
        buffers[target] = snapshot;
        live.store (target, std::memory_order_release);
        sequence.fetch_add (1, std::memory_order_acq_rel);
    }

    bool consume (T& destination) noexcept
    {
        const auto s1 = sequence.load (std::memory_order_acquire);
        if ((s1 & 1u) != 0u)
            return false;

        const T candidate = buffers[live.load (std::memory_order_acquire)];

        const auto s2 = sequence.load (std::memory_order_acquire);
        if (s1 != s2)
            return false;

        destination = candidate;
        return true;
    }

private:
    std::atomic<unsigned int> sequence { 0 };
    std::atomic<int> live { 0 };
    T buffers[2];
};

/** Generates every modulation source and distributes it into the shared
    parameter registry. Sources are not hardwired to modules: the matrix resolves
    destinations through registry indices.

    All editing happens through lock-free snapshots; the audio thread only reads.
*/
class ModulationEngine
{
public:
    void prepare (double sampleRate);
    void reset();

    /** Measures the envelope follower from the signal that will be processed. */
    void processInput (const juce::AudioBuffer<float>& input, int numSamples, int channels) noexcept;

    /** Advances sources, applies the matrix, and accumulates into the registry.
        The caller must call ParameterRegistry::commitBlock afterwards. */
    void render (int numSamples, const HostContext& host, ParameterRegistry& params) noexcept;

    void publishMatrix (const MatrixSnapshot& matrix) noexcept { matrixBox.publish (matrix); }
    void publishConfig (const SourceConfigSnapshot& config) noexcept { configBox.publish (config); }

    float sourceValue (int sourceId) const noexcept;
    float getLfo (int index) const noexcept { return lfoValue[(size_t) juce::jlimit (0, numLfos - 1, index)]; }
    float getMseg (int index) const noexcept { return msegValue[(size_t) juce::jlimit (0, numMsegs - 1, index)]; }
    float getEnvelope() const noexcept { return envValue; }

    const MatrixSnapshot& currentMatrix() const noexcept { return activeMatrix; }
    const SourceConfigSnapshot& currentConfig() const noexcept { return activeConfig; }

private:
    float evaluateLfo (const LfoConfig& config, int index, int numSamples, const HostContext& host) noexcept;
    float evaluateMseg (const MsegConfig& config, int index, int numSamples, const HostContext& host) noexcept;

    double sr = 44100.0;

    std::array<double, numLfos> lfoPhase {};
    std::array<double, numLfos> lfoLastPhase {};
    std::array<float, numLfos> lfoValue {};
    std::array<float, numLfos> lfoHold {};
    std::array<float, numLfos> lfoHoldPrev {};
    std::array<bool, numLfos> lfoWrapped {};

    std::array<double, numMsegs> msegPhase {};
    std::array<float, numMsegs> msegValue {};

    std::array<float, numModSources> sourceValues {};

    float envValue = 0.0f;
    float envAttack = 0.0f;
    float envRelease = 0.0f;

    float randomValue = 0.0f;
    float randomTarget = 0.0f;
    double randomTimer = 0.0;

    ModMailbox<MatrixSnapshot> matrixBox;
    ModMailbox<SourceConfigSnapshot> configBox;
    MatrixSnapshot activeMatrix;
    SourceConfigSnapshot activeConfig;
    bool haveMatrix = false;
    bool haveConfig = false;

    juce::Random random;
};

int modSourceFromId (const juce::String& id) noexcept;
juce::String modSourceToString (int sourceId);
juce::String modSourceName (int sourceId);

SourceConfigSnapshot buildSourceConfigSnapshot (const juce::ValueTree& modulationState);
MatrixSnapshot buildMatrixSnapshot (const juce::ValueTree& modulationState,
                                    const ParameterRegistry& params);
juce::ValueTree makeDefaultModulationState();
}
