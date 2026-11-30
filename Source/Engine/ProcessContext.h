#pragma once
#include <JuceHeader.h>

namespace acna
{
class ParameterRegistry;

/** Host/transport information valid for the current block. */
struct HostContext
{
    double sampleRate = 44100.0;
    double bpm = 120.0;
    double ppqPosition = 0.0;          // beats since song start, if reported
    bool transportPlaying = false;
    bool transportValid = false;       // true if the host supplied position info
};

/** Everything a module needs to process one block. All parameter access flows
    through the registry so that modulation is applied uniformly and no module
    reaches into the APVTS or performs string lookups on the audio thread.
*/
struct ProcessContext
{
    HostContext host;
    const ParameterRegistry* params = nullptr;
    int blockSize = 0;

    /** Reads a (already modulated) destination value. Safe on the audio thread. */
    float param (int index, float fallback = 0.0f) const noexcept;
};
}
