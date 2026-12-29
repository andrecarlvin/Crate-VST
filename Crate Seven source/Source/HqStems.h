#pragma once
#include "Song.h"
#include <functional>

// Studio-quality stems from Demucs, a free neural splitter that runs on this computer.
// It is installed separately (see Scripts/); the plugin finds it and uses it if it is there.
namespace hq
{
juce::File homeFolder();                       // where the setup script puts Demucs
juce::File findDemucs();                       // empty if not installed
// best = the fine-tuned models: one per stem, a little cleaner and about four times slower.
// The frames in `first` (sorted, not touching) are split before the rest. onFirst gets just those, end to end, as soon as they are done.
using Spans = std::vector<std::pair<int, int>>;
bool separate (const juce::File& demucs, const Pcm&, bool best, std::array<PcmPtr, kStems>& out, juce::String& error, const std::function<bool (float)>& progress,
               const Spans& first = {}, const std::function<void (const std::array<PcmPtr, kStems>&)>& onFirst = {});
void saveCached (const juce::String& cacheKey, bool best, const std::array<PcmPtr, kStems>&);
bool loadCached (const juce::String& cacheKey, bool best, int frames, std::array<PcmPtr, kStems>& out);

// Runs a program and hands over each line as it is printed. Returns the exit code, -1 if it wouldn't start, -2 if stopped.
int runProcess (const juce::StringArray& args, const std::function<void (const juce::String&)>& onLine, const std::function<bool()>& stop);
}
