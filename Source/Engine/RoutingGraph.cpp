#include "RoutingGraph.h"
#include <cmath>

namespace acna
{
namespace
{
const char* const moduleIds[] { "spectral", "timestop", "pitch", "frequency", "repeat" };
const char* const moduleNames[] { "Spectral Delay", "Time Stop", "Pitch Shifter", "Frequency Shifter", "Beat Repeater" };

constexpr int maxFeedbackMs = 2000;
}

int moduleSlotFromId (const juce::String& id) noexcept
{
    for (int i = 0; i < maxRoutingModules; ++i)
        if (id == moduleIds[i])
            return i;
    return -1;
}

juce::String moduleIdFromSlot (int slot)
{
    if (slot < 0 || slot >= maxRoutingModules) return {};
    return moduleIds[slot];
}

juce::String moduleNameFromSlot (int slot)
{
    if (slot < 0 || slot >= maxRoutingModules) return {};
    return moduleNames[slot];
}

juce::String pathToString (RoutePath path)
{
    switch (path)
    {
        case RoutePath::main:      return "main";
        case RoutePath::parallelA: return "a";
        case RoutePath::parallelB: return "b";
        case RoutePath::bypass:    return "bypass";
    }
    return "main";
}

RoutePath pathFromString (const juce::String& text) noexcept
{
    if (text == "a") return RoutePath::parallelA;
    if (text == "b") return RoutePath::parallelB;
    if (text == "bypass") return RoutePath::bypass;
    return RoutePath::main;
}

RoutingSnapshot buildRoutingSnapshot (const juce::ValueTree& routingState,
                                      const int* moduleLatencies,
                                      double sampleRate,
                                      int maxBlockSize)
{
    RoutingSnapshot s;

    // Fallback: serial rack in slot order.
    for (int i = 0; i < maxRoutingModules; ++i)
        s.mainSlots[i] = i;
    s.numMainNodes = maxRoutingModules;

    if (! routingState.isValid())
        return s;

    bool hasModules = false;
    for (const auto child : routingState)
        if (child.hasType ("MODULE"))
        {
            hasModules = true;
            break;
        }

    if (! hasModules)
        return s;

    s.numMainNodes = 0;
    s.branches[0] = {};
    s.branches[1] = {};

    if (const auto fb = routingState.getChildWithName ("FEEDBACK"); fb.isValid())
    {
        s.feedbackEnabled = ((int) fb.getProperty ("enabled", 0)) != 0;
        const auto ms = (double) fb.getProperty ("timeMs", 350.0);
        const auto toneHz = juce::jlimit (200.0, 20000.0, (double) fb.getProperty ("toneHz", 8000.0));
        s.feedbackDamping = juce::jlimit (0.0f, 1.0f, (float) (1.0 - toneHz / 20000.0));

        const int requested = (int) std::round (ms * 0.001 * sampleRate);
        s.feedbackDelaySamples = juce::jlimit (maxBlockSize, (int) (sampleRate * (double) maxFeedbackMs * 0.001),
                                               requested);
    }
    else
    {
        s.feedbackDelaySamples = juce::jmax (maxBlockSize, (int) std::round (0.35 * sampleRate));
    }

    for (const auto branch : routingState)
    {
        if (! branch.hasType ("BRANCH"))
            continue;

        const int index = juce::jlimit (0, maxRoutingBranches - 1, (int) branch.getProperty ("index", 0));
        s.branches[index].gain = juce::jlimit (0.0f, 2.0f, (float) (double) branch.getProperty ("gain", 1.0));
        s.branches[index].pan = juce::jlimit (-1.0f, 1.0f, (float) (double) branch.getProperty ("pan", 0.0));
    }

    for (const auto module : routingState)
    {
        if (! module.hasType ("MODULE"))
            continue;

        const int slot = moduleSlotFromId (module.getProperty ("id").toString());
        if (slot < 0)
            continue;

        const auto path = pathFromString (module.getProperty ("path", "main").toString());
        switch (path)
        {
            case RoutePath::main:
                if (s.numMainNodes < maxRoutingModules)
                    s.mainSlots[s.numMainNodes++] = slot;
                break;
            case RoutePath::parallelA:
            case RoutePath::parallelB:
            {
                auto& branch = s.branches[path == RoutePath::parallelA ? 0 : 1];
                if (branch.numNodes < maxRoutingModules)
                    branch.slots[branch.numNodes++] = slot;
                break;
            }
            case RoutePath::bypass:
                break;
        }
    }

    // ---- latency compensation ----
    auto chainLatency = [moduleLatencies] (const int* slots, int count)
    {
        int total = 0;
        for (int i = 0; i < count; ++i)
            if (slots[i] >= 0 && slots[i] < maxRoutingModules)
                total += moduleLatencies[slots[i]];
        return total;
    };

    const int mainLatency = chainLatency (s.mainSlots, s.numMainNodes);

    int total = mainLatency;
    for (int b = 0; b < maxRoutingBranches; ++b)
        if (s.branches[b].numNodes > 0)
            total = juce::jmax (total, chainLatency (s.branches[b].slots, s.branches[b].numNodes));

    s.totalLatencySamples = total;
    s.mainCompSamples = total - mainLatency;
    for (int b = 0; b < maxRoutingBranches; ++b)
        s.branchCompSamples[b] = (s.branches[b].numNodes > 0)
                                    ? total - chainLatency (s.branches[b].slots, s.branches[b].numNodes)
                                    : 0;

    return s;
}

juce::ValueTree makeDefaultRoutingState()
{
    juce::ValueTree routing ("ROUTING");

    juce::ValueTree feedback ("FEEDBACK");
    feedback.setProperty ("enabled", 0, nullptr);
    feedback.setProperty ("timeMs", 350.0, nullptr);
    feedback.setProperty ("toneHz", 8000.0, nullptr);
    routing.addChild (feedback, -1, nullptr);

    for (int i = 0; i < maxRoutingModules; ++i)
    {
        juce::ValueTree module ("MODULE");
        module.setProperty ("id", moduleIdFromSlot (i), nullptr);
        module.setProperty ("path", "main", nullptr);
        routing.addChild (module, -1, nullptr);
    }

    for (int b = 0; b < maxRoutingBranches; ++b)
    {
        juce::ValueTree branch ("BRANCH");
        branch.setProperty ("index", b, nullptr);
        branch.setProperty ("gain", 1.0, nullptr);
        branch.setProperty ("pan", 0.0, nullptr);
        routing.addChild (branch, -1, nullptr);
    }

    return routing;
}
}
