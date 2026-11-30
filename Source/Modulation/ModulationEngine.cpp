#include "ModulationEngine.h"
#include <cmath>

namespace acna
{
namespace
{
constexpr double twoPi = juce::MathConstants<double>::twoPi;

struct Curve
{
    static float apply (float t, float bend) noexcept
    {
        t = juce::jlimit (0.0f, 1.0f, t);
        if (std::abs (bend) < 1.0e-4f)
            return t;
        const auto exponent = std::pow (2.0, (double) bend);
        return (float) std::pow ((double) t, exponent);
    }
};

MsegConfig makeDefaultMseg (int index)
{
    MsegConfig m;
    m.loop = true;
    m.sync = true;
    m.lengthBeats = 4.0f;
    m.sustain = false;
    m.depth = 1.0f;

    const float xs[]  { 0.00f, 0.16f, 0.30f, 0.48f, 0.62f, 0.72f, 0.84f, 1.00f };
    const float ys[]  { -1.0f,  0.6f, -0.35f, -0.35f,  0.05f, 0.05f,  0.95f, 0.0f };
    m.numPoints = (int) (sizeof (xs) / sizeof (xs[0]));
    juce::ignoreUnused (index);

    for (int i = 0; i < m.numPoints; ++i)
    {
        m.points[i].x = xs[i];
        m.points[i].y = ys[i];
        m.points[i].curve = 0.0f;
    }
    return m;
}
}

int modSourceFromId (const juce::String& id) noexcept
{
    if (id.startsWith ("lfo"))
        return juce::jlimit (0, numLfos - 1, id.substring (3).getIntValue() - 1);
    if (id.startsWith ("mseg"))
        return sourceMseg1 + juce::jlimit (0, numMsegs - 1, id.substring (4).getIntValue() - 1);
    if (id == "env") return sourceEnv;
    if (id == "random") return sourceRandom;
    return -1;
}

juce::String modSourceToString (int sourceId)
{
    if (sourceId >= sourceLfo1 && sourceId < sourceLfo1 + numLfos)
        return "lfo" + juce::String (sourceId - sourceLfo1 + 1);
    if (sourceId >= sourceMseg1 && sourceId < sourceMseg1 + numMsegs)
        return "mseg" + juce::String (sourceId - sourceMseg1 + 1);
    if (sourceId == sourceEnv) return "env";
    if (sourceId == sourceRandom) return "random";
    return {};
}

juce::String modSourceName (int sourceId)
{
    if (sourceId >= sourceLfo1 && sourceId < sourceLfo1 + numLfos)
        return "LFO " + juce::String (sourceId - sourceLfo1 + 1);
    if (sourceId >= sourceMseg1 && sourceId < sourceMseg1 + numMsegs)
        return "MSEG " + juce::String (sourceId - sourceMseg1 + 1);
    if (sourceId == sourceEnv) return "ENV Follow";
    if (sourceId == sourceRandom) return "Random";
    return "Source";
}

void ModulationEngine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 44100.0;
    envAttack = (float) std::exp (-1.0 / (0.005 * sr));
    envRelease = (float) std::exp (-1.0 / (0.120 * sr));
    reset();
}

void ModulationEngine::reset()
{
    lfoPhase.fill (0.0);
    lfoLastPhase.fill (0.0);
    lfoValue.fill (0.0f);
    lfoHold.fill (0.0f);
    lfoHoldPrev.fill (0.0f);
    lfoWrapped.fill (false);
    msegPhase.fill (0.0);
    msegValue.fill (0.0f);
    sourceValues.fill (0.0f);
    envValue = 0.0f;
    randomValue = 0.0f;
    randomTarget = 0.0f;
    randomTimer = 0.0;
}

void ModulationEngine::processInput (const juce::AudioBuffer<float>& input, int numSamples, int channels) noexcept
{
    const int chans = juce::jmin (channels, input.getNumChannels());
    if (chans <= 0 || numSamples <= 0)
        return;

    float env = envValue;
    for (int i = 0; i < numSamples; ++i)
    {
        float frame = 0.0f;
        for (int c = 0; c < chans; ++c)
            frame = juce::jmax (frame, std::abs (input.getReadPointer (c)[i]));

        const float coeff = frame > env ? envAttack : envRelease;
        env = coeff * env + (1.0f - coeff) * frame;
    }
    envValue = juce::jlimit (0.0f, 1.0f, env);
}

float ModulationEngine::evaluateLfo (const LfoConfig& config, int index, int numSamples,
                                     const HostContext& host) noexcept
{
    const auto cycleBeats = juce::jmax (0.0625f, config.divisionBeats);
    const double bpm = host.bpm > 0.0 ? host.bpm : 120.0;
    const double cyclesPerSecond = config.sync
        ? (bpm / 60.0) / (double) cycleBeats
        : (double) juce::jmax (0.0f, config.rateHz);

    double p;
    if (config.sync && host.transportValid)
        p = std::fmod (host.ppqPosition / (double) cycleBeats + (double) config.phaseOffset, 1.0);
    else
    {
        auto& phase = lfoPhase[(size_t) index];
        phase = std::fmod (phase + cyclesPerSecond * (double) numSamples / sr, 1.0);
        p = std::fmod (phase + (double) config.phaseOffset, 1.0);
    }

    if (p < 0.0) p += 1.0;

    const bool wrapped = p < lfoLastPhase[(size_t) index];
    lfoLastPhase[(size_t) index] = p;
    lfoWrapped[(size_t) index] = wrapped;

    switch ((LfoShape) config.shape)
    {
        case LfoShape::sine:
            return (float) std::sin (twoPi * p);

        case LfoShape::triangle:
            return (float) (1.0 - 4.0 * std::abs (p - 0.5));

        case LfoShape::square:
            return p < 0.5 ? 1.0f : -1.0f;

        case LfoShape::sawUp:
            return (float) (2.0 * p - 1.0);

        case LfoShape::sawDown:
            return (float) (1.0 - 2.0 * p);

        case LfoShape::sampleHold:
            if (wrapped)
                lfoHold[(size_t) index] = random.nextFloat() * 2.0f - 1.0f;
            return lfoHold[(size_t) index];

        case LfoShape::smoothRandom:
        {
            if (wrapped)
            {
                lfoHoldPrev[(size_t) index] = lfoHold[(size_t) index];
                lfoHold[(size_t) index] = random.nextFloat() * 2.0f - 1.0f;
            }
            const float t = (float) juce::jlimit (0.0, 1.0, p);
            const float s = t * t * (3.0f - 2.0f * t); // smoothstep
            return lfoHoldPrev[(size_t) index]
                 + (lfoHold[(size_t) index] - lfoHoldPrev[(size_t) index]) * s;
        }

        case LfoShape::count:
        default:
            return 0.0f;
    }
}

float ModulationEngine::evaluateMseg (const MsegConfig& config, int index, int numSamples,
                                      const HostContext& host) noexcept
{
    if (config.numPoints <= 0)
        return 0.0f;

    if (config.numPoints == 1)
        return juce::jlimit (-1.0f, 1.0f, config.points[0].y);

    const auto cycleBeats = juce::jmax (0.0625f, config.lengthBeats);
    double p;

    if (config.sync && host.transportValid)
    {
        p = std::fmod (host.ppqPosition / (double) cycleBeats, 1.0);
        if (p < 0.0) p += 1.0;
    }
    else
    {
        const double bpm = host.bpm > 0.0 ? host.bpm : 120.0;
        const double cyclesPerSecond = (bpm / 60.0) / (double) cycleBeats;
        auto& phase = msegPhase[(size_t) index];
        phase = std::fmod (phase + cyclesPerSecond * (double) numSamples / sr, 1.0);
        p = phase;
    }

    if (! config.loop)
        p = juce::jmin (1.0, p);

    const float x = (float) p;

    for (int k = 0; k < config.numPoints - 1; ++k)
    {
        const auto& a = config.points[k];
        const auto& b = config.points[k + 1];

        if (x <= b.x)
        {
            const float span = b.x - a.x;
            const float t = span > 1.0e-6f ? (x - a.x) / span : 0.0f;
            const float curved = Curve::apply (t, a.curve);
            return juce::jlimit (-1.0f, 1.0f, a.y + (b.y - a.y) * curved);
        }
    }

    return juce::jlimit (-1.0f, 1.0f, config.points[config.numPoints - 1].y);
}

void ModulationEngine::render (int numSamples, const HostContext& host, ParameterRegistry& params) noexcept
{
    if (configBox.consume (activeConfig))
        haveConfig = true;
    if (matrixBox.consume (activeMatrix))
        haveMatrix = true;

    for (int i = 0; i < numLfos; ++i)
    {
        const auto& config = activeConfig.lfos[i];
        const float value = config.enabled ? evaluateLfo (config, i, numSamples, host) : 0.0f;
        lfoValue[(size_t) i] = value;
        sourceValues[(size_t) (sourceLfo1 + i)] = value * juce::jlimit (0.0f, 1.0f, config.depth);
    }

    for (int i = 0; i < numMsegs; ++i)
    {
        const auto& config = activeConfig.msegs[i];
        const float value = config.enabled ? evaluateMseg (config, i, numSamples, host) : 0.0f;
        msegValue[(size_t) i] = value;
        sourceValues[(size_t) (sourceMseg1 + i)] = value * juce::jlimit (0.0f, 1.0f, config.depth);
    }

    sourceValues[(size_t) sourceEnv] = envValue;

    randomTimer += (double) numSamples / sr;
    if (randomTimer >= 0.25)
    {
        randomTimer = std::fmod (randomTimer, 0.25);
        randomTarget = random.nextFloat() * 2.0f - 1.0f;
    }
    randomValue += (randomTarget - randomValue) * juce::jmin (1.0f, (float) ((double) numSamples / sr * 20.0));
    sourceValues[(size_t) sourceRandom] = randomValue;

    if (! haveMatrix)
        return;

    for (int r = 0; r < activeMatrix.numRoutes; ++r)
    {
        const auto& route = activeMatrix.routes[r];
        if (! route.enabled || route.dest < 0 || route.dest >= params.size())
            continue;
        if (route.source < 0 || route.source >= numModSources)
            continue;

        params.addModulation (route.dest,
                              juce::jlimit (-1.0f, 1.0f, route.depth) * sourceValues[(size_t) route.source]);
    }
}

float ModulationEngine::sourceValue (int sourceId) const noexcept
{
    if (sourceId < 0 || sourceId >= numModSources) return 0.0f;
    return sourceValues[(size_t) sourceId];
}

SourceConfigSnapshot buildSourceConfigSnapshot (const juce::ValueTree& modulationState)
{
    SourceConfigSnapshot config;

    for (int i = 0; i < numLfos; ++i)
        config.lfos[i] = {};

    for (int i = 0; i < numMsegs; ++i)
        config.msegs[i] = makeDefaultMseg (i);

    if (! modulationState.isValid())
        return config;

    for (const auto child : modulationState)
    {
        if (child.hasType ("LFO"))
        {
            const int index = juce::jlimit (0, numLfos - 1, (int) child.getProperty ("index", 0));
            auto& lfo = config.lfos[index];
            lfo.shape = juce::jlimit (0, (int) LfoShape::count - 1, (int) child.getProperty ("shape", (int) LfoShape::sine));
            lfo.rateHz = juce::jlimit (0.01f, 40.0f, (float) (double) child.getProperty ("rate", 0.25));
            lfo.sync = ((int) child.getProperty ("sync", 0)) != 0;
            lfo.divisionBeats = juce::jlimit (0.0625f, 64.0f, (float) (double) child.getProperty ("division", 4.0));
            lfo.phaseOffset = (float) (double) child.getProperty ("phase", 0.0);
            lfo.depth = juce::jlimit (0.0f, 1.0f, (float) (double) child.getProperty ("depth", 1.0));
            lfo.enabled = ((int) child.getProperty ("enabled", 1)) != 0;
        }
        else if (child.hasType ("MSEG"))
        {
            const int index = juce::jlimit (0, numMsegs - 1, (int) child.getProperty ("index", 0));
            auto& mseg = config.msegs[index];
            mseg.loop = ((int) child.getProperty ("loop", 1)) != 0;
            mseg.sync = ((int) child.getProperty ("sync", 1)) != 0;
            mseg.lengthBeats = juce::jlimit (0.0625f, 256.0f, (float) (double) child.getProperty ("lengthBeats", 4.0));
            mseg.sustain = ((int) child.getProperty ("sustain", 0)) != 0;
            mseg.depth = juce::jlimit (0.0f, 1.0f, (float) (double) child.getProperty ("depth", 1.0));
            mseg.enabled = ((int) child.getProperty ("enabled", 1)) != 0;

            int count = 0;
            for (const auto point : child)
            {
                if (! point.hasType ("POINT") || count >= maxMsegPoints)
                    continue;
                auto& p = mseg.points[count++];
                p.x = juce::jlimit (0.0f, 1.0f, (float) (double) point.getProperty ("x", 0.0));
                p.y = juce::jlimit (-1.0f, 1.0f, (float) (double) point.getProperty ("y", 0.0));
                p.curve = juce::jlimit (-1.0f, 1.0f, (float) (double) point.getProperty ("curve", 0.0));
            }

            if (count >= 2)
                mseg.numPoints = count;
        }
    }

    return config;
}

MatrixSnapshot buildMatrixSnapshot (const juce::ValueTree& modulationState,
                                    const ParameterRegistry& params)
{
    MatrixSnapshot matrix;

    if (! modulationState.isValid())
        return matrix;

    for (const auto child : modulationState)
    {
        if (! child.hasType ("ROUTE") || matrix.numRoutes >= maxModRoutes)
            continue;

        const int dest = params.indexFor (child.getProperty ("dest").toString());
        if (dest < 0)
            continue;

        auto& route = matrix.routes[matrix.numRoutes];
        route.source = modSourceFromId (child.getProperty ("source").toString());
        route.dest = dest;
        route.depth = juce::jlimit (-1.0f, 1.0f, (float) (double) child.getProperty ("depth", 0.0));
        route.enabled = ((int) child.getProperty ("enabled", 1)) != 0;

        if (route.source >= 0)
            ++matrix.numRoutes;
    }

    return matrix;
}

juce::ValueTree makeDefaultModulationState()
{
    juce::ValueTree modulation ("MODULATION");

    for (int i = 0; i < numLfos; ++i)
    {
        juce::ValueTree lfo ("LFO");
        lfo.setProperty ("index", i, nullptr);
        lfo.setProperty ("shape", (int) LfoShape::sine, nullptr);
        lfo.setProperty ("rate", 0.25, nullptr);
        lfo.setProperty ("sync", 0, nullptr);
        lfo.setProperty ("division", 4.0, nullptr);
        lfo.setProperty ("phase", 0.0, nullptr);
        lfo.setProperty ("depth", 1.0, nullptr);
        lfo.setProperty ("enabled", i == 0 ? 1 : 0, nullptr);
        modulation.addChild (lfo, -1, nullptr);
    }

    for (int i = 0; i < numMsegs; ++i)
    {
        const auto defaults = makeDefaultMseg (i);
        juce::ValueTree mseg ("MSEG");
        mseg.setProperty ("index", i, nullptr);
        mseg.setProperty ("loop", defaults.loop ? 1 : 0, nullptr);
        mseg.setProperty ("sync", defaults.sync ? 1 : 0, nullptr);
        mseg.setProperty ("lengthBeats", defaults.lengthBeats, nullptr);
        mseg.setProperty ("sustain", 0, nullptr);
        mseg.setProperty ("depth", 1.0, nullptr);
        mseg.setProperty ("enabled", 0, nullptr);

        for (int p = 0; p < defaults.numPoints; ++p)
        {
            juce::ValueTree point ("POINT");
            point.setProperty ("x", defaults.points[p].x, nullptr);
            point.setProperty ("y", defaults.points[p].y, nullptr);
            point.setProperty ("curve", defaults.points[p].curve, nullptr);
            mseg.addChild (point, -1, nullptr);
        }

        modulation.addChild (mseg, -1, nullptr);
    }

    return modulation;
}
}
