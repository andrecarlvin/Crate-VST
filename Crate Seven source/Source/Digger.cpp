#include "Digger.h"
#include "YouTube.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <map>
#include <thread>

static const char* userAgent = "User-Agent: CrateSeven/1.7 (audio plugin)";

juce::var Digger::getJson (const juce::URL& url, const juce::String& headers, juce::String& error, const juce::String& site)
{
    int status = 0;
    auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                       .withExtraHeaders (juce::String (userAgent) + (headers.isEmpty() ? "" : "\r\n" + headers))
                                       .withConnectionTimeoutMs (15000).withNumRedirectsToFollow (5).withStatusCode (&status));
    if (in == nullptr)          { error = "Couldn't reach " + site + ". Check your internet connection."; return {}; }
    if (status == 401 || status == 403) { error = site + " didn't accept the request. Check your token in Settings."; return {}; }
    if (status == 429)          { error = site + " is limiting requests. Wait a minute, then dig again."; return {}; }
    if (status == 404)          { error = "That page isn't on " + site + "."; return {}; }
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

juce::String Digger::cleanName (juce::String s)
{
    s = (s + " ").replace ("* ", " ").replace ("*,", ",");
    for (int at = 0; (at = s.indexOf (at, " (")) >= 0;)             // several artists can each have a number
    {
        const int end = s.indexOf (at, ")"); const auto n = end > 0 ? s.substring (at + 2, end) : juce::String();
        if (n.isNotEmpty() && n.length() < 5 && n.containsOnly ("0123456789")) s = s.substring (0, at) + s.substring (end + 1); else ++at;
    }
    s = s.trim();
    if (const int eq = s.indexOf (" = "); eq > 0 && s.substring (0, eq).equalsIgnoreCase (s.substring (eq + 3))) s = s.substring (0, eq);      // "Name = Name"
    if (s.endsWithIgnoreCase (", The")) s = "The " + s.dropLastCharacters (5);
    return s.trim();
}

DiscogsLink readDiscogsLink (const juce::String& typed)
{
    DiscogsLink l; auto t = typed.trim(); if (! t.startsWithIgnoreCase ("http://") && ! t.startsWithIgnoreCase ("https://")) t = "https://" + t;
    const juce::URL u (t.upToFirstOccurrenceOf ("#", false, false)); const auto host = u.getDomain().toLowerCase(); if (host != "discogs.com" && ! host.endsWith (".discogs.com")) return l;
    l.isLink = true; const auto path = juce::StringArray::fromTokens (u.getSubPath (false), "/", "");
    for (int i = 0; i < path.size(); ++i)                                       // may start with a language, and old links with the record's name
    {
        const auto n = path[i + 1].initialSectionContainingOnly ("0123456789");
        if ((path[i] == "release" || path[i] == "master") && n.isNotEmpty()) { l.record = (path[i] == "master" ? "m" : "") + n; return l; }
        l.isSearch = l.isSearch || path[i] == "search";
    }
    if (! l.isSearch) return l;

    const juce::StringArray same { "q", "title", "release_title", "artist", "anv", "label", "credit", "track", "catno", "barcode", "contributor", "submitter", "genre", "style", "country", "year", "format" };
    auto add = [&] (const juce::String& k, const juce::String& v) { const auto had = l.search[k]; l.search.set (k, had.isEmpty() ? v : had + "," + v); };
    juce::String decade; int number = 1, perPage = 25;
    for (int i = 0; i < u.getParameterNames().size(); ++i)
    {
        const auto name = u.getParameterNames()[i], value = u.getParameterValues()[i].trim(), plain = name.endsWith ("_exact") ? name.dropLastCharacters (6) : name; if (value.isEmpty()) continue;
        if (same.contains (plain)) add (plain, value);
        else if (plain == "decade") decade = value;
        else if (name == "sort") { l.search.set ("sort", value.upToFirstOccurrenceOf (",", false, false)); l.search.set ("sort_order", value.endsWith (",asc") ? "asc" : "desc"); }
        else if (name == "page") number = juce::jlimit (1, 400, value.getIntValue());
        else if (name == "limit") perPage = juce::jlimit (1, 250, value.getIntValue());
        else if (name.endsWith ("_exact")) add ("format", value);               // size, speed, channels and so on are all "format" to the API
    }
    if (const int y = decade.getIntValue(); y > 0 && l.search["year"].isEmpty()) l.search.set ("year", juce::String (y) + "-" + juce::String (y + 9));
    l.page = juce::jmin (100, (number - 1) * perPage / 100 + 1);                // we ask for 100 at a time; the API stops at 10,000
    return l;
}

juce::URL discogsPage (const DigFilter& f)
{
    if (const auto t = f.text.trim(); readDiscogsLink (t).isLink) return juce::URL (t.startsWithIgnoreCase ("http") ? t : "https://" + t);
    auto u = juce::URL ("https://www.discogs.com/search").withParameter ("type", "release");
    if (f.text.trim().isNotEmpty()) u = u.withParameter ("q", f.text.trim());
    if (f.style.isNotEmpty())       u = u.withParameter ("style_exact", f.style);
    if (f.country.isNotEmpty())     u = u.withParameter ("country_exact", f.country);
    if (f.yearFrom > 0 && f.yearTo == f.yearFrom + 9) u = u.withParameter ("decade", juce::String (f.yearFrom));      // the site can only pick one decade
    return u;
}

juce::Array<RecordInfo> Digger::searchDiscogs (const DigFilter& asked, juce::String& error, juce::Random& rng)
{
    juce::Array<RecordInfo> out; const auto words = asked.text.trim(); const auto link = readDiscogsLink (words);
    auto f = asked; if (link.isLink) f = {};                                    // the link brings its own filters
    if (discogsToken.trim().isEmpty()) { error = "Discogs needs a free access token. Add yours in Settings."; return out; }
    const auto auth = "Authorization: Discogs token=" + discogsToken.trim();
    auto make = [&] (int page, int year, const char* wordsField)
    {
        juce::URL u (discogsBase + "/database/search");
        if (link.isLink)
        {
            u = u.withParameter ("type", "release").withParameter ("per_page", "100").withParameter ("page", juce::String (link.page));
            for (auto& k : link.search.getAllKeys()) u = u.withParameter (k, link.search[k]);
            return u;
        }
        u = u.withParameter ("type", "release").withParameter ("per_page", words.isEmpty() ? "50" : "100").withParameter ("page", juce::String (page));
        if (f.style.isNotEmpty())   u = u.withParameter ("style", f.style);
        if (f.country.isNotEmpty()) u = u.withParameter ("country", f.country);
        if (words.isNotEmpty())     u = u.withParameter (wordsField, words);
        if (year > 0)               u = u.withParameter ("year", juce::String (year));
        return u;
    };
    const int thisYear = juce::Time::getCurrentTime().getYear(), first = f.yearFrom > 0 ? f.yearFrom : 1900, last = juce::jmax (first, f.yearTo > 0 ? juce::jmin (f.yearTo, thisYear) : thisYear);      // this decade isn't over
    const bool anyYear = f.yearFrom <= 0 && f.yearTo <= 0;
    // Discogs filters by a single year. Digging takes a random one from the range; a search looks at all of them and filters below.
    const int year = anyYear || words.isNotEmpty() ? 0 : first + rng.nextInt (last - first + 1);

    auto page = getJson (make (1, year, "q"), auth, error, "Discogs");
    if (error.isNotEmpty()) return out;
    if (words.isNotEmpty())
    {
        if (auto* a = page["results"].getArray(); ! link.isLink && (a == nullptr || a->isEmpty())) { page = getJson (make (1, 0, "track"), auth, error, "Discogs"); if (error.isNotEmpty()) return out; }
    }
    else if (const int pages = juce::jlimit (1, 200, (int) page["pagination"]["pages"]); pages > 1)
    {
        juce::String e; auto p = getJson (make (1 + rng.nextInt (pages), year, "q"), auth, e, "Discogs"); if (e.isEmpty()) page = p;
    }

    juce::Array<RecordInfo> rest; juce::StringArray albums;
    if (auto* a = page["results"].getArray())
        for (auto& r : *a)
        {
            RecordInfo i; i.source = "Discogs"; i.id = r["id"].toString(); i.release = i.id;
            const auto full = r["title"].toString();                             // "Artist - Title"
            i.artist = cleanName (full.upToFirstOccurrenceOf (" - ", false, false)); i.title = full.fromFirstOccurrenceOf (" - ", false, false).trim();
            if (i.title.isEmpty()) { i.title = full; i.artist = {}; }
            i.year = r["year"].toString(); i.country = r["country"].toString(); i.style = text (r["style"]);
            i.have = r["community"]["have"]; i.want = r["community"]["want"];
            i.pageUrl = "https://www.discogs.com" + r["uri"].toString();
            if (words.isNotEmpty())
            {
                if (! anyYear && (i.year.getIntValue() < first || i.year.getIntValue() > last)) continue;
                const auto album = r["master_id"].toString();                    // every pressing of an album shares this, so list it once
                if (album.getLargeIntValue() > 0 && ! albums.addIfNotAlreadyThere (album)) continue;
            }
            const bool fits = f.rarity == 0 || (f.rarity == 1 ? i.have >= 500 : i.have < 100);
            (fits ? out : rest).add (i);
        }
    if (out.isEmpty()) out = rest;                                              // nothing matched the rarity on this page: show what there is
    if (words.isEmpty()) for (int i = out.size(); --i > 0;) out.swap (i, rng.nextInt (i + 1));      // a search stays in Discogs's order, best match first
    if (words.isNotEmpty() && ! link.isLink)                                    // just an artist's name: their own records first, best known at the top
    {
        const auto who = yt::wordsOf (words); auto theirs = [&] (const RecordInfo& r) { return yt::wordsOf (r.artist) == who; };
        std::stable_sort (out.begin(), out.end(), [&] (const RecordInfo& a, const RecordInfo& b) { const bool x = theirs (a), y = theirs (b); return x != y ? x : x && a.have > b.have; });
    }
    if (out.isEmpty()) error = words.isEmpty() ? "No records matched. Widen the years or clear a filter." : "Nothing on Discogs matched. Try fewer words, or clear the filters.";
    return out;
}

static juce::String artistNames (const juce::var& v)
{
    juce::String s;
    if (auto* a = v.getArray())
        for (int i = 0; i < a->size(); ++i)
        {
            const auto& x = a->getReference (i); s << Digger::cleanName (x["name"].toString());
            if (i + 1 < a->size()) { const auto j = x["join"].toString().trim(); s << (j.isEmpty() || j == "," ? juce::String (", ") : " " + j + " "); }
        }
    return s;
}

static int clock (const juce::String& s)       // "3:45" or "1:02:03" in seconds, 0 if not given
{
    int t = 0; for (auto& p : juce::StringArray::fromTokens (s, ":", "")) t = t * 60 + p.getIntValue(); return t;
}

bool Digger::discogsDetails (RecordInfo& r, juce::String& error, juce::Array<RecordInfo>* tracks)
{
    if (discogsToken.trim().isEmpty()) { error = "Discogs needs a free access token. Add yours in Settings."; return false; }
    const auto auth = "Authorization: Discogs token=" + discogsToken.trim();
    if (r.id.startsWith ("m")) { const auto m = getJson (juce::URL (discogsBase + "/masters/" + r.id.substring (1)), auth, error, "Discogs"); if (error.isNotEmpty()) return false; r.id = r.release = m["main_release"].toString(); }
    auto v = getJson (juce::URL (discogsBase + "/releases/" + r.id), auth, error, "Discogs");
    if (error.isNotEmpty()) return false;
    if (r.title.isEmpty())                                                      // opened from a link, so nothing is known yet
    {
        r.title = v["title"].toString(); r.artist = artistNames (v["artists"]); r.country = v["country"].toString(); r.style = text (v["styles"]); r.pageUrl = v["uri"].toString();
        if ((int) v["year"] > 0) r.year = v["year"].toString();
        r.have = v["community"]["have"]; r.want = v["community"]["want"];
    }
    if (auto* a = v["videos"].getArray())
        for (auto& x : *a)
        {
            const auto link = x["uri"].toString(); if (r.videoUrl.isEmpty()) r.videoUrl = link;
            if (const auto id = yt::videoId (link); id.isNotEmpty()) { VideoRef ref; ref.id = id; ref.title = x["title"].toString(); ref.seconds = x["duration"]; r.videos.add (ref); }
        }
    if (tracks == nullptr) return true;

    const auto albumArtist = artistNames (v["artists"]);
    std::function<void (const juce::var&)> list = [&] (const juce::var& songs)
    {
        if (auto* a = songs.getArray())
            for (auto& x : *a)
            {
                if (x["sub_tracks"].isArray()) { list (x["sub_tracks"]); continue; }
                const auto kind = x["type_"].toString(), title = x["title"].toString().trim(); if (title.isEmpty() || (kind.isNotEmpty() && kind != "track")) continue;
                RecordInfo t = r; t.source = "Discogs song"; t.title = title; t.release = r.id; t.seconds = clock (x["duration"].toString()); t.have = t.want = 0; t.videoUrl = {};
                const auto own = artistNames (x["artists"]); t.artist = own.isNotEmpty() ? own : albumArtist.isNotEmpty() ? albumArtist : r.artist;
                t.id = r.id + "/" + juce::String (tracks->size() + 1);
                tracks->add (t);
            }
    };
    list (v["tracklist"]); return true;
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

// Every song under a folder, until `use` returns false. Ten times faster than JUCE's folder iterator on a big library.
static bool eachSong (const juce::File& folder, const std::function<bool (RecordInfo&, const std::filesystem::path&)>& use)
{
    namespace fs = std::filesystem; const juce::StringArray kinds { ".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3", ".m4a" }; std::error_code e, skip;
    for (fs::recursive_directory_iterator i (fs::u8path (folder.getFullPathName().toStdString()), fs::directory_options::skip_permission_denied, e), end; ! e && i != end; i.increment (e))
    {
        const auto path = juce::String::fromUTF8 (i->path().u8string().c_str()); if (! kinds.contains (path.fromLastOccurrenceOf (".", true, false), true) || ! i->is_regular_file (skip)) continue;
        RecordInfo r; r.file = juce::File (path); if (r.file.getFileName().startsWith ("._")) continue;
        r.source = "My folder"; r.id = path; r.title = r.file.getFileNameWithoutExtension(); r.style = r.file.getParentDirectory().getFileName(); if (! use (r, i->path())) return false;
    }
    return true;
}

juce::Array<RecordInfo> Digger::scanFolder (const juce::File& folder, juce::Random& rng)
{
    juce::Array<RecordInfo> out;
    eachSong (folder, [&] (RecordInfo& r, const std::filesystem::path&) { out.add (r); return out.size() < 5000; });
    for (int i = out.size(); --i > 0;) out.swap (i, rng.nextInt (i + 1));
    return out;
}

// ---------------------------------------------------------------- tempo and key search
int parseKey (const juce::String& typed)
{
    const auto t = typed.trim().replace (juce::String::fromUTF8 ("\xe2\x99\xaf"), "#").replace (juce::String::fromUTF8 ("\xe2\x99\xad"), "b"); if (t.isEmpty()) return -1;
    if (juce::CharacterFunctions::isDigit (t[0]))                                                // "8A" on the key wheel, or "1m"/"1d" as Traktor writes it
    {
        const int hour = t.getIntValue(); const auto side = t.trimCharactersAtStart ("0123456789"); if (hour < 1 || hour > 12 || side.length() != 1) return -1;
        const auto c = juce::CharacterFunctions::toLowerCase (side[0]); const bool open = c == 'm' || c == 'd'; if (! open && c != 'a' && c != 'b') return -1;
        const int h = open ? (hour + 6) % 12 + 1 : hour, from = c == 'a' || c == 'm' ? 12 : 0; for (int k = from; k < from + 12; ++k) if (wheelHour (k) == h) return k; return -1;
    }
    static const int notes[7] { 9, 11, 0, 2, 4, 5, 7 }; if (t[0] < 'A' || t[0] > 'G') return -1;
    int k = notes[t[0] - 'A']; auto rest = t.substring (1); if (rest.startsWith ("#")) { ++k; rest = rest.substring (1); } else if (rest.startsWith ("b")) { k += 11; rest = rest.substring (1); }
    k %= 12; rest = rest.trim(); if (rest.isEmpty() || rest == "M" || rest.equalsIgnoreCase ("maj") || rest.equalsIgnoreCase ("major")) return k;
    return rest == "m" || rest.equalsIgnoreCase ("min") || rest.equalsIgnoreCase ("minor") ? k + 12 : -1;
}

void readSearch (const juce::String& typed, DigFilter& f)
{
    auto words = juce::StringArray::fromTokens (typed.replaceCharacter (',', ' '), true); words.removeEmptyStrings(); juce::StringArray rest, unsure;
    auto tempo = [&] (const juce::String& w) { const auto a = w.upToFirstOccurrenceOf ("-", false, false), b = w.fromFirstOccurrenceOf ("-", false, false); const char* digits = "0123456789."; if (a.isEmpty() || ! a.containsOnly (digits) || ! b.containsOnly (digits)) return false; const double x = a.getDoubleValue(), y = b.isEmpty() ? x : b.getDoubleValue(); if (x < 40 || y > 220 || y < x) return false; f.bpmFrom = b.isEmpty() ? x * 0.97 : x; f.bpmTo = b.isEmpty() ? x * 1.03 : y; return true; };
    for (int i = 0; i < words.size(); ++i)
    {
        const auto w = words[i], next = words[i + 1]; const bool mode = next.equalsIgnoreCase ("minor") || next.equalsIgnoreCase ("major") || next.equalsIgnoreCase ("min") || next.equalsIgnoreCase ("maj");
        if (next.equalsIgnoreCase ("bpm") && tempo (w)) { ++i; continue; }
        if (w.endsWithIgnoreCase ("bpm") && tempo (w.dropLastCharacters (3))) continue;
        if (const int k = mode ? parseKey (w + " " + next) : w.length() > 1 ? parseKey (w) : -1; k >= 0) { f.keys.addIfNotAlreadyThere (k); if (mode) ++i; continue; }
        if (parseKey (w) >= 0 || w.containsOnly ("0123456789.-")) unsure.add (w); else rest.add (w);
    }
    for (auto& w : unsure) { const int k = parseKey (w); if (! rest.isEmpty()) rest.add (w); else if (k >= 0) f.keys.addIfNotAlreadyThere (k); else if (! tempo (w)) rest.add (w); }      // "A" or "50" next to other words is part of a name
    f.text = rest.joinIntoString (" ");
}

static juce::String tagText (const juce::uint8* d, int n)
{
    if (n < 2) return {}; const auto* c = reinterpret_cast<const char*> (d + 1); --n;
    if (d[0] == 1 || d[0] == 2) { juce::String s; bool big = d[0] == 2; int i = 0; if (n >= 2 && d[1] == 0xff && d[2] == 0xfe) i = 2; else if (n >= 2 && d[1] == 0xfe && d[2] == 0xff) { big = true; i = 2; } for (; i + 1 < n; i += 2) { const auto u = (juce::juce_wchar) (big ? d[1 + i] << 8 | d[2 + i] : d[2 + i] << 8 | d[1 + i]); if (u == 0) break; s << u; } return s.trim(); }
    if (d[0] == 3) return juce::String::fromUTF8 (c, (int) strnlen (c, (size_t) n)).trim();
    juce::String s; for (int i = 0; i < n && c[i] != 0; ++i) s << (juce::juce_wchar) (juce::uint8) c[i]; return s.trim();
}

bool Digger::readTags (const juce::File& file, RecordInfo& r)
{
    juce::FileInputStream in (file); if (! in.openedOk()) return false;
    auto use = [&] (const juce::String& name, const juce::String& v)
    {
        if (v.isEmpty()) return;
        if (name == "TIT2" || name == "TT2" || name == "TITLE") r.title = v; else if (name == "TPE1" || name == "TP1" || name == "ARTIST") r.artist = v;
        else if (name == "TBPM" || name == "TBP" || name == "BPM") { const double b = v.getDoubleValue(); if (b >= 40 && b <= 220) r.bpm = b; }
        else if (name == "TKEY" || name == "TKE" || name == "INITIALKEY") r.key = parseKey (v);
    };
    juce::uint8 h[12] {}; if (in.read (h, 12) != 12) return false;
    if (memcmp (h, "fLaC", 4) == 0)
    {
        in.setPosition (4);
        for (bool last = false; ! last && ! in.isExhausted();)
        {
            juce::uint8 b[4]; if (in.read (b, 4) != 4) break; last = (b[0] & 0x80) != 0; const int size = b[1] << 16 | b[2] << 8 | b[3]; const auto end = in.getPosition() + size;
            if ((b[0] & 0x7f) == 4 && size < 1 << 22) { const int vendor = juce::jlimit (0, size, in.readInt()); in.skipNextBytes (vendor); const int count = in.readInt(); for (int i = 0; i < count && in.getPosition() < end; ++i) { const int len = in.readInt(); if (len < 0 || in.getPosition() + len > end) break; if (len > 2000) { in.skipNextBytes (len); continue; } juce::MemoryBlock m; in.readIntoMemoryBlock (m, len); const auto s = m.toString(); use (s.upToFirstOccurrenceOf ("=", false, false).toUpperCase(), s.fromFirstOccurrenceOf ("=", false, false).trim()); } return true; }
            in.setPosition (end);
        }
        return true;
    }
    juce::int64 at = 0;
    if (memcmp (h, "FORM", 4) == 0)                                                              // AIFF keeps its ID3 tag in a chunk
    {
        at = -1; for (juce::int64 p = 12; p + 8 < in.getTotalLength();) { in.setPosition (p); char id[4]; if (in.read (id, 4) != 4) break; const auto size = (juce::uint32) in.readIntBigEndian(); if (memcmp (id, "ID3", 3) == 0) { at = p + 8; break; } p += 8 + (juce::int64) size + (size & 1); }
        if (at < 0) return true;
    }
    in.setPosition (at); if (in.read (h, 10) != 10 || memcmp (h, "ID3", 3) != 0) return true;
    auto seven = [] (const juce::uint8* b) { return (b[0] & 127) << 21 | (b[1] & 127) << 14 | (b[2] & 127) << 7 | (b[3] & 127); };
    const int version = h[3], head = version == 2 ? 6 : 10; const auto end = at + 10 + seven (h + 6);
    if (version > 2 && (h[5] & 0x40)) { juce::uint8 b[4]; if (in.read (b, 4) != 4) return true; in.skipNextBytes (version == 4 ? seven (b) - 4 : (int) (b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3])); }
    while (in.getPosition() + head < end)
    {
        juce::uint8 b[10]; if (in.read (b, head) != head || b[0] == 0) break;
        const int size = version == 2 ? b[3] << 16 | b[4] << 8 | b[5] : version == 4 ? seven (b + 4) : (int) ((juce::uint32) b[4] << 24 | (juce::uint32) b[5] << 16 | (juce::uint32) b[6] << 8 | b[7]); if (size < 0 || in.getPosition() + size > end) break;
        if (b[0] == 'T' && size < 4000) { juce::HeapBlock<juce::uint8> t ((size_t) juce::jmax (1, size)); if (in.read (t, size) != size) break; use (juce::String (reinterpret_cast<const char*> (b), version == 2 ? 3 : 4), tagText (t, size)); } else in.skipNextBytes (size);
    }
    return true;
}

// One line per song: path, when it last changed, tempo, key, title, artist.
static std::map<juce::String, juce::StringArray> loadIndex (const juce::File& f)
{
    std::map<juce::String, juce::StringArray> m; juce::StringArray lines; f.readLines (lines);
    for (auto& l : lines) if (auto t = juce::StringArray::fromTokens (l, "\t", ""); t.size() == 6) m[t[0].convertToPrecomposedUnicode()] = t;      // the same accented name can be spelled two ways
    return m;
}
static juce::StringArray indexLine (const RecordInfo& r, const juce::String& changed) { auto flat = [] (const juce::String& s) { return s.replaceCharacters ("\t\r\n", "   "); }; return { r.file.getFullPathName(), changed, juce::String (r.bpm, 2), juce::String (r.key), flat (r.title), flat (r.artist) }; }
static juce::CriticalSection indexLock;
static juce::String changedAt (const std::filesystem::path& p) { std::error_code e; const auto t = std::filesystem::last_write_time (p, e); return e ? juce::String ("0") : juce::String ((juce::int64) std::chrono::duration_cast<std::chrono::seconds> (t.time_since_epoch()).count()); }

void Digger::remember (const juce::File& index, const RecordInfo& r)
{
    if (! r.file.existsAsFile() || r.file.getFullPathName().containsAnyOf ("\t\r\n")) return;
    const juce::ScopedLock l (indexLock); index.getParentDirectory().createDirectory(); index.appendText (indexLine (r, changedAt (std::filesystem::u8path (r.file.getFullPathName().toStdString()))).joinIntoString ("\t") + "\n", false, false, "\n");      // a later line wins
}

juce::Array<RecordInfo> Digger::searchFolder (const juce::File& folder, const juce::File& index, const DigFilter& f, const std::function<bool (int)>& keepGoing)
{
    std::map<juce::String, juce::StringArray> known; { const juce::ScopedLock l (indexLock); known = loadIndex (index); }
    std::vector<RecordInfo> songs; std::vector<juce::String> changed; std::vector<size_t> fresh;
    if (! eachSong (folder, [&] (RecordInfo& r, const std::filesystem::path& p)
    {
        if (r.id.containsAnyOf ("\t\r\n")) return true;
        changed.push_back (changedAt (p));
        if (const auto it = known.find (r.id.convertToPrecomposedUnicode()); it != known.end() && it->second[1] == changed.back()) { const auto& t = it->second; r.bpm = t[2].getDoubleValue(); r.key = juce::jlimit (-1, 23, t[3].getIntValue()); r.title = t[4]; r.artist = t[5]; }
        else fresh.push_back (songs.size());
        songs.push_back (r); return songs.size() % 1000 != 0 || keepGoing ((int) songs.size());
    })) return {};

    std::atomic<size_t> next { 0 }; std::atomic<bool> stopped { false }; std::vector<char> read (songs.size(), 0); std::vector<std::thread> readers;
    for (int k = 0; k < 6 && ! fresh.empty(); ++k) readers.emplace_back ([&] { for (size_t i; ! stopped && (i = next++) < fresh.size();) { readTags (songs[fresh[i]].file, songs[fresh[i]]); read[fresh[i]] = 1; } });
    while (! readers.empty() && ! stopped && next < fresh.size()) { if (! keepGoing ((int) (songs.size() - fresh.size() + juce::jmin (next.load(), fresh.size())))) stopped = true; juce::Thread::sleep (50); }
    for (auto& t : readers) t.join();
    juce::String added; for (auto i : fresh) if (read[i]) added << indexLine (songs[i], changed[i]).joinIntoString ("\t") << "\n";
    if (added.isNotEmpty()) { const juce::ScopedLock l (indexLock); index.getParentDirectory().createDirectory(); index.appendText (added, false, false, "\n"); }

    juce::Array<RecordInfo> out; const auto words = yt::wordsOf (f.text);
    for (auto& r : songs)
    {
        if (! f.keys.isEmpty()) { bool fits = false; for (auto k : f.keys) fits = fits || keyDistance (r.key, k) < 2; if (! fits) continue; }
        if (f.bpmTo > 0) { bool fits = false; for (double x : { 1.0, 2.0, 0.5 }) fits = fits || (r.bpm * x >= f.bpmFrom && r.bpm * x <= f.bpmTo); if (! fits) continue; }
        if (! words.isEmpty()) { const auto has = yt::wordsOf (r.title + " " + r.artist + " " + r.file.getFileNameWithoutExtension() + " " + r.style); bool all = true; for (auto& w : words) all = all && has.contains (w); if (! all) continue; }
        out.add (r);
    }
    if (stopped) return {};
    const double middle = 0.5 * (f.bpmFrom + f.bpmTo); auto rank = [&] (const RecordInfo& r) { int k = 2; for (auto x : f.keys) k = juce::jmin (k, keyDistance (r.key, x)); return (f.keys.isEmpty() ? 0 : k) * 1000.0 + (f.bpmTo > 0 ? juce::jmin (500.0, std::abs (r.bpm - middle)) : 0); };      // same key first, then the closest tempo
    std::stable_sort (out.begin(), out.end(), [&] (const RecordInfo& a, const RecordInfo& b) { return rank (a) < rank (b); });
    if (out.size() > 500) out.removeRange (500, out.size() - 500);
    return out;
}
