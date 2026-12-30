#pragma once
#include "Song.h"
#include <functional>

namespace dsp7
{
using Progress = std::function<bool (float)>;    // return false to cancel

PcmPtr decode (const juce::File&, juce::String& error, double maxSeconds = 420.0);
std::vector<float> overview (const Pcm&, int columns);
std::shared_ptr<Analysis> analyse (const Pcm&);
void rescaleTempo (Analysis&, double factor);     // factor 2 = twice as many beats, 0.5 = half
std::shared_ptr<Analysis> withFeatures (const Pcm&, Analysis);

Pads    autoChop (const Analysis&, juce::Random&);
PadSpec pickChop (const Analysis&, int kind, double beats, const std::vector<double>& avoid, juce::Random&);

// Built-in splitter: instant and approximate. The four parts always add back up to the original.
bool quickStems (const Pcm&, std::array<PcmPtr, kStems>& out, const Progress&);

std::vector<float> resample (const float* in, int inFrames, double start, double step, int outFrames);

struct RenderSettings { double sampleRate = 44100, targetBpm = 0; int semitones = 0; bool tape = false; }; // targetBpm 0 = record's own tempo
juce::String renderKey (const Song&, const PadSpec&, const RenderSettings&);
double hitNear (const Pcm&, double seconds);
std::shared_ptr<RenderedPad> renderPad (const Song&, const PadSpec&, const RenderSettings&);

// Sample to notes. Times are in beats from the start of the range.
std::vector<NoteEvent> bassNotes  (const Pcm&, const Analysis&, double startBeat, double beats);
std::vector<NoteEvent> drumNotes  (const Pcm&, const Analysis&, double startBeat, double beats);
std::vector<NoteEvent> chordNotes (const Pcm&, const Analysis&, double startBeat, double beats);
}
