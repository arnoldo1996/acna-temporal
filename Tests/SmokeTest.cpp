/*
    Headless smoke test for ACNA TEMPORAL.

    Links the plugin's shared code and exercises the real AudioProcessor:
      - construction and bus configuration
      - sustained block processing with finite, bounded output
      - structural state injection (parallel branches + feedback edge)
      - modulation actually changing the rendered audio
      - full state save / restore round-trip, including structural children

    This is not a DSP-quality test; it is a crash/NaN/state-integrity gate.
*/

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <cstdio>
#include <memory>

extern juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
constexpr int blockSize = 512;
constexpr double testSampleRate = 48000.0;

int failures = 0;

void check (bool condition, const char* message)
{
    if (! condition)
    {
        std::printf ("FAIL: %s\n", message);
        ++failures;
    }
}

bool bufferIsFiniteAndBounded (const juce::AudioBuffer<float>& buffer, float limit)
{
    for (int c = 0; c < buffer.getNumChannels(); ++c)
    {
        const auto* x = buffer.getReadPointer (c);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if (! std::isfinite (x[i]) || std::abs (x[i]) > limit)
                return false;
    }
    return true;
}

void fillBlock (juce::AudioBuffer<float>& buffer, double& phase, double frequency, float amplitude)
{
    buffer.clear();
    for (int i = 0; i < blockSize; ++i)
    {
        const float s = amplitude * (float) std::sin (phase)
                      + 0.02f * (juce::Random::getSystemRandom().nextFloat() * 2.0f - 1.0f);
        buffer.setSample (0, i, s);
        buffer.setSample (1, i, s * 0.85f);
        phase += juce::MathConstants<double>::twoPi * frequency / testSampleRate;
    }
}

class MockPlayHead final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (120.0);
        p.setPpqPosition (ppq);
        p.setIsPlaying (true);
        return p;
    }

    double ppq = 0.0;
};

double runBlocks (juce::AudioProcessor& processor, int blocks, double frequency, float amplitude,
                  MockPlayHead* playHead = nullptr)
{
    juce::AudioBuffer<float> buffer (2, blockSize);
    juce::MidiBuffer midi;
    double phase = 0.0;
    double lastRms = 0.0;

    for (int b = 0; b < blocks; ++b)
    {
        fillBlock (buffer, phase, frequency, amplitude);
        processor.processBlock (buffer, midi);

        if (! bufferIsFiniteAndBounded (buffer, 32.0f))
        {
            check (false, "output became non-finite or exceeded the safety bound");
            return 0.0;
        }

        if (b == blocks - 1)
        {
            double sum = 0.0;
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                for (int i = 0; i < buffer.getNumSamples(); ++i)
                    sum += (double) buffer.getSample (c, i) * buffer.getSample (c, i);
            lastRms = std::sqrt (sum / (double) (buffer.getNumChannels() * buffer.getNumSamples()));
        }

        if (playHead != nullptr)
            playHead->ppq += (double) blockSize * 120.0 / 60.0 / testSampleRate;
    }

    return lastRms;
}

void setParameter (juce::AudioProcessor& processor, const juce::String& id, float normalised)
{
    for (auto* parameter : processor.getParameters())
    {
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameter))
        {
            if (withId->paramID == id)
            {
                parameter->setValueNotifyingHost (normalised);
                return;
            }
        }
    }
}

juce::ValueTree makeRoutingTree (bool parallelAndFeedback)
{
    juce::ValueTree routing ("ROUTING");

    juce::ValueTree feedback ("FEEDBACK");
    feedback.setProperty ("enabled", parallelAndFeedback ? 1 : 0, nullptr);
    feedback.setProperty ("timeMs", 180.0, nullptr);
    feedback.setProperty ("toneHz", 6000.0, nullptr);
    routing.addChild (feedback, -1, nullptr);

    const char* ids[]   { "spectral", "timestop", "pitch", "frequency", "repeat" };
    const char* serial[] { "main", "main", "main", "main", "main" };
    const char* hybrid[] { "main", "a", "main", "b", "main" };
    const char* const* paths = parallelAndFeedback ? hybrid : serial;

    for (int i = 0; i < 5; ++i)
    {
        juce::ValueTree module ("MODULE");
        module.setProperty ("id", ids[i], nullptr);
        module.setProperty ("path", paths[i], nullptr);
        routing.addChild (module, -1, nullptr);
    }

    for (int b = 0; b < 2; ++b)
    {
        juce::ValueTree branch ("BRANCH");
        branch.setProperty ("index", b, nullptr);
        branch.setProperty ("gain", 0.7, nullptr);
        branch.setProperty ("pan", b == 0 ? -0.3 : 0.3, nullptr);
        routing.addChild (branch, -1, nullptr);
    }

    return routing;
}

juce::ValueTree makeModulationTree()
{
    juce::ValueTree modulation ("MODULATION");

    juce::ValueTree lfo ("LFO");
    lfo.setProperty ("index", 0, nullptr);
    lfo.setProperty ("shape", 0, nullptr);       // sine
    lfo.setProperty ("rate", 8.0, nullptr);      // fast enough to move inside the test
    lfo.setProperty ("sync", 0, nullptr);
    lfo.setProperty ("depth", 1.0, nullptr);
    lfo.setProperty ("enabled", 1, nullptr);
    modulation.addChild (lfo, -1, nullptr);

    juce::ValueTree route ("ROUTE");
    route.setProperty ("source", "lfo1", nullptr);
    route.setProperty ("dest", "spectral_mix", nullptr);
    route.setProperty ("depth", 1.0, nullptr);
    route.setProperty ("enabled", 1, nullptr);
    modulation.addChild (route, -1, nullptr);

    juce::ValueTree route2 ("ROUTE");
    route2.setProperty ("source", "lfo1", nullptr);
    route2.setProperty ("dest", "global_feedback", nullptr);
    route2.setProperty ("depth", -0.5, nullptr);
    route2.setProperty ("enabled", 1, nullptr);
    modulation.addChild (route2, -1, nullptr);

    juce::ValueTree mseg ("MSEG");
    mseg.setProperty ("index", 0, nullptr);
    mseg.setProperty ("loop", 1, nullptr);
    mseg.setProperty ("sync", 1, nullptr);
    mseg.setProperty ("lengthBeats", 16.0, nullptr);
    mseg.setProperty ("sustain", 0, nullptr);
    mseg.setProperty ("depth", 1.0, nullptr);
    mseg.setProperty ("enabled", 1, nullptr);
    const float xs[] { 0.0f, 0.22f, 0.42f, 0.62f, 0.78f, 0.9f, 1.0f };
    const float ys[] { -1.0f, 0.55f, -0.35f, 0.1f, 0.1f, 0.9f, 0.0f };
    for (int i = 0; i < 7; ++i)
    {
        juce::ValueTree point ("POINT");
        point.setProperty ("x", xs[i], nullptr);
        point.setProperty ("y", ys[i], nullptr);
        point.setProperty ("curve", 0.0, nullptr);
        mseg.addChild (point, -1, nullptr);
    }
    modulation.addChild (mseg, -1, nullptr);

    return modulation;
}

void injectStructuralState (juce::AudioProcessor& processor,
                            const juce::ValueTree& routing,
                            const juce::ValueTree& modulation)
{
    juce::MemoryBlock current;
    processor.getStateInformation (current);

    std::unique_ptr<juce::XmlElement> xml (
        juce::AudioProcessor::getXmlFromBinary (current.getData(), (int) current.getSize()));
    if (xml == nullptr)
    {
        check (false, "state serialisation produced no XML");
        return;
    }

    auto state = juce::ValueTree::fromXml (*xml);
    state.removeChild (state.getChildWithName ("ROUTING"), nullptr);
    state.removeChild (state.getChildWithName ("MODULATION"), nullptr);
    state.addChild (routing.createCopy(), -1, nullptr);
    state.addChild (modulation.createCopy(), -1, nullptr);

    auto newXml = state.createXml();
    juce::MemoryBlock replacement;
    juce::AudioProcessor::copyXmlToBinary (*newXml, replacement);
    processor.setStateInformation (replacement.getData(), (int) replacement.getSize());
}

double renderDifference (juce::AudioProcessor& a, juce::AudioProcessor& b, int blocks)
{
    juce::AudioBuffer<float> bufferA (2, blockSize), bufferB (2, blockSize);
    juce::MidiBuffer midi;
    double phase = 0.0;
    double difference = 0.0;

    for (int block = 0; block < blocks; ++block)
    {
        fillBlock (bufferA, phase, 220.0, 0.4f);
        bufferB.makeCopyOf (bufferA);

        a.processBlock (bufferA, midi);
        b.processBlock (bufferB, midi);

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
                difference += std::abs (bufferA.getSample (c, i) - bufferB.getSample (c, i));
    }

    return difference;
}
}

int main()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    juce::ScopedJuceInitialiser_GUI gui;

    std::printf ("ACNA TEMPORAL smoke test\n");

    std::unique_ptr<juce::AudioProcessor> processor (createPluginFilter());
    check (processor != nullptr, "createPluginFilter returned null");
    if (processor == nullptr)
        return 1;

    processor->setPlayConfigDetails (2, 2, testSampleRate, blockSize);
    processor->prepareToPlay (testSampleRate, blockSize);

    // 1. default serial state
    {
        const double rms = runBlocks (*processor, 80, 220.0, 0.4f);
        check (failures == 0, "default serial processing");
        check (rms > 0.005, "spectral engine produced silence");
        std::printf ("  serial default: ok (rms %.4f)\n", rms);
    }

    // 2. structural state: parallel branches + feedback edge + matrix routes
    injectStructuralState (*processor, makeRoutingTree (true), makeModulationTree());

    setParameter (*processor, "mod1_on", 1.0f);
    setParameter (*processor, "mod3_on", 1.0f);
    setParameter (*processor, "global_feedback", 0.6f);

    processor->prepareToPlay (testSampleRate, blockSize);
    runBlocks (*processor, 240, 110.0, 0.5f);
    check (failures == 0, "parallel + feedback processing");
    std::printf ("  parallel + feedback: ok\n");

    // 3. spectral engine: FFT size switching and freeze
    {
        setParameter (*processor, "spectral_fft", 0.0f); // 1024
        auto rms = runBlocks (*processor, 120, 440.0, 0.4f);
        check (failures == 0, "spectral 1024");
        check (rms > 0.002, "spectral 1024 produced silence");

        setParameter (*processor, "spectral_fft", 0.5f); // 2048
        rms = runBlocks (*processor, 120, 440.0, 0.4f);
        check (failures == 0, "spectral 2048");
        check (rms > 0.002, "spectral 2048 produced silence");

        setParameter (*processor, "spectral_fft", 1.0f); // 4096
        setParameter (*processor, "spectral_freeze", 1.0f);
        rms = runBlocks (*processor, 120, 440.0, 0.4f);
        check (failures == 0, "spectral freeze");
        check (rms > 0.002, "spectral freeze produced silence");
        setParameter (*processor, "spectral_freeze", 0.0f);

        setParameter (*processor, "spectral_fft", 1.0f);
        std::printf ("  spectral engine: ok (rms %.4f)\n", rms);

        setParameter (*processor, "spectral_mode", 1.0f); // Taps
        rms = runBlocks (*processor, 120, 440.0, 0.4f);
        check (failures == 0, "spectral taps");
        check (rms > 0.002, "spectral taps produced silence");
        setParameter (*processor, "spectral_mode", 0.0f); // Spectral
        std::printf ("  spectral taps: ok (rms %.4f)\n", rms);
    }

    // 4. isolated SSB frequency shifter
    {
        std::unique_ptr<juce::AudioProcessor> dsp (createPluginFilter());
        check (dsp != nullptr, "frequency test processor construction failed");

        if (dsp != nullptr)
        {
            dsp->setPlayConfigDetails (2, 2, testSampleRate, blockSize);
            injectStructuralState (*dsp, makeRoutingTree (false), makeModulationTree());
            setParameter (*dsp, "mod0_on", 0.0f);
            setParameter (*dsp, "mod1_on", 0.0f);
            setParameter (*dsp, "mod2_on", 0.0f);
            setParameter (*dsp, "mod3_on", 1.0f);
            setParameter (*dsp, "mod4_on", 0.0f);
            setParameter (*dsp, "frequency_mode", 1.0f); // SSB
            setParameter (*dsp, "frequency_hz", 0.62f);  // ~+480 Hz
            setParameter (*dsp, "frequency_mix", 1.0f);
            dsp->prepareToPlay (testSampleRate, blockSize);

            const double rms = runBlocks (*dsp, 160, 1000.0, 0.4f);
            check (failures == 0, "SSB frequency shifter stability");
            check (rms > 0.01, "SSB frequency shifter produced silence");
            std::printf ("  SSB frequency shifter: ok (rms %.4f)\n", rms);
        }
    }

    // 5. isolated pitch shifter
    {
        std::unique_ptr<juce::AudioProcessor> dsp (createPluginFilter());
        check (dsp != nullptr, "pitch test processor construction failed");

        if (dsp != nullptr)
        {
            dsp->setPlayConfigDetails (2, 2, testSampleRate, blockSize);
            injectStructuralState (*dsp, makeRoutingTree (false), makeModulationTree());
            setParameter (*dsp, "mod0_on", 0.0f);
            setParameter (*dsp, "mod1_on", 0.0f);
            setParameter (*dsp, "mod2_on", 1.0f);
            setParameter (*dsp, "mod3_on", 0.0f);
            setParameter (*dsp, "mod4_on", 0.0f);
            setParameter (*dsp, "pitch_semitones", 0.65f); // about +7 st
            setParameter (*dsp, "pitch_mix", 1.0f);
            dsp->prepareToPlay (testSampleRate, blockSize);

            const double rms = runBlocks (*dsp, 200, 440.0, 0.4f);
            check (failures == 0, "pitch shifter stability");
            check (rms > 0.01, "pitch shifter produced silence");
            std::printf ("  pitch shifter: ok (rms %.4f)\n", rms);
        }
    }

    // 6. isolated beat repeater with a transport playhead
    {
        MockPlayHead mock;
        std::unique_ptr<juce::AudioProcessor> dsp (createPluginFilter());
        check (dsp != nullptr, "beat repeater test processor construction failed");

        if (dsp != nullptr)
        {
            dsp->setPlayHead (&mock);
            dsp->setPlayConfigDetails (2, 2, testSampleRate, blockSize);
            injectStructuralState (*dsp, makeRoutingTree (false), makeModulationTree());
            setParameter (*dsp, "mod0_on", 0.0f);
            setParameter (*dsp, "mod1_on", 0.0f);
            setParameter (*dsp, "mod2_on", 0.0f);
            setParameter (*dsp, "mod3_on", 0.0f);
            setParameter (*dsp, "mod4_on", 1.0f);
            setParameter (*dsp, "repeat_mix", 1.0f);
            setParameter (*dsp, "repeat_stutter", 0.0f); // 1/2 note slices
            dsp->prepareToPlay (testSampleRate, blockSize);

            const double rms = runBlocks (*dsp, 300, 220.0, 0.4f, &mock);
            check (failures == 0, "beat repeater stability");
            check (rms > 0.01, "beat repeater produced silence");
            std::printf ("  beat repeater: ok (rms %.4f)\n", rms);
        }
    }

    // 3. modulation must audibly change the render
    {
        std::unique_ptr<juce::AudioProcessor> plain (createPluginFilter());
        std::unique_ptr<juce::AudioProcessor> modulated (createPluginFilter());
        check (plain != nullptr && modulated != nullptr, "second processor construction failed");

        if (plain != nullptr && modulated != nullptr)
        {
            plain->setPlayConfigDetails (2, 2, testSampleRate, blockSize);
            modulated->setPlayConfigDetails (2, 2, testSampleRate, blockSize);
            injectStructuralState (*modulated, makeRoutingTree (false), makeModulationTree());
            plain->prepareToPlay (testSampleRate, blockSize);
            modulated->prepareToPlay (testSampleRate, blockSize);

            const double difference = renderDifference (*plain, *modulated, 120);
            check (difference > 1.0e-3, "modulation matrix had no audible effect");
            std::printf ("  modulation delta: %.3f\n", difference);
        }
    }

    // 4. state round-trip, including structural children
    {
        juce::MemoryBlock saved;
        processor->getStateInformation (saved);
        check (saved.getSize() > 0, "state save produced an empty block");

        processor->setStateInformation (saved.getData(), (int) saved.getSize());
        runBlocks (*processor, 60, 330.0, 0.35f);
        check (failures == 0, "state restore processing");

        juce::MemoryBlock restored;
        processor->getStateInformation (restored);
        std::unique_ptr<juce::XmlElement> xml (
            juce::AudioProcessor::getXmlFromBinary (restored.getData(), (int) restored.getSize()));
        check (xml != nullptr, "restored state is unreadable");

        if (xml != nullptr)
        {
            auto state = juce::ValueTree::fromXml (*xml);
            const auto routing = state.getChildWithName ("ROUTING");
            const auto modulation = state.getChildWithName ("MODULATION");
            check (routing.isValid(), "ROUTING did not survive the round-trip");
            check (modulation.isValid(), "MODULATION did not survive the round-trip");

            bool foundBranchPath = false;
            for (const auto module : routing)
                if (module.hasType ("MODULE") && module.getProperty ("path").toString() == "a")
                    foundBranchPath = true;
            check (foundBranchPath, "parallel path assignment did not survive the round-trip");
        }
    }
    std::printf ("  state round-trip: ok\n");

    // 7. CPU benchmark with all engines active
    {
        MockPlayHead mock;
        std::unique_ptr<juce::AudioProcessor> bench (createPluginFilter());
        check (bench != nullptr, "benchmark processor construction failed");

        if (bench != nullptr)
        {
            bench->setPlayHead (&mock);
            bench->setPlayConfigDetails (2, 2, testSampleRate, blockSize);
            injectStructuralState (*bench, makeRoutingTree (false), makeModulationTree());
            for (int i = 0; i < 5; ++i)
                setParameter (*bench, "mod" + juce::String (i) + "_on", 1.0f);
            setParameter (*bench, "spectral_mix", 1.0f);
            setParameter (*bench, "freeze_mix", 1.0f);
            setParameter (*bench, "pitch_mix", 1.0f);
            setParameter (*bench, "frequency_mix", 1.0f);
            setParameter (*bench, "repeat_mix", 0.6f);
            bench->prepareToPlay (testSampleRate, blockSize);

            const int blocks = (int) (testSampleRate * 5.0 / blockSize);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            runBlocks (*bench, blocks, 330.0, 0.3f, &mock);
            const auto elapsed = juce::Time::getMillisecondCounterHiRes() - start;
            const double audioSeconds = (double) blocks * blockSize / testSampleRate;
            const double realtimeFactor = audioSeconds * 1000.0 / juce::jmax (0.001, elapsed);
            check (realtimeFactor > 1.0, "all-engine CPU below real-time");
            std::printf ("  CPU: %.1fx real-time (%.1fs audio in %.2fs)\n",
                         realtimeFactor, audioSeconds, elapsed / 1000.0);
        }
    }

    // 5. editor construction, layout and paint
    {
        std::printf ("  creating editor...\n");
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor->createEditor());
        check (editor != nullptr, "createEditor returned null");

        if (editor != nullptr)
        {
            editor->setVisible (true);

            auto saveSnapshot = [] (juce::Component& component, int w, int h, const juce::String& name)
            {
                component.setVisible (true);
                component.setSize (w, h);

                juce::Image image (juce::Image::ARGB, w, h, true);
                {
                    juce::Graphics g (image);
                    g.fillAll (juce::Colours::red); // diagnostic: paint must overwrite this
                    component.paintEntireComponent (g, true);
                }
                std::printf ("  snapshot pixel=%08x size=%dx%d\n",
                             image.getPixelAt (5, 5).getARGB(), image.getWidth(), image.getHeight());

                const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                      .getChildFile (name);
                file.deleteFile();
                juce::FileOutputStream stream (file);
                juce::PNGImageFormat png;
                bool written = false;
                if (stream.openedOk())
                    written = png.writeImageToStream (image, stream);
                stream.flush();
                std::printf ("  snapshot: written=%d %s\n", written ? 1 : 0, file.getFullPathName().toRawUTF8());
            };

            saveSnapshot (*editor, 1500, 960, "ACNA_TEMPORAL_editor_1500x960.png");
            saveSnapshot (*editor, 1180, 780, "ACNA_TEMPORAL_editor_1180x780.png");

            std::function<juce::TextButton* (juce::Component&)> findButton =
                [&findButton] (juce::Component& c) -> juce::TextButton*
                {
                    if (auto* b = dynamic_cast<juce::TextButton*> (&c))
                        if (b->getButtonText() == "ROUTING")
                            return b;
                    for (auto* child : c.getChildren())
                        if (auto* found = findButton (*child))
                            return found;
                    return nullptr;
                };

            if (auto* routing = findButton (*editor))
                if (routing->onClick != nullptr)
                    routing->onClick();

            saveSnapshot (*editor, 1500, 960, "ACNA_TEMPORAL_routing_1500x960.png");
        }
        std::printf ("  editor: ok\n");
    }

    processor->releaseResources();

    if (failures == 0)
    {
        std::printf ("PASS\n");
        return 0;
    }

    std::printf ("FAILED (%d)\n", failures);
    return 1;
}
