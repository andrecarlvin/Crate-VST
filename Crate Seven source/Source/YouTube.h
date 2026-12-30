#pragma once
#include "Song.h"
#include <functional>

// Finds and grabs audio from YouTube with yt-dlp, a separate free program that runs on this computer.
// It is installed separately (see Scripts/); the plugin finds it and uses it if it is there.
// All calls except the parsers block; run them off the message thread.
namespace yt
{
constexpr int kMaxSeconds = 900;

juce::File findYtDlp();                                          // empty if not installed
bool looksLikeLink (const juce::String&);
juce::String videoId (const juce::String& link);                 // empty unless it is a link to one YouTube video
juce::String pageFor (const juce::String& id);
RecordInfo recordFor (const juce::String& id);

juce::Array<RecordInfo> search (const juce::String& words, juce::String& error, const std::function<bool()>& shouldStop);

// Finds one song. Returns the matches worth trying, best first; empty if nothing is close enough.
// The song's title, artist and seconds (0 if unknown) say what to look for; song.videos can suggest some to consider.
juce::Array<VideoRef> findSong (const RecordInfo& song, juce::String& error, const std::function<bool()>& shouldStop, bool officialOnly = false);
juce::StringArray wordsOf (const juce::String&);                 // lower case, without accents or punctuation
double matchScore (const VideoRef&, const RecordInfo& song);     // 0 or less: not the same recording

// Saves the best stereo audio YouTube has: Opus kept as FLAC on a Mac, otherwise AAC.
// details can be a VideoRef's, which saves several seconds.
bool grab (RecordInfo&, const juce::File& folder, juce::String& error, const std::function<bool (float)>& progress, const juce::File& details = {});
}
