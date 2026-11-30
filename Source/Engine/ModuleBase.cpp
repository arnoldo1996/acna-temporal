#include "ModuleBase.h"

namespace acna
{
void ModuleBase::prepare (double sampleRate, int maxBlockSize, int channels)
{
    sr = sampleRate;
    maxBlock = maxBlockSize;
    numChannels = juce::jmax (1, channels);
    workBuffer.setSize (numChannels, maxBlock, false, true, true);
}
void ModuleBase::reset()
{
    workBuffer.clear();
}
}
