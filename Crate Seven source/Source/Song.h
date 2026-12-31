#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <memory>
#include <vector>

// Shared data types. Everything decoded lives at 44.1 kHz stereo, 16-bit, to keep memory reasonable.
constexpr int    kPads   = 7;
constexpr int    kStems  = 4;
constexpr double kSongSR = 44100.0;
enum Stem { Vocals = 0, Drums, Bass, Music };
inline const char* stemName (int s) { static const char* n[] { "Vocals", "Drums", "Bass", "Music" }; return n[s]; }
// Keys are 0-11 for C major to B major, then 12-23 for C minor to B minor. -1 = not known.
inline juce::String keyName (int key)
{
    static const char* n[] { "C","Db","D","Eb","E","F","F#","G","Ab","A","Bb","B", "Cm","C#m","Dm","Ebm","Em","Fm","F#m","Gm","G#m","Am","Bbm","Bm" };
    return key >= 0 && key < 24 ? n[key] : "";
}
inline int wheelHour (int key) { return 7 * ((key < 12 ? key + 9 : key - 12) + 4) % 12 + 1; }                  // place on the DJ key wheel, 1-12
inline juce::String wheelName (int key) { return key < 0 ? juce::String() : juce::String (wheelHour (key)) + (key < 12 ? "B" : "A"); }
inline int keyDistance (int a, int b)          // 0 same key, 1 mixes well (relative key, or a fifth away), 2 clashes
{
    if (a < 0 || b < 0) return 2; if (a == b) return 0;
    const int d = (wheelHour (a) - wheelHour (b) + 12) % 12; return (a < 12) == (b < 12) ? (d == 1 || d == 11 ? 1 : 2) : (d == 0 ? 1 : 2);
}
int parseKey (const juce::String&);            // "Am", "F# minor", "Bb", "8A". -1 if it isn't a key
inline const char* noteName (int k) { static const char* n[] { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }; return n[((k % 12) + 12) % 12]; }

struct Pcm
{
    std::vector<float> d;                    // interleaved stereo
    double fileSeconds = 0;                  // the whole file, which can be longer than what is kept here
    int frames() const { return (int) (d.size() / 2); }
    float get (int ch, int i) const { return (i < 0 || i >= frames()) ? 0.0f : d[(size_t) i * 2 + (size_t) ch]; }
};
using PcmPtr = std::shared_ptr<Pcm>;

struct VideoRef { juce::String id, title, channel; int seconds = 0; bool official = false; juce::File details; };   // details: what YouTube said about it, so it needn't be asked again; official: the label's own upload on YouTube Music

struct RecordInfo
{
    juce::String title, artist, year, country, style, licence, pageUrl, audioUrl, videoUrl, source, id;
    juce::String release;                         // Discogs release number, if the song was picked from one
    int have = 0, want = 0, seconds = 0;
    double bpm = 0; int key = -1;                 // 0 and -1 = not known
    bool missing = false;                         // looked for on YouTube, and not there
    juce::Array<VideoRef> videos;                 // places to get it from, best first. Not saved.
    juce::File file;
    juce::String display() const { return artist.isNotEmpty() ? artist + juce::String::fromUTF8 (" \xe2\x80\x93 ") + title : title; }

    juce::ValueTree toTree() const
    {
        juce::ValueTree t ("RECORD");
        t.setProperty ("title", title, nullptr).setProperty ("artist", artist, nullptr).setProperty ("year", year, nullptr)
         .setProperty ("country", country, nullptr).setProperty ("style", style, nullptr).setProperty ("licence", licence, nullptr)
         .setProperty ("page", pageUrl, nullptr).setProperty ("audio", audioUrl, nullptr).setProperty ("video", videoUrl, nullptr)
         .setProperty ("source", source, nullptr).setProperty ("id", id, nullptr).setProperty ("release", release, nullptr).setProperty ("bpm", bpm, nullptr).setProperty ("key", key, nullptr).setProperty ("file", file.getFullPathName(), nullptr);
        return t;
    }
    static RecordInfo fromTree (const juce::ValueTree& t)
    {
        RecordInfo r;
        r.title = t["title"]; r.artist = t["artist"]; r.year = t["year"]; r.country = t["country"]; r.style = t["style"];
        r.licence = t["licence"]; r.pageUrl = t["page"]; r.audioUrl = t["audio"]; r.videoUrl = t["video"];
        r.source = t["source"]; r.id = t["id"]; r.release = t["release"]; r.bpm = t["bpm"]; r.key = juce::jlimit (-1, 23, (int) t.getProperty ("key", -1));
        auto f = t["file"].toString();
        if (juce::File::isAbsolutePath (f)) r.file = juce::File (f);
        return r;
    }
};

struct BeatFeature { float level = 0, flux = 0; std::array<float, 12> chroma {}; };

struct Analysis
{
    std::vector<double> beats;               // seconds
    double bpm = 120.0;
    int    downbeat = 0;                     // index of the first bar line
    int    beatsPerBar = 4;                  // 3 or 4
    int    key = 0; bool minor = false;
    int    keyIndex() const { return key + (minor ? 12 : 0); }
    std::vector<BeatFeature> features;       // one per beat

    double timeOfBeat (double b) const
    {
        if (beats.size() < 2) return b * 60.0 / bpm;
        const int n = (int) beats.size();
        const int i = juce::jlimit (0, n - 2, (int) std::floor (b));
        return beats[(size_t) i] + (b - i) * (beats[(size_t) i + 1] - beats[(size_t) i]);
    }
    double beatOfTime (double t) const
    {
        if (beats.size() < 2) return t * bpm / 60.0;
        auto it = std::upper_bound (beats.begin(), beats.end(), t);
        const int i = juce::jlimit (0, (int) beats.size() - 2, (int) (it - beats.begin()) - 1);
        return i + (t - beats[(size_t) i]) / (beats[(size_t) i + 1] - beats[(size_t) i]);
    }
};

struct Song
{
    RecordInfo info;
    PcmPtr full;
    std::array<PcmPtr, kStems> stems;
    bool hasStems = false, neuralStems = false, bestStems = false, fastStems = false;
    std::vector<std::pair<double, double>> ready; int readyQuality = 0;      // seconds that already have better stems while the rest is still being made
    std::shared_ptr<const Analysis> an;
    std::vector<float> overview;             // peak per column
    int frames() const { return full ? full->frames() : 0; }
    double seconds() const { return frames() / kSongSR; }
    int stemQuality (double from, double to) const    // 0 not split, 1 quick, 2 studio, 3 finest, 4 fast (between quick and studio)
    {
        from = juce::jmax (0.0, from); to = juce::jmin (seconds(), to);
        for (auto& r : ready) if (from >= r.first && to <= r.second) return readyQuality;
        return hasStems ? (bestStems ? 3 : neuralStems ? 2 : fastStems ? 4 : 1) : 0;
    }
};
using SongPtr = std::shared_ptr<const Song>;

struct PadSpec
{
    enum Kind { Loop, Break, Wild };
    double startBeat = 0, beats = 4;
    float  gainDb = 0; int semis = 0; bool reverse = false; int stemMask = 15; int kind = Loop;

    juce::ValueTree toTree() const
    {
        juce::ValueTree t ("PAD");
        t.setProperty ("start", startBeat, nullptr).setProperty ("beats", beats, nullptr).setProperty ("gain", gainDb, nullptr)
         .setProperty ("semis", semis, nullptr).setProperty ("rev", reverse, nullptr).setProperty ("mask", stemMask, nullptr).setProperty ("kind", kind, nullptr);
        return t;
    }
    static PadSpec fromTree (const juce::ValueTree& t)
    {
        PadSpec p;
        p.startBeat = t.getProperty ("start", 0.0); p.beats = juce::jlimit (0.25, 64.0, (double) t.getProperty ("beats", 4.0));
        p.gainDb = t.getProperty ("gain", 0.0f); p.semis = t.getProperty ("semis", 0); p.reverse = t.getProperty ("rev", false);
        p.stemMask = t.getProperty ("mask", 15); p.kind = t.getProperty ("kind", 0);
        return p;
    }
};
using Pads = std::array<PadSpec, kPads>;

// A chop rendered at the project's tempo, pitch and sample rate.
struct RenderedPad
{
    std::array<juce::AudioBuffer<float>, kStems> stem;   // when !split, only stem[0] is used and holds the full mix
    bool split = false;
    int  length = 0, tail = 0;                           // loop length, plus extra samples used to crossfade the loop point
    double beats = 4, sampleRate = 44100;
    juce::String key;
};
using RenderedPtr = std::shared_ptr<const RenderedPad>;

struct NoteEvent { double beat = 0, length = 0.25; int note = 60; float vel = 0.8f; int channel = 1; };
