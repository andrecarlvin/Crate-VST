#include "HqStems.h"
#include "Exporter.h"
#include "Dsp.h"

namespace hq
{
static const char* files[kStems] { "vocals", "drums", "bass", "other" };

juce::File homeFolder() { return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".crate-seven"); }
static juce::File cache (const juce::String& key) { return homeFolder().getChildFile ("stems").getChildFile (key); }

juce::File findDemucs()
{
    juce::Array<juce::File> tries;
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
   #if JUCE_WINDOWS
    const juce::String exe ("demucs.exe"); tries.add (homeFolder().getChildFile ("demucs-env/Scripts").getChildFile (exe)); const char* sep = ";";
   #else
    const juce::String exe ("demucs"); tries.add (homeFolder().getChildFile ("demucs-env/bin").getChildFile (exe)); const char* sep = ":";
    for (auto* p : { "/opt/homebrew/bin/demucs", "/usr/local/bin/demucs" }) tries.add (juce::File (p));
    tries.add (home.getChildFile (".local/bin/demucs"));
   #endif
    for (auto& d : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), sep, "\""))
        if (juce::File::isAbsolutePath (d)) tries.add (juce::File (d).getChildFile (exe));
    for (auto& f : tries) if (f.existsAsFile()) return f;
    return {};
}

static PcmPtr readStem (const juce::File& f, int frames)
{
    juce::WavAudioFormat wav; juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->sampleRate != kSongSR || std::abs (r->lengthInSamples - frames) > 4096) return {};
    auto p = std::make_shared<Pcm>(); p->d.resize ((size_t) frames * 2);
    juce::AudioBuffer<float> b (2, 65536);
    for (int at = 0; at < frames; at += 65536)
    {
        const int n = juce::jmin (65536, frames - at); b.clear(); r->read (&b, 0, n, at, true, true);
        for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) p->d[(size_t) (at + i) * 2 + (size_t) c] = Pcm::enc (b.getSample (r->numChannels > 1 ? c : 0, i));
    }
    return p;
}

bool loadCached (const juce::String& key, int frames, std::array<PcmPtr, kStems>& out)
{
    std::array<PcmPtr, kStems> s;
    for (int i = 0; i < kStems; ++i) { const auto f = cache (key).getChildFile (juce::String (files[i]) + ".flac"); if (! f.existsAsFile() || (s[(size_t) i] = readStem (f, frames)) == nullptr) return false; }
    out = s; return true;
}

bool separate (const juce::File& demucs, const Pcm& pcm, const juce::String& key, std::array<PcmPtr, kStems>& out, juce::String& error, const std::function<bool()>& stop)
{
    const auto work = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("crate-seven-" + juce::Uuid().toString());
    struct Cleanup { juce::File f; ~Cleanup() { f.deleteRecursively(); } } cleanup { work };
    work.createDirectory();
    const auto in = work.getChildFile ("in.wav"); const int n = pcm.frames();
    {
        juce::AudioBuffer<float> b (2, n); for (int c = 0; c < 2; ++c) { auto* d = b.getWritePointer (c); for (int i = 0; i < n; ++i) d[i] = pcm.get (c, i); }
        if (! exporter::writeWav (in, b, n, kSongSR, 0, 0)) { error = "Can't write temporary files."; return false; }
    }
    auto run = [&] (const juce::StringArray& extra)
    {
        juce::StringArray a { demucs.getFullPathName(), "-n", "htdemucs", "-o", work.getFullPathName() }; a.addArray (extra); a.add (in.getFullPathName());
        juce::ChildProcess p;
        // No output is captured, so a full pipe can never stall it.
        if (! p.start (a, 0)) return -1;
        while (p.isRunning()) { if (stop()) { p.kill(); return -2; } juce::Thread::sleep (100); }
        return (int) p.getExitCode();
    };
    const auto res = work.getChildFile ("htdemucs").getChildFile ("in"); int code = -1;
   #if JUCE_MAC && JUCE_ARM
    code = run ({ "-d", "mps" });
    if (code == -2) return false;
   #endif
    if (! res.getChildFile ("vocals.wav").existsAsFile()) code = run ({});
    if (code == -2) return false;
    std::array<PcmPtr, kStems> s;
    for (int i = 0; i < kStems; ++i)
        if ((s[(size_t) i] = readStem (res.getChildFile (juce::String (files[i]) + ".wav"), n)) == nullptr)
        { error = "Demucs didn't finish (code " + juce::String (code) + "). Using the built-in splitter."; return false; }
    out = s;

    const auto dir = cache (key); dir.createDirectory();
    for (int i = 0; i < kStems; ++i)
    {
        const auto f = dir.getChildFile (juce::String (files[i]) + ".flac"); f.deleteFile(); auto os = f.createOutputStream(); if (os == nullptr) break;
        juce::FlacAudioFormat flac; std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (os.get(), kSongSR, 2, 16, {}, 5)); if (w == nullptr) break; os.release();
        juce::AudioBuffer<float> b (2, n); for (int c = 0; c < 2; ++c) { auto* d = b.getWritePointer (c); for (int k = 0; k < n; ++k) d[k] = s[(size_t) i]->get (c, k); }
        w->writeFromAudioSampleBuffer (b, 0, n);
    }
    return true;
}
}
