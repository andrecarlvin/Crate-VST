#pragma once
#include "Song.h"
#include <functional>

struct DigFilter
{
    juce::String style, country, text;
    int yearFrom = 0, yearTo = 0;                 // 0 = any
    int rarity = 0;                               // 0 any, 1 hits, 2 obscure
    bool sampleSafe = true;                       // archive only: skip licences that forbid remixing or commercial use
};

// All calls block; run them off the message thread.
class Digger
{
public:
    juce::String discogsToken;
    juce::String discogsBase { "https://api.discogs.com" }, archiveBase { "https://archive.org" };

    juce::Array<RecordInfo> searchDiscogs (const DigFilter&, juce::String& error, juce::Random&);
    bool discogsDetails (RecordInfo&, juce::String& error);                       // fills in the video link
    juce::Array<RecordInfo> searchArchive (const DigFilter&, juce::String& error, juce::Random&);
    bool archiveDetails (RecordInfo&, juce::String& error, juce::Random&);        // picks a track and its audio link
    bool download (RecordInfo&, const juce::File& folder, juce::String& error, const std::function<bool (float)>&);
    static juce::Array<RecordInfo> scanFolder (const juce::File&, juce::Random&);

    static juce::String licenceName (const juce::String& url);
    static bool isSampleSafe (const juce::String& url);

private:
    juce::var getJson (const juce::URL&, const juce::String& headers, juce::String& error, const juce::String& site);
};
