// Loads the finished .vst3 the way a DAW does. Usage: HostTest "Crate Seven.vst3" [state.bin]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <iostream>
struct Head : juce::AudioPlayHead { double ppq = 0; juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (120.0); p.setPpqPosition (ppq); p.setIsPlaying (true); p.setTimeInSamples ((juce::int64) (ppq * 24000)); return p; } };
static int fails = 0; static void check (bool ok, const juce::String& w) { std::cout << (ok ? "  ok    " : "  FAIL  ") << w << std::endl; if (! ok) ++fails; }
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; juce::VST3PluginFormat fmt; juce::OwnedArray<juce::PluginDescription> d; fmt.findAllTypesForFile (d, juce::String::fromUTF8 (argv[1])); check (d.size() == 1, "VST3 found"); if (d.isEmpty()) return 1;
    std::cout << "        " << d[0]->name << " | " << d[0]->manufacturerName << " | " << d[0]->category << " | instrument: " << (int) d[0]->isInstrument << "\n";
    juce::String e; auto p = fmt.createInstanceFromDescription (*d[0], 48000, 256, e); check (p != nullptr, "opens in a host " + e); if (! p) return 1;
    check (d[0]->isInstrument && p->acceptsMidi() && p->producesMidi(), "is an instrument that takes and sends MIDI"); Head h; p->setPlayHead (&h); p->prepareToPlay (48000, 256);
    if (argc > 2) { juce::MemoryBlock raw; juce::File (juce::String::fromUTF8 (argv[2])).loadFileAsData (raw); juce::XmlElement x ("VST3PluginState"); x.createNewChildElement ("IComponent")->addTextElement (raw.toBase64Encoding()); juce::MemoryBlock mb; juce::AudioProcessor::copyXmlToBinary (x, mb); p->setStateInformation (mb.getData(), (int) mb.getSize()); }
    auto play = [&] (double s, int note) { float m = 0; juce::AudioBuffer<float> b (juce::jmax (2, p->getTotalNumOutputChannels()), 256); const int n = (int) (s * 48000 / 256); for (int i = 0; i < n; ++i) { juce::MidiBuffer mb; if (i == 0) mb.addEvent (juce::MidiMessage::noteOn (1, note, 0.9f), 0); if (i == n - 8) mb.addEvent (juce::MidiMessage::noteOff (1, note), 0); b.clear(); p->processBlock (b, mb); m = juce::jmax (m, b.getMagnitude (0, 256)); h.ppq += 256 / 24000.0; } return m; };
    float m = 0; for (int i = 0; i < 100 && m < 0.01f; ++i) { juce::MessageManager::getInstance()->runDispatchLoopUntil (200); m = play (0.2, 60); } check (argc < 3 || m > 0.01f, "restores a project and plays from MIDI, peak " + juce::String (m, 2));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (3000); if (argc > 2) for (int n : { 60, 62, 64, 65, 67, 69, 71 }) check (play (0.5, n) > 0.01f, "note " + juce::String (n));
    { std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditorIfNeeded()); check (ed != nullptr, "window opens"); if (ed) { juce::DocumentWindow w ("Host", juce::Colours::black, 0); w.setUsingNativeTitleBar (true); w.setContentNonOwned (ed.get(), true); w.setVisible (true); juce::MessageManager::getInstance()->runDispatchLoopUntil (1500); check (ed->getWidth() > 600, "window size " + juce::String (ed->getWidth()) + " x " + juce::String (ed->getHeight())); } }
    p->releaseResources(); p.reset(); std::cout << (fails ? "FAILED" : "ALL PASSED") << std::endl; return fails;
}
