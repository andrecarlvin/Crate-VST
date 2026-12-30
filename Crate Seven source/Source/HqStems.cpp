#include "HqStems.h"
#include "Exporter.h"
#include "Dsp.h"
#include <atomic>
#include <string>
#include <thread>

namespace hq
{
static const char* files[kStems] { "vocals", "drums", "bass", "other" };

// Runs the same models as the demucs command, but takes the parts the pads play first, overlaps sections by a tenth
// instead of a quarter, and passes plain samples instead of WAV files. It gets ready, then waits
// for a file called "go" with the frames to do first.
static const char* splitter = R"PY(
import os, sys, time
sys.dont_write_bytecode = False  # -I turns this on, and compiling PyTorch again for every song costs seconds
import numpy as np, torch as th
from demucs.pretrained import get_model
name, out = sys.argv[1:3]
spare = len(sys.argv) > 3
parent, patience = os.getppid(), time.time() + 900
th.set_grad_enabled(False)
th.set_flush_denormal(True)  # near-silent passages otherwise slow the processor down
plain = th.nn.functional.conv_transpose1d

def direct(*a, **k):  # the usual route spends five seconds preparing itself for the last layer
    with th.backends.mkldnn.flags(enabled=False):
        return plain(*a, **k)

th.nn.functional.conv_transpose1d = direct
bag = get_model(name)
device = "mps" if th.backends.mps.is_available() else "cpu"
models = [m.to(device).eval() for m in bag.models]
seg = int(bag.models[0].segment * bag.samplerate)
if spare:  # there is time, so get the slow first run over with
    for m in models:
        if not os.path.exists(out + "/go"):
            m(th.randn(1, 2, seg, device=device) * 0.1)
while not os.path.exists(out + "/go"):
    if os.getppid() != parent or time.time() > patience:
        sys.exit(1)
    time.sleep(0.02)
spans = [tuple(map(int, s.split("-"))) for s in open(out + "/go").read().split(",") if s]
mix = th.from_numpy(np.fromfile(out + "/in.raw", "<f4").reshape(-1, 2).T.copy())
length = mix.shape[-1]
mean, std = mix.mean(), mix.mean(0).std() + 1e-8
mix = (mix - mean) / std
lap = seg // 10

# As few sections as possible over the parts wanted first, then others to fill the gaps between them.
first = []
for a, b in spans:
    while not first or first[-1] + seg < length:
        done = first[-1] + seg - lap // 2 if first else 0
        if done >= b:
            break
        first.append(max(0, min(max(a, done) - lap // 2, length - seg)))
rest, end = [], 0
for s in first + [length]:
    if s > (end - lap // 4 if 0 < end and s < length else end):
        lo, hi = max(0, end - lap), max(0, min(s + lap, length) - seg)
        n = max(0, -((lo - hi) // (seg - lap)))
        rest += [lo + (hi - lo) * k // n for k in range(n + 1)] if n else [max(0, min((lo + hi) // 2, length - seg))]
    end = s + seg
# The parts that need the fewest sections go first, so most pads are ready early.
need = [{s for s in first if s < b and s + seg > a} for a, b in spans]
left, queue = [set(x) for x in need], []
while any(left):
    quick = min((x for x in left if x), key=len)
    queue += sorted(quick)
    left = [x - set(queue) for x in left]
order = queue + rest
fade = th.minimum(th.arange(1, seg + 1), th.arange(seg, 0, -1)).float()
# Later sections fade out before the finished parts, so those never change again.
open_ = th.ones(length)
ramp = 4410
for a, b in spans if rest else []:
    lo, hi = max(0, a - ramp), min(length, b + ramp)
    t = th.arange(lo, hi)
    open_[lo:hi] = th.minimum(open_[lo:hi], th.maximum((a - t) / ramp, (t - b + 1) / ramp).clamp(0, 1))
total, weight = th.zeros(len(bag.sources), 2, length), th.zeros(length)

def save(prefix, parts):
    for i, source in enumerate(bag.sources):
        with open(f"{out}/{prefix}{source}.raw", "wb") as f:
            for a, b in parts:
                x = (total[i, :, a:b] / weight[a:b] * std + mean)
                f.write(x.T.contiguous().numpy().astype("<f4").tobytes())

sent, done = set(), set()
for n, s in enumerate(order, 1):
    piece = mix[:, s:s + seg]
    size = piece.shape[-1]
    w = fade[:size] if n <= len(queue) else fade[:size] * open_[s:s + size]
    piece = th.nn.functional.pad(piece, (0, seg - size))[None].to(device)
    for m, model in enumerate(models):
        y = model(piece)[0, ..., :size].cpu()
        for i in range(len(bag.sources)):
            share = bag.weights[m][i] / sum(w[i] for w in bag.weights)
            if share:
                total[i, :, s:s + size] += y[i] * w * share
        print("PROGRESS", (n - 1 + (m + 1) / len(models)) / len(order), flush=True)
    weight[s:s + size] += w
    done.add(s)
    for i, x in enumerate(need):
        if i not in sent and x <= done:
            save(f"first{i}-", [spans[i]])
            print("FIRST", i, flush=True)
            sent.add(i)
save("", [(0, length)])
)PY";

juce::File homeFolder() { return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".crate-seven"); }
static juce::File cache (const juce::String& key, bool best) { return homeFolder().getChildFile ("stems").getChildFile (key + (best ? "-best" : "")); }

static int follow (juce::ChildProcess& p, const std::function<void (const juce::String&)>& onLine, const std::function<bool()>& stop)
{
    juce::CriticalSection lock; juce::StringArray lines; std::atomic<bool> ended { false };
    // Reading blocks, so it has its own thread: a full pipe never stalls the program, and Cancel stays quick.
    std::thread reader ([&]
    {
        std::string s; char c;
        auto flush = [&] { if (! s.empty()) { const juce::ScopedLock l (lock); lines.add (juce::String::fromUTF8 (s.data(), (int) s.size())); s.clear(); } };
        while (p.readProcessOutput (&c, 1) == 1) { if (c == '\n' || c == '\r') flush(); else if (s.size() < 65536) s += c; }
        flush(); ended = true;
    });
    auto drain = [&] { juce::StringArray l; { const juce::ScopedLock sl (lock); l.swapWith (lines); } for (auto& x : l) onLine (x); };
    bool stopped = false;
    while (! ended) { drain(); if (! stopped && stop()) { stopped = true; p.kill(); } juce::Thread::sleep (40); }
    reader.join(); drain();
    if (stopped) return -2;
    p.waitForProcessToFinish (5000);
    return (int) p.getExitCode();
}

int runProcess (const juce::StringArray& args, const std::function<void (const juce::String&)>& onLine, const std::function<bool()>& stop)
{
    juce::ChildProcess p; return p.start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr) ? follow (p, onLine, stop) : -1;
}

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

static PcmPtr readStem (const juce::File& f, int frames, float gain = 1)
{
    juce::WavAudioFormat wav; juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->sampleRate != kSongSR || std::abs (r->lengthInSamples - frames) > 4096) return {};
    auto p = std::make_shared<Pcm>(); p->d.resize ((size_t) frames * 2);
    juce::AudioBuffer<float> b (2, 65536);
    for (int at = 0; at < frames; at += 65536)
    {
        const int n = juce::jmin (65536, frames - at); b.clear(); r->read (&b, 0, n, at, true, true);
        for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) p->d[(size_t) (at + i) * 2 + (size_t) c] = gain * b.getSample (r->numChannels > 1 ? c : 0, i);
    }
    return p;
}

// The splitter leaves a little of the song out of all four parts. Drums and Music get it back, so that together they are exactly the song.
static void addUp (std::array<PcmPtr, kStems>& s, const Pcm& song, int from)
{
    const bool made = s[Music] != nullptr; if (! made) { s[Music] = std::make_shared<Pcm>(); s[Music]->d.resize (s[0]->d.size()); }
    auto& drums = s[Drums]->d; auto& music = s[Music]->d; const float share = made ? 0.5f : 0.0f;      // drums and music both score better with half each; vocals and bass stay clean
    for (size_t i = 0; i < music.size(); ++i) { const float left = song.d[(size_t) from * 2 + i] - s[Vocals]->d[i] - drums[i] - s[Bass]->d[i] - music[i]; drums[i] += left * share; music[i] += left * (1 - share); }
}

bool loadCached (const juce::String& key, bool best, const Pcm& song, std::array<PcmPtr, kStems>& out)
{
    std::array<PcmPtr, kStems> s;
    for (int i = 0; i < 3; ++i)                                                 // Music is what is left
    {
        const auto dir = cache (key, best), half = dir.getChildFile (juce::String (files[i]) + "-half.flac"), old = dir.getChildFile (juce::String (files[i]) + ".flac");      // before 1.6 they were 16-bit, at full level
        const bool now = half.existsAsFile(); if (! now && ! old.existsAsFile()) return false;
        if ((s[(size_t) i] = readStem (now ? half : old, song.frames(), now ? 2.0f : 1.0f)) == nullptr) return false;
    }
    addUp (s, song, 0); out = s; return true;
}

static juce::StringArray lowPriority()
{
   #if JUCE_MAC || JUCE_LINUX
    return { "/usr/bin/nice", "-n", "15" };                                            // the DAW's audio comes first
   #else
    return {};
   #endif
}

struct Engine
{
    juce::File work = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("crate-seven-" + juce::Uuid().toString()); juce::ChildProcess process; bool best = false;
    Engine() { work.createDirectory(); }
    ~Engine() { if (process.isRunning()) { process.kill(); process.waitForProcessToFinish (2000); } work.deleteRecursively(); }
};

static std::shared_ptr<Engine> start (const juce::File& demucs, bool best, bool spare)
{
    if (demucs == juce::File()) return {};
   #if JUCE_WINDOWS
    const auto python = demucs.getSiblingFile ("python.exe");
   #else
    const auto python = demucs.getSiblingFile ("python3");
   #endif
    if (! python.existsAsFile()) return {};
    auto e = std::make_shared<Engine>(); e->best = best; const auto script = e->work.getChildFile ("split.py"); if (! script.replaceWithText (splitter)) return {};
    auto args = lowPriority(); args.addArray ({ python.getFullPathName(), "-I", script.getFullPathName(), best ? "htdemucs_ft" : "htdemucs", e->work.getFullPathName() }); if (spare) args.add ("spare");
    return e->process.start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr) ? e : nullptr;
}

static juce::CriticalSection spareLock; static std::shared_ptr<Engine> spareEngine;
std::shared_ptr<Engine> warmUp (const juce::File& demucs, bool best)
{
    std::shared_ptr<Engine> e; { const juce::ScopedLock l (spareLock); e.swap (spareEngine); }      // stopping one takes a moment, so never while holding the lock
    if (e != nullptr && e->best == best && e->process.isRunning()) return e;
    return start (demucs, best, false);
}
void keepReady (bool best)
{
    { const juce::ScopedLock l (spareLock); if (spareEngine != nullptr && spareEngine->best == best && spareEngine->process.isRunning()) return; }
    auto e = start (findDemucs(), best, true); const juce::ScopedLock l (spareLock); e.swap (spareEngine);
}
void giveBack (std::shared_ptr<Engine> e) { if (e != nullptr && e->process.isRunning()) { const juce::ScopedLock l (spareLock); if (spareEngine == nullptr) spareEngine = e; } }
void releaseSpare() { std::shared_ptr<Engine> e; const juce::ScopedLock l (spareLock); e.swap (spareEngine); }

bool separate (const juce::File& demucs, std::shared_ptr<Engine> engine, const Pcm& pcm, bool best, std::array<PcmPtr, kStems>& out, juce::String& error, const std::function<bool (float)>& progress,
               const Spans& first, const std::function<void (int, const std::array<PcmPtr, kStems>&)>& onFirst)
{
    const int n = pcm.frames(); const juce::String model (best ? "htdemucs_ft" : "htdemucs"); juce::String lastLine;
    if (engine == nullptr || engine->best != best || ! engine->process.isRunning()) engine = warmUp (demucs, best);
    if (engine != nullptr)
    {
        const auto& work = engine->work; juce::StringArray spans; for (auto& [a, b] : first) spans.add (juce::String (a) + "-" + juce::String (b));
        if (! work.getChildFile ("in.raw").replaceWithData (pcm.d.data(), pcm.d.size() * sizeof (float)) || ! work.getChildFile ("go.part").replaceWithText (spans.joinIntoString (",")) || ! work.getChildFile ("go.part").moveFileTo (work.getChildFile ("go"))) { error = "Can't write temporary files."; return false; }
        auto read = [&] (const juce::String& prefix, int frames, std::array<PcmPtr, kStems>& to)
        {
            for (int i = 0; i < kStems; ++i)
            {
                juce::FileInputStream f (work.getChildFile (prefix + files[i] + ".raw")); const auto bytes = (size_t) frames * 2 * sizeof (float); if (! f.openedOk() || f.getTotalLength() != (juce::int64) bytes) return false;
                auto p = std::make_shared<Pcm>(); p->d.resize ((size_t) frames * 2); if ((size_t) f.read (p->d.data(), bytes) != bytes) return false; to[(size_t) i] = p;
            }
            return true;
        };
        float done = 0;
        const int code = follow (engine->process, [&] (const juce::String& l)
        {
            if (l.startsWith ("PROGRESS")) done = juce::jlimit (0.0f, 1.0f, l.substring (9).getFloatValue());
            else if (l.startsWith ("FIRST")) { const int i = l.substring (6).getIntValue(); std::array<PcmPtr, kStems> s; if (onFirst && i < (int) first.size() && read ("first" + juce::String (i) + "-", first[(size_t) i].second - first[(size_t) i].first, s)) { addUp (s, pcm, first[(size_t) i].first); onFirst (i, s); } }
        }, [&] { return ! progress (done); });
        if (code == -2) return false;
        std::array<PcmPtr, kStems> s; if (code == 0 && read ({}, n, s)) { addUp (s, pcm, 0); out = s; return true; }
    }

    const auto work = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("crate-seven-" + juce::Uuid().toString());
    struct Cleanup { juce::File f; ~Cleanup() { f.deleteRecursively(); } } cleanup { work };
    work.createDirectory();

    // Demucs was installed some other way: use its own command.
    const auto in = work.getChildFile ("in.wav");
    {
        juce::AudioBuffer<float> b (2, n); for (int c = 0; c < 2; ++c) { auto* d = b.getWritePointer (c); for (int i = 0; i < n; ++i) d[i] = pcm.get (c, i); }
        if (! exporter::writeWav (in, b, n, kSongSR, 0, 0)) { error = "Can't write temporary files."; return false; }
    }
    const int passes = best ? kStems : 1;
    auto run = [&] (const juce::StringArray& extra)
    {
        auto a = lowPriority();
        // Clamping keeps every stem at its true level; the default would turn a loud stem down on its own.
        a.addArray ({ demucs.getFullPathName(), "-n", model, "--clip-mode", "clamp", "-o", work.getFullPathName() }); a.addArray (extra); a.add (in.getFullPathName());
        int pass = 0; float last = 0, done = 0;
        return runProcess (a, [&] (const juce::String& l)
        {
            if (! l.contains ("%|")) { if (l.trim().isNotEmpty()) lastLine = l.trim(); return; }
            const float f = juce::jlimit (0.0f, 1.0f, l.trimStart().upToFirstOccurrenceOf ("%", false, false).getFloatValue() / 100.0f);
            if (f < last - 0.5f) pass = juce::jmin (pass + 1, passes - 1);             // each model draws its own bar
            last = f; done = ((float) pass + f) / (float) passes;
        }, [&] { return ! progress (done); });
    };
    const auto res = work.getChildFile (model).getChildFile ("in"); int code = -1;
   #if JUCE_MAC && JUCE_ARM
    code = run ({ "-d", "mps" });
    if (code == -2) return false;
   #endif
    if (! res.getChildFile ("vocals.wav").existsAsFile()) code = run ({});
    if (code == -2) return false;
    std::array<PcmPtr, kStems> s;
    for (int i = 0; i < kStems; ++i)
        if ((s[(size_t) i] = readStem (res.getChildFile (juce::String (files[i]) + ".wav"), n)) == nullptr)
        { error = "Demucs didn't finish (" + (code == -1 ? juce::String ("it wouldn't start") : lastLine.isNotEmpty() ? lastLine.substring (0, 80) : "code " + juce::String (code)) + "). Using the quick stems."; return false; }
    addUp (s, pcm, 0); out = s; return true;
}

void saveCached (const juce::String& key, bool best, const std::array<PcmPtr, kStems>& s)
{
    const int n = s[0]->frames(); const auto dir = cache (key, best); dir.createDirectory();
    for (int i = 0; i < 3; ++i)
    {
        // Half level, because one part alone can peak higher than the song. Written aside first, in case two copies of the plugin save the same song.
        juce::TemporaryFile temp (dir.getChildFile (juce::String (files[i]) + "-half.flac")); auto os = temp.getFile().createOutputStream(); if (os == nullptr) break;
        juce::FlacAudioFormat flac; std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (os.get(), kSongSR, 2, 24, {}, 2)); if (w == nullptr) break; os.release();
        juce::AudioBuffer<float> b (2, n); for (int c = 0; c < 2; ++c) { auto* d = b.getWritePointer (c); for (int k = 0; k < n; ++k) d[k] = 0.5f * s[(size_t) i]->get (c, k); }
        const bool ok = w->writeFromAudioSampleBuffer (b, 0, n); w.reset(); if (! ok || ! temp.overwriteTargetFileWithTemporary()) break;
    }
}
}
