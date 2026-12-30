#include "Dsp.h"
#include "Digger.h"
#include "Exporter.h"
#include <iostream>

static int fails = 0;
static void check (bool ok, const juce::String& what) { std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl; if (! ok) ++fails; }
static double nowS() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

struct Parts { std::array<std::vector<float>, 3> p; };      // drums, bass, chords (stereo interleaved)
static const int chordRoots[4] { 57, 53, 48, 55 };           // Am F C G
static const bool chordMinor[4] { true, false, false, false };

static Parts makeSong (double bpm, double secs, double offset, double drift, int per = 4, double late = 0)      // late: the first hit of each bar drags by this many seconds
{
    Parts s; const int n = (int) (secs * kSongSR); for (auto& v : s.p) v.assign ((size_t) n * 2, 0.0f);
    juce::Random r (7);
    std::vector<double> beat; double t = offset; int bi = 0;
    while (t < secs) { beat.push_back (t); t += 60 / (bpm * (1 + drift * std::sin (bi++ * 0.06))); }
    auto add = [&] (int part, double at, double len, auto fn, float gl, float gr) { const int a = (int) (at * kSongSR); for (int i = 0; i < (int) (len * kSongSR) && a + i < n; ++i) { const float v = (float) fn (i / kSongSR); s.p[(size_t) part][(size_t) (a + i) * 2] += v * gl; s.p[(size_t) part][(size_t) (a + i) * 2 + 1] += v * gr; } };
    const double tp = juce::MathConstants<double>::twoPi;
    for (size_t b = 0; b + 1 < beat.size(); ++b)
    {
        const double sp = beat[b + 1] - beat[b]; const int bar = (int) b / per, q = (int) b % per;
        if (q == 0 || (q == 2 && per == 4)) add (0, beat[b] + (q == 0 ? late : 0), 0.25, [&] (double x) { return 0.8 * std::sin (tp * (50 * x + 4 * (1 - std::exp (-x * 30)))) * std::exp (-x * 14); }, 1, 1);
        else add (0, beat[b], 0.2, [&] (double x) { return (0.35 * (r.nextFloat() * 2 - 1) + 0.25 * std::sin (tp * 190 * x)) * std::exp (-x * 22); }, 1, 1);
        for (int h = 0; h < 2; ++h) { float prev = 0; add (0, beat[b] + h * sp / 2, 0.05, [&] (double x) { const float w = r.nextFloat() * 2 - 1, d = w - prev; prev = w; return 0.10 * d * std::exp (-x * 90); }, 1, 1); }
        const int root = chordRoots[bar % 4];
        if (q == 0 || (q == 2 && per == 4)) { const double f = 440 * std::pow (2, (root - 24 + (q == 2 ? 7 : 0) - 69) / 12.0); add (1, beat[b], sp * 1.8, [&] (double x) { return 0.28 * (std::sin (tp * f * x) + 0.4 * std::sin (tp * 2 * f * x)) * juce::jmin (1.0, x * 200) * std::exp (-x * 0.8); }, 1, 1); }
        if (q == 0) for (int iv : { 0, chordMinor[bar % 4] ? 3 : 4, 7 }) { const double f = 440 * std::pow (2, (root + iv - 69) / 12.0); add (2, beat[b], sp * per, [&] (double x) { double v = 0; for (int h = 1; h < 5; ++h) v += std::sin (tp * f * h * x + h) / h; return 0.06 * v * juce::jmin (1.0, x * 50); }, iv == 0 ? 1.0f : 0.5f, iv == 0 ? 0.5f : 1.0f); }
    }
    return s;
}
static PcmPtr toPcm (const std::vector<float>& v) { auto p = std::make_shared<Pcm>(); for (auto x : v) p->d.push_back ((x)); return p; }
static double corr (const Pcm& a, const std::vector<float>& b) { double ab = 0, aa = 0, bb = 0; for (size_t i = 0; i < a.d.size(); ++i) { const double x = a.d[i], y = b[i]; ab += x * y; aa += x * x; bb += y * y; } return ab / std::sqrt (aa * bb + 1e-12); }

int main (int argc, char** argv)
{
    std::cout << "Tempo and key\n";
    for (auto [bpm, off, drift] : { std::tuple<double, double, double> { 93.0, 0.37, 0 }, { 120.5, 0.1, 0 }, { 74.0, 0.2, 0 }, { 138.0, 0.5, 0 }, { 97.0, 0.2, 0.02 } })
    {
        auto s = makeSong (bpm, 40, off, drift); auto mix = s.p[0]; for (size_t i = 0; i < mix.size(); ++i) mix[i] += s.p[1][i] + s.p[2][i];
        auto a = dsp7::analyse (*toPcm (mix));
        const double tol = drift > 0 ? 3 : 0.1; double err = 0; if (bpm == 138.0) dsp7::rescaleTempo (*a, 2);      // counted in half time, as DJ software does: the x2 button

        if (drift == 0) { const double pos = (a->timeOfBeat (20) - off) * bpm / 60; err = (pos - std::round (pos)) * 60 / bpm * 1000; }
        else { // compare with true beat times
            double t = off; int i = 0; std::vector<double> tr; while (t < 38) { tr.push_back (t); t += 60 / (bpm * (1 + drift * std::sin (i++ * 0.06))); }
            for (auto x : tr) if (x > 2) { double m = 9; for (auto y : a->beats) m = juce::jmin (m, std::abs (y - x)); err = juce::jmax (err, m * 1000); } }
        const bool keyOk = (a->key == 9 && a->minor) || (a->key == 0 && ! a->minor);
        const int db = (int) std::lround ((a->timeOfBeat (a->downbeat) - off) * bpm / 60);
        check (std::abs (a->bpm - bpm) < tol && std::abs (err) < (drift > 0 ? 45 : 12) && keyOk, juce::String (bpm) + (drift > 0 ? " BPM (drifting)" : " BPM") + " -> " + juce::String (a->bpm, 2) + ", beat error " + juce::String (err, 1) + " ms, key " + noteName (a->key) + (a->minor ? "m" : ""));
        if (drift == 0 && bpm != 138.0) check (((db % 4) + 4) % 4 == 0 && a->beatsPerBar == 4, "bar line found, 4/4");
    }
    {
        auto s = makeSong (110, 90, 0.2, 0, 3); auto mix = s.p[0]; for (size_t i = 0; i < mix.size(); ++i) mix[i] += s.p[1][i] + s.p[2][i]; auto a = dsp7::analyse (*toPcm (mix)); const int db = (int) std::lround ((a->timeOfBeat (a->downbeat) - 0.2) * 110 / 60);
        check (a->beatsPerBar == 3 && ((db % 3) + 3) % 3 == 0 && std::abs (a->bpm - 110) < 0.1, "a waltz is 3/4: " + juce::String (a->beatsPerBar) + "/4, " + juce::String (a->bpm, 2) + " BPM"); juce::Random r (2); check (dsp7::autoChop (*a, r)[5].beats == 3, "and its chops are whole bars");
    }
    {
        auto s = makeSong (100, 40, 0.3, 0, 4, 0.025); auto full = toPcm (s.p[0]); const double want = 0.3 + 0.025 + 8 * 0.6, got = dsp7::hitNear (*full, 0.3 + 8 * 0.6);
        check (std::abs (got - want) < 0.003, "a chop starts on the hit, even 25 ms behind the beat: off by " + juce::String ((got - want) * 1000, 1) + " ms"); Pcm quiet; quiet.d.assign (88200, 0); check (dsp7::hitNear (quiet, 0.5) == 0.5, "silence keeps the beat");
        Song x; x.full = full; auto a = std::make_shared<Analysis>(); a->bpm = 100; for (int i = 0; i < 60; ++i) a->beats.push_back (0.3 + i * 0.6); x.an = a; PadSpec q; q.startBeat = 8; q.beats = 4; auto r = dsp7::renderPad (x, q, {}); int first = 0; while (first < r->length && std::abs (r->stem[0].getSample (0, first)) < 0.02f) ++first;
        check (first < 0.006 * 44100 && std::abs (r->length - 2.4 * 44100) < 200, "the pad sounds " + juce::String (first / 44.1, 1) + " ms after it is hit, and lasts exactly one bar");
        float jump = 0, usual = 0; for (int i = 1; i < r->length; ++i) usual = juce::jmax (usual, std::abs (r->stem[0].getSample (0, i) - r->stem[0].getSample (0, i - 1))); jump = std::abs (r->stem[0].getSample (0, r->length) - r->stem[0].getSample (0, 0)); check (jump <= usual, "the loop point has no click");
        q.reverse = true; q.startBeat = 9.2; q.beats = 0.5; r = dsp7::renderPad (x, q, {}); const auto* d = r->stem[0].getReadPointer (0); usual = 0; for (int i = 1; i < r->length; ++i) usual = juce::jmax (usual, std::abs (d[i] - d[i - 1])); float differs = 0; for (int i = 0; i < r->tail; ++i) differs = juce::jmax (differs, std::abs (d[r->length + i] - d[i]));
        check (std::abs (d[r->length] - d[r->length - 1]) <= usual && differs > 0.001f, "a backwards loop blends into what came before the chop");
    }
    std::cout << "Keys and search\n";
    {
        check (wheelName (parseKey ("Am")) == "8A" && wheelName (parseKey ("C")) == "8B" && wheelName (parseKey ("G#m")) == "1A" && wheelName (parseKey ("E major")) == "12B" && wheelName (parseKey ("Bbm")) == "3A" && wheelName (parseKey ("F#")) == "2B", "keys and their place on the wheel");
        bool round = true; for (int k = 0; k < 24; ++k) round = round && parseKey (keyName (k)) == k && parseKey (wheelName (k)) == k; check (round && parseKey ("1m") == 21 && parseKey ("H") < 0 && parseKey ("13A") < 0 && parseKey ("Abba") < 0 && parseKey ("") < 0, "every key reads back, and other words aren't keys");
        check (keyDistance (21, 21) == 0 && keyDistance (21, 0) == 1 && keyDistance (21, 16) == 1 && keyDistance (21, 14) == 1 && keyDistance (21, 22) == 2 && keyDistance (21, -1) == 2, "Am mixes with C, Em and Dm, not Bbm");
        DigFilter f; readSearch ("120 Am", f); check (f.keys == juce::Array<int> (21) && f.bpmFrom < 120 && f.bpmTo > 120 && f.text.isEmpty(), "120 Am"); f = {}; readSearch ("90-100 bpm soul 8b", f); check (f.bpmFrom == 90 && f.bpmTo == 100 && f.text == "soul" && f.keys == juce::Array<int> (0), "90-100 bpm soul 8b");
        f = {}; readSearch ("50 Cent", f); DigFilter h; readSearch ("A Tribe Called Quest", h); check (f.text == "Cent 50" && f.bpmTo == 0 && h.keys.isEmpty(), "names stay names");
        auto lib = juce::File::getCurrentWorkingDirectory().getChildFile ("engine-out/library"); lib.deleteRecursively(); lib.createDirectory(); const auto index = lib.getSiblingFile ("test.index"); index.deleteFile();
        auto mp3 = [&] (const juce::String& name, const juce::String& key, const juce::String& bpm, int version) { juce::MemoryOutputStream t; auto frame = [&] (const char* id, const juce::String& v) { t.write (id, 4); t.writeIntBigEndian ((int) v.length() + 1); t.writeShort (0); t.writeByte (0); t << v; }; frame ("TIT2", name); frame ("TKEY", key); frame ("TBPM", bpm); juce::MemoryOutputStream o; o.write ("ID3", 3); o.writeByte ((char) version); o.writeByte (0); o.writeByte (0); const int n = (int) t.getDataSize(); for (int s : { 21, 14, 7, 0 }) o.writeByte ((char) ((n >> s) & 127)); o << t; lib.getChildFile (name + ".mp3").replaceWithData (o.getData(), o.getDataSize()); };
        mp3 ("Same", "Am", "121", 3); mp3 ("Neighbour", "9A", "119", 4); mp3 ("Clash", "Bbm", "120", 3); mp3 ("Slow", "Am", "95", 3); mp3 ("Half", "C", "60", 3); lib.getChildFile (juce::String::fromUTF8 ("Untagg\xc3\xa9.mp3")).replaceWithText ("nothing to see here"); lib.getChildFile ("Broken.mp3").replaceWithData ("ID3\3\0\0\x7f\x7f\x7f\x7fTKEY\x7f\x7f\x7f\x7f", 18);
        auto names = [&] (const juce::String& q) { DigFilter x; readSearch (q, x); juce::StringArray n; for (auto& r : Digger::searchFolder (lib, index, x, [] (int) { return true; })) n.add (r.title); return n.joinIntoString (","); };
        const auto one = names ("120 Am"), two = names ("120 Am"); check (one == "Same,Neighbour,Half" && one == two, "120 Am finds: " + one + " (again: " + two + ")"); check (names ("neighbour") == "Neighbour", "by name");
        RecordInfo u; u.file = lib.getChildFile (juce::String::fromUTF8 ("Untagge\xcc\x81.mp3")); u.title = "Untagged"; u.key = 21; u.bpm = 120; Digger::remember (index, u); check (names ("120 Am").startsWith ("Untagged,"), "a song without tags is found once it has been loaded, however its accents are spelled");
        mp3 ("Same", "Ebm", "100", 3); lib.getChildFile ("Same.mp3").setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (5)); check (! names ("120 Am").contains ("Same"), "a changed tag is noticed");
    }

    auto s = makeSong (93, 60, 0.37, 0); auto mix = s.p[0]; for (size_t i = 0; i < mix.size(); ++i) mix[i] += s.p[1][i] + s.p[2][i];
    auto song = std::make_shared<Song>(); song->full = toPcm (mix); song->info.title = "Test Groove"; song->info.artist = "Synthetic";
    auto an = dsp7::analyse (*song->full); song->an = an;

    std::cout << "Stems\n"; double t = nowS();
    const bool did = dsp7::quickStems (*song->full, song->stems, {}); check (did, "split 60 s in " + juce::String (nowS() - t, 1) + " s");
    song->hasStems = true; double worst = 0;
    for (size_t i = 0; i < song->full->d.size(); ++i) { double v = 0; for (auto& k : song->stems) v += k->d[i]; worst = juce::jmax (worst, std::abs (v - song->full->d[i])); }
    check (worst < 1e-4, "stems add back up to the original (worst error " + juce::String (worst, 7) + ")");
    const double cd = corr (*song->stems[Drums], s.p[0]), cb = corr (*song->stems[Bass], s.p[1]), cm = corr (*song->stems[Music], s.p[2]);
    check (cd > 0.8 && cb > 0.8 && cm > 0.7, "similarity to the true parts: drums " + juce::String (cd, 2) + ", bass " + juce::String (cb, 2) + ", music " + juce::String (cm, 2));

    std::cout << "Chops\n"; juce::Random rng (3); auto pads = dsp7::autoChop (*an, rng);
    for (int i = 0; i < kPads; ++i) std::cout << "        pad " << i + 1 << ": beat " << pads[(size_t) i].startBeat << " len " << pads[(size_t) i].beats << " kind " << pads[(size_t) i].kind << "\n";
    bool uniq = true; for (int i = 0; i < 5; ++i) for (int j = 0; j < i; ++j) uniq &= pads[(size_t) i].startBeat != pads[(size_t) j].startBeat;
    check (uniq && pads[5].kind == PadSpec::Break && pads[6].kind == PadSpec::Wild, "five different loops, a break and a wild card");

    std::cout << "Rendering\n";
    PadSpec ps; ps.startBeat = an->downbeat + 8; ps.beats = 4;
    auto onsets = [&] (const RenderedPad& r) { Pcm p; for (int i = 0; i < r.length; ++i) for (int c = 0; c < 2; ++c) { float v = 0; for (int k = 0; k < (r.split ? 4 : 1); ++k) v += r.stem[(size_t) k].getSample (c, i); p.d.push_back ((v * 0.7f)); } return p; };
    for (auto [bpm, st, sr, tape] : { std::tuple<double, int, double, bool> { 0, 0, 44100, false }, { 120, 0, 48000, false }, { 80, 3, 44100, false }, { 93, -5, 96000, false }, { 110, 0, 44100, true } })
    {
        dsp7::RenderSettings rs; rs.targetBpm = bpm; rs.semitones = st; rs.sampleRate = sr; rs.tape = tape; t = nowS();
        auto r = dsp7::renderPad (*song, ps, rs); const double took = nowS() - t, want = 4 * 60 / (bpm > 0 ? bpm : an->bpm);
        // The kick (strongest low peak) must land on beats 0 and 2.
        auto& d = r->stem[Drums]; auto peakNear = [&] (double c) { double best = 0; int at = 0; const int m = (int) (c * sr); for (int i = juce::jmax (0, m - (int) (0.12 * sr)); i < juce::jmin (r->length, m + (int) (0.12 * sr)); ++i) if (std::abs (d.getSample (0, i)) > best) { best = std::abs (d.getSample (0, i)); at = i; } return at / sr - c; };
        const double k0 = peakNear (0) * 1000, k2 = peakNear (want / 2) * 1000;
        check (std::abs (r->length / sr - want) < 0.001 && d.getMagnitude (0, r->length) > 0.1f && std::abs (k0 - k2) < 12, juce::String (bpm) + " BPM, " + juce::String (st) + " st, " + juce::String (sr / 1000) + " kHz" + (tape ? ", tape" : "") + ": " + juce::String (r->length / sr, 3) + " s, hits at " + juce::String (k0, 1) + "/" + juce::String (k2, 1) + " ms, rendered in " + juce::String (took, 2) + " s");
        if (st == 3 || bpm == 0)
        {
            auto p = onsets (*r); Analysis flat; flat.bpm = bpm > 0 ? bpm : an->bpm; for (int i = 0; i < 10; ++i) flat.beats.push_back (i * 60 / flat.bpm);
            auto bp = std::make_shared<Pcm>(); for (int i = 0; i < r->length; ++i) for (int c = 0; c < 2; ++c) bp->d.push_back ((r->stem[Bass].getSample (c, i)));
            auto bn = dsp7::bassNotes (*bp, flat, 0, 4); const int expect = chordRoots[2] - 24 + st;
            juce::String l; for (auto& x : bn) l << x.note << " "; check (! bn.empty() && bn[0].note == expect, "bass pitch after render: " + l + "(expected " + juce::String (expect) + " first)");
        }
    }
    {   // loop seam
        dsp7::RenderSettings rs; rs.targetBpm = 100; auto r = dsp7::renderPad (*song, ps, rs); check (r->tail > 100 && r->stem[0].getNumSamples() == r->length + r->tail, "loop crossfade tail present");
        rs = {}; ps.beats = 0.25; auto q = dsp7::renderPad (*song, ps, { 44100, 150, 5, false }); check (q->stem[Drums].getMagnitude (0, q->length) > 0.02f, "very short chop still makes sound"); ps.beats = 4;
    }

    std::cout << "Sample to MIDI\n";
    auto bn = dsp7::bassNotes (*song->stems[Bass], *an, ps.startBeat, 4); auto dn = dsp7::drumNotes (*song->stems[Drums], *an, ps.startBeat, 4); auto cn = dsp7::chordNotes (*song->stems[Music], *an, ps.startBeat, 4);
    juce::String l; for (auto& x : bn) l << x.note << "@" << juce::String (x.beat, 2) << " "; check (bn.size() == 2 && bn[0].note == 24 && bn[1].note == 31 && std::abs (bn[1].beat - 2) < 0.12, "bass: " + l);
    l = {}; int k = 0, sn = 0, hh = 0; for (auto& x : dn) { l << (x.note == 36 ? "K" : x.note == 38 ? "S" : "H") << juce::String (x.beat, 2) << " "; k += x.note == 36; sn += x.note == 38; hh += x.note == 42; } check (k == 2 && sn == 2 && hh >= 3, "drums: " + l);
    l = {}; for (auto& x : cn) l << noteName (x.note) << " "; check (cn.size() == 3 && l == "C E G ", "chord: " + l);

    auto dir = juce::File::getCurrentWorkingDirectory().getChildFile ("engine-out"); dir.createDirectory();
    auto mid = dir.getChildFile ("t.mid"); check (exporter::writeMidi (mid, { { "Bass", bn }, { "Chords", cn }, { "Drums", dn } }, 120, 4), "MIDI file written");
    { juce::FileInputStream in (mid); juce::MidiFile mf; mf.readFrom (in); check (mf.getNumTracks() == 4, "MIDI file reads back with 3 parts"); }
    auto r = dsp7::renderPad (*song, ps, { 48000, 120, 0, false }); auto wav = dir.getChildFile ("t.wav");
    check (exporter::writeWav (wav, exporter::mixPad (*r, { 1, 1, 1, 1 }, 1), r->length, 48000, 120, 4), "WAV written");
    { juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (wav)); check (rd && rd->lengthInSamples == 96000 && rd->bitsPerSample == 24 && rd->metadataValues[juce::WavAudioFormat::acidTempo].getDoubleValue() == 120, "WAV is exactly 4 beats at 120 BPM, 24-bit, tempo-tagged"); }
    { juce::AudioBuffer<float> b (2, song->frames()); for (int i = 0; i < song->frames(); ++i) for (int c = 0; c < 2; ++c) b.setSample (c, i, song->full->get (c, i)); exporter::writeWav (dir.getChildFile ("Synthetic - Test Groove.wav"), b, song->frames(), kSongSR, 0, 0); }
    juce::String err; check (dsp7::decode (dir.getChildFile ("Synthetic - Test Groove.wav"), err) != nullptr, "decode"); const bool refused = dsp7::decode (mid, err) == nullptr; check (refused && err.isNotEmpty(), "bad file is refused: " + err);

    if (argc > 1)      // address of the stand-in web server
    {
        std::cout << "Digging\n"; Digger d; d.archiveBase = argv[1]; d.discogsBase = argv[1]; DigFilter f; f.style = "Funk"; f.yearFrom = 1970; f.yearTo = 1979;
        juce::String e; auto a = d.searchArchive (f, e, rng); check (a.size() == 2, "archive results, non-commercial and no-remix licences removed: " + juce::String (a.size()) + " " + e);
        if (a.size()) { auto x = a[0]; check (d.archiveDetails (x, e, rng) && d.download (x, dir, e, [] (float) { return true; }), "archive track downloaded: " + x.display() + ", " + x.licence + " " + e); juce::String de; check (dsp7::decode (x.file, de) != nullptr, "downloaded MP3 decodes " + de); }
        e = {}; d.searchDiscogs (f, e, rng); check (e.contains ("token"), "Discogs without a token: " + e);
        e = {}; d.discogsToken = "abc"; auto g = d.searchDiscogs (f, e, rng); check (g.size() == 2 && g[0].artist == "Test Artist", "Discogs results " + e);
        f.rarity = 2; g = d.searchDiscogs (f, e, rng); check (g.size() == 1 && g[0].have < 100, "obscure filter"); if (g.size()) { check (d.discogsDetails (g.getReference (0), e) && g[0].videoUrl.isNotEmpty(), "Discogs video link"); }
        e = {}; d.discogsToken = "bad"; d.searchDiscogs (f, e, rng); check (e.isNotEmpty(), "bad token: " + e);
        e = {}; d.archiveBase = "http://127.0.0.1:1"; d.searchArchive (f, e, rng); check (e.isNotEmpty(), "offline: " + e);
    }
    std::cout << (fails ? "FAILED: " + juce::String (fails) : juce::String ("ALL PASSED")) << std::endl; return fails;
}
