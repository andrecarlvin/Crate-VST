// Checks link reading, then (with "online") searches, grabs, chops and plays a Creative Commons video.
// Uses the plugin's real settings folder, so run it with CFFIXED_USER_HOME set to a throwaway folder on a Mac.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>
static int fails = 0;
static void check (bool ok, const juce::String& w) { std::cout << (ok ? "  ok    " : "  FAIL  ") << w << std::endl; if (! ok) ++fails; }
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <class F> static bool waitFor (F f, int ms) { for (int t = 0; t < ms; t += 50) { if (f()) return true; pump (50); } return f(); }
static void shot (CrateSevenEditor& e, const juce::String& f) { pump (400); auto img = e.createComponentSnapshot (e.getLocalBounds(), true, 1.5f); juce::File o (juce::File::getCurrentWorkingDirectory().getChildFile (f)); o.deleteFile(); juce::FileOutputStream s (o); juce::PNGImageFormat().writeImageToStream (img, s); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc == 3 && juce::String (argv[1]) == "official")            // loads a video, then swaps it for the label's own upload
    {
        auto pp = std::make_unique<CrateSevenProcessor>(); auto& p = *pp; p.setPlayConfigDetails (0, 2, 48000, 512); p.prepareToPlay (48000, 512); p.prefs->setValue ("neural", false); std::unique_ptr<CrateSevenEditor> ed (static_cast<CrateSevenEditor*> (p.createEditor()));
        p.grabYouTube (argv[2]); waitFor ([&] { return p.song() && ! p.busy; }, 120000); if (! p.song()) { std::cout << p.status() << std::endl; return 1; } const auto was = p.song(); std::cout << was->info.display() << " " << was->info.id << " " << was->full->fileSeconds << " s" << std::endl; shot (*ed, "yt-official.png");
        p.findOfficial(); waitFor ([&] { return ! p.busy; }, 120000); std::cout << p.song()->info.display() << " " << p.song()->info.id << " " << p.song()->full->fileSeconds << " s. " << p.status() << std::endl; return 0;
    }
 const juce::String id ("aqz-KE-bpKQ");      // Big Buck Bunny, Blender Foundation, CC BY
    std::cout << "Links\n";
    for (auto* s : { "https://www.youtube.com/watch?v=aqz-KE-bpKQ", "https://youtu.be/aqz-KE-bpKQ?si=abc&t=10", "youtube.com/watch?list=PL1&v=aqz-KE-bpKQ&index=2", " https://m.youtube.com/watch?v=aqz-KE-bpKQ#x ", "https://music.youtube.com/watch?v=aqz-KE-bpKQ", "https://www.youtube.com/shorts/aqz-KE-bpKQ?feature=share", "http://youtube.com/live/aqz-KE-bpKQ" })
        check (yt::looksLikeLink (s) && yt::videoId (s) == id, juce::String (s).trim());
    for (auto* s : { "https://example.com/watch?v=aqz-KE-bpKQ", "https://youtube.com.example.com/watch?v=aqz-KE-bpKQ", "https://www.youtube.com/watch?v=short", "https://www.youtube.com/@Blender", "file:///etc/passwd", "https://youtu.be/--exec=aaaaa" })
        check (yt::looksLikeLink (s) && yt::videoId (s).isEmpty(), "refused: " + juce::String (s));
    check (! yt::looksLikeLink ("dusty soul drums"), "words are a search");

    if (argc > 1 && juce::String (argv[1]) == "online")
    {
        auto pp = std::make_unique<CrateSevenProcessor>(); auto& p = *pp; p.setPlayConfigDetails (0, 2, 48000, 512); p.prepareToPlay (48000, 512); p.prefs->setValue ("neural", false);
        std::unique_ptr<CrateSevenEditor> ed (static_cast<CrateSevenEditor*> (p.createEditor())); auto* mv = dynamic_cast<MainView*> (ed->getChildComponent (0)->getChildComponent (0)); mv->dig.updateSource (3); shot (*ed, "yt-empty.png");
        std::cout << "Search\n";
        p.grabYouTube ("Big Buck Bunny blender"); check (waitFor ([&] { return ! p.busy; }, 60000) && p.results().size() > 0 && p.results()[0].source == "YouTube", juce::String (p.results().size()) + " results: " + p.status()); shot (*ed, "yt-search.png");
        std::cout << "Grab\n";
        p.grabYouTube ("https://example.com/x"); check (p.statusIsError() && ! p.busy, "other sites are refused: " + p.status());
        p.grabYouTube ("https://youtu.be/" + id); pump (2500); p.loadRecord (yt::recordFor ("aaaaaaaaaaa")); check (waitFor ([&] { return ! p.busy; }, 60000) && p.status() == "That video isn't available.", "a cancelled grab gives way to the next; a missing video says so: " + p.status());
        p.grabYouTube ("https://youtu.be/" + id); check (waitFor ([&] { return p.song() && p.song()->hasStems && ! p.busy; }, 240000), "grabbed, analysed and split: " + p.status());
        if (auto s = p.song())
        {
            check (s->info.licence == "CC BY" && s->info.id == id && s->info.file.existsAsFile(), s->info.display() + " | " + s->info.licence + " | " + s->info.file.getFileName());
            check (std::abs (s->full->frames() / kSongSR - 420.0) < 1.0, "first seven minutes decoded: " + juce::String (s->full->frames() / kSongSR, 1) + " s");
            check (waitFor ([&] { const auto k = p.kitSnapshot(); for (auto& r : k) if (! r) return false; return true; }, 30000), "seven pads rendered"); pump (400);
            int sounding = 0; for (int i = 0; i < kPads; ++i) { float m = 0; for (int b = 0; b < 100; ++b) { juce::AudioBuffer<float> a (2, 512); a.clear(); juce::MidiBuffer mb; const int n = CrateSevenProcessor::noteForPad (i); if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, n, 0.9f), 0); if (b == 98) mb.addEvent (juce::MidiMessage::noteOff (1, n), 0); p.processBlock (a, mb); m = juce::jmax (m, a.getMagnitude (0, 512)); } if (m > 0.001f) ++sounding; }
            check (sounding == kPads, juce::String (sounding) + " of 7 pads make sound"); check (p.exportPadWav (0).size() == 1, "pad exports as WAV");
        }
        shot (*ed, "yt-loaded.png"); for (int i = 0; i < 3; ++i) { mv->dig.updateSource (i); if (i == 0) shot (*ed, "yt-tab-free.png"); } ed.reset();
    }
    std::cout << (fails ? "FAILED" : "ALL PASSED") << std::endl; return fails;
}
