#pragma once
#include "Song.h"
#include <functional>

struct DigFilter
{
    juce::String style, country, text;
    int yearFrom = 0, yearTo = 0;                 // 0 = any
    int rarity = 0;                               // 0 any, 1 hits, 2 obscure
    double bpmFrom = 0, bpmTo = 0;                // 0 = any. My folder only.
    juce::Array<int> keys;                        // empty = any. My folder only.
    bool sampleSafe = true;                       // archive only: skip licences that forbid remixing or commercial use
};

// Reads what someone typed into the My folder box: "120 Am", "8A", "90-100 bpm soul". Whatever isn't a tempo or key stays in f.text.
void readSearch (const juce::String& typed, DigFilter&);

// A link copied from discogs.com: a search with its filters, or one record.
struct DiscogsLink
{
    bool isLink = false;                          // it points at discogs.com
    bool isSearch = false; juce::StringPairArray search; int page = 1;      // what to ask the Discogs API for
    juce::String record;                          // a release number, or "m" and a master number
};
DiscogsLink readDiscogsLink (const juce::String&);
juce::URL discogsPage (const DigFilter&);         // the same search on the website

// All calls block; run them off the message thread.
class Digger
{
public:
    juce::String discogsToken;
    juce::String discogsBase { "https://api.discogs.com" }, archiveBase { "https://archive.org" };

    juce::Array<RecordInfo> searchDiscogs (const DigFilter&, juce::String& error, juce::Random&);
    bool discogsDetails (RecordInfo&, juce::String& error, juce::Array<RecordInfo>* tracks = nullptr);   // fills in the video links, and lists the songs
    static juce::String cleanName (juce::String);                                 // "Nirvana (2)*" is how Discogs writes the second Nirvana
    juce::Array<RecordInfo> searchArchive (const DigFilter&, juce::String& error, juce::Random&);
    bool archiveDetails (RecordInfo&, juce::String& error, juce::Random&);        // picks a track and its audio link
    bool download (RecordInfo&, const juce::File& folder, juce::String& error, const std::function<bool (float)>&);
    static juce::Array<RecordInfo> scanFolder (const juce::File&, juce::Random&);

    // Songs in a folder that match, best first. Tempo and key come from each file's tags, or from the plugin once it has loaded the song.
    // What it reads is remembered in `index`, so only the first search of a big folder is slow. keepGoing gets how many files were looked at.
    static juce::Array<RecordInfo> searchFolder (const juce::File& folder, const juce::File& index, const DigFilter&, const std::function<bool (int)>& keepGoing);
    static void remember (const juce::File& index, const RecordInfo&);
    static bool readTags (const juce::File&, RecordInfo&);                        // ID3 (MP3, AIFF) and FLAC

    static juce::String licenceName (const juce::String& url);
    static bool isSampleSafe (const juce::String& url);

private:
    juce::var getJson (const juce::URL&, const juce::String& headers, juce::String& error, const juce::String& site);
};
