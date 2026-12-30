// Checks how songs are matched, then (with the address of mock_server.py) searches the stand-in Discogs, opens a record,
// finds one of its songs on the real YouTube, loads it and plays it. The song is Creative Commons licensed.
// "find ARTIST TITLE SECONDS" shows what the matcher picks for one song, and "time" the same way shows how long each step takes.
// With a Discogs token in DISCOGS_TOKEN, "app" tries the whole plugin on the real Discogs, and "live WORDS..." shows matches.
// Uses the plugin's real settings folder, so run it with CFFIXED_USER_HOME set to a throwaway folder on a Mac.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>
static int fails = 0;
static void check (bool ok, const juce::String& w) { std::cout << (ok ? "  ok    " : "  FAIL  ") << w << std::endl; if (! ok) ++fails; }
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <class F> static bool waitFor (F f, int ms) { static const int slow = juce::jmax (1, juce::SystemStats::getEnvironmentVariable ("SLOW", "1").getIntValue()); ms *= slow; for (int t = 0; t < ms; t += 50) { if (f()) return true; pump (50); } return f(); }
static void shot (CrateSevenEditor& e, const juce::String& f) { pump (400); auto img = e.createComponentSnapshot (e.getLocalBounds(), true, 1.5f); juce::File o (juce::File::getCurrentWorkingDirectory().getChildFile (f)); o.deleteFile(); juce::FileOutputStream s (o); juce::PNGImageFormat().writeImageToStream (img, s); }
static double score (const char* title, const char* channel, int secs, const char* wantTitle, const char* wantArtist, int wantSecs) { VideoRef v; v.title = juce::String::fromUTF8 (title); v.channel = juce::String::fromUTF8 (channel); v.seconds = secs; RecordInfo r; r.title = juce::String::fromUTF8 (wantTitle); r.artist = juce::String::fromUTF8 (wantArtist); r.seconds = wantSecs; return yt::matchScore (v, r); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc == 5 && juce::String (argv[1]) == "find")
    {
        RecordInfo r; r.artist = juce::String::fromUTF8 (argv[2]); r.title = juce::String::fromUTF8 (argv[3]); r.seconds = juce::String (argv[4]).getIntValue(); juce::String e; const auto t0 = juce::Time::getMillisecondCounter(); const auto a = yt::findSong (r, e, [] { return false; });
        std::cout << r.display() << " (" << r.seconds << " s), took " << (juce::Time::getMillisecondCounter() - t0) / 1000 << " s " << e << "\n"; for (auto& v : a) std::cout << "    " << juce::String (yt::matchScore (v, r), 1) << (v.official ? " official " : "          ") << v.id << " " << v.seconds << " s  " << v.title << " | " << v.channel << "\n"; return a.isEmpty();
    }
    if (argc == 5 && juce::String (argv[1]) == "time")                // where the seconds go when a song loads
    {
        RecordInfo r; r.artist = juce::String::fromUTF8 (argv[2]); r.title = juce::String::fromUTF8 (argv[3]); r.seconds = juce::String (argv[4]).getIntValue(); r.release = "1"; juce::String e;
        auto t0 = juce::Time::getMillisecondCounterHiRes(), start = t0; auto lap = [&] (const char* w) { const auto t = juce::Time::getMillisecondCounterHiRes(); std::cout << juce::String ((t - t0) / 1000, 2).paddedLeft (' ', 8) << " s  " << w << std::endl; t0 = t; };
        auto a = yt::findSong (r, e, [] { return false; }); lap ("find"); if (a.isEmpty()) return 1; r.id = a[0].id; r.videos = a;
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("crate-time"); dir.deleteRecursively(); double heard = 0;
        if (! yt::grab (r, dir, e, [&] (float p) { if (p >= 1 && heard == 0) heard = juce::Time::getMillisecondCounterHiRes(); return true; }, a[0].details)) { std::cout << e << "\n"; return 1; } std::cout << "           (downloaded after " << juce::String ((heard - t0) / 1000, 2) << " s)\n"; lap ("grab and save");
        auto pcm = dsp7::decode (r.file, e); lap ("read"); auto an = dsp7::analyse (*pcm); lap ("tempo and key"); dsp7::overview (*pcm, 1400); lap ("waveform"); std::cout << juce::String ((juce::Time::getMillisecondCounterHiRes() - start) / 1000, 2).paddedLeft (' ', 8) << " s  total until playable\n"; t0 = juce::Time::getMillisecondCounterHiRes(); a = yt::findSong (r, e, [] { return false; }); const bool again = ! a.isEmpty() && yt::grab (r, dir, e, [] (float) { return true; }, a[0].details); lap (again ? "the same song a second time" : "second time failed"); dir.deleteRecursively(); return ! again;
    }
    const auto token = juce::SystemStats::getEnvironmentVariable ("DISCOGS_TOKEN", {});
    if (argc > 2 && juce::String (argv[1]) == "live")                 // the real Discogs: search for each phrase, open the best match, look for its first songs
    {
        int looked = 0, matched = 0; Digger d; d.discogsToken = token; juce::Random rng (7);
        for (int i = 2; i < argc; ++i)
        {
            DigFilter f; f.text = juce::String::fromUTF8 (argv[i]); juce::String e; auto r = d.searchDiscogs (f, e, rng); std::cout << "\n\"" << f.text << "\": " << r.size() << " records " << e << "\n"; if (r.isEmpty()) { ++fails; continue; }
            for (int k = 0; k < juce::jmin (3, r.size()); ++k) std::cout << "   " << r[k].display() << ", " << r[k].year << ", " << r[k].country << "\n";
            juce::Array<RecordInfo> songs; auto x = r[0]; if (! d.discogsDetails (x, e, &songs)) { std::cout << "   " << e << "\n"; ++fails; continue; }
            std::cout << "   opened: " << songs.size() << " songs, " << x.videos.size() << " videos linked\n";
            for (int k = 0; k < juce::jmin (3, songs.size()); ++k) { const auto a = yt::findSong (songs[k], e, [] { return false; }); ++looked; if (! a.isEmpty()) ++matched; std::cout << "   " << songs[k].display() << " (" << songs[k].seconds << ") -> "; if (a.isEmpty()) std::cout << "none " << e << "\n"; else std::cout << juce::String (yt::matchScore (a[0], songs[k]), 1) << (a[0].official ? " official " : " ") << a[0].title << " | " << a[0].channel << " (" << a[0].seconds << ") " << a[0].id << "\n"; }
        }
        std::cout << "\n" << matched << " of " << looked << " songs matched\n"; return fails;
    }
    if (argc == 2 && juce::String (argv[1]) == "app")                 // the whole plugin on the real Discogs and YouTube
    {
        auto pp = std::make_unique<CrateSevenProcessor>(); auto& p = *pp; p.setPlayConfigDetails (0, 2, 44100, 256); p.prepareToPlay (44100, 256); p.prefs->setValue ("neural", false); p.prefs->setValue ("discogsToken", "wrong");
        std::unique_ptr<CrateSevenEditor> ed (static_cast<CrateSevenEditor*> (p.createEditor())); auto* mv = dynamic_cast<MainView*> (ed->getChildComponent (0)->getChildComponent (0)); auto& d = mv->dig; for (auto* c : { &d.style, &d.country, &d.from, &d.to, &d.rarity }) c->setSelectedId (1); d.updateSource (1);
        auto idle = [&] (int ms) { return waitFor ([&] { return ! p.busy; }, ms); };
        d.query.setText ("Bob James One"); d.next.onClick(); check (idle (20000) && p.statusIsError(), "a wrong token says so: " + p.status()); p.prefs->setValue ("discogsToken", token);
        d.next.onClick(); check (idle (20000) && p.results().size() > 0, juce::String (p.results().size()) + " records: " + p.status()); shot (*ed, "live-search.png"); if (p.results().isEmpty()) return 1;
        p.openResult (p.results()[0]); check (idle (20000) && p.songs().size() > 2, p.lead().display() + ": " + juce::String (p.songs().size()) + " songs"); shot (*ed, "live-songs.png"); const auto songs = p.songs(); if (songs.size() < 3) return 1;
        p.openResult (songs[1]); pump (1500); p.openResult (songs[0]); pump (6000); p.openResult (songs[2]); check (waitFor ([&] { return p.song() != nullptr; }, 120000) && p.song()->info.title == songs[2].title, "after three quick clicks the last one loads: " + (p.song() ? p.song()->info.display() : p.status()));
        check (waitFor ([&] { return p.song() && p.song()->hasStems && ! p.busy; }, 120000), "stems ready"); shot (*ed, "live-loaded.png");
        p.toggleKeep(); check (p.isKept(), "kept"); { const auto k = p.keptRecords(); check (k.size() > 0 && k[0].release == p.song()->info.release, "Kept remembers where it came from"); } p.toggleKeep();
        juce::MemoryBlock state; p.getStateInformation (state); { CrateSevenProcessor q; q.prefs->setValue ("neural", false); q.setStateInformation (state.getData(), (int) state.getSize()); check (waitFor ([&] { return q.song() && ! q.busy; }, 120000) && q.song()->info.title == p.song()->info.title, "a saved project brings the song back"); }
        d.query.setText (""); for (int i = 0; i < 4; ++i) { d.next.onClick(); check (idle (25000) && ! p.statusIsError() && p.songs().size() > 0, "surprise: " + p.lead().display() + ", " + p.lead().year + ", " + juce::String (p.songs().size()) + " songs. " + p.status()); }
        d.style.setSelectedId (2); d.country.setSelectedId (4); d.from.setSelectedId (1970); d.to.setSelectedId (1979); d.rarity.setSelectedId (3); d.next.onClick(); check (idle (25000) && ! p.statusIsError() && p.lead().country == "Brazil" && p.lead().year.startsWith ("197") && p.lead().have < 100, "obscure Brazilian funk from the 70s: " + p.lead().display() + ", " + p.lead().country + ", " + p.lead().year + ", " + juce::String (p.lead().have) + " own it");
        shot (*ed, "live-dig.png"); ed.reset(); std::cout << (fails ? "FAILED" : "ALL PASSED") << std::endl; return fails;
    }
    std::cout << "Matching\n";
    const char *t = "Feeling Good", *a = "Nina Simone";
    check (score ("Nina Simone - Feeling Good (Official Video)", "Nina Simone", 175, t, a, 174) >= 4, "the right song");
    check (score ("Feeling Good", "Nina Simone", 174, t, a, 0) >= 4, "the right song, length not given");
    check (score ("Carly Rose Sonenclar cover - Feeling Good -Nina Simone -  Live at THE X FACTOR", "SavvyGate", 176, t, a, 174) < 4, "a cover is refused");
    check (score ("Feeling Good (Bassnectar Remix)", "Nina Simone", 170, t, a, 174) < 4, "a remix is refused");
    check (score ("Feeling Good (Bassnectar Remix)", "Nina Simone", 170, "Feeling Good (Bassnectar Remix)", a, 174) >= 4, "a remix is fine if that's what is on the record");
    check (score ("Muse - Feeling Good", "Muse", 199, t, a, 174) < 4, "another artist is refused");
    check (score ("Nina Simone - Greatest Hits full album Feeling Good", "x", 3600, t, a, 174) < 4, "a whole album is refused");
    check (score ("Azymuth - V\xc3\xb4o Sobre o Horizonte", "Azymuth", 218, "Linha do Horizonte", "Azymuth", 267) < 4, "a similar title is refused");
    check (score ("JOAO GILBERTO Agua de Marco", "z", 322, "\xc3\x81gua De Mar\xc3\xa7o", "Jo\xc3\xa3o Gilberto", 320) >= 4, "accents don't matter");
    check (score ("\xe5\xb1\xb1\xe4\xb8\x8b\xe9\x81\x94\xe9\x83\x8e - Sparkle", "Tatsuro", 255, "Sparkle", "\xe5\xb1\xb1\xe4\xb8\x8b\xe9\x81\x94\xe9\x83\x8e", 255) >= 4, "Japanese names work");
    check (score ("Yekatit Tezeta", "Mulatu Astatke", 247, "Yekitir Tezeta", "Mulatu Astatke", 247) >= 4 && score ("Yekatit Tezeta", "Mulatu Astatke", 300, "Yekitir Tezeta", "Mulatu Astatke", 247) < 4, "another spelling is fine if the length agrees");
    check (score ("Tatsuro Yamashita - Big Wave", "x", 200, "Big Wave = \xe3\x83\x93\xe3\x83\x83\xe3\x82\xb0", "Tatsuro Yamashita = \xe5\xb1\xb1\xe4\xb8\x8b", 201) >= 4, "titles in two languages");
    check (Digger::cleanName ("Eruption (4) Featuring Precious Wilson") == "Eruption Featuring Precious Wilson" && Digger::cleanName ("Foo* & Bar (12)*") == "Foo & Bar", "and inside a list of artists");
    check (Digger::cleanName ("Nirvana (2)*") == "Nirvana" && Digger::cleanName ("Meters, The") == "The Meters" && Digger::cleanName ("Sun Ra (Live)") == "Sun Ra (Live)", "Discogs's artist name marks are removed");

    std::cout << "Links\n";
    {
        auto rec = [] (const char* s) { return readDiscogsLink (s).record; };
        check (rec ("https://www.discogs.com/release/249504-Rick-Astley-Never-Gonna-Give-You-Up") == "249504" && rec (" discogs.com/de/master/96559?x=1#y ") == "m96559" && rec ("https://www.discogs.com/Some-Artist-Title/release/12") == "12" && rec ("https://www.discogs.com/sell/release/12") == "12", "record links");
        check (! readDiscogsLink ("https://discogs.com.example.com/release/1").isLink && ! readDiscogsLink ("https://example.com/discogs.com/release/1").isLink && ! readDiscogsLink ("master release 7").isLink && ! readDiscogsLink ("").isLink, "other sites and plain words are not links");
        const auto a = readDiscogsLink ("https://www.discogs.com/artist/1-X"); check (a.isLink && ! a.isSearch && a.record.isEmpty(), "a Discogs page that is neither");
        const auto l = readDiscogsLink ("https://www.discogs.com/search?q=a+b&type=release&decade=1970&year=1979&page=6&size_exact=7%22&style_exact=Rhythm+%26+Blues"); check (l.isSearch && l.page == 2 && l.search["q"] == "a b" && l.search["year"] == "1979" && l.search["format"] == "7\"" && l.search["style"] == "Rhythm & Blues", "search links keep their filters and page");
        DigFilter f; f.text = "a & b"; f.style = "Soul"; f.yearFrom = 1970; f.yearTo = 1979; const auto back = readDiscogsLink (discogsPage (f).toString (true)); check (back.search["q"] == "a & b" && back.search["style"] == "Soul" && back.search["year"] == "1970-1979", "the website opens on the same search: " + discogsPage (f).toString (true));
    }

    if (argc > 1)
    {
        auto pp = std::make_unique<CrateSevenProcessor>(); auto& p = *pp; p.setPlayConfigDetails (0, 2, 48000, 512); p.prepareToPlay (48000, 512); p.prefs->setValue ("neural", false); p.prefs->removeValue ("discogsToken"); p.discogsBase = argv[1];
        std::unique_ptr<CrateSevenEditor> ed (static_cast<CrateSevenEditor*> (p.createEditor())); auto* mv = dynamic_cast<MainView*> (ed->getChildComponent (0)->getChildComponent (0)); auto& d = mv->dig; for (auto* c : { &d.style, &d.country, &d.from, &d.to, &d.rarity }) c->setSelectedId (1);
        std::cout << "Search\n"; d.updateSource (1); shot (*ed, "dc-token.png"); check (d.next.getButtonText() == "Add your Discogs token", "asks for a token first"); d.next.onClick(); check (mv->settings.isVisible(), "and opens Settings"); mv->settings.token.setText ("abc"); mv->settings.close.onClick(); check (! d.needsToken() && d.next.getButtonText() == "Next record", "token saved");
        d.query.setText ("the slip"); pump (50); check (d.next.getButtonText() == "Search Discogs", "typing turns the button into a search"); d.next.onClick();
        check (waitFor ([&] { return ! p.busy; }, 20000) && p.results().size() == 2 && p.results()[0].title == "The Slip" && p.results()[1].artist == "Kevin MacLeod", juce::String (p.results().size()) + " records, repeat pressings merged: " + p.status()); shot (*ed, "dc-search.png");
        auto f = d.filter(); f.text = "songs only"; p.dig (DigSource::Discogs, f); check (waitFor ([&] { return ! p.busy; }, 20000) && p.results().size() == 2 && ! p.statusIsError(), "looks through song titles if nothing else matches");
        f.yearFrom = 1970; f.yearTo = 1979; p.dig (DigSource::Discogs, f); check (waitFor ([&] { return ! p.busy; }, 20000) && p.statusIsError(), "years narrow a search: " + p.status());
        { const int now = juce::Time::getCurrentTime().getYear() / 10 * 10, n = (now - 1920) / 10 + 2; std::cout << "  years: " << d.from.getItemText (1) << " ... " << d.to.getItemText (d.to.getNumItems() - 1) << std::endl;
          check (d.from.getNumItems() == n && d.to.getNumItems() == n && d.from.getItemId (1) == 1920 && d.to.getItemId (1) == 1929 && d.from.getItemId (n - 1) == now && d.to.getItemId (n - 1) == now + 9, "years go in tens from the 1920s to this decade"); }
        juce::SystemClipboard::copyTextToClipboard ("https://www.discogs.com/master/7-The-Slip"); d.paste.onClick(); check (d.next.getButtonText() == "Open Discogs link" && waitFor ([&] { return ! p.busy; }, 20000) && p.songs().size() == 3 && p.lead().title == "The Slip" && p.lead().artist == "Nine Inch Nails" && p.lead().release == "70", "a pasted record link opens its songs: " + p.lead().display()); shot (*ed, "dc-link.png");
        d.rarity.setSelectedId (3); d.query.setText ("https://www.discogs.com/search?q=funk&type=release&style_exact=Soul&style_exact=Rhythm+%26+Blues&decade=1970&format_name_exact=Vinyl&size_exact=7%22&country_exact=US&sort=want%2Cdesc"); d.next.onClick(); check (waitFor ([&] { return ! p.busy; }, 20000) && p.results().size() == 2 && p.results()[0].id == "3", "a pasted search link lists the same records in the same order: " + p.status()); d.rarity.setSelectedId (1);
        d.query.setText ("https://www.discogs.com/artist/1"); d.next.onClick(); check (p.statusIsError() && ! p.busy, "other Discogs pages are explained: " + p.status());
        f = d.filter(); f.text = "songs only"; p.dig (DigSource::Discogs, f); waitFor ([&] { return ! p.busy; }, 20000);
        std::cout << "Songs\n"; p.openResult (p.results()[0]); check (waitFor ([&] { return ! p.busy; }, 20000) && p.songs().size() == 3, juce::String (p.songs().size()) + " songs listed: " + p.status()); const auto songs = p.songs(); shot (*ed, "dc-songs.png");
        if (songs.size() == 3)
        {
            check (songs[0].display().contains ("Nine Inch Nails") && songs[0].seconds == 259 && songs[1].title == "Corona Radiata" && songs[2].artist == "Qwxz Nobody & Someone", "titles, lengths, artists and suites read");
            p.openResult (songs[2]); check (waitFor ([&] { return ! p.busy; }, 90000) && p.statusIsError() && p.songs()[2].missing && ! p.song(), "a song YouTube doesn't have says so: " + p.status());
            const auto t0 = juce::Time::getMillisecondCounter(); p.openResult (songs[0]); check (waitFor ([&] { return p.song() != nullptr; }, 180000), "found and loaded after " + juce::String ((juce::Time::getMillisecondCounter() - t0) / 1000.0, 1) + " s: " + p.status());
            if (auto s = p.song())
            {
                const auto& i = s->info; check (i.title == "Discipline" && i.release == "70" && i.pageUrl.contains ("discogs.com") && i.year == "2008", "keeps the Discogs details: " + i.display() + ", " + i.videoUrl);
                check (std::abs (s->full->frames() / kSongSR - 259) < 6, "right length: " + juce::String (s->full->frames() / kSongSR, 1) + " s, " + i.file.getFileName() + ", " + juce::File::descriptionOfSizeInBytes (i.file.getSize()));
                check (RecordInfo::fromTree (i.toTree()).release == "70", "survives being saved"); check (waitFor ([&] { return p.song()->hasStems && ! p.busy; }, 240000), "split: " + p.status());
                waitFor ([&] { const auto k = p.kitSnapshot(); for (auto& r : k) if (! r) return false; return true; }, 30000);
                float m = 0; for (int b = 0; b < 100; ++b) { juce::AudioBuffer<float> x (2, 512); x.clear(); juce::MidiBuffer mb; if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, CrateSevenProcessor::noteForPad (0), 0.9f), 0); p.processBlock (x, mb); m = juce::jmax (m, x.getMagnitude (0, 512)); } check (m > 0.001f, "pad 1 plays");
            }
            shot (*ed, "dc-loaded.png"); d.back.onClick(); check (p.songs().isEmpty() && d.rows.size() == 2, "back to the records");
        }
        ed.reset();
    }
    std::cout << (fails ? "FAILED" : "ALL PASSED") << std::endl; return fails;
}
