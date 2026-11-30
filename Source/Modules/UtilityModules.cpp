#include "UtilityModules.h"
#include "../Modulation/ParameterRegistry.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace acna
{
// ---------------------------------------------------------------------------
// Spectral Delay (true STFT engine)
//
// Analysis: Hann-windowed 75%-overlap STFT. The spectrum is grouped into bands;
// each band has a complex delay line with feedback. The delayed band magnitude
// is reapplied to the current per-bin phases, and a spectral shift, diffusion
// and blur are applied before overlap-add synthesis. A fixed 4096-sample
// latency keeps host delay compensation stable across FFT sizes.
// ---------------------------------------------------------------------------
void SpectralDelayStarter::bind (ParameterRegistry& registry, int)
{
    iTime = registry.indexFor ("spectral_time");
    iFeedback = registry.indexFor ("spectral_feedback");
    iMix = registry.indexFor ("spectral_mix");
    iSpread = registry.indexFor ("spectral_spread");
    iDiffusion = registry.indexFor ("spectral_diffusion");
    iBlur = registry.indexFor ("spectral_blur");
    iFreeze = registry.indexFor ("spectral_freeze");
    iShift = registry.indexFor ("spectral_shift");
    iFft = registry.indexFor ("spectral_fft");
    iBands = registry.indexFor ("spectral_bands");
    iMode = registry.indexFor ("spectral_mode");
    iColor = registry.indexFor ("spectral_color");
    iStereo = registry.indexFor ("spectral_stereo");
}

void SpectralDelayStarter::prepareWindows()
{
    const int sizes[3] { 1024, 2048, 4096 };
    for (int i = 0; i < 3; ++i)
    {
        windows[(size_t) i].resize ((size_t) sizes[i]);
        for (int n = 0; n < sizes[i]; ++n)
            windows[(size_t) i][(size_t) n] = 0.5f - 0.5f
                * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) (sizes[i] - 1));
    }
}

void SpectralDelayStarter::prepare (double sampleRate, int block, int channels)
{
    ModuleBase::prepare (sampleRate, block, channels);

    ffts[0] = std::make_unique<juce::dsp::FFT> (10); // 1024
    ffts[1] = std::make_unique<juce::dsp::FFT> (11); // 2048
    ffts[2] = std::make_unique<juce::dsp::FFT> (12); // 4096
    prepareWindows();

    maxDelaySamples = juce::jmax (2, (int) (sampleRate * maxDelaySeconds) + 1);

    for (int ch = 0; ch < 2; ++ch)
    {
        history[(size_t) ch].assign ((size_t) (2 * maxFftSize), 0.0f);
        outRing[(size_t) ch].assign ((size_t) (2 * maxFftSize), 0.0f);
        fixedRing[(size_t) ch].assign ((size_t) (fixedLatency + 1), 0.0f);
        dryRing[(size_t) ch].assign ((size_t) (fixedLatency + 1), 0.0f);

        bandRe[(size_t) ch].setSize (maxBands, maxDelaySamples, false, true, true);
        bandIm[(size_t) ch].setSize (maxBands, maxDelaySamples, false, true, true);
        bandRe[(size_t) ch].clear();
        bandIm[(size_t) ch].clear();
    }

    shiftBuffer.assign ((size_t) (2 * maxFftSize), 0.0f);
    phaseFrames = juce::jmax (2, (int) (sampleRate * maxDelaySeconds / 256.0) + 2);
    phaseHistory.assign ((size_t) phaseFrames * (size_t) maxBins * 2, 0.0f);
    phaseWrite = 0;

    tapFrames = phaseFrames;
    tapRe.assign ((size_t) tapFrames * (size_t) maxBins * 2, 0.0f);
    tapIm.assign ((size_t) tapFrames * (size_t) maxBins * 2, 0.0f);
    tapOutput.assign ((size_t) maxBins * 2, 0.0f);
    tapWrite = 0;
    fftData.fill (0.0f);
    bandWrite.fill (0);
    bandDelaySamples.fill (1);
    historyWrite = 0;
    sampleCounter = 0;
    hopCounter = 0;
}

void SpectralDelayStarter::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill (history[(size_t) ch].begin(), history[(size_t) ch].end(), 0.0f);
        std::fill (outRing[(size_t) ch].begin(), outRing[(size_t) ch].end(), 0.0f);
        std::fill (fixedRing[(size_t) ch].begin(), fixedRing[(size_t) ch].end(), 0.0f);
        std::fill (dryRing[(size_t) ch].begin(), dryRing[(size_t) ch].end(), 0.0f);
        bandRe[(size_t) ch].clear();
        bandIm[(size_t) ch].clear();
    }

    std::fill (shiftBuffer.begin(), shiftBuffer.end(), 0.0f);
    std::fill (phaseHistory.begin(), phaseHistory.end(), 0.0f);
    phaseWrite = 0;
    std::fill (tapRe.begin(), tapRe.end(), 0.0f);
    std::fill (tapIm.begin(), tapIm.end(), 0.0f);
    std::fill (tapOutput.begin(), tapOutput.end(), 0.0f);
    tapWrite = 0;
    fftData.fill (0.0f);
    bandWrite.fill (0);
    historyWrite = 0;
    sampleCounter = 0;
    hopCounter = 0;
}

void SpectralDelayStarter::processSpectrum (int channel, const Params& params)
{
    const int N = params.fftSize;
    const int bins = N / 2 + 1;
    const int bands = juce::jlimit (1, maxBands, params.bands);
    float previousRe = 0.0f, previousIm = 0.0f;
    float previousDelayedMag = 0.0f;

    if (params.mode == 2)
    {
        processPerBinTaps (channel, params);
        return;
    }

    // Capture this frame's per-bin phases. The output reads the phase from the
    // frame that corresponds to the band delay, giving per-bin phase handling
    // without per-bin audio delay lines.
    if (! phaseHistory.empty())
    {
        for (int k = 0; k < bins; ++k)
        {
            const float re = fftData[(size_t) (2 * k)];
            const float im = fftData[(size_t) (2 * k + 1)];
            phaseHistory[(((size_t) channel * (size_t) phaseFrames + (size_t) phaseWrite)
                          * (size_t) maxBins) + (size_t) k] = std::atan2 (im, re);
        }
    }

    for (int b = 0; b < bands; ++b)
    {
        const int first = (int) ((int64_t) b * bins / bands);
        const int last = (int) ((int64_t) (b + 1) * bins / bands);
        if (last <= first)
            continue;

        float sumRe = 0.0f, sumIm = 0.0f;
        for (int k = first; k < last; ++k)
        {
            sumRe += fftData[(size_t) (2 * k)];
            sumIm += fftData[(size_t) (2 * k + 1)];
        }

        const float inv = 1.0f / (float) (last - first);
        float averageRe = sumRe * inv;
        float averageIm = sumIm * inv;

        if (params.diffusion > 0.001f && b > 0)
        {
            const float d = params.diffusion * 0.35f;
            averageRe = averageRe * (1.0f - d) + previousRe * d;
            averageIm = averageIm * (1.0f - d) + previousIm * d;
        }
        previousRe = averageRe;
        previousIm = averageIm;

        const int write = bandWrite[(size_t) b];
        const int delay = juce::jlimit (1, maxDelaySamples - 1, bandDelaySamples[(size_t) b]);
        const int read = (write - delay + maxDelaySamples) % maxDelaySamples;

        const int delayFrames = juce::jlimit (0, juce::jmax (0, phaseFrames - 1),
                                              juce::roundToInt ((float) delay / (float) params.hop));
        const int phaseFrame = (phaseWrite - delayFrames + phaseFrames) % phaseFrames;

        const float delayedRe = bandRe[(size_t) channel].getSample (b, read);
        const float delayedIm = bandIm[(size_t) channel].getSample (b, read);

        if (! params.freeze)
        {
            bandRe[(size_t) channel].setSample (b, write,
                averageRe + delayedRe * params.feedback);
            bandIm[(size_t) channel].setSample (b, write,
                averageIm + delayedIm * params.feedback);
        }

        float delayedMagnitude = std::sqrt (delayedRe * delayedRe + delayedIm * delayedIm);
        if (params.blur > 0.001f && b > 0)
            delayedMagnitude = delayedMagnitude * (1.0f - params.blur * 0.45f)
                             + previousDelayedMag * (params.blur * 0.45f);
        previousDelayedMag = delayedMagnitude;

        const float averageMagnitude = std::sqrt (averageRe * averageRe + averageIm * averageIm) + 1.0e-6f;

        for (int k = first; k < last; ++k)
        {
            const float re = fftData[(size_t) (2 * k)];
            const float im = fftData[(size_t) (2 * k + 1)];
            const float binMagnitude = std::sqrt (re * re + im * im);
            const float relative = juce::jlimit (0.0f, 4.0f, binMagnitude / averageMagnitude);

            const float normalisedFrequency = bins > 1 ? (float) k / (float) (bins - 1) : 1.0f;
            const float tilt = std::pow (juce::jmax (0.0001f, normalisedFrequency),
                                         (params.color - 0.5f) * 1.5f);

            const float outMagnitude = delayedMagnitude * relative * juce::jlimit (0.1f, 4.0f, tilt);
            const float delayedPhase = phaseHistory.empty()
                ? std::atan2 (im, re)
                : phaseHistory[(((size_t) channel * (size_t) phaseFrames + (size_t) phaseFrame)
                                * (size_t) maxBins) + (size_t) k];

            fftData[(size_t) (2 * k)] = outMagnitude * std::cos (delayedPhase);
            fftData[(size_t) (2 * k + 1)] = outMagnitude * std::sin (delayedPhase);

            if (k == 0 || k == N / 2)
                fftData[(size_t) (2 * k + 1)] = 0.0f;
        }
    }

    applyShift (params);
}

void SpectralDelayStarter::applyShift (const Params& params)
{
    if (std::abs (params.shift) <= 0.01f)
        return;

    const int N = params.fftSize;
    const int bins = N / 2 + 1;
    const float ratio = std::pow (2.0f, params.shift / 12.0f);
    std::copy (fftData.begin(), fftData.end(), shiftBuffer.begin());

    for (int k = 0; k < bins; ++k)
    {
        const float source = (float) k / ratio;
        if (source >= (float) (bins - 1))
        {
            fftData[(size_t) (2 * k)] = 0.0f;
            fftData[(size_t) (2 * k + 1)] = 0.0f;
        }
        else
        {
            const int a = (int) source;
            const float frac = source - (float) a;
            const int z = juce::jmin (bins - 1, a + 1);
            fftData[(size_t) (2 * k)] = shiftBuffer[(size_t) (2 * a)]
                + (shiftBuffer[(size_t) (2 * z)] - shiftBuffer[(size_t) (2 * a)]) * frac;
            fftData[(size_t) (2 * k + 1)] = shiftBuffer[(size_t) (2 * a + 1)]
                + (shiftBuffer[(size_t) (2 * z + 1)] - shiftBuffer[(size_t) (2 * a + 1)]) * frac;
        }
    }
}

void SpectralDelayStarter::processPerBinTaps (int channel, const Params& params)
{
    const int N = params.fftSize;
    const int bins = N / 2 + 1;
    const int bands = juce::jlimit (1, maxBands, params.bands);

    if (tapFrames <= 1 || tapRe.empty())
        return;

    for (int k = 0; k < bins; ++k)
    {
        const int band = juce::jlimit (0, bands - 1, (int) ((int64_t) k * bands / bins));
        const int delayFrames = juce::jlimit (1, tapFrames - 1,
            juce::roundToInt ((float) bandDelaySamples[(size_t) band] / (float) params.hop));
        const int readFrame = (tapWrite - delayFrames + tapFrames) % tapFrames;
        const auto readIndex = ((size_t) channel * (size_t) tapFrames + (size_t) readFrame)
                                * (size_t) maxBins + (size_t) k;
        const float delayedRe = tapRe[readIndex];
        const float delayedIm = tapIm[readIndex];

        const float currentRe = fftData[(size_t) (2 * k)];
        const float currentIm = fftData[(size_t) (2 * k + 1)];

        if (! params.freeze)
        {
            const auto writeIndex = ((size_t) channel * (size_t) tapFrames + (size_t) tapWrite)
                                     * (size_t) maxBins + (size_t) k;
            tapRe[writeIndex] = currentRe + delayedRe * params.feedback;
            tapIm[writeIndex] = currentIm + delayedIm * params.feedback;
        }

        tapOutput[(size_t) (2 * k)] = delayedRe;
        tapOutput[(size_t) (2 * k + 1)] = delayedIm;
    }

    const float smoothing = juce::jlimit (0.0f, 1.0f, params.blur + params.diffusion * 0.5f);

    for (int k = 0; k < bins; ++k)
    {
        const int left = juce::jmax (0, k - 1);
        const int right = juce::jmin (bins - 1, k + 1);

        const float re = tapOutput[(size_t) (2 * k)];
        const float im = tapOutput[(size_t) (2 * k + 1)];
        const float leftRe = tapOutput[(size_t) (2 * left)];
        const float leftIm = tapOutput[(size_t) (2 * left + 1)];
        const float rightRe = tapOutput[(size_t) (2 * right)];
        const float rightIm = tapOutput[(size_t) (2 * right + 1)];

        const float outRe = re * (1.0f - smoothing) + (leftRe + rightRe) * 0.5f * smoothing;
        const float outIm = im * (1.0f - smoothing) + (leftIm + rightIm) * 0.5f * smoothing;

        const float magnitude = std::sqrt (outRe * outRe + outIm * outIm);
        const float phase = std::atan2 (outIm, outRe);
        const float normalisedFrequency = bins > 1 ? (float) k / (float) (bins - 1) : 1.0f;
        const float tilt = std::pow (juce::jmax (0.0001f, normalisedFrequency),
                                     (params.color - 0.5f) * 1.5f);
        const float outMagnitude = magnitude * juce::jlimit (0.1f, 4.0f, tilt);

        fftData[(size_t) (2 * k)] = outMagnitude * std::cos (phase);
        fftData[(size_t) (2 * k + 1)] = outMagnitude * std::sin (phase);

        if (k == 0 || k == N / 2)
            fftData[(size_t) (2 * k + 1)] = 0.0f;
    }

    applyShift (params);
}

void SpectralDelayStarter::processFrame (int time, const Params& params, int channels)
{
    const int N = params.fftSize;
    const int bins = N / 2 + 1;
    const auto& window = windows[(size_t) params.fftIndex];
    const int historySize = (int) history[0].size();
    const int outSize = (int) outRing[0].size();
    const float synthesisScale = 1.0f / 1.5f;

    for (int ch = 0; ch < channels; ++ch)
    {
        for (int i = 0; i < N; ++i)
        {
            const int index = (historyWrite - N + i + historySize) % historySize;
            fftData[(size_t) i] = history[(size_t) ch][(size_t) index] * window[(size_t) i];
        }
        for (int i = N; i < 2 * N; ++i)
            fftData[(size_t) i] = 0.0f;

        ffts[(size_t) params.fftIndex]->performRealOnlyForwardTransform (fftData.data(), true);

        processSpectrum (ch, params);

        // Rebuild the conjugate negative frequencies for the inverse transform.
        for (int k = 1; k < bins - 1; ++k)
        {
            fftData[(size_t) (2 * (N - k))] = fftData[(size_t) (2 * k)];
            fftData[(size_t) (2 * (N - k) + 1)] = -fftData[(size_t) (2 * k + 1)];
        }

        ffts[(size_t) params.fftIndex]->performRealOnlyInverseTransform (fftData.data());

        for (int i = 0; i < N; ++i)
        {
            const int index = (time + 1 + i) % outSize;
            outRing[(size_t) ch][(size_t) index] += fftData[(size_t) i] * window[(size_t) i] * synthesisScale;
        }
    }

    for (int b = 0; b < params.bands; ++b)
        bandWrite[(size_t) b] = (bandWrite[(size_t) b] + 1) % maxDelaySamples;

    if (params.mode == 2)
        tapWrite = (tapWrite + 1) % tapFrames;
    else if (phaseFrames > 0)
        phaseWrite = (phaseWrite + 1) % phaseFrames;
}

void SpectralDelayStarter::process (juce::AudioBuffer<float>& b, const ProcessContext& ctx)
{
    const int n = b.getNumSamples();
    const int channels = juce::jmin (b.getNumChannels(), 2);
    if (n <= 0 || channels <= 0)
        return;

    Params params;
    params.fftIndex = juce::jlimit (0, 2, (int) p (ctx, iFft, 2.0f));
    params.fftSize = 1024 << params.fftIndex;
    params.hop = params.fftSize / 4;
    params.bands = juce::jlimit (4, maxBands, (int) p (ctx, iBands, 32.0f));
    params.mode = (int) p (ctx, iMode, 0.0f);
    params.stereo = (int) p (ctx, iStereo, 0.0f);
    if (params.mode == 1) params.bands = juce::jmax (4, params.bands / 2);

    params.delayMs = p (ctx, iTime, 350.0f);
    params.feedback = juce::jlimit (0.0f, 0.95f, p (ctx, iFeedback, 0.25f));
    params.spread = juce::jlimit (0.0f, 2.0f, p (ctx, iSpread, 1.3f));
    params.diffusion = juce::jlimit (0.0f, 1.0f, p (ctx, iDiffusion, 0.42f));
    params.blur = juce::jlimit (0.0f, 1.0f, p (ctx, iBlur, 0.24f));
    params.shift = juce::jlimit (-24.0f, 24.0f, p (ctx, iShift, 0.0f));
    params.color = juce::jlimit (0.0f, 1.0f, p (ctx, iColor, 0.68f));
    params.mix = juce::jlimit (0.0f, 1.0f, p (ctx, iMix, 0.35f));
    params.freeze = p (ctx, iFreeze, 0.0f) > 0.5f;

    const float baseDelay = juce::jlimit (1.0f, (float) (maxDelaySamples - 1),
                                          params.delayMs * 0.001f * (float) sr);

    for (int band = 0; band < params.bands; ++band)
    {
        const float position = params.bands > 1 ? (float) band / (float) (params.bands - 1) - 0.5f : 0.0f;
        const float scale = 1.0f + (params.spread - 1.0f) * position;
        bandDelaySamples[(size_t) band] = juce::jlimit (1, maxDelaySamples - 1,
                                                        (int) (baseDelay * scale));
    }

    const int historySize = (int) history[0].size();
    const int outSize = (int) outRing[0].size();
    const int drySize = (int) dryRing[0].size();
    const int fixedSize = (int) fixedRing[0].size();
    const int extraDelay = fixedLatency - params.fftSize;

    for (int i = 0; i < n; ++i)
    {
        const int time = sampleCounter;

        for (int ch = 0; ch < channels; ++ch)
        {
            history[(size_t) ch][(size_t) historyWrite] = b.getReadPointer (ch)[i];
            dryRing[(size_t) ch][(size_t) (time % drySize)] = b.getReadPointer (ch)[i];
        }

        historyWrite = (historyWrite + 1) % historySize;
        hopCounter++;
        if (hopCounter >= params.hop)
        {
            hopCounter = 0;
            processFrame (time, params, channels);
        }

        float output[2] { 0.0f, 0.0f };
        for (int ch = 0; ch < channels; ++ch)
        {
            const int dryIndex = (time - fixedLatency + drySize) % drySize;
            const float dry = dryRing[(size_t) ch][(size_t) dryIndex];

            const int outIndex = time % outSize;
            const float stft = outRing[(size_t) ch][(size_t) outIndex];
            outRing[(size_t) ch][(size_t) outIndex] = 0.0f;

            fixedRing[(size_t) ch][(size_t) (time % fixedSize)] = stft;
            const int wetIndex = (time - extraDelay + fixedSize) % fixedSize;
            const float wet = fixedRing[(size_t) ch][(size_t) wetIndex];
            fixedRing[(size_t) ch][(size_t) wetIndex] = 0.0f;

            output[ch] = dry * (1.0f - params.mix) + wet * params.mix;
        }

        if (channels == 2)
        {
            if (params.stereo == 1)
            {
                const float mid = (output[0] + output[1]) * 0.5f;
                output[0] = output[1] = mid;
            }
            else if (params.stereo == 2)
            {
                const float side = (output[0] - output[1]) * 0.5f;
                output[0] = side;
                output[1] = -side;
            }
        }

        for (int ch = 0; ch < channels; ++ch)
            b.getWritePointer (ch)[i] = output[ch];

        sampleCounter++;
    }
}

// ---------------------------------------------------------------------------
// Time Stop
// ---------------------------------------------------------------------------
void TimeStopModule::bind (ParameterRegistry& registry, int)
{
    iFreeze = registry.indexFor ("freeze");
    iMix = registry.indexFor ("freeze_mix");
    iMode = registry.indexFor ("timestop_mode");
    iBuffer = registry.indexFor ("timestop_buffer");
    iGrain = registry.indexFor ("timestop_grain");
    iDecay = registry.indexFor ("timestop_decay");
}

void TimeStopModule::prepare (double sampleRate, int block, int channels)
{
    ModuleBase::prepare (sampleRate, block, channels);
    capture.setSize (channels, juce::jmax (block, (int) (sampleRate * 1.05)), false, true, true);
    capture.clear();
    capturePos = 0;
    frozenStart = 0;
    playPos = 0.0;
    holdGain = 1.0f;
    wasFrozen = false;
}

void TimeStopModule::reset()
{
    capture.clear();
    capturePos = 0;
    frozenStart = 0;
    playPos = 0.0;
    holdGain = 1.0f;
    wasFrozen = false;
}

void TimeStopModule::process (juce::AudioBuffer<float>& b, const ProcessContext& ctx)
{
    const bool frozen = p (ctx, iFreeze, 0.0f) > 0.5f;
    const float mix = juce::jlimit (0.0f, 1.0f, p (ctx, iMix, 0.5f));
    const int mode = (int) p (ctx, iMode, 0.0f);
    const float bufferSeconds = juce::jlimit (0.05f, 1.0f, p (ctx, iBuffer, 0.5f));
    const float grainSeconds = juce::jlimit (0.01f, 0.5f, p (ctx, iGrain, 80.0f) * 0.001f);
    const float decay = juce::jlimit (0.0f, 1.0f, p (ctx, iDecay, 0.0f));

    const int capLen = juce::jlimit (1, capture.getNumSamples(), (int) (sr * bufferSeconds));
    const int n = b.getNumSamples();
    const int channels = juce::jmin (b.getNumChannels(), capture.getNumChannels());
    if (n <= 0 || channels <= 0)
        return;

    if (! frozen)
    {
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < channels; ++c)
                capture.getWritePointer (c)[(capturePos + i) % capLen] = b.getReadPointer (c)[i];

        capturePos = (capturePos + n) % capLen;
        playPos = 0.0;
        holdGain = 1.0f;
        wasFrozen = false;
        return;
    }

    if (! wasFrozen)
    {
        wasFrozen = true;
        frozenStart = capturePos;
        playPos = 0.0;
        holdGain = 1.0f;
    }

    int loopLength = capLen;
    if (mode == 2)
        loopLength = juce::jlimit (1, capLen, (int) (grainSeconds * (float) sr));

    const float decayCoefficient = 1.0f - decay * 0.5f / (float) sr;

    for (int i = 0; i < n; ++i)
    {
        const int offset = (int) playPos % loopLength;
        int index = mode == 3 ? (frozenStart - offset) : (frozenStart + offset);
        index = ((index % capLen) + capLen) % capLen;

        for (int c = 0; c < channels; ++c)
        {
            const float held = capture.getReadPointer (c)[index] * holdGain;
            b.getWritePointer (c)[i] = b.getReadPointer (c)[i] * (1.0f - mix) + held * mix;
        }

        playPos += 1.0;
        if (playPos >= loopLength)
            playPos -= loopLength;
        holdGain = juce::jlimit (0.0f, 1.0f, holdGain * decayCoefficient);
    }
}

// ---------------------------------------------------------------------------
// Pitch Shifter (phase vocoder)
//
// Hann-windowed 75 % overlap STFT. Bin phases are advanced by each bin's true
// frequency and the output is time-stretched by the pitch ratio; a fractional
// resampler restores the original duration. The dry path is delayed by the
// fixed engine latency so dry/wet stays aligned.
// ---------------------------------------------------------------------------
void PitchShiftStarter::bind (ParameterRegistry& registry, int)
{
    iSemitones = registry.indexFor ("pitch_semitones");
    iCents = registry.indexFor ("pitch_cents");
    iFormant = registry.indexFor ("pitch_formant");
    iMix = registry.indexFor ("pitch_mix");
    iMode = registry.indexFor ("pitch_mode");
}

void PitchShiftStarter::prepare (double sampleRate, int block, int channels)
{
    ModuleBase::prepare (sampleRate, block, channels);

    fft = std::make_unique<juce::dsp::FFT> (11); // 2048
    window.resize (fftSize);
    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f
            * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));

    for (int c = 0; c < 2; ++c)
    {
        analysis[(size_t) c].assign ((size_t) (2 * fftSize), 0.0f);
        overlap[(size_t) c].assign ((size_t) fftSize, 0.0f);
        weight[(size_t) c].assign ((size_t) fftSize, 0.0f);
        fifo[(size_t) c].assign ((size_t) fifoSize, 0.0f);
        dry[(size_t) c].assign ((size_t) (fixedLatency + 1), 0.0f);
        prevPhase[(size_t) c].fill (0.0f);
        sumPhase[(size_t) c].fill (0.0f);
    }

    fftData.fill (0.0f);
    formantLP.fill (0.0f);
    analysisWrite = 0;
    hopCounter = 0;
    fifoWrite = fftSize;
    fifoRead = 0.0;
    dryWrite = 0;
}

void PitchShiftStarter::reset()
{
    for (int c = 0; c < 2; ++c)
    {
        std::fill (analysis[(size_t) c].begin(), analysis[(size_t) c].end(), 0.0f);
        std::fill (overlap[(size_t) c].begin(), overlap[(size_t) c].end(), 0.0f);
        std::fill (weight[(size_t) c].begin(), weight[(size_t) c].end(), 0.0f);
        std::fill (fifo[(size_t) c].begin(), fifo[(size_t) c].end(), 0.0f);
        std::fill (dry[(size_t) c].begin(), dry[(size_t) c].end(), 0.0f);
        prevPhase[(size_t) c].fill (0.0f);
        sumPhase[(size_t) c].fill (0.0f);
    }

    fftData.fill (0.0f);
    formantLP.fill (0.0f);
    analysisWrite = 0;
    hopCounter = 0;
    fifoWrite = fftSize;
    fifoRead = 0.0;
    dryWrite = 0;
}

void PitchShiftStarter::processFrame (float ratio)
{
    if (fft == nullptr)
        return;

    const int synthesisHop = juce::jlimit (1, fftSize - 1,
                                           juce::roundToInt ((float) analysisHop * ratio));
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    for (int c = 0; c < 2; ++c)
    {
        for (int i = 0; i < fftSize; ++i)
        {
            const int index = (analysisWrite - fftSize + i + 2 * fftSize) % (2 * fftSize);
            fftData[(size_t) i] = analysis[(size_t) c][(size_t) index] * window[(size_t) i];
        }
        for (int i = fftSize; i < 2 * fftSize; ++i)
            fftData[(size_t) i] = 0.0f;

        fft->performRealOnlyForwardTransform (fftData.data(), true);

        for (int k = 0; k < bins; ++k)
        {
            const float re = fftData[(size_t) (2 * k)];
            const float im = fftData[(size_t) (2 * k + 1)];
            const float magnitude = std::sqrt (re * re + im * im);
            const float phase = std::atan2 (im, re);

            const double expected = twoPi * (double) k * (double) analysisHop / (double) fftSize;
            double delta = (double) phase - (double) prevPhase[(size_t) c][(size_t) k] - expected;
            delta = std::remainder (delta, twoPi);
            const double trueFrequency = (expected + delta) / (double) analysisHop;

            double advanced = (double) sumPhase[(size_t) c][(size_t) k]
                            + trueFrequency * (double) synthesisHop;
            advanced = std::remainder (advanced, twoPi);
            sumPhase[(size_t) c][(size_t) k] = (float) advanced;
            prevPhase[(size_t) c][(size_t) k] = phase;

            fftData[(size_t) (2 * k)] = magnitude * (float) std::cos (advanced);
            fftData[(size_t) (2 * k + 1)] = magnitude * (float) std::sin (advanced);

            if (k == 0 || k == bins - 1)
                fftData[(size_t) (2 * k + 1)] = 0.0f;
        }

        for (int k = 1; k < bins - 1; ++k)
        {
            fftData[(size_t) (2 * (fftSize - k))] = fftData[(size_t) (2 * k)];
            fftData[(size_t) (2 * (fftSize - k) + 1)] = -fftData[(size_t) (2 * k + 1)];
        }

        fft->performRealOnlyInverseTransform (fftData.data());

        for (int i = 0; i < fftSize; ++i)
        {
            overlap[(size_t) c][(size_t) i] += fftData[(size_t) i] * window[(size_t) i];
            weight[(size_t) c][(size_t) i] += window[(size_t) i] * window[(size_t) i];
        }

        for (int i = 0; i < synthesisHop; ++i)
        {
            const float w = juce::jmax (1.0e-6f, weight[(size_t) c][(size_t) i]);
            fifo[(size_t) c][(size_t) ((fifoWrite + i) % fifoSize)] =
                overlap[(size_t) c][(size_t) i] / w;
        }

        for (int i = 0; i < fftSize - synthesisHop; ++i)
        {
            overlap[(size_t) c][(size_t) i] = overlap[(size_t) c][(size_t) (i + synthesisHop)];
            weight[(size_t) c][(size_t) i] = weight[(size_t) c][(size_t) (i + synthesisHop)];
        }
        for (int i = fftSize - synthesisHop; i < fftSize; ++i)
        {
            overlap[(size_t) c][(size_t) i] = 0.0f;
            weight[(size_t) c][(size_t) i] = 0.0f;
        }
    }

    fifoWrite = (fifoWrite + synthesisHop) % fifoSize;
}

void PitchShiftStarter::process (juce::AudioBuffer<float>& b, const ProcessContext& ctx)
{
    const float semitones = p (ctx, iSemitones, 0.0f) + p (ctx, iCents, 0.0f) * 0.01f;
    const float formant = juce::jlimit (-12.0f, 12.0f, p (ctx, iFormant, 0.0f)) / 12.0f;
    const float mix = juce::jlimit (0.0f, 1.0f, p (ctx, iMix, 0.5f));
    const int mode = (int) p (ctx, iMode, 0.0f);

    const double ratio = juce::jlimit (0.5, 2.0, std::pow (2.0, (double) semitones / 12.0));
    const int channels = juce::jmin (b.getNumChannels(), 2);
    const int drySize = fixedLatency + 1;
    const float formantCoefficient = 0.18f;

    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        for (int c = 0; c < channels; ++c)
        {
            analysis[(size_t) c][(size_t) analysisWrite] = b.getReadPointer (c)[i];
            dry[(size_t) c][(size_t) dryWrite] = b.getReadPointer (c)[i];
        }

        analysisWrite = (analysisWrite + 1) % (2 * fftSize);
        hopCounter++;

        if (hopCounter >= analysisHop)
        {
            hopCounter = 0;
            processFrame ((float) ratio);
        }

        int i0 = (int) std::floor (fifoRead);
        i0 = ((i0 % fifoSize) + fifoSize) % fifoSize;
        const int i1 = (i0 + 1) % fifoSize;
        const float frac = (float) (fifoRead - std::floor (fifoRead));
        const int distance = (fifoWrite - (int) fifoRead + fifoSize) % fifoSize;

        for (int c = 0; c < channels; ++c)
        {
            float wet = 0.0f;
            if (distance > fftSize / 2)
            {
                const auto& data = fifo[(size_t) c];
                wet = data[(size_t) i0] + (data[(size_t) i1] - data[(size_t) i0]) * frac;
            }

            float& lp = formantLP[(size_t) juce::jmin (c, 1)];
            lp += formantCoefficient * (wet - lp);
            wet += (wet - lp) * formant * (mode == 1 ? 0.35f : 0.75f);

            const int dryRead = (dryWrite - fixedLatency + drySize) % drySize;
            const float drySample = dry[(size_t) c][(size_t) dryRead];

            b.getWritePointer (c)[i] = drySample * (1.0f - mix) + wet * mix;
        }

        fifoRead += ratio;
        if (fifoRead >= (double) fifoSize)
            fifoRead -= (double) fifoSize;

        dryWrite = (dryWrite + 1) % drySize;
    }
}

// ---------------------------------------------------------------------------
// Frequency Shifter (true single-sideband Hilbert/IQ translation)
// ---------------------------------------------------------------------------
void FrequencyShiftStarter::bind (ParameterRegistry& registry, int)
{
    iHz = registry.indexFor ("frequency_hz");
    iFeedback = registry.indexFor ("frequency_feedback");
    iMix = registry.indexFor ("frequency_mix");
    iMode = registry.indexFor ("frequency_mode");
}

void FrequencyShiftStarter::prepare (double sampleRate, int block, int channels)
{
    ModuleBase::prepare (sampleRate, block, channels);

    const int centre = hilbertTaps / 2;
    for (int n = 0; n < hilbertTaps; ++n)
    {
        const int m = n - centre;
        float h = (m % 2 != 0) ? 2.0f / (juce::MathConstants<float>::pi * (float) m) : 0.0f;
        const float window = 0.42f
            - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) (hilbertTaps - 1))
            + 0.08f * std::cos (2.0f * juce::MathConstants<float>::twoPi * (float) n / (float) (hilbertTaps - 1));
        hilbert[(size_t) n] = h * window;
    }

    reset();
}

void FrequencyShiftStarter::reset()
{
    for (auto& h : history) h.fill (0.0f);
    lastWet.fill (0.0f);
    writePos = 0;
    phase = 0.0;
}

void FrequencyShiftStarter::process (juce::AudioBuffer<float>& b, const ProcessContext& ctx)
{
    const float hz = p (ctx, iHz, 80.0f);
    const float feedback = juce::jlimit (0.0f, 0.9f, p (ctx, iFeedback, 0.0f));
    const float mix = juce::jlimit (0.0f, 1.0f, p (ctx, iMix, 0.5f));
    const int mode = (int) p (ctx, iMode, 0.0f);
    const double increment = juce::MathConstants<double>::twoPi * (double) hz / sr;
    const int centre = hilbertTaps / 2;

    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float cosPhase = (float) std::cos (phase);
        const float sinPhase = (float) std::sin (phase);

        for (int c = 0; c < b.getNumChannels(); ++c)
        {
            auto* x = b.getWritePointer (c);
            auto& line = history[(size_t) juce::jmin (c, 1)];

            line[(size_t) writePos] = x[i] + lastWet[(size_t) juce::jmin (c, 1)] * feedback;

            float quadrature = 0.0f;
            for (int n = 0; n < hilbertTaps; ++n)
            {
                const int index = (writePos - n + hilbertTaps) % hilbertTaps;
                quadrature += hilbert[(size_t) n] * line[(size_t) index];
            }

            const int inPhaseIndex = (writePos - centre + hilbertTaps) % hilbertTaps;
            const float inPhase = line[(size_t) inPhaseIndex];

            const float wet = mode == 1
                ? inPhase * cosPhase - quadrature * sinPhase
                : inPhase * cosPhase;

            lastWet[(size_t) juce::jmin (c, 1)] = wet;
            x[i] = inPhase * (1.0f - mix) + wet * mix;
        }

        writePos = (writePos + 1) % hilbertTaps;
        phase += increment;
        if (phase >= juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
        if (phase <= -juce::MathConstants<double>::twoPi) phase += juce::MathConstants<double>::twoPi;
    }
}

// ---------------------------------------------------------------------------
// Beat Repeater (transport-synchronised slice capture and loop)
// ---------------------------------------------------------------------------
void BeatRepeaterModule::bind (ParameterRegistry& registry, int)
{
    iDivision = registry.indexFor ("repeat_division");
    iMix = registry.indexFor ("repeat_mix");
    iStutter = registry.indexFor ("repeat_stutter");
    iSwing = registry.indexFor ("repeat_swing");
    iReverse = registry.indexFor ("repeat_reverse");
    iProbability = registry.indexFor ("repeat_probability");
    iTransient = registry.indexFor ("repeat_transient");
}

void BeatRepeaterModule::prepare (double sampleRate, int block, int channels)
{
    ModuleBase::prepare (sampleRate, block, channels);
    const int length = juce::jmax (block, (int) (sampleRate * maxCaptureSeconds));
    for (auto& buf : capture)
        buf.assign ((size_t) length, 0.0f);

    reset();
}

void BeatRepeaterModule::reset()
{
    for (auto& buf : capture) std::fill (buf.begin(), buf.end(), 0.0f);
    writePos = 0;
    sliceStart = 0;
    sliceLength = 0;
    playPos = 0;
    slicePhase = 0.0;
    repeating = false;
    fastEnv = 0.0f;
    slowEnv = 0.0f;
    pendingStart = 0;
    pendingRemaining = 0;
    random.setSeed (0x5EED);
}

void BeatRepeaterModule::process (juce::AudioBuffer<float>& b, const ProcessContext& ctx)
{
    const float mix = juce::jlimit (0.0f, 1.0f, p (ctx, iMix, 0.0f));
    const float division = juce::jmax (1.0f, p (ctx, iDivision, 4.0f));
    const int stutter = juce::jlimit (0, 4, (int) p (ctx, iStutter, 3.0f));
    const float swing = juce::jlimit (0.0f, 0.75f, p (ctx, iSwing, 0.0f));
    const float probability = juce::jlimit (0.0f, 1.0f, p (ctx, iProbability, 1.0f));
    const bool reverse = p (ctx, iReverse, 0.0f) > 0.5f;
    const bool transientMode = p (ctx, iTransient, 0.0f) > 0.5f;

    const int channels = juce::jmin (b.getNumChannels(), 2);
    const int ringSize = capture[0].empty() ? 0 : (int) capture[0].size();
    if (channels <= 0 || ringSize <= 1 || ! ctx.host.transportPlaying || ctx.host.bpm <= 0.0)
    {
        repeating = false;
        return;
    }

    const double multiplier = std::pow (0.5, (double) stutter);
    const double beatSeconds = 60.0 / ctx.host.bpm;
    const double sliceSeconds = juce::jmax (0.001, beatSeconds * 4.0 / (double) division * multiplier);
    const int sliceSamples = juce::jlimit (1, ringSize - 1, (int) (sr * sliceSeconds));
    const double increment = 1.0 / (sr * sliceSeconds);
    const float fastCoefficient = 1.0f - std::exp (-1.0f / (0.002f * (float) sr));
    const float slowCoefficient = 1.0f - std::exp (-1.0f / (0.080f * (float) sr));

    if (ctx.host.transportValid)
    {
        const double sliceBeats = 4.0 / (double) division * multiplier;
        slicePhase = std::fmod (ctx.host.ppqPosition / juce::jmax (0.0001, sliceBeats), 1.0);
        if (slicePhase < 0.0)
            slicePhase += 1.0;
    }

    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        for (int c = 0; c < channels; ++c)
            capture[(size_t) c][(size_t) writePos] = b.getReadPointer (c)[i];

        if (transientMode)
        {
            float frame = 0.0f;
            for (int c = 0; c < channels; ++c)
                frame = juce::jmax (frame, std::abs (b.getReadPointer (c)[i]));

            fastEnv += fastCoefficient * (frame - fastEnv);
            slowEnv += slowCoefficient * (frame - slowEnv);

            if (fastEnv > slowEnv * 1.6f && fastEnv > 0.03f && pendingRemaining <= 0)
            {
                pendingStart = writePos;
                pendingRemaining = sliceSamples;
            }
        }

        if (pendingRemaining > 0)
        {
            --pendingRemaining;
            if (pendingRemaining == 0)
            {
                sliceLength = sliceSamples;
                sliceStart = pendingStart;
                playPos = 0;
                repeating = mix > 0.001f
                            && (probability >= 0.999f || random.nextFloat() <= probability);
            }
        }

        slicePhase += increment;
        if (slicePhase >= 1.0)
        {
            slicePhase -= std::floor (slicePhase);
            sliceLength = sliceSamples;
            sliceStart = (writePos - sliceLength + 1 + ringSize * 2) % ringSize;
            playPos = 0;
            repeating = mix > 0.001f && (probability >= 0.999f || random.nextFloat() <= probability);
        }

        float wet[2] { 0.0f, 0.0f };
        if (repeating && sliceLength > 0)
        {
            int offset = playPos;
            if (swing > 0.0001f)
                offset = (offset + (int) (swing * (float) sliceLength * 0.25f)) % sliceLength;
            if (reverse)
                offset = sliceLength - 1 - offset;

            const int index = (sliceStart + offset) % ringSize;
            wet[0] = capture[0][(size_t) index];
            if (channels > 1)
                wet[1] = capture[1][(size_t) index];

            if (stutter == 4 && playPos >= sliceLength / 2)
                wet[0] = wet[1] = 0.0f;

            const int fadeSamples = juce::jmin (64, sliceLength / 4);
            if (fadeSamples > 1)
            {
                const float fadeIn = (float) playPos / (float) fadeSamples;
                const float fadeOut = (float) (sliceLength - 1 - playPos) / (float) fadeSamples;
                const float gain = juce::jlimit (0.0f, 1.0f, juce::jmin (fadeIn, fadeOut));
                wet[0] *= gain;
                wet[1] *= gain;
            }

            playPos = (playPos + 1) % sliceLength;
        }

        for (int c = 0; c < channels; ++c)
            b.getWritePointer (c)[i] = b.getReadPointer (c)[i] * (1.0f - mix) + wet[c] * mix;

        writePos = (writePos + 1) % ringSize;
    }
}
}
