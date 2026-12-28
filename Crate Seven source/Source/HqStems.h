#pragma once
#include "Song.h"
#include <functional>

// Studio-quality stems from Demucs, a free neural splitter that runs on this computer.
// It is installed separately (see Scripts/); the plugin finds it and uses it if it is there.
namespace hq
{
juce::File homeFolder();                       // where the setup script puts Demucs
juce::File findDemucs();                       // empty if not installed
bool separate (const juce::File& demucs, const Pcm&, const juce::String& cacheKey, std::array<PcmPtr, kStems>& out,
               juce::String& error, const std::function<bool()>& shouldStop);
bool loadCached (const juce::String& cacheKey, int frames, std::array<PcmPtr, kStems>& out);
}
