#if __APPLE__
 #define Point CarbonDummyPointName
 #define Component CarbonDummyCompName
 #include <AudioToolbox/AudioToolbox.h>
 #undef Point
 #undef Component
#endif
#include "WebmOpus.h"
#include "Song.h"
#include <thread>
#include <vector>

namespace webm
{
#if JUCE_MAC
struct Packets
{
    juce::MemoryBlock data; std::vector<std::pair<size_t, size_t>> at;     // where each Opus packet starts, and its size
    int channels = 2, skip = 0;
};

// Reads an EBML number. With keepMarker the length bits stay in, as element IDs are written.
static bool vint (const juce::uint8* d, size_t size, size_t& pos, juce::uint64& v, bool keepMarker, bool* unknown = nullptr)
{
    if (pos >= size || d[pos] == 0) return false;
    int len = 1; for (int m = 0x80; ! (d[pos] & m); m >>= 1) ++len;
    if (pos + (size_t) len > size) return false;
    v = keepMarker ? d[pos] : (juce::uint64) (d[pos] & (0xff >> len)); bool ones = (d[pos] & (0xff >> len)) == (0xff >> len);
    for (int i = 1; i < len; ++i) { v = (v << 8) | d[pos + (size_t) i]; ones = ones && d[pos + (size_t) i] == 0xff; }
    if (unknown) *unknown = ones;
    pos += (size_t) len; return true;
}

static bool readPackets (const juce::File& f, Packets& p)
{
    if (! f.loadFileAsData (p.data)) return false;
    const auto* d = static_cast<const juce::uint8*> (p.data.getData()); const size_t size = p.data.getSize(); size_t pos = 0; bool opus = false;
    while (pos < size)
    {
        juce::uint64 id = 0, len = 0; bool open = false;
        if (! vint (d, size, pos, id, true) || ! vint (d, size, pos, len, false, &open)) return false;
        // Step inside the containers that matter, and read everything else in one go.
        if (id == 0x18538067 || id == 0x1654AE6B || id == 0xAE || id == 0x1F43B675 || id == 0xA0) continue;
        if (open || len > size - pos) return false;
        const auto* e = d + pos; const size_t n = (size_t) len;
        if (id == 0x86) opus = juce::String::fromUTF8 ((const char*) e, (int) n).startsWith ("A_OPUS");
        else if (id == 0x63A2 && n >= 19 && memcmp (e, "OpusHead", 8) == 0) { p.channels = e[9]; p.skip = e[10] | (e[11] << 8); }
        else if (id == 0xA3 || id == 0xA1)
        {
            size_t q = 0; juce::uint64 track = 0;
            if (! vint (e, n, q, track, false) || q + 3 >= n || (e[q + 2] & 0x06) != 0) return false;      // laced blocks aren't used by YouTube
            const size_t start = pos + q + 3, bytes = n - q - 3; const int toc = d[start], config = toc >> 3;
            const bool twentyMs = config >= 16 ? (config & 3) == 3 : config >= 12 ? (config & 1) == 1 : (config & 3) == 1;
            if (! twentyMs || (toc & 3) != 0) return false;                                                  // the decoder is set up for one 20 ms frame per packet
            p.at.push_back ({ start, bytes });
        }
        pos += n;
    }
    return opus && ! p.at.empty() && (p.channels == 1 || p.channels == 2);
}

struct Feed { const Packets& p; size_t next = 0, end = 0; AudioStreamPacketDescription desc {}; };
static OSStatus feed (AudioConverterRef, UInt32* count, AudioBufferList* io, AudioStreamPacketDescription** desc, void* user)
{
    auto& f = *static_cast<Feed*> (user);
    if (f.next >= f.end) { *count = 0; io->mBuffers[0].mDataByteSize = 0; return noErr; }
    const auto [start, bytes] = f.p.at[f.next++];
    io->mNumberBuffers = 1; io->mBuffers[0].mNumberChannels = (UInt32) f.p.channels; io->mBuffers[0].mDataByteSize = (UInt32) bytes;
    io->mBuffers[0].mData = const_cast<char*> (static_cast<const char*> (f.p.data.getData()) + start);
    f.desc = { 0, 0, (UInt32) bytes }; if (desc) *desc = &f.desc;
    *count = 1; return noErr;
}

static bool decode (const Packets& p, size_t first, size_t last, const std::function<bool (const float*, int)>& sink)
{
    AudioStreamBasicDescription in {}, out {};
    in.mFormatID = kAudioFormatOpus; in.mSampleRate = 48000; in.mChannelsPerFrame = (UInt32) p.channels; in.mFramesPerPacket = 960;
    out.mFormatID = kAudioFormatLinearPCM; out.mSampleRate = kSongSR; out.mChannelsPerFrame = in.mChannelsPerFrame; out.mBitsPerChannel = 32;
    out.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked; out.mFramesPerPacket = 1; out.mBytesPerFrame = out.mBytesPerPacket = 4 * out.mChannelsPerFrame;
    AudioConverterRef c = nullptr; if (AudioConverterNew (&in, &out, &c) != noErr) return false;
    UInt32 finest = kAudioConverterSampleRateConverterComplexity_Mastering; AudioConverterSetProperty (c, kAudioConverterSampleRateConverterComplexity, sizeof (finest), &finest);
    Feed f { p, first, last }; std::vector<float> buf (8192 * (size_t) p.channels); bool ok = true;
    for (;;)
    {
        AudioBufferList l; l.mNumberBuffers = 1; l.mBuffers[0] = { (UInt32) p.channels, (UInt32) (buf.size() * 4), buf.data() };
        UInt32 frames = 8192; if (AudioConverterFillComplexBuffer (c, feed, &f, &frames, &l, nullptr) != noErr) { ok = false; break; }
        if (frames == 0) break;
        if (! sink (buf.data(), (int) frames)) { ok = false; break; }
    }
    AudioConverterDispose (c); return ok;
}

bool canDecode() { return true; }
bool toFlac (const juce::File& src, const juce::File& dst, const std::function<bool()>& stop)
{
    Packets p; if (! readPackets (src, p)) return false;
    // Straight to the plugin's own sample rate, so nothing has to convert it again.
    // In parts, side by side. Each starts a second early, for the decoder to settle, and runs a little over; 960 samples become exactly 882.
    const size_t packets = p.at.size(), ch = (size_t) p.channels, parts = juce::jlimit ((size_t) 1, (size_t) juce::jlimit (1, 8, juce::SystemStats::getNumPhysicalCpus()), packets / 500);
    static_assert (kSongSR == 44100.0); constexpr size_t each = 882, early = 50, over = 5; const auto total = (juce::int64) (packets * each);
    std::vector<float> song (packets * each * ch); std::vector<char> good (parts, 0); std::vector<std::thread> crew;
    for (size_t k = 0; k < parts; ++k) crew.emplace_back ([&, k]
    {
        const size_t a = packets * k / parts, b = packets * (k + 1) / parts, from = a > early ? a - early : 0; size_t at = from * each * ch; const size_t lo = a * each * ch, hi = b * each * ch;
        const bool ok = decode (p, from, juce::jmin (packets, b + over), [&] (const float* d, int n)
        {
            for (size_t i = 0, m = (size_t) n * ch; i < m; ++i, ++at) if (at >= lo && at < hi) song[at] = d[i];
            return ! stop();
        });
        good[k] = ok && (at >= hi || (k + 1 == parts && at + 4800 * ch > hi));
    });
    for (auto& t : crew) t.join();
    for (auto g : good) if (! g) return false;
    // Decoded peaks can go past full scale. Turn the whole song down just enough not to clip.
    float peak = 0; for (auto x : song) peak = juce::jmax (peak, std::abs (x));
    const float gain = peak > 0.999f ? 0.999f / peak : 1.0f;

    juce::TemporaryFile temp (dst); auto os = std::make_unique<juce::FileOutputStream> (temp.getFile()); if (! os->openedOk()) return false;
    juce::FlacAudioFormat flac; std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (os.get(), kSongSR, (unsigned) p.channels, 24, {}, 2)); if (! w) return false;
    os.release(); juce::AudioBuffer<float> b (p.channels, 65536); bool ok = true;
    for (auto at = (juce::int64) (p.skip * kSongSR / 48000); ok && at < total; at += 65536)
    {
        const int m = (int) juce::jmin ((juce::int64) 65536, total - at);
        for (int c = 0; c < p.channels; ++c) { auto* o = b.getWritePointer (c); const auto* i = song.data() + at * p.channels + c; for (int k = 0; k < m; ++k) o[k] = gain * i[k * p.channels]; }
        ok = ! stop() && w->writeFromAudioSampleBuffer (b, 0, m);
    }
    w.reset(); return ok && temp.overwriteTargetFileWithTemporary();
}
#else
bool canDecode() { return false; }
bool toFlac (const juce::File&, const juce::File&, const std::function<bool()>&) { return false; }
#endif
}
