#include "Digger.h"

static const char* userAgent = "User-Agent: CrateSeven/1.0 (audio plugin)";

juce::var Digger::getJson (const juce::URL& url, const juce::String& headers, juce::String& error, const juce::String& site)
{
    int status = 0;
    auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                       .withExtraHeaders (juce::String (userAgent) + (headers.isEmpty() ? "" : "\r\n" + headers))
                                       .withConnectionTimeoutMs (15000).withNumRedirectsToFollow (5).withStatusCode (&status));
    if (in == nullptr)          { error = "Couldn't reach " + site + ". Check your internet connection."; return {}; }
    if (status == 401 || status == 403) { error = site + " didn't accept the request. Check your token in Settings."; return {}; }
    if (status == 429)          { error = site + " is limiting requests. Wait a minute, then dig again."; return {}; }
    if (status >= 400)          { error = site + " returned an error (" + juce::String (status) + "). Try again shortly."; return {}; }
    auto v = juce::JSON::parse (in->readEntireStreamAsString());
    if (! v.isObject()) error = site + " sent a reply that couldn't be read. Try again.";
    return v;
}

static juce::String text (const juce::var& v)     // archive.org fields may be a string or a list
{
    if (auto* a = v.getArray()) { juce::StringArray s; for (auto& x : *a) s.add (x.toString()); return s.joinIntoString (", "); }
    return v.toString();
}

juce::Array<RecordInfo> Digger::searchDiscogs (const DigFilter& f, juce::String& error, juce::Random& rng)
{
    juce::Array<RecordInfo> out;
    if (discogsToken.trim().isEmpty()) { error = "Discogs needs a free access token. Add yours in Settings."; return out; }
    const auto auth = "Authorization: Discogs token=" + discogsToken.trim();
    auto make = [&] (int page, int year)
    {
        juce::URL u (discogsBase + "/database/search");
        u = u.withParameter ("type", "release").withParameter ("per_page", "50").withParameter ("page", juce::String (page));
        if (f.style.isNotEmpty())   u = u.withParameter ("style", f.style);
        if (f.country.isNotEmpty()) u = u.withParameter ("country", f.country);
        if (f.text.isNotEmpty())    u = u.withParameter ("q", f.text);
        if (year > 0)               u = u.withParameter ("year", juce::String (year));
        return u;
    };
    // Discogs filters by a single year, so take a random one from the chosen range.
    int year = 0;
    const int thisYear = juce::Time::getCurrentTime().getYear();
    if (f.yearFrom > 0 || f.yearTo > 0)
    {
        const int a = f.yearFrom > 0 ? f.yearFrom : 1900, b = juce::jmax (a, f.yearTo > 0 ? f.yearTo : thisYear);
        year = a + rng.nextInt (b - a + 1);
    }
    auto first = getJson (make (1, year), auth, error, "Discogs");
    if (error.isNotEmpty()) return out;
    const int pages = juce::jlimit (1, 200, (int) first["pagination"]["pages"]);
    auto page = first;
    if (pages > 1 && f.text.isEmpty()) { juce::String e; auto p = getJson (make (1 + rng.nextInt (pages), year), auth, e, "Discogs"); if (e.isEmpty()) page = p; }

    juce::Array<RecordInfo> rest;
    if (auto* a = page["results"].getArray())
        for (auto& r : *a)
        {
            RecordInfo i; i.source = "Discogs"; i.id = r["id"].toString();
            const auto full = r["title"].toString();                             // "Artist - Title"
            i.artist = full.upToFirstOccurrenceOf (" - ", false, false); i.title = full.fromFirstOccurrenceOf (" - ", false, false);
            if (i.title.isEmpty()) { i.title = full; i.artist = {}; }
            i.year = r["year"].toString(); i.country = r["country"].toString(); i.style = text (r["style"]);
            i.have = r["community"]["have"]; i.want = r["community"]["want"];
            i.pageUrl = "https://www.discogs.com" + r["uri"].toString();
            const bool fits = f.rarity == 0 || (f.rarity == 1 ? i.have >= 500 : i.have < 100);
            (fits ? out : rest).add (i);
        }
    if (out.isEmpty()) out = rest;                                              // nothing matched the rarity on this page: show what there is
    for (int i = out.size(); --i > 0;) out.swap (i, rng.nextInt (i + 1));
    if (out.isEmpty()) error = "No records matched. Widen the years or clear a filter.";
    return out;
}

bool Digger::discogsDetails (RecordInfo& r, juce::String& error)
{
    auto v = getJson (juce::URL (discogsBase + "/releases/" + r.id), "Authorization: Discogs token=" + discogsToken.trim(), error, "Discogs");
    if (error.isNotEmpty()) return false;
    if (auto* a = v["videos"].getArray()) if (a->size() > 0) r.videoUrl = (*a)[0]["uri"].toString();
    return true;
}

juce::String Digger::licenceName (const juce::String& url)
{
    if (url.containsIgnoreCase ("publicdomain/zero")) return "CC0";
    if (url.containsIgnoreCase ("publicdomain")) return "Public domain";
    const auto p = url.fromFirstOccurrenceOf ("licenses/", false, true);
    if (p.isEmpty()) return "Licence not stated";
    return ("CC " + p.upToFirstOccurrenceOf ("/", false, false) + " " + p.fromFirstOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("/", false, false)).toUpperCase().trim();
}
bool Digger::isSampleSafe (const juce::String& url)
{
    if (url.containsIgnoreCase ("publicdomain")) return true;
    const auto code = url.fromFirstOccurrenceOf ("licenses/", false, true).upToFirstOccurrenceOf ("/", false, false).toLowerCase();
    return code.isNotEmpty() && ! code.contains ("nc") && ! code.contains ("nd");
}

juce::Array<RecordInfo> Digger::searchArchive (const DigFilter& f, juce::String& error, juce::Random& rng)
{
    juce::Array<RecordInfo> out;
    juce::String q = "mediatype:audio AND -collection:(podcasts OR librivoxaudio OR radio OR audio_bookspoetry OR audio_news OR audio_religion)";
    q << (f.sampleSafe ? " AND (licenseurl:*publicdomain* OR licenseurl:*licenses/by/* OR licenseurl:*licenses/by-sa/*)" : " AND licenseurl:*creativecommons*");
    if (f.style.isNotEmpty())  q << " AND subject:(\"" << f.style << "\")";
    if (f.text.isNotEmpty())   q << " AND (" << f.text.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ") << ")";
    if (f.yearFrom > 0 || f.yearTo > 0) q << " AND year:[" << (f.yearFrom > 0 ? f.yearFrom : 1900) << " TO " << (f.yearTo > 0 ? f.yearTo : 2100) << "]";
    if (f.rarity == 1) q << " AND downloads:[5000 TO 999999999]";
    if (f.rarity == 2) q << " AND downloads:[0 TO 1000]";
    auto make = [&] (int page)
    {
        juce::URL u (archiveBase + "/advancedsearch.php");
        u = u.withParameter ("q", q).withParameter ("rows", "50").withParameter ("page", juce::String (page)).withParameter ("output", "json");
        for (auto* k : { "identifier", "title", "creator", "year", "licenseurl", "subject", "downloads" }) u = u.withParameter ("fl[]", k);
        return u;
    };
    auto page = getJson (make (1), {}, error, "the Internet Archive");
    if (error.isNotEmpty()) return out;
    const int found = page["response"]["numFound"], pages = juce::jlimit (1, 200, (found + 49) / 50);
    if (pages > 1 && f.text.isEmpty()) { juce::String e; auto p = getJson (make (1 + rng.nextInt (pages)), {}, e, "the Internet Archive"); if (e.isEmpty()) page = p; }
    if (auto* a = page["response"]["docs"].getArray())
        for (auto& d : *a)
        {
            const auto lic = text (d["licenseurl"]);
            if (f.sampleSafe && ! isSampleSafe (lic)) continue;
            RecordInfo i; i.source = "Internet Archive"; i.id = d["identifier"].toString(); i.title = text (d["title"]); i.artist = text (d["creator"]);
            i.year = text (d["year"]); i.style = text (d["subject"]).substring (0, 60); i.licence = licenceName (lic); i.have = d["downloads"];
            i.pageUrl = "https://archive.org/details/" + i.id;
            out.add (i);
        }
    for (int i = out.size(); --i > 0;) out.swap (i, rng.nextInt (i + 1));
    if (out.isEmpty()) error = "No records matched. Widen the years or clear a filter.";
    return out;
}

static double seconds (const juce::String& s)      // "215.3" or "3:35"
{
    double t = 0; for (auto& p : juce::StringArray::fromTokens (s, ":", "")) t = t * 60 + p.getDoubleValue(); return t;
}

bool Digger::archiveDetails (RecordInfo& r, juce::String& error, juce::Random& rng)
{
    auto v = getJson (juce::URL (archiveBase + "/metadata/" + juce::URL::addEscapeChars (r.id, false)), {}, error, "the Internet Archive");
    if (error.isNotEmpty()) return false;
    juce::Array<juce::var> ok;
    if (auto* a = v["files"].getArray())
        for (auto& f : *a)
        {
            const auto name = f["name"].toString(); const double len = seconds (f["length"].toString()), size = f["size"].toString().getDoubleValue();
            if (! name.endsWithIgnoreCase (".mp3") && ! name.endsWithIgnoreCase (".ogg")) continue;
            if (size > 40.0e6 || (len > 0 && (len < 20 || len > 900))) continue;
            ok.add (f);
        }
    if (ok.isEmpty()) { error = "That record has no track that fits. Trying another may help."; return false; }
    const auto f = ok[rng.nextInt (ok.size())];
    r.audioUrl = archiveBase + "/download/" + juce::URL::addEscapeChars (r.id, false) + "/" + juce::URL::addEscapeChars (f["name"].toString(), false).replace ("%2F", "/");
    if (f["title"].toString().isNotEmpty()) { if (r.artist.isEmpty()) r.artist = r.title; r.title = f["title"].toString(); }
    return true;
}

bool Digger::download (RecordInfo& r, const juce::File& folder, juce::String& error, const std::function<bool (float)>& progress)
{
    folder.createDirectory();
    const auto ext = r.audioUrl.fromLastOccurrenceOf (".", true, false).substring (0, 5);
    auto name = juce::File::createLegalFileName (r.display()).substring (0, 80).trim();
    const auto dest = folder.getChildFile (name + " [" + juce::String::toHexString (r.audioUrl.hashCode()) + "]" + ext);
    if (dest.existsAsFile() && dest.getSize() > 50000) { r.file = dest; return true; }
    int status = 0;
    // The address is already escaped, so it must not be parsed for parameters.
    auto in = juce::URL::createWithoutParsing (r.audioUrl).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                 .withExtraHeaders (userAgent).withConnectionTimeoutMs (20000).withNumRedirectsToFollow (8).withStatusCode (&status));
    if (in == nullptr || status >= 400) { error = "The audio for that record couldn't be downloaded. Try the next one."; return false; }
    juce::TemporaryFile tmp (dest);
    {
        juce::FileOutputStream o (tmp.getFile()); if (! o.openedOk()) { error = "Can't write to " + folder.getFullPathName(); return false; }
        juce::HeapBlock<char> buf (65536); const auto total = in->getTotalLength(); juce::int64 done = 0;
        for (;;)
        {
            const int n = in->read (buf, 65536); if (n <= 0) break;
            o.write (buf, (size_t) n); done += n;
            if (! progress (total > 0 ? (float) ((double) done / (double) total) : 0.5f)) { error = "Cancelled."; return false; }
            if (done > 60 * 1024 * 1024) { error = "That file is too large."; return false; }
        }
        if (done < 20000 || (total > 0 && done < total)) { error = "The download was cut off. Try again."; return false; }
    }
    if (! tmp.overwriteTargetFileWithTemporary()) { error = "Can't write to " + folder.getFullPathName(); return false; }
    r.file = dest; return true;
}

juce::Array<RecordInfo> Digger::scanFolder (const juce::File& folder, juce::Random& rng)
{
    juce::Array<RecordInfo> out;
    for (const auto& e : juce::RangedDirectoryIterator (folder, true, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a"))
    {
        RecordInfo i; i.file = e.getFile(); i.source = "My folder"; i.id = i.file.getFullPathName();
        i.title = i.file.getFileNameWithoutExtension(); i.style = i.file.getParentDirectory().getFileName();
        out.add (i); if (out.size() >= 5000) break;
    }
    for (int i = out.size(); --i > 0;) out.swap (i, rng.nextInt (i + 1));
    return out;
}
