#pragma once
#include "../Engine/ModuleBase.h"
#include <array>

namespace acna
{
class SpectralDelayStarter final : public ModuleBase
{
public:
    SpectralDelayStarter() : ModuleBase (ModuleType::spectralDelay) {}
    void bind (ParameterRegistry&, int) override;
    void prepare (double, int, int) override;
    void reset() override;
    void process (juce::AudioBuffer<float>&, const ProcessContext&) override;
    int getLatencySamples() const noexcept override { return fixedLatency; }

private:
    struct Params
    {
        int fftIndex = 2, fftSize = 4096, hop = 1024, bands = 32, mode = 0, stereo = 0;
        float delayMs = 350.0f, feedback = 0.25f, spread = 1.3f;
        float diffusion = 0.42f, blur = 0.24f, shift = 0.0f, color = 0.68f, mix = 0.35f;
        bool freeze = false;
    };

    void processFrame (int time, const Params& params, int channels);
    void processSpectrum (int channel, const Params& params);
    void processPerBinTaps (int channel, const Params& params);
    void applyShift (const Params& params);
    void prepareWindows();

    static constexpr int maxFftSize = 4096;
    static constexpr int maxBands = 64;
    static constexpr int fixedLatency = 4096;
    static constexpr double maxDelaySeconds = 1.0;

    std::array<std::unique_ptr<juce::dsp::FFT>, 3> ffts;
    std::array<std::vector<float>, 3> windows;
    std::array<std::vector<float>, 2> history;
    std::array<std::vector<float>, 2> outRing;
    std::array<std::vector<float>, 2> fixedRing;
    std::array<std::vector<float>, 2> dryRing;
    std::array<juce::AudioBuffer<float>, 2> bandRe, bandIm;
    std::array<int, maxBands> bandWrite {};
    std::array<int, maxBands> bandDelaySamples {};

    std::vector<float> shiftBuffer;
    std::vector<float> phaseHistory;
    std::vector<float> tapRe, tapIm, tapOutput;
    std::array<float, 2 * maxFftSize> fftData {};

    int historyWrite = 0;
    int sampleCounter = 0;
    int hopCounter = 0;
    int maxDelaySamples = 1;
    int phaseWrite = 0;
    int phaseFrames = 0;
    int tapWrite = 0;
    int tapFrames = 0;
    static constexpr int maxBins = maxFftSize / 2 + 1;

    int iTime = -1, iFeedback = -1, iMix = -1, iSpread = -1;
    int iDiffusion = -1, iBlur = -1, iFreeze = -1, iShift = -1;
    int iFft = -1, iBands = -1, iMode = -1, iColor = -1, iStereo = -1;
};

class TimeStopModule final : public ModuleBase
{
public:
    TimeStopModule() : ModuleBase (ModuleType::timeStop) {}
    void bind (ParameterRegistry&, int) override;
    void prepare (double, int, int) override;
    void reset() override;
    void process (juce::AudioBuffer<float>&, const ProcessContext&) override;
private:
    juce::AudioBuffer<float> capture;
    int capturePos = 0;
    int frozenStart = 0;
    double playPos = 0.0;
    float holdGain = 1.0f;
    bool wasFrozen = false;
    int iFreeze = -1, iMix = -1, iMode = -1, iBuffer = -1, iGrain = -1, iDecay = -1;
};

class PitchShiftStarter final : public ModuleBase
{
public:
    PitchShiftStarter() : ModuleBase (ModuleType::pitchShifter) {}
    void bind (ParameterRegistry&, int) override;
    void prepare (double, int, int) override;
    void reset() override;
    void process (juce::AudioBuffer<float>&, const ProcessContext&) override;
    int getLatencySamples() const noexcept override { return fixedLatency; }

private:
    static constexpr int fftSize = 2048;
    static constexpr int analysisHop = 512;
    static constexpr int bins = fftSize / 2 + 1;
    static constexpr int fifoSize = 4 * fftSize;
    static constexpr int fixedLatency = 2 * fftSize;

    void processFrame (float ratio);

    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window;
    std::array<std::vector<float>, 2> analysis, overlap, weight, fifo, dry;
    std::array<std::array<float, bins>, 2> prevPhase {}, sumPhase {};
    std::array<float, 2 * fftSize> fftData {};

    int analysisWrite = 0;
    int hopCounter = 0;
    int fifoWrite = 0;
    int dryWrite = 0;
    double fifoRead = 0.0;

    std::array<float, 2> formantLP {};
    int iSemitones = -1, iCents = -1, iFormant = -1, iMix = -1, iMode = -1;
};

class FrequencyShiftStarter final : public ModuleBase
{
public:
    FrequencyShiftStarter() : ModuleBase (ModuleType::frequencyShifter) {}
    void bind (ParameterRegistry&, int) override;
    void prepare (double, int, int) override;
    void reset() override;
    void process (juce::AudioBuffer<float>&, const ProcessContext&) override;
    int getLatencySamples() const noexcept override { return hilbertTaps / 2; }

private:
    static constexpr int hilbertTaps = 127;
    std::array<float, hilbertTaps> hilbert {};
    std::array<std::array<float, hilbertTaps>, 2> history {};
    int writePos = 0;
    double phase = 0.0;
    std::array<float, 2> lastWet {};
    int iHz = -1, iFeedback = -1, iMix = -1, iMode = -1;
};

class BeatRepeaterModule final : public ModuleBase
{
public:
    BeatRepeaterModule() : ModuleBase (ModuleType::beatRepeater) {}
    void bind (ParameterRegistry&, int) override;
    void prepare (double, int, int) override;
    void reset() override;
    void process (juce::AudioBuffer<float>&, const ProcessContext&) override;
private:
    static constexpr double maxCaptureSeconds = 8.0;

    std::array<std::vector<float>, 2> capture;
    int writePos = 0;
    int sliceStart = 0;
    int sliceLength = 0;
    int playPos = 0;
    double slicePhase = 0.0;
    bool repeating = false;
    juce::Random random;
    float fastEnv = 0.0f, slowEnv = 0.0f;
    int pendingStart = 0, pendingRemaining = 0;
    int iDivision = -1, iMix = -1, iStutter = -1, iSwing = -1, iReverse = -1, iProbability = -1, iTransient = -1;
};
}
