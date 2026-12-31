// Scores the stems against the true parts and checks that mute, solo and level do exactly what they say.
// Usage: StemTest <folder with mix.wav, vocals.wav, drums.wav, bass.wav, other.wav> [studio|best]
// Uses the plugin's real settings folder, so run it with CFFIXED_USER_HOME set to a throwaway folder on a Mac.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "HqStems.h"
#include <iostream>
static int fails = 0;
static void check (bool ok, const juce::String& w) { std::cout << (ok ? "  ok    " : "  FAIL  ") << w << std::endl; if (! ok) ++fails; }
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <class F> static bool waitFor (F f, int ms) { for (int t = 0; t < ms; t += 50) { if (f()) return true; pump (50); } return f(); }
static void shot (CrateSevenEditor& e, const juce::String& f) { pump (400); auto img = e.createComponentSnapshot (e.getLocalBounds(), true, 1.5f); juce::File o (juce::File::getCurrentWorkingDirectory().getChildFile (f)); o.deleteFile(); juce::FileOutputStream s (o); juce::PNGImageFormat().writeImageToStream (img, s); }

static double score (const Pcm& est, const juce::File& truth)       // scale-invariant signal to distortion, in dB
{
    juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (truth)); if (! r) return -99;
    const int n = juce::jmin (est.frames(), (int) r->lengthInSamples); juce::AudioBuffer<float> t (2, n); r->read (&t, 0, n, 0, true, true); double et = 0, tt = 0, ee = 0;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { const double a = est.get (c, i), b = t.getSample (c, i); et += a * b; tt += b * b; ee += a * a; }
    const double sig = et * et / (tt + 1e-12); return 10 * std::log10 (sig / (ee - sig + 1e-12));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; if (argc < 2) return 1; const juce::File dir (juce::String::fromUTF8 (argv[1])); const juce::String mode (argc > 2 ? argv[2] : ""); static const char* names[] { "vocals.wav", "drums.wav", "bass.wav", "other.wav" };
    auto pp = std::make_unique<CrateSevenProcessor>(); auto& p = *pp; p.setPlayConfigDetails (0, 2, 48000, 512); p.prepareToPlay (48000, 512); p.prefs->setValue ("neural", false); p.prefs->setValue ("stemsBest", false);
    auto set = [&] (const juce::String& id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
    auto scores = [&] (const char* what) { const auto s = p.song(); std::array<double, kStems> d {}; std::cout << "  " << what << ":"; for (int k = 0; k < kStems; ++k) { d[(size_t) k] = score (*s->stems[(size_t) k], dir.getChildFile (names[k])); std::cout << "  " << stemName (k) << " " << juce::String (d[(size_t) k], 1) << " dB"; } std::cout << std::endl; return d; };
    p.loadFile (dir.getChildFile ("mix.wav")); check (waitFor ([&] { return p.song() && p.song()->hasStems && ! p.busy; }, 60000), "loaded and split"); if (! p.song()) return 1;
    if (mode == "time")      // from dropping a song in, to playing it, to studio stems
    {
        p.prefs->setValue ("neural", true); if (argc > 3) { hq::keepReady (false); pump (15000); }      // a third word: the window has been open for a while
        const auto t0 = juce::Time::getMillisecondCounter(); auto since = [&] { return juce::String ((juce::Time::getMillisecondCounter() - t0) / 1000.0, 1) + " s"; }; p.loadFile (dir.getChildFile ("mix.wav")); const auto old = p.song();
        auto studioPads = [&] { int n = 0; const auto k = p.kitSnapshot(); for (auto& r : k) n += r && r->key.contains (".wav|2|"); return n; };
        waitFor ([&] { if (p.song() == old) return false; const auto k = p.kitSnapshot(); for (auto& r : k) if (! r) return false; return true; }, 60000); std::cout << "  pads play        " << since() << std::endl;
        waitFor ([&] { return p.song() != old && p.song()->hasStems; }, 60000); std::cout << "  quick stems      " << since() << std::endl; int seen = 0; bool fast = false; waitFor ([&] { if (! fast && p.song()->fastStems) { fast = true; std::cout << "  whole song, fast " << since() << std::endl; } if (const int n = studioPads(); n > seen) { seen = n; std::cout << "  " << n << " studio pads    " << since() << std::endl; } return seen == kPads; }, 600000);
        waitFor ([&] { return p.song()->neuralStems && ! p.neuralBusy; }, 600000); std::cout << "  whole song       " << since() << std::endl; return 0;
    }
    std::unique_ptr<CrateSevenEditor> ed (static_cast<CrateSevenEditor*> (p.createEditor()));
    std::cout << "Accuracy (higher is better)\n"; const auto quick = scores ("quick ");
    std::array<juce::String, kPads> firstKeys;
    auto remake = [&] (bool best) { p.prefs->setValue ("neural", true); p.prefs->setValue ("stemsBest", best); const auto t = juce::Time::getMillisecondCounter(); p.remakeStems(); if (! best && hq::homeFolder().getChildFile ("spleeter/model.index").existsAsFile()) { check (waitFor ([&] { return p.song()->fastStems; }, 120000), "the whole song is split first, after " + juce::String ((juce::Time::getMillisecondCounter() - t) / 1000.0, 1) + " s"); const auto f = scores ("fast  "); for (int k = 0; k < kStems; ++k) check (f[(size_t) k] > quick[(size_t) k], juce::String (stemName (k)) + " better than quick"); } bool drew = false; double early = 0; const bool ok = waitFor ([&] { if (! drew && p.neuralBusy && p.neuralProgress > 0.05f) { drew = true; shot (*ed, "stems-working.png"); } const auto s = p.song(); if (early == 0 && ! s->ready.empty()) { const auto k = p.kitSnapshot(); bool all = true; for (auto& r : k) all = all && r && r->key.contains (best ? ".wav|3|" : ".wav|2|"); if (all) { early = (juce::Time::getMillisecondCounter() - t) / 1000.0; for (int i = 0; i < kPads; ++i) firstKeys[(size_t) i] = k[(size_t) i]->key; } } return ! p.busy && ! p.neuralBusy && s->neuralStems && s->bestStems == best; }, 1500000); check (ok, "studio stems made in " + juce::String ((juce::Time::getMillisecondCounter() - t) / 1000) + " s for " + juce::String (p.song()->seconds(), 0) + " s of music, progress shown: " + juce::String (drew ? "yes" : "no") + ". " + p.status()); if (p.song()->seconds() > 120) { check (early > 0, "all seven pads had them after " + juce::String (early, 1) + " s");      // in a short song the pads cover nearly everything
        const auto k = p.kitSnapshot(); bool same = true; for (int i = 0; i < kPads; ++i) same = same && k[(size_t) i]->key == firstKeys[(size_t) i]; check (same, "pads don't change again when the song is finished"); } return ok; };
    if (mode.isNotEmpty() && remake (false)) { const auto st = scores ("studio"); for (int k = 0; k < kStems; ++k) check (st[(size_t) k] > quick[(size_t) k], juce::String (stemName (k)) + " better than quick by " + juce::String (st[(size_t) k] - quick[(size_t) k], 1) + " dB"); }
    if (mode == "best" && remake (true)) scores ("best  ");
    { const auto s = p.song(); float worst = 0; for (size_t i = 0; i < s->full->d.size(); ++i) worst = juce::jmax (worst, std::abs (s->full->d[i] - s->stems[0]->d[i] - s->stems[1]->d[i] - s->stems[2]->d[i] - s->stems[3]->d[i])); check (worst < 1e-4f, "all four stems together are the song itself, off by " + juce::String (juce::Decibels::gainToDecibels (worst, -200.0f), 0) + " dB"); }

    std::cout << "Mixer\n";
    const int want = p.song()->bestStems ? 3 : p.song()->neuralStems ? 2 : 1;
    check (waitFor ([&] { const auto k = p.kitSnapshot(); for (auto& r : k) if (! r || ! r->split || ! r->key.contains ("|" + juce::String (want) + "|")) return false; return true; }, 30000), "pads use the newest stems"); pump (300);
    auto spec = p.pads()[0]; spec.stemMask = 15; p.setPad (0, spec); pump (500);
    auto play = [&] { juce::AudioBuffer<float> out (2, 48000); for (int pass = 0; pass < 2; ++pass) { p.stopAll(); for (int b = 0; b < 40; ++b) { juce::AudioBuffer<float> a (2, 512); juce::MidiBuffer m; p.processBlock (a, m); } for (int at = 0; at + 480 <= 48000; at += 480) { juce::AudioBuffer<float> a (2, 480); juce::MidiBuffer m; if (at == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0); p.processBlock (a, m); for (int c = 0; c < 2; ++c) out.copyFrom (c, at, a, c, 0, 480); } juce::AudioBuffer<float> a (2, 480); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOff (1, 60), 0); p.processBlock (a, m); } return out; };
    auto diff = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, float g) { float d = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < a.getNumSamples(); ++i) d = juce::jmax (d, std::abs (a.getSample (c, i) - g * b.getSample (c, i))); return d; };
    const juce::String ids[] { "Vocals", "Drums", "Bass", "Music" }; const auto all = play(); std::array<juce::AudioBuffer<float>, kStems> alone;
    for (int k = 0; k < kStems; ++k) { set ("solo" + ids[k], 1); alone[(size_t) k] = play(); set ("solo" + ids[k], 0); }
    { juce::AudioBuffer<float> sum (2, 48000); sum.clear(); for (auto& a : alone) for (int c = 0; c < 2; ++c) sum.addFrom (c, 0, a, c, 0, 48000); check (all.getMagnitude (0, 48000) > 0.01f && diff (all, sum, 1) < 1e-4f, "the four solos add up to the full mix"); }
    for (int k = 0; k < kStems; ++k)
    {
        set ("mute" + ids[k], 1); const auto m = play(); juce::AudioBuffer<float> rest (2, 48000); rest.clear(); for (int j = 0; j < kStems; ++j) if (j != k) for (int c = 0; c < 2; ++c) rest.addFrom (c, 0, alone[(size_t) j], c, 0, 48000);
        set ("solo" + ids[k], 1); const auto both = play(); set ("solo" + ids[k], 0); set ("mute" + ids[k], 0);
        check (diff (m, rest, 1) < 1e-4f && both.getMagnitude (0, 48000) == 0, ids[k] + ": mute removes every trace of the stem, and beats solo");
        set ("solo" + ids[k], 1); set ("lvl" + ids[k], 0.5f); const auto half = play(); set ("lvl" + ids[k], 2); const auto dbl = play(); set ("lvl" + ids[k], 0); const auto off = play(); set ("lvl" + ids[k], 1); set ("solo" + ids[k], 0);
        check (diff (half, alone[(size_t) k], 0.5f) < 1e-4f && diff (dbl, alone[(size_t) k], 2) < 1e-4f && off.getMagnitude (0, 48000) == 0, ids[k] + ": level is exact at half, double and zero");
    }
    for (auto& i : ids) set ("mute" + i, 1); check (play().getMagnitude (0, 48000) == 0, "all four muted is digital silence"); for (auto& i : ids) set ("mute" + i, 0);
    check (CrateSevenProcessor::unsplitGain ({ 1, 1, 0, 1 }) == 0 && CrateSevenProcessor::unsplitGain ({ 1, 1, 1, 1 }) == 1, "before stems are ready, a muted part is never heard");
    auto* mv = dynamic_cast<MainView*> (ed->getChildComponent (0)->getChildComponent (0));
    mv->stems[0]->mute.triggerClick(); pump (300); mv->stems[0]->solo.triggerClick(); pump (300); { const auto g = p.stemGains(); check (g[0] == 1 && g[1] == 0 && g[2] == 0 && g[3] == 0, "pressing Solo on a muted stem un-mutes it"); }
    mv->stems[0]->mute.triggerClick(); pump (300); { const auto g = p.stemGains(); check (g[0] == 0 && g[1] == 1, "pressing Mute on a soloed stem releases the solo"); }
    set ("lvlBass", 0.5f); set ("lvlDrums", 1.5f); shot (*ed, "stems-mixer.png"); mv->settings.setVisible (true); shot (*ed, "stems-settings.png"); ed.reset();
    std::cout << (fails ? "FAILED" : "ALL PASSED") << std::endl; return fails;
}
