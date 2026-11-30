#include "ParameterRegistry.h"
#include "../Engine/ProcessContext.h"

namespace acna
{
float ProcessContext::param (int index, float fallback) const noexcept
{
    if (params != nullptr && index >= 0 && index < params->size())
        return params->value (index);
    return fallback;
}

void ParameterRegistry::registerFrom (juce::AudioProcessorValueTreeState& state)
{
    entries.clear();
    entries.reserve ((size_t) maxDestinations);

    for (auto* ap : state.processor.getParameters())
    {
        if ((int) entries.size() >= maxDestinations)
            break;

        auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (ap);
        if (withId == nullptr)
            continue;

        auto* raw = state.getRawParameterValue (withId->paramID);
        if (raw == nullptr)
            continue;

        Entry e;
        e.id = withId->paramID;
        e.name = withId->name;
        e.raw = raw;

        if (dynamic_cast<juce::AudioParameterFloat*> (ap) != nullptr)
        {
            e.modulatable = true;
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (ap))
            {
                const auto range = ranged->getNormalisableRange();
                e.lo = range.start;
                e.hi = range.end;
            }
        }

        entries.push_back (std::move (e));
    }

    numDest = (int) entries.size();
}

void ParameterRegistry::prepare (double sampleRate)
{
    for (int i = 0; i < numDest; ++i)
    {
        baseValues[(size_t) i] = entries[(size_t) i].raw->load();
        accum[(size_t) i] = 0.0f;
        currentValues[(size_t) i] = baseValues[(size_t) i];
        smoothed[(size_t) i] = false;
        if (entries[(size_t) i].modulatable)
        {
            smoothers[(size_t) i].reset (sampleRate, 0.02); // 20 ms de-zipper
            smoothers[(size_t) i].setCurrentAndTargetValue (baseValues[(size_t) i]);
        }
    }
}

int ParameterRegistry::indexFor (const juce::String& id) const noexcept
{
    for (int i = 0; i < numDest; ++i)
        if (entries[(size_t) i].id == id)
            return i;
    return -1;
}

const juce::String& ParameterRegistry::idFor (int index) const noexcept
{
    static const juce::String empty;
    if (index < 0 || index >= numDest) return empty;
    return entries[(size_t) index].id;
}

const juce::String& ParameterRegistry::nameFor (int index) const noexcept
{
    static const juce::String empty;
    if (index < 0 || index >= numDest) return empty;
    return entries[(size_t) index].name;
}

bool ParameterRegistry::isModulatable (int index) const noexcept
{
    return index >= 0 && index < numDest && entries[(size_t) index].modulatable;
}

float ParameterRegistry::rangeMin (int index) const noexcept
{
    return (index >= 0 && index < numDest) ? entries[(size_t) index].lo : 0.0f;
}

float ParameterRegistry::rangeMax (int index) const noexcept
{
    return (index >= 0 && index < numDest) ? entries[(size_t) index].hi : 1.0f;
}

void ParameterRegistry::readBaseValues() noexcept
{
    for (int i = 0; i < numDest; ++i)
    {
        baseValues[(size_t) i] = entries[(size_t) i].raw->load();
        accum[(size_t) i] = 0.0f;
    }
}

void ParameterRegistry::addModulation (int index, float normalisedAmount) noexcept
{
    if (index < 0 || index >= numDest || ! entries[(size_t) index].modulatable)
        return;

    accum[(size_t) index] += normalisedAmount * (entries[(size_t) index].hi - entries[(size_t) index].lo);
}

void ParameterRegistry::commitBlock (int numSamples) noexcept
{
    for (int i = 0; i < numDest; ++i)
    {
        const auto& e = entries[(size_t) i];
        if (! e.modulatable)
        {
            currentValues[(size_t) i] = baseValues[(size_t) i];
            continue;
        }

        const float target = juce::jlimit (e.lo, e.hi, baseValues[(size_t) i] + accum[(size_t) i]);

        if (! smoothed[(size_t) i])
        {
            smoothers[(size_t) i].setCurrentAndTargetValue (target);
            smoothed[(size_t) i] = true;
        }
        else
        {
            smoothers[(size_t) i].setTargetValue (target);
            smoothers[(size_t) i].skip (numSamples);
        }

        currentValues[(size_t) i] = smoothers[(size_t) i].getCurrentValue();
    }
}

float ParameterRegistry::value (int index) const noexcept
{
    if (index < 0 || index >= numDest) return 0.0f;
    return currentValues[(size_t) index];
}

float ParameterRegistry::base (int index) const noexcept
{
    if (index < 0 || index >= numDest) return 0.0f;
    return baseValues[(size_t) index];
}
}
