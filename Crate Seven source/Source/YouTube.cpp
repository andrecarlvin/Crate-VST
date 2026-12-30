#include "YouTube.h"
#include "HqStems.h"
#include "WebmOpus.h"
#include <algorithm>
#include <map>

namespace yt
{
static const char* setupHint = "YouTube needs a one-time setup. Run \"YouTube setup\" in the Scripts folder.";

juce::File findYtDlp()
{
    juce::Array<juce::File> tries;
   #if JUCE_WINDOWS
    const juce::String exe ("yt-dlp.exe"); const char* sep = ";";
    tries.add (hq::homeFolder().getChildFile ("yt-dlp").getChildFile (exe));
   #else
    const juce::String exe ("yt-dlp"); const char* sep = ":";
    tries.add (hq::homeFolder().getChildFile ("yt-dlp/yt-dlp_macos"));
    for (auto* p : { "/opt/homebrew/bin/yt-dlp", "/usr/local/bin/yt-dlp" }) tries.add (juce::File (p));
    tries.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/bin/yt-dlp"));
   #endif
    for (auto& d : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), sep, "\""))
        if (juce::File::isAbsolutePath (d)) tries.add (juce::File (d).getChildFile (exe));
    for (auto& f : tries) if (f.existsAsFile()) return f;
    return {};
}

bool looksLikeLink (const juce::String& s)
{
    const auto t = s.trim();
    return ! t.containsChar (' ') && (t.contains ("://") || t.startsWithIgnoreCase ("www.") || t.startsWithIgnoreCase ("youtu.be/")
                                      || t.startsWithIgnoreCase ("youtube.com/") || t.startsWithIgnoreCase ("m.youtube.com/") || t.startsWithIgnoreCase ("music.youtube.com/"));
}

static bool validId (const juce::String& id)
{
    return id.length() == 11 && id.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_");
}

juce::String videoId (const juce::String& link)
{
    auto t = link.trim();
    if (t.startsWithIgnoreCase ("https://")) t = t.substring (8); else if (t.startsWithIgnoreCase ("http://")) t = t.substring (7); else if (t.contains ("://")) return {};
    auto host = t.upToFirstOccurrenceOf ("/", false, false).toLowerCase(); const auto rest = t.fromFirstOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("#", false, false);
    for (auto* p : { "www.", "m.", "music." }) if (host.startsWith (p)) { host = host.substring ((int) juce::String (p).length()); break; }
    const auto path = rest.upToFirstOccurrenceOf ("?", false, false), query = rest.fromFirstOccurrenceOf ("?", false, false);
    juce::String id;
    if (host == "youtu.be") id = path.upToFirstOccurrenceOf ("/", false, false);
    else if (host == "youtube.com")
    {
        if (path == "watch" || path == "watch/") { for (auto& q : juce::StringArray::fromTokens (query, "&", "")) if (q.startsWith ("v=")) { id = q.substring (2); break; } }
        else for (auto* p : { "shorts/", "live/", "embed/", "v/" }) if (path.startsWith (p)) { id = path.fromFirstOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("/", false, false); break; }
    }
    return validId (id) ? id : juce::String();
}

juce::String pageFor (const juce::String& id) { return "https://www.youtube.com/watch?v=" + id; }
RecordInfo recordFor (const juce::String& id)
{
    RecordInfo r; r.source = "YouTube"; r.id = id; r.title = "YouTube video"; r.pageUrl = pageFor (id); return r;
}

// Runs yt-dlp and hands over each line as it is printed. Returns the exit code, -1 if it wouldn't start, -2 if stopped.
static int run (const juce::File& exe, const juce::StringArray& extra, const std::function<void (const juce::String&)>& onLine, const std::function<bool()>& stop)
{
    juce::StringArray a { exe.getFullPathName(), "--ignore-config", "--no-plugin-dirs", "--no-warnings", "--encoding", "utf-8" };
   #if JUCE_WINDOWS
    const auto deno = hq::homeFolder().getChildFile ("deno/deno.exe");
   #else
    const auto deno = hq::homeFolder().getChildFile ("deno/deno");
   #endif
    if (deno.existsAsFile()) { a.add ("--js-runtimes"); a.add ("deno:" + deno.getFullPathName()); }
    a.addArray (extra);

    return hq::runProcess (a, onLine, stop);
}

static juce::String explain (const juce::String& log, int code)
{
    auto has = [&] (const char* s) { return log.containsIgnoreCase (s); };
    if (code == -1) return "yt-dlp couldn't be started. Run \"YouTube setup\" in the Scripts folder again.";
    if (has ("private video"))                                      return "That video is private.";
    if (has ("confirm your age") || has ("age-restricted"))         return "That video is age-restricted, so it can't be grabbed.";
    if (has ("not a bot"))                                          return "YouTube is asking for a sign-in. Wait a while, then try again.";
    if (has ("429") || has ("rate-limit"))                          return "YouTube is limiting requests. Wait a few minutes, then try again.";
    if (has ("DRM"))                                                return "That video is copy-protected, so it can't be grabbed.";
    if (has ("video unavailable") || has ("video is unavailable") || has ("not available"))         return "That video isn't available.";
    if (has ("resolve") || has ("timed out") || has ("Network is unreachable") || has ("getaddrinfo")) return "Couldn't reach YouTube. Check your internet connection.";
    return "YouTube didn't give up the audio. If this keeps happening, run \"YouTube setup\" again to update.";
}

juce::Array<RecordInfo> search (const juce::String& words, juce::String& error, const std::function<bool()>& stop)
{
    juce::Array<RecordInfo> out; const auto exe = findYtDlp();
    if (exe == juce::File()) { error = setupHint; return out; }
    juce::String log;
    const int code = run (exe, { "--flat-playlist", "--print", "CRATE%(.{id,title,channel,duration})j", "--", "ytsearch20:" + words.trim().substring (0, 200) }, [&] (const juce::String& l)
    {
        if (! l.startsWith ("CRATE")) { log << l << "\n"; return; }
        const auto v = juce::JSON::parse (l.substring (5)); const auto id = v["id"].toString(); const double len = v["duration"];
        if (! validId (id) || len < 1 || len > kMaxSeconds) return;            // no length: a live stream or a channel
        auto r = recordFor (id); r.title = v["title"].toString(); r.artist = v["channel"].toString();
        r.style = juce::String ((int) len / 60) + ":" + juce::String ((int) len % 60).paddedLeft ('0', 2); out.add (r);
    }, stop);
    if (code == -2) { error = "Cancelled."; return {}; }
    if (out.isEmpty()) error = code == 0 ? "Nothing on YouTube matched, or every match was over 15 minutes." : explain (log, code);
    return out;
}

// ---------------------------------------------------------------- finding one song
// Lower case, accents off, everything but letters and digits turned into spaces.
juce::StringArray wordsOf (const juce::String& s)
{
    static const auto from = juce::String::fromUTF8 ("\xc3\xa0\xc3\xa1\xc3\xa2\xc3\xa3\xc3\xa4\xc3\xa5\xc3\xa7\xc3\xa8\xc3\xa9\xc3\xaa\xc3\xab\xc3\xac\xc3\xad\xc3\xae\xc3\xaf\xc3\xb1\xc3\xb2\xc3\xb3\xc3\xb4\xc3\xb5\xc3\xb6\xc3\xb8\xc3\xb9\xc3\xba\xc3\xbb\xc3\xbc\xc3\xbd\xc3\xbf"),
                      to = juce::String ("aaaaaaceeeeiiiinoooooouuuuyy");
    juce::String o; const auto low = s.toLowerCase();
    for (auto p = low.getCharPointer(); ! p.isEmpty();)
    {
        auto c = p.getAndAdvance(); if (c == '\'' || c == 0x2019) continue;                 // don't and dont are the same word
        if (c == '&') { o << " and "; continue; }
        if ((c >= 0xc0 && c <= 0xde && c != 0xd7) || (c >= 0x391 && c <= 0x3a9) || (c >= 0x410 && c <= 0x42f)) c += 0x20;      // capitals the system may have left alone
        if (c >= 0x300 && c <= 0x36f) continue;                                                    // an accent stored on its own, as Macs do
        const int k = from.indexOfChar (c); o << juce::String::charToString (k >= 0 ? to[k] : juce::CharacterFunctions::isLetterOrDigit (c) || c > 0xbf ? c : (juce::juce_wchar) ' ');
    }
    auto a = juce::StringArray::fromTokens (o, " ", ""); a.removeEmptyStrings(); return a;
}

static juce::String mainTitle (const juce::String& t)     // without "(Remastered)", "[Mono]" or "feat. somebody"
{
    juce::String o; int depth = 0;
    for (auto p = t.getCharPointer(); ! p.isEmpty();) { const auto c = p.getAndAdvance(); if (c == '(' || c == '[') ++depth; else if (c == ')' || c == ']') depth = juce::jmax (0, depth - 1); else if (depth == 0) o << juce::String::charToString (c); }
    for (auto* f : { " feat.", " feat ", " ft.", " ft ", " featuring " }) if (const int i = o.indexOfIgnoreCase (f); i > 0) o = o.substring (0, i);
    return wordsOf (o).isEmpty() ? t : o.trim();
}

static double share (const juce::StringArray& want, const juce::StringArray& have) { if (want.isEmpty()) return 0; int n = 0; for (auto& w : want) if (have.contains (w)) ++n; return n / (double) want.size(); }

// The same word spelled a little differently, as names from other alphabets often are: "Yekitir" and "Yekatit".
static bool nearly (const juce::String& a, const juce::String& b)
{
    const int n = a.length(), m = b.length(), allowed = juce::jmin (n, m) >= 6 ? 2 : juce::jmin (n, m) >= 5 ? 1 : 0; if (std::abs (n - m) > allowed || allowed == 0) return false;
    std::vector<int> row ((size_t) m + 1); for (int j = 0; j <= m; ++j) row[(size_t) j] = j;
    for (int i = 1; i <= n; ++i) { int diag = row[0]; row[0] = i; for (int j = 1; j <= m; ++j) { const int up = row[(size_t) j]; row[(size_t) j] = juce::jmin (up + 1, row[(size_t) j - 1] + 1, diag + (a[i - 1] == b[j - 1] ? 0 : 1)); diag = up; } }
    return row[(size_t) m] <= allowed;
}

// Discogs gives some titles in two languages, as "Big Wave = ...". Either one will do.
static juce::StringArray eitherWay (const juce::String& s) { juce::StringArray a; for (int i = 0, j; i >= 0; i = j < 0 ? -1 : j + 3) { j = s.indexOf (i, " = "); a.add (j < 0 ? s.substring (i) : s.substring (i, j)); } return a; }

double matchScore (const VideoRef& v, const RecordInfo& song)
{
    if (song.title.contains (" = ") || song.artist.contains (" = "))
    {
        double top = 0; auto s = song; for (auto& t : eitherWay (song.title)) for (auto& a : eitherWay (song.artist)) { s.title = t; s.artist = a; top = juce::jmax (top, matchScore (v, s)); }
        return top;
    }
    const auto title = wordsOf (mainTitle (song.title)), all = wordsOf (song.title), theirs = wordsOf (v.title);
    auto where = theirs; where.addArray (wordsOf (v.channel)); double respelled = 0;
    if (share (title, theirs) < (title.size() >= 5 ? 0.8 : 1.0))
    {
        // Close spellings count too, if the length agrees.
        if (song.seconds == 0 || std::abs (song.seconds - v.seconds) > 4) return 0;
        for (auto& w : title) if (! theirs.contains (w)) { bool near = false; for (auto& t : theirs) near = near || nearly (w, t); if (! near) return 0; ++respelled; }
    }

    auto artist = wordsOf (song.artist); for (auto* w : { "the", "and", "a", "his", "her", "orchestra" }) if (artist.size() > 1) artist.removeString (w);
    const double byArtist = share (artist, where); const bool suggested = v.channel.isEmpty() && ! v.official;      // linked from the Discogs page, so the artist is a given
    const bool named = ! artist.isEmpty() && ! artist.contains ("various");
    if (named && ! suggested && byArtist < 0.5) return 0;
    double s = 4 - 1.5 * respelled + 2 * byArtist + (suggested ? 1 : 0) + (v.official ? 2 : 0);

    if (song.seconds > 0 && v.seconds > 0)
    {
        const int off = std::abs (song.seconds - v.seconds);
        if (off > juce::jmax (20, song.seconds / 4)) return 0;                                     // another version, or a whole album
        s += off <= 4 ? 3 : off <= 10 ? 1.5 : off <= 20 ? 0 : -2;
    }
    // A different take of the song is no good, unless that is the one on the record.
    for (auto* w : { "live", "cover", "karaoke", "remix", "instrumental", "acapella", "reaction", "tutorial", "lesson", "slowed", "sped", "reverb", "nightcore", "8d", "demo", "acoustic", "vivo", "loop", "edit", "mix", "rework", "bootleg", "mashup", "drumless", "bass", "boosted" })
        if (theirs.contains (w) != all.contains (w) && ! artist.contains (w)) s -= juce::String (w) == "edit" || juce::String (w) == "mix" || juce::String (w) == "bass" ? 1.5 : 7;
    // Words left over once title and artist are gone hint at another song: "Voo sobre o horizonte" for "Horizonte".
    int spare = 0; for (auto& w : wordsOf (mainTitle (v.title))) if (! all.contains (w) && ! artist.contains (w) && ! (respelled > 0 && std::any_of (title.begin(), title.end(), [&] (const juce::String& t) { return nearly (t, w); })) && w != "the" && w != "and" && w != "official" && w != "audio" && w != "video" && w != "hq" && w != "hd" && w.getIntValue() == 0) ++spare;
    s -= juce::jmin (3.0, spare * 0.6);
    return s;
}

static juce::Array<VideoRef> list (const juce::StringArray& args, bool official, juce::String& log, int& code, const std::function<bool()>& stop)
{
    juce::Array<VideoRef> out; juce::StringArray a { "--print", "CRATE%(.{id,title,channel,artist,track,duration})j" }; a.addArray (args);
    code = run (yt::findYtDlp(), a, [&] (const juce::String& l)
    {
        if (! l.startsWith ("CRATE")) { log << l << "\n"; return; }
        const auto j = juce::JSON::parse (l.substring (5)); VideoRef v; v.id = j["id"].toString(); if (! validId (v.id)) return;
        v.title = j["track"].toString().isNotEmpty() ? j["track"].toString() : j["title"].toString(); v.channel = j["artist"].toString().isNotEmpty() ? j["artist"].toString() : j["channel"].toString();
        v.seconds = (int) (double) j["duration"]; v.official = official; if (v.seconds <= kMaxSeconds) out.add (v);
    }, stop);
    return out;
}

juce::Array<VideoRef> findSong (const RecordInfo& song, juce::String& error, const std::function<bool()>& stop, bool officialOnly)
{
    if (findYtDlp() == juce::File()) { error = setupHint; return {}; }
    // Remember what was found, so picking the same song again is quick.
    static juce::CriticalSection lock; static std::map<juce::String, juce::Array<VideoRef>> before; const auto key = song.artist + "\n" + song.title + "\n" + juce::String (song.seconds) + (officialOnly ? " official" : "");
    { const juce::ScopedLock l (lock); if (auto it = before.find (key); it != before.end()) return it->second; }
    juce::String log; int code = 0, worst = 0; juce::Array<VideoRef> found;
    const bool various = wordsOf (song.artist).contains ("various"); const auto words = ((various ? juce::String() : eitherWay (song.artist)[0] + " ") + mainTitle (eitherWay (song.title)[0])).trim().substring (0, 200);
    const auto notes = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Crate Seven"); notes.createDirectory();
    for (auto& f : notes.findChildFiles (juce::File::findFiles, false, "*.info.json")) if (juce::Time::getCurrentTime() - f.getLastModificationTime() > juce::RelativeTime::minutes (30)) f.deleteFile();

    // Record labels' own uploads first. The list has titles only, so look closer at the one that fits best, and keep what
    // YouTube says about it: grab() can then start at once. Asking as little as possible also keeps YouTube friendly.
    const auto music = list ({ "--flat-playlist", "--playlist-items", "1:10", "--", "https://music.youtube.com/search?q=" + juce::URL::addEscapeChars (words, true) + "#songs" }, true, log, code, stop);
    if (code == -2) { error = "Cancelled."; return {}; }
    if (code == -1) { error = explain (log, code); return {}; }
    const auto title = wordsOf (mainTitle (eitherWay (song.title)[0])); juce::StringArray fitting;
    auto fits = [&] (const juce::StringArray& t) { int n = 0; for (auto& w : title) if (t.contains (w) || std::any_of (t.begin(), t.end(), [&] (const juce::String& x) { return nearly (w, x); })) ++n; return n >= 0.8 * title.size(); };
    for (auto& v : music) if (fitting.size() < 3 && fits (wordsOf (v.title))) fitting.add (v.id);
    auto closer = [&] (juce::StringArray ids, juce::String& l, int& c)
    {
        const auto stem = notes.getFullPathName().replace ("%", "%%") + juce::File::getSeparatorString(), tag = juce::Uuid().toString();
        juce::StringArray a { "--no-playlist", "--ignore-errors", "--no-simulate", "--skip-download", "--write-info-json", "-o", "infojson:" + stem + tag + "-%(id)s", "--" }; for (auto& i : ids) a.add (pageFor (i));
        auto v = list (a, true, l, c, stop); for (auto& x : v) x.details = notes.getChildFile (tag + "-" + x.id + ".info.json");
        return v;
    };
    if (! fitting.isEmpty()) { found = closer ({ fitting[0] }, log, code); if (code == -2) { error = "Cancelled."; return {}; } }

    // Unless that is clearly the one, look at everyone else's, and only then at the other official ones, which take longest.
    auto best = [&] { double top = 0; for (auto& v : found) top = juce::jmax (top, matchScore (v, song)); return top; };
    const double sure = song.seconds > 0 ? 9.5 : 7.5;
    if (best() < sure)
    {
        if (! officialOnly) found.addArray (list ({ "--flat-playlist", "--", "ytsearch15:" + words }, false, log, worst, stop));
        if (worst == -2) { error = "Cancelled."; return {}; }
        fitting.remove (0);
        if (! fitting.isEmpty() && (officialOnly || best() < sure - 1.5)) { found.addArray (closer (fitting, log, code)); if (code == -2) { error = "Cancelled."; return {}; } }
    }
    found.addArray (song.videos);

    juce::Array<VideoRef> good; std::vector<std::pair<double, VideoRef>> scored;
    for (auto& v : found) if (validId (v.id)) if (const double m = matchScore (v, song); m >= 4) scored.push_back ({ m, v });
    std::stable_sort (scored.begin(), scored.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
    juce::StringArray seen; for (auto& [m, v] : scored) if (good.size() < 4 && seen.addIfNotAlreadyThere (v.id)) good.add (v);
    if (good.isEmpty()) error = found.isEmpty() && worst != 0 ? explain (log, worst) : juce::String();
    if (! good.isEmpty()) { const juce::ScopedLock l (lock); if (before.size() > 500) before.clear(); before[key] = good; }
    return good;
}

// ---------------------------------------------------------------- grabbing
bool grab (RecordInfo& r, const juce::File& folder, juce::String& error, const std::function<bool (float)>& progress, const juce::File& details)
{
    if (! validId (r.id)) { error = "That isn't a link to a YouTube video."; return false; }
    const auto exe = findYtDlp(); if (exe == juce::File()) { error = setupHint; return false; }
    if (! folder.createDirectory()) { error = "Can't write to " + folder.getFullPathName(); return false; }
    if (r.release.isNotEmpty())                                                // saved earlier? Discogs supplies the rest
        for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.flac;*.m4a")) if (f.getFileNameWithoutExtension().endsWith ("[yt-" + r.id + "]") && f.getSize() > 0) { r.file = f; r.licence = "Rights not cleared"; return progress (1.0f); }
    juce::String log; float done = 0; juce::var info;
    const auto name = folder.getFullPathName().replace ("%", "%%") + juce::File::getSeparatorString() + "%(title).70B [yt-%(id)s].%(ext)s";
    const juce::String aac ("bestaudio[ext=m4a][audio_channels<=2]/bestaudio[ext=m4a]/best[ext=mp4]");
    auto fetch = [&] (const juce::String& format, const juce::File& known)
    {
        log = {}; info = juce::var(); done = 0;
        juce::StringArray a { "--no-playlist", "--no-mtime", "--fixup", "never", "-f", format,
                           "--match-filters", "!is_live & duration<=" + juce::String (kMaxSeconds),
                           "--newline", "--progress", "--progress-template", "download:CRATEP%(progress._percent_str)s",
                           "--print", "after_move:CRATE%(.{id,title,channel,artist,track,release_year,license,filepath})j",
                           "-o", name };
        if (known.existsAsFile()) { a.add ("--load-info-json"); a.add (known.getFullPathName()); } else { a.add ("--"); a.add (pageFor (r.id)); }
        return run (exe, a, [&] (const juce::String& l)
        {
            if (l.startsWith ("CRATEP")) done = juce::jlimit (0.0f, 1.0f, l.substring (6).trim().getFloatValue() / 100.0f);
            else if (l.startsWith ("CRATE")) info = juce::JSON::parse (l.substring (5));
            else log << l << "\n";
        }, [&] { return ! progress (done); });
    };
    auto got = [&] { const auto p = info["filepath"].toString(); return juce::File::isAbsolutePath (p) && juce::File (p).existsAsFile() ? juce::File (p) : juce::File(); };

    const auto best = webm::canDecode() ? "bestaudio[ext=webm][acodec=opus][audio_channels<=2]/" + aac : aac;
    int code = 0; if (details.existsAsFile()) { code = fetch (best, details); details.deleteFile(); }
    if (code != -2 && got() == juce::File()) code = fetch (best, {});               // not asked yet, or the answer has gone stale
    if (code == -2) { error = "Cancelled."; return false; }
    auto file = got();
    if (file.hasFileExtension ("webm"))
    {
        const auto flac = file.withFileExtension ("flac"); const bool ok = webm::toFlac (file, flac, [&] { return ! progress (1.0f); }); file.deleteFile();
        if (ok) file = flac;
        else { if (! progress (0)) { error = "Cancelled."; return false; } code = fetch (aac, {}); if (code == -2) { error = "Cancelled."; return false; } file = got(); }
    }
    if (file == juce::File())
    {
        error = code == 0 ? "That video is live or over 15 minutes, so it can't be chopped." : explain (log, code); return false;
    }
    r.file = file; r.licence = info["license"].toString().containsIgnoreCase ("creative commons") ? "CC BY" : "Rights not cleared";
    if (r.release.isNotEmpty()) return true;                                   // picked from Discogs, which already says what it is
    r.title = info["title"].toString(); r.artist = info["channel"].toString(); r.style = {};
    const auto track = info["track"].toString(), artist = info["artist"].toString();
    if (track.isNotEmpty() && artist.isNotEmpty()) { r.title = track; r.artist = artist; }
    else if (r.title.contains (" - ")) { r.artist = r.title.upToFirstOccurrenceOf (" - ", false, false).trim(); r.title = r.title.fromFirstOccurrenceOf (" - ", false, false).trim(); }
    if ((int) info["release_year"] > 0) r.year = info["release_year"].toString();
    return true;
}
}
