// Drives the plugin's own code: load, chop, split, play, export, save, draw.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>
static int fails = 0;
static void check (bool ok, const juce::String& w) { std::cout << (ok ? "  ok    " : "  FAIL  ") << w << std::endl; if (! ok) ++fails; }
struct Head : juce::AudioPlayHead { double bpm = 120, ppq = 0; bool playing = true; juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing); return p; } };
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <class F> static bool waitFor (F f, int ms) { static const int slow = juce::jmax (1, juce::SystemStats::getEnvironmentVariable ("SLOW", "1").getIntValue()); ms *= slow; for (int t = 0; t < ms; t += 50) { if (f()) return true; pump (50); } return f(); }

static juce::AudioBuffer<float> run (CrateSevenProcessor& p, Head& h, double secs, std::vector<std::tuple<double, int, bool>> ev, double sr = 48000, int block = 512)
{
    const int n = (int) (secs * sr); juce::AudioBuffer<float> out (2, n); out.clear();
    for (int a = 0; a < n; a += block)
    {
        const int m = juce::jmin (block, n - a); juce::AudioBuffer<float> b (2, m); juce::MidiBuffer mb;
        for (auto& [t, note, on] : ev) { const int s = (int) (t * sr); if (s >= a && s < a + m) mb.addEvent (on ? juce::MidiMessage::noteOn (1, note, 0.9f) : juce::MidiMessage::noteOff (1, note), s - a); }
        p.processBlock (b, mb); for (int c = 0; c < 2; ++c) out.copyFrom (c, a, b, c, 0, m); if (h.playing) h.ppq += m / sr * h.bpm / 60;
    }
    return out;
}
static float rms (const juce::AudioBuffer<float>& b, double from, double len, double sr = 48000) { return b.getRMSLevel (0, (int) (from * sr), (int) (len * sr)); }
static void shot (CrateSevenEditor& e, const juce::String& f) { pump (400); auto img = e.createComponentSnapshot (e.getLocalBounds(), true, 1.5f); juce::File o (juce::File::getCurrentWorkingDirectory().getChildFile (f)); o.deleteFile(); juce::FileOutputStream s (o); juce::PNGImageFormat().writeImageToStream (img, s); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; if (argc < 2) return 1; const juce::File song (juce::String::fromUTF8 (argv[1]));
    auto pp = std::make_unique<CrateSevenProcessor>(); auto& p = *pp; Head h; p.setPlayHead (&h); p.setPlayConfigDetails (0, 2, 48000, 512); p.prepareToPlay (48000, 512);
    p.prefs->setValue ("neural", false); p.prefs->setValue ("zoom", 1.0); p.prefs->removeValue ("crate"); p.prefs->removeValue ("discogsToken");
    { auto b = run (p, h, 0.2, { { 0, 60, true } }); check (b.getMagnitude (0, b.getNumSamples()) == 0, "silent, no crash, before a record is loaded"); }
    std::unique_ptr<CrateSevenEditor> ed (static_cast<CrateSevenEditor*> (p.createEditor())); shot (*ed, "ui-empty.png");
    p.rng.setSeed (5); p.loadFile (song);
    check (waitFor ([&] { return p.song() && p.song()->hasStems && ! p.busy; }, 60000), "record loaded, analysed and split: " + p.status());
    auto kitReady = [&] { const auto k = p.kitSnapshot(); for (auto& r : k) if (! r || ! r->split || std::abs (r->length / r->sampleRate - r->beats * 60 / p.targetBpm()) > 0.002) return false; return true; };
    check (waitFor (kitReady, 200000), "seven pads rendered at the project tempo"); pump (400);
    auto set = [&] (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };

    std::cout << "Playing\n";
    run (p, h, 0.05, {});
    for (int i = 0; i < kPads; ++i) { h.ppq = 0; auto b = run (p, h, 1.2, { { 0.0, CrateSevenProcessor::noteForPad (i), true }, { 0.6, CrateSevenProcessor::noteForPad (i), false } }); check (rms (b, 0.0, 0.5) > 0.005f && rms (b, 0.8, 0.3) < 1e-5f, "pad " + juce::String (i + 1) + " plays (" + juce::String (rms (b, 0, 0.5), 3) + ") and stops on release"); }
    { auto b = run (p, h, 0.3, { { 0, 61, true }, { 0.2, 61, false } }); check (b.getMagnitude (0, b.getNumSamples()) == 0, "black keys are silent in pad mode"); auto c = run (p, h, 0.4, { { 0, 36, true }, { 0.3, 36, false } }); check (rms (c, 0, 0.2) > 0.005f, "pads answer in every octave"); }
    {   // one-bar loop repeats exactly every 2 s at 120 BPM
        auto q = p.pads()[0]; q.beats = 4; q.stemMask = 15; q.reverse = false; p.setPad (0, q); waitFor ([&] { auto r = p.kitSnapshot()[0]; return r && r->beats == 4 && std::abs (r->length - 96000) < 2; }, 50000); pump (400); run (p, h, 0.05, {});
        auto b = run (p, h, 6.5, { { 0, 60, true }, { 6.2, 60, false } }); double ab = 0, aa = 0, bb = 0; for (int i = 4800; i < 90000; ++i) { const double x = b.getSample (0, i), y = b.getSample (0, i + 96000); ab += x * y; aa += x * x; bb += y * y; } check (ab / std::sqrt (aa * bb) > 0.999, "loop repeats exactly once per bar at the project's tempo");
        float jump = 0, usual = 0; for (int i = 1; i < 280000; ++i) { const float d = std::abs (b.getSample (0, i) - b.getSample (0, i - 1)); const int m = i % 96000; if (i > 90000 && (m < 200 || m > 95800)) jump = juce::jmax (jump, d); else usual = juce::jmax (usual, d); } check (jump <= usual * 1.2f, "no click at the loop point");
    }
    { h.bpm = 90; run (p, h, 0.05, {}); check (waitFor ([&] { return std::abs (p.targetBpm() - 90) < 0.1 && kitReady(); }, 200000), "pads follow a tempo change to 90 BPM"); h.bpm = 120; run (p, h, 0.05, {}); waitFor (kitReady, 200000); pump (400); run (p, h, 0.05, {}); }
    { set ("gate", 0); auto b = run (p, h, 1.0, { { 0, 60, true }, { 0.1, 60, false } }); auto c = run (p, h, 0.6, { { 0, 60, true }, { 0.05, 60, false } }); check (rms (b, 0.6, 0.3) > 0.003f && rms (c, 0.3, 0.2) < 1e-5f, "gate off: pad keeps going, second press stops it"); set ("gate", 1); }
    { set ("loop", 0); auto b = run (p, h, 2.6, { { 0, 60, true } }); check (rms (b, 0.5, 1) > 0.003f && rms (b, 2.1, 0.4) < 1e-5f, "loop off: plays once"); set ("loop", 1); p.stopAll(); run (p, h, 0.2, {}); }
    { set ("muteDrums", 1); set ("muteBass", 1); set ("muteMusic", 1); set ("muteVocals", 1); auto b = run (p, h, 0.6, { { 0, 60, true }, { 0.5, 60, false } }); set ("muteDrums", 0); auto c = run (p, h, 0.6, { { 0, 60, true }, { 0.5, 60, false } }); for (auto* m : { "muteBass", "muteMusic", "muteVocals" }) set (m, 0); check (rms (b, 0.05, 0.4) < 1e-5f && rms (c, 0, 0.4) > 0.003f, "stem mutes work"); }
    { set ("launch", 2); h.ppq = 0.5; auto b = run (p, h, 0.6, { { 0, 60, true }, { 0.55, 60, false } }); check (rms (b, 0.0, 0.24) < 1e-6f && rms (b, 0.25, 0.2) > 0.003f, "launch on beat waits for the beat"); set ("launch", 0); }
    { set ("keys", 1); p.selected = 0; auto b = run (p, h, 0.5, { { 0, 72, true }, { 0, 76, true }, { 0.4, 72, false }, { 0.4, 76, false } }); check (rms (b, 0, 0.3) > 0.003f, "keys mode plays the pad across the keyboard, as chords"); set ("keys", 0); run (p, h, 0.2, {}); }

    std::cout << "Sequencer and capture\n";
    {   // pad 1 plays, then pad 2 is pressed early: pad 1 carries on until the next bar
        set ("choke", 1); set ("launch", 3); h.ppq = 0; auto b = run (p, h, 2.6, { { 0, 60, true }, { 1.0, 62, true } }); check (rms (b, 1.3, 0.5) > 0.003f && rms (b, 2.2, 0.3) > 0.003f, "a pad waiting for the bar doesn't cut the others off early"); set ("launch", 0); p.stopAll(); run (p, h, 0.3, {});
    }
    {   // what the sequencer sends out
        set ("seqOn", 1); p.seqRow[0] = 1; p.seqRow[1] = 1 << 4; h.ppq = 0; int on = 0, off = 0, wheel = 0; std::array<int, 128> held {}; bool twice = false;
        for (int i = 0; i < 500; ++i) { if (i == 400) set ("seqOn", 0); juce::AudioBuffer<float> a (2, 256); juce::MidiBuffer m; if (i == 10) m.addEvent (juce::MidiMessage::controllerEvent (1, 1, 64), 5); p.processBlock (a, m); h.ppq += 256 / 48000.0 * h.bpm / 60; for (const auto x : m) { const auto e = x.getMessage(); if (e.isNoteOn()) { ++on; twice = twice || held[(size_t) e.getNoteNumber()]++ > 0; } else if (e.isNoteOff()) { ++off; --held[(size_t) e.getNoteNumber()]; } else if (e.isController()) ++wheel; } }
        check (on > 1 && on == off && ! twice && wheel == 1, "every sequenced note ends, and other MIDI passes through: " + juce::String (on) + " on, " + juce::String (off) + " off"); p.seqRow[0] = 0; p.seqRow[1] = 0; p.stopAll(); run (p, h, 0.3, {});
    }
    { set ("seqOn", 1); p.seqRow[0] = 1; p.seqRow[1] = 1 << 4; h.ppq = 0; auto b = run (p, h, 1.9, {}); check (rms (b, 0, 0.3) > 0.003f, "sequencer plays with the host"); set ("seqOn", 0); p.stopAll(); run (p, h, 0.3, {}); check (p.exportSequence().size() == 1, "sequence exported"); }
    { pump (200); h.ppq = 64; run (p, h, 2.2, { { 0.01, 60, true }, { 0.49, 60, false }, { 0.51, 64, true }, { 0.99, 64, false }, { 1.0, 62, true }, { 1.99, 62, false } }); pump (200); const auto f = p.exportTake(); check (p.captured() == 3 && f.size() == 1, "last performance captured: " + juce::String (p.captured()) + " notes"); if (f.size()) { juce::FileInputStream in { juce::File (f[0]) }; juce::MidiFile mf; mf.readFrom (in); auto* t = mf.getTrack (1); juce::String s; for (auto* e : *t) if (e->message.isNoteOn()) s << e->message.getNoteNumber() << "@" << e->message.getTimeStamp() / 960 << " "; check (s == "60@0 64@1 62@2 ", "notes land on the grid: " + s); } }

    std::cout << "Dragging out\n";
    { const auto f = p.exportPadWav (0); juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> r (f.size() ? fm.createReaderFor (juce::File (f[0])) : nullptr); check (r && r->lengthInSamples == 96000 && r->sampleRate == 48000, "pad WAV is exactly one bar: " + (f.size() ? juce::File (f[0]).getFileName() : juce::String())); }
    { auto f = p.exportPadMidi (0); check (f.size() == 1 && juce::File (f[0]).getSize() > 60, "pad notes MIDI"); } check (p.exportPadStems (0).size() == 4, "four pad stems"); check (p.exportAllPads().size() == 7, "all seven pads"); check (p.exportSongStems().size() == 4, "full-song stems");

    std::cout << "Crate, tempo fix, saving\n";
    p.toggleKeep(); check (p.isKept() && p.keptRecords().size() == 1, "record kept"); 
    const double was = p.song()->an->bpm; p.rescaleTempo (2); check (waitFor ([&] { return std::abs (p.song()->an->bpm - was * 2) < 0.1; }, 5000), "double-tempo fix"); p.rescaleTempo (0.5); waitFor ([&] { return std::abs (p.song()->an->bpm - was) < 0.1; }, 5000);
    { auto q = p.pads()[3]; q.startBeat = 12; q.semis = 2; q.reverse = true; q.stemMask = 5; p.setPad (3, q); set ("pitch", -3); set ("keylock", 5); }
    juce::MemoryBlock st; p.getStateInformation (st); juce::File::getCurrentWorkingDirectory().getChildFile ("state.bin").replaceWithData (st.getData(), st.getSize());
    { CrateSevenProcessor r; r.setPlayHead (&h); r.prepareToPlay (44100, 256); r.setStateInformation (st.getData(), (int) st.getSize()); juce::MemoryBlock mid; r.getStateInformation (mid); const bool ok = waitFor ([&] { return r.song() && r.song()->hasStems; }, 60000); const auto q = r.pads()[3]; check (ok && q.startBeat == 12 && q.semis == 2 && q.reverse && q.stemMask == 5 && r.seqRow[0] == 1 && *r.apvts.getRawParameterValue ("pitch") == -3, "a saved project comes back the same"); auto mx = juce::AudioProcessor::getXmlFromBinary (mid.getData(), (int) mid.getSize()); check (mx && mx->getChildByName ("RECORD") != nullptr, "saving while still loading keeps the record"); }
    { CrateSevenProcessor r; r.setStateInformation (st.getData(), (int) st.getSize()); pump (300); } check (true, "closing mid-load is clean");
    { auto bad = p.status(); p.loadFile (juce::File ("/nope/missing.wav")); waitFor ([&] { return p.statusIsError(); }, 5000); check (p.statusIsError() && p.song() != nullptr, "missing file: " + p.status()); }
    p.loadFile (song); waitFor ([&] { return p.song()->hasStems && ! p.busy; }, 60000); set ("pitch", 0); set ("keylock", 0); pump (500); waitFor (kitReady, 200000);

    std::cout << "Window\n"; h.ppq = 0; run (p, h, 0.05, {}); run (p, h, 0.7, { { 0, 64, true } }); shot (*ed, "ui-pads.png"); p.stopAll(); run (p, h, 0.2, {});
    for (int i = 0; i < 16; ++i) if (i % 2 == 0) p.seqRow[(size_t) ((i * 3 / 2) % 7)].fetch_or (1 << i);
    if (auto* mv = dynamic_cast<MainView*> (ed->getChildComponent (0)->getChildComponent (0))) { mv->setPage (true); shot (*ed, "ui-seq.png"); mv->setPage (false); mv->settings.setVisible (true); shot (*ed, "ui-settings.png"); mv->settings.setVisible (false); mv->dig.updateSource (1); shot (*ed, "ui-discogs.png");
        p.prefs->setValue ("folder", song.getParentDirectory().getFullPathName()); mv->dig.updateSource (2); mv->dig.match.onClick(); waitFor ([&] { return ! p.busy; }, 60000); pump (300); bool found = false; for (auto& r : mv->dig.rows) found = found || (r.file == song && r.key == p.song()->an->keyIndex() && r.bpm > 0);
        check (found, "Match this song finds it again by tempo and key: " + mv->dig.query.getText() + ", " + p.status()); shot (*ed, "ui-folder.png"); mv->dig.updateSource (0); }
    if (hq::findDemucs() != juce::File())
    {
        p.prefs->setValue ("neural", true); p.loadFile (song); check (waitFor ([&] { return p.song()->neuralStems; }, 900000), "studio stems replace the quick ones: " + p.status());
        p.loadFile (song); waitFor ([&] { return ! p.busy && p.song()->hasStems; }, 60000); check (p.song()->neuralStems, "studio stems are remembered next time"); waitFor (kitReady, 200000); pump (300);
    }
    ed.reset(); { double worst = 0; juce::AudioBuffer<float> b (2, 128); set ("loop", 1); set ("gate", 0); set ("choke", 0); for (int i = 0; i < 400; ++i) { juce::MidiBuffer m; if (i < 7) m.addEvent (juce::MidiMessage::noteOn (1, CrateSevenProcessor::noteForPad (i), 0.9f), 0); const auto t = juce::Time::getMillisecondCounterHiRes(); p.processBlock (b, m); worst = juce::jmax (worst, juce::Time::getMillisecondCounterHiRes() - t); } check (worst < 2.67, "all seven pads at a 128-sample buffer: worst block " + juce::String (worst, 2) + " ms of 2.67 ms"); }
    pp.reset(); std::cout << (fails ? "FAILED: " + juce::String (fails) : juce::String ("ALL PASSED")) << std::endl; return fails;
}
