#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include "Engine/ModuleManager.h"
#include "Modulation/ParameterRegistry.h"
#include "Modulation/ModulationEngine.h"

class ACNATemporalAudioProcessor final : public juce::AudioProcessor
{
public:
    ACNATemporalAudioProcessor();
    ~ACNATemporalAudioProcessor() override = default;

    void prepareToPlay (double, int) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    /** Message thread: called by the editor after it edits the structural
        ROUTING or MODULATION state. Rebuilds and republishes the graph, source
        configuration and modulation matrix. */
    void rebuildStructure();

    // ---- structural routing helpers (message thread) ----
    void setModulePath (int slot, acna::RoutePath path);
    void moveModuleToIndex (int slot, int targetIndex);
    int getModuleOrderIndex (int slot) const;
    void addModulationRoute (int source, const juce::String& dest, float depth);
    void toggleModulationRoute (int source, const juce::String& dest, float depth);
    void removeModulationRoute (int source, const juce::String& dest);
    void clearModulationRoutes (const juce::String& dest);
    bool hasModulationRoute (int source, const juce::String& dest) const;
    juce::String getModulationSummary (const juce::String& dest) const;
    float getModulationDepth (const juce::String& dest) const;
    juce::ValueTree getRoutingState() const;
    juce::ValueTree getModulationState() const;

    // ---- display data (lock-free reads from the editor timer) ----
    static constexpr int numSpectrumBins = 64;
    float getSpectrumBin (int index) const noexcept;
    float getOutputMeter (int channel) const noexcept;

    juce::AudioProcessorValueTreeState parameters;
    acna::ParameterRegistry parameterRegistry;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    void ensureStructuralState();
    void cacheParameterIndices();
    void analyseBlock (const juce::AudioBuffer<float>& buffer, int numSamples, int channels);

    acna::ModuleManager moduleManager;
    acna::ModulationEngine modulation;

    int indexInputGain = -1, indexOutputGain = -1, indexMix = -1;
    int indexLimiterOn = -1, indexLimiterCeiling = -1, indexWidth = -1;

    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> dryDelay;
    int dryDelayWrite = 0;
    static constexpr int maxDryDelaySamples = 16384;

    juce::AudioBuffer<float> oversamplingBuffer;
    juce::dsp::Oversampling<float> oversampler { 2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true };
    int oversamplerLatency = 0;

    juce::dsp::Limiter<float> limiter;
    juce::LinearSmoothedValue<float> inputGain, outputGain, wetMix;

    double currentSampleRate = 44100.0;
    int hostBlockSize = 512;

    // spectrum analyser
    juce::dsp::FFT analyserFft { 11 };
    std::array<float, 4096> analyserData {};
    std::array<float, 4096> analyserRing {};
    int analyserWrite = 0;
    int analyserCountdown = 0;
    std::array<float, numSpectrumBins> spectrumSmooth {};
    std::array<std::atomic<float>, numSpectrumBins> spectrumBins {};
    std::array<std::atomic<float>, 2> outputMeters {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ACNATemporalAudioProcessor)
};
