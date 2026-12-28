#pragma once
#include "Song.h"

namespace exporter
{
juce::File folder();                                     // Documents/Crate Seven
juce::File exportsFor (const RecordInfo&);
bool writeWav (const juce::File&, const juce::AudioBuffer<float>&, int frames, double sampleRate, double bpm, double beats);
juce::AudioBuffer<float> mixPad (const RenderedPad&, const std::array<float, kStems>& gains, float gain);
struct Track { juce::String name; std::vector<NoteEvent> notes; };
bool writeMidi (const juce::File&, const std::vector<Track>&, double bpm, double lengthBeats);
}
