#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

// Decodes the Opus audio in a .webm file and saves it as 24-bit FLAC, using the decoder built into macOS.
// Opus is the fullest-sounding stream YouTube offers, but audio file readers can't open it in a .webm.
namespace webm
{
bool canDecode();                                                // false on Windows and Linux
bool toFlac (const juce::File& webmFile, const juce::File& flacFile, const std::function<bool()>& shouldStop);
}
