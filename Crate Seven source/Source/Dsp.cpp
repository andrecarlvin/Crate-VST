#include "Dsp.h"
#include "KeyModel.h"
#include <thread>
#include <mutex>
#include <deque>
#include <atomic>
#include <complex>
#include "../ThirdParty/signalsmith-stretch/signalsmith-stretch.h"
#include <cmath>

namespace dsp7
{
static constexpr float kPi = juce::MathConstants<float>::pi;

static std::vector<float> hann (int n)
{
    std::vector<float> w ((size_t) n);
    for (int i = 0; i < n; ++i) w[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) n);
    return w;
}

// ---------------------------------------------------------------- resampling
struct SincTable
{
    static constexpr int half = 16, res = 512;
    std::vector<float> t;
    SincTable() : t ((size_t) (half * res + 2), 0.0f)
    {
        for (int i = 0; i <= half * res; ++i)
        {
            const double x = i / (double) res, w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * x / half);
            t[(size_t) i] = (float) (i == 0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x) * w);
        }
    }
    float at (double x) const
    {
        x = std::abs (x) * res; const int i = (int) x;
        if (i >= half * res) return 0.0f;
        const float f = (float) (x - i);
        return t[(size_t) i] + f * (t[(size_t) i + 1] - t[(size_t) i]);
    }
};

std::vector<float> resample (const float* in, int inFrames, double start, double step, int outFrames)
{
    static const SincTable table;
    std::vector<float> out ((size_t) juce::jmax (0, outFrames), 0.0f);
    const double fc = juce::jmin (1.0, 1.0 / step), reach = SincTable::half / fc;
    for (int i = 0; i < outFrames; ++i)
    {
        const double pos = start + i * step;
        const int a = juce::jmax (0, (int) std::ceil (pos - reach)), b = juce::jmin (inFrames - 1, (int) std::floor (pos + reach));
        double s = 0;
        for (int k = a; k <= b; ++k) s += in[k] * table.at ((pos - k) * fc);
        out[(size_t) i] = (float) (s * fc);
    }
    return out;
}

// ---------------------------------------------------------------- decoding
PcmPtr decode (const juce::File& file, juce::String& error, double maxSeconds)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (! r) { error = file.existsAsFile() ? "That file type can't be read. Try WAV, AIFF, FLAC, OGG or MP3." : "The audio file is missing: " + file.getFileName(); return {}; }
    if (r->sampleRate < 8000 || r->lengthInSamples < (juce::int64) (r->sampleRate * 1.0)) { error = "That file is too short to chop. It needs at least a second of audio."; return {}; }

    const int n = (int) juce::jmin ((double) r->lengthInSamples, maxSeconds * r->sampleRate);
    juce::AudioBuffer<float> b (2, n);
    r->read (&b, 0, n, 0, true, true);
    if (r->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, n);
    const float peak = b.getMagnitude (0, n);
    if (peak < 1.0e-4f) { error = "That file is silent."; return {}; }
    b.applyGain (juce::jlimit (0.25f, 4.0f, 0.95f / peak));

    auto p = std::make_shared<Pcm>(); p->fileSeconds = r->lengthInSamples / r->sampleRate;
    const double step = r->sampleRate / kSongSR;
    const int m = (int) (n / step);
    p->d.resize ((size_t) m * 2);
    for (int c = 0; c < 2; ++c)
    {
        if (std::abs (step - 1.0) < 1e-9) for (int i = 0; i < m; ++i) p->d[(size_t) i * 2 + (size_t) c] = b.getSample (c, i);
        else { auto v = resample (b.getReadPointer (c), n, 0, step, m); for (int i = 0; i < m; ++i) p->d[(size_t) i * 2 + (size_t) c] = v[(size_t) i]; }
    }
    return p;
}

std::vector<float> overview (const Pcm& p, int columns)
{
    std::vector<float> o ((size_t) columns, 0.0f);
    const int n = p.frames();
    for (int c = 0; c < columns; ++c)
    {
        const int a = (int) ((juce::int64) n * c / columns), b = (int) ((juce::int64) n * (c + 1) / columns);
        float m = 0;
        for (int i = a; i < b; i += 4) m = juce::jmax (m, std::abs (p.get (0, i)), std::abs (p.get (1, i)));
        o[(size_t) c] = m;
    }
    return o;
}

// ---------------------------------------------------------------- tempo, beats, key
static constexpr int kHop = 256;

struct Flux { std::vector<float> all, low; double rate = kSongSR / kHop; };

static Flux onsetFlux (const Pcm& p, int from = 0, int count = -1)
{
    constexpr int order = 10, N = 1 << order, bands = 36;
    static const auto win = hann (N);
    if (count < 0) count = p.frames();
    const int frames = juce::jmax (0, count / kHop);
    std::array<int, bands + 1> edge {};
    for (int b = 0; b <= bands; ++b)
        edge[(size_t) b] = juce::jmax (b + 1, (int) (45.0 * std::pow (15000.0 / 45.0, b / (double) bands) * N / kSongSR));
    Flux f; f.all.assign ((size_t) frames, 0); f.low = f.all;
    auto part = [&] (int first, int last)
    {
        juce::dsp::FFT fft (order); std::array<float, bands> prev {}; std::vector<float> buf (2 * N); const int from0 = juce::jmax (0, first - 1);
        for (int i = from0; i < last; ++i)
        {
            std::fill (buf.begin(), buf.end(), 0.0f);
            const int s = from + i * kHop - N / 2;
            for (int k = 0; k < N; ++k) buf[(size_t) k] = 0.5f * (p.get (0, s + k) + p.get (1, s + k)) * win[(size_t) k];
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            float sum = 0, low = 0;
            for (int b = 0; b < bands; ++b)
            {
                float e = 0; const int a = edge[(size_t) b], z = juce::jmax (a + 1, edge[(size_t) b + 1]);
                for (int k = a; k < z; ++k) e += buf[(size_t) k] * buf[(size_t) k];
                const float l = std::log (1.0f + 10.0f * std::sqrt (e / (float) (z - a)));
                const float d = i > from0 ? juce::jmax (0.0f, l - prev[(size_t) b]) : 0.0f;
                sum += d; if (b < 9) low += d;
                prev[(size_t) b] = l;
            }
            if (i >= first) { f.all[(size_t) i] = sum / bands; f.low[(size_t) i] = low / 9; }
        }
    };
    const int parts = juce::jlimit (1, 4, frames / 5000); std::vector<std::thread> crew;
    for (int k = 1; k < parts; ++k) crew.emplace_back (part, (int) ((juce::int64) frames * k / parts), (int) ((juce::int64) frames * (k + 1) / parts));
    part (0, frames / parts); for (auto& t : crew) t.join();
    return f;
}

static std::vector<float> normalise (std::vector<float> x, int radius)
{
    const int n = (int) x.size(); if (n == 0) return x;
    std::vector<double> c ((size_t) n + 1, 0.0);
    for (int i = 0; i < n; ++i) c[(size_t) i + 1] = c[(size_t) i] + x[(size_t) i];
    std::vector<float> y ((size_t) n); double sq = 0;
    for (int i = 0; i < n; ++i)
    {
        const int a = juce::jmax (0, i - radius), b = juce::jmin (n, i + radius + 1);
        y[(size_t) i] = juce::jmax (0.0f, x[(size_t) i] - (float) ((c[(size_t) b] - c[(size_t) a]) / (b - a)));
        sq += y[(size_t) i] * y[(size_t) i];
    }
    const float g = (float) (1.0 / std::sqrt (sq / n + 1e-12));
    for (auto& v : y) v *= g;
    return y;
}

// Where the bars start, and whether they have three or four beats.
static void findBars (Analysis& a, const Flux& f)
{
    const int n = (int) a.features.size(); if (n < 12) return;
    std::vector<double> low ((size_t) n), change ((size_t) n), chord ((size_t) n); int first = -1; double loudest = 0;
    for (auto& x : a.features) loudest = juce::jmax (loudest, (double) x.level);
    for (int i = 0; i < n; ++i)
    {
        if (first < 0 && a.features[(size_t) i].level > 0.05 * loudest) first = i;
        const int c = (int) (a.beats[(size_t) i] * kSongSR / kHop); for (int k = c - 6; k <= c + 6; ++k) if (k >= 0 && k < (int) f.low.size()) low[(size_t) i] = juce::jmax (low[(size_t) i], (double) f.low[(size_t) k]);
        if (i > 0) for (size_t q = 0; q < 12; ++q) change[(size_t) i] += std::abs (a.features[(size_t) i].chroma[q] - a.features[(size_t) i - 1].chroma[q]);
    }
    auto even = [n] (std::vector<double>& v) { double m = 1e-9; for (auto x : v) m += x / n; for (auto& x : v) x /= m; }; even (low); even (change);
    auto repeats = [&] (int lag) { double xy = 0, xx = 1e-9; for (int i = 1; i + lag < n; ++i) { const double x = low[(size_t) i] + change[(size_t) i] - 2, y = low[(size_t) (i + lag)] + change[(size_t) (i + lag)] - 2; xy += x * y; xx += 0.5 * (x * x + y * y); } return xy / xx; };
    a.beatsPerBar = n > 40 && repeats (3) > 0.2 && repeats (3) + repeats (6) > repeats (4) + repeats (8) + 0.3 ? 3 : 4;
    const int bar = a.beatsPerBar; std::array<double, 4> phase {};
    for (int i = bar; i + bar <= n; ++i)                                                         // the notes change at a bar line: a bar before against a bar after
    {
        double xy = 0, xx = 1e-9, yy = 1e-9; for (size_t q = 0; q < 12; ++q) { double x = 0, y = 0; for (int k = 0; k < bar; ++k) { x += a.features[(size_t) (i - 1 - k)].chroma[q]; y += a.features[(size_t) (i + k)].chroma[q]; } xy += x * y; xx += x * x; yy += y * y; }
        chord[(size_t) i] = 1 - xy / std::sqrt (xx * yy);
    }
    even (chord); for (int i = 0; i < n; ++i) phase[(size_t) (i % bar)] += (low[(size_t) i] + chord[(size_t) i]) * bar / n;
    phase[(size_t) (juce::jmax (0, first) % bar)] += 0.12;                                       // most songs start on a bar line
    a.downbeat = (int) (std::max_element (phase.begin(), phase.begin() + bar) - phase.begin());
}

static void fillFeatures (const Pcm& p, Analysis& a, const Flux& f)
{
    constexpr int order = 13, N = 1 << order;
    juce::dsp::FFT fft (order); static const auto win = hann (N);
    const int n = (int) a.beats.size();
    a.features.assign ((size_t) n, {});
    std::vector<float> buf (2 * N);
    for (int i = 0; i < n; ++i)
    {
        auto& bf = a.features[(size_t) i];
        const double t0 = a.beats[(size_t) i], t1 = a.timeOfBeat (i + 1);
        const int s0 = (int) (t0 * kSongSR), s1 = (int) (t1 * kSongSR);
        double e = 0; for (int s = s0; s < s1; s += 4) { const float v = p.get (0, s) + p.get (1, s); e += v * v; }
        bf.level = (float) std::sqrt (e / juce::jmax (1, (s1 - s0) / 4)) * 0.5f;
        for (int k = juce::jmax (0, s0 / kHop); k < juce::jmin ((int) f.all.size(), s1 / kHop); ++k) bf.flux += f.all[(size_t) k];
        const int s = s0 + juce::jmax (0, ((s1 - s0) - N) / 2);
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int k = 0; k < N; ++k) buf[(size_t) k] = 0.5f * (p.get (0, s + k) + p.get (1, s + k)) * win[(size_t) k];
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        float norm = 1e-9f;
        for (int k = 12; k < N / 2 && k * kSongSR / N < 2000.0; ++k)
        {
            const float m = buf[(size_t) k];
            if (m < buf[(size_t) k - 1] || m < buf[(size_t) k + 1]) continue;                   // spectral peaks only
            const float l = buf[(size_t) k - 1], r = buf[(size_t) k + 1];
            const double bin = k + 0.5 * (l - r) / (l - 2 * m + r - 1e-12f);
            const double midi = 69.0 + 12.0 * std::log2 (bin * kSongSR / N / 440.0);
            bf.chroma[(size_t) (((int) std::lround (midi) % 12 + 12) % 12)] += std::sqrt (m);
        }
        for (auto v : bf.chroma) norm = juce::jmax (norm, v);
        for (auto& v : bf.chroma) v /= norm;
    }
    findBars (a, f);
}

// The song's key: how strong each note is across the whole song, compared with what each of the 24 keys looks like (KeyModel.h).
static void findKey (const Pcm& p, Analysis& a)
{
    constexpr int order = 14, N = 1 << order, hop = N / 2, notes = keymodel::notes, lowest = 24;
    juce::dsp::FFT fft (order); const auto win = hann (N); std::vector<float> buf (2 * N);
    struct Peak { float midi, size; int frame; }; std::vector<Peak> peaks; double cx = 0, cy = 0; std::vector<double> sum (2050);
    for (int s = 0, frame = 0; s + N <= juce::jmax (N, p.frames()); s += hop, ++frame)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int k = 0; k < N; ++k) buf[(size_t) k] = 0.5f * (p.get (0, s + k) + p.get (1, s + k)) * win[(size_t) k];
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        for (int k = 0; k < 2048; ++k) sum[(size_t) k + 1] = sum[(size_t) k] + buf[(size_t) k];
        for (int k = 14; k < 1600; ++k)                                                         // 38 Hz to 4.3 kHz
        {
            const float m = buf[(size_t) k], l = buf[(size_t) k - 1], r = buf[(size_t) k + 1]; if (m <= l || m < r) continue;
            const int z0 = k * 3 / 4, z1 = juce::jmin (2048, k * 4 / 3 + 4); const float over = m / ((float) ((sum[(size_t) z1] - sum[(size_t) z0]) / (z1 - z0)) + 1e-3f);
            if (over < 1.2f) continue;                                                           // no louder than what's around it: noise
            const float midi = 69 + 12 * std::log2 ((k + 0.5f * (l - r) / (l - 2 * m + r - 1e-12f)) * (float) kSongSR / N / 440); peaks.push_back ({ midi, std::sqrt (m), frame });
            const double q = juce::MathConstants<double>::twoPi * midi; cx += over * std::cos (q); cy += over * std::sin (q);
        }
    }
    const float tuning = (float) (std::atan2 (cy, cx) / juce::MathConstants<double>::twoPi);     // records are often a little sharp or flat
    std::array<double, notes> total {};
    for (size_t i = 0; i < peaks.size();)
    {
        std::array<float, notes> now {}; float top = 1e-9f; const int frame = peaks[i].frame;
        for (; i < peaks.size() && peaks[i].frame == frame; ++i)
        {
            const float q = peaks[i].midi - tuning; const int z = (int) std::lround (q) - lowest; if (z < 0 || z >= notes) continue;
            const float d = q - std::round (q), v = peaks[i].size * std::exp (-12 * d * d); now[(size_t) z] = juce::jmax (now[(size_t) z], v); top = juce::jmax (top, v);
        }
        for (int z = 0; z < notes; ++z) total[(size_t) z] += now[(size_t) z] / top;
    }
    double mean = 1e-9; for (auto v : total) mean += v / notes;
    double best = -1e9;
    for (int root = 0; root < 12; ++root)
        for (int m = 0; m < 2; ++m)
        {
            double v = keymodel::bias[m];
            for (int z = 0; z < notes; ++z) v += keymodel::weight[m][z] * std::sqrt (total[(size_t) (z / 12 * 12 + (z + root) % 12)] / mean);
            if (v > best) { best = v; a.key = root; a.minor = m == 1; }
        }
}

// Autocorrelation at half a beat, one beat and two beats, and how common each tempo is. Weights learned from 400 songs with known tempos.
static double roughTempo (const std::vector<float>& env, double rate)
{
    const int n = (int) env.size(), maxLag = juce::jmin (n / 2, (int) (rate * 60 / 55 * 2) + 2);
    std::vector<double> ac ((size_t) juce::jmax (1, maxLag + 1), 0.0);
    for (int l = (int) (rate * 60 / 200 / 2) - 1; l <= maxLag; ++l) { double s = 0; for (int i = l; i < n; ++i) s += env[(size_t) i] * env[(size_t) (i - l)]; ac[(size_t) l] = s / (n - l); }
    auto acAt = [&] (double l) { const int i = (int) l; if (i < 1 || i + 1 > maxLag) return 0.0; const double x = l - i; return ac[(size_t) i] * (1 - x) + ac[(size_t) i + 1] * x; };
    static constexpr double usual[8][2] { { 62, -2.96 }, { 72, 2.01 }, { 84, 0.69 }, { 98, 1.45 }, { 114, 1.16 }, { 132, 1.98 }, { 155, -1.67 }, { 182, -1.11 } };
    double best = -1e9, bpm = 100;
    for (double b = 55; b <= 195; b *= 1.002)
    {
        const double lag = rate * 60 / b; double s = 6.60 * acAt (lag * 0.5) + 6.22 * acAt (lag) + 5.35 * acAt (lag * 2);
        for (auto& u : usual) { const double o = std::log2 (b / u[0]) / 0.12; s += u[1] * std::exp (-0.5 * o * o); }
        if (s > best) { best = s; bpm = b; }
    }
    return bpm;
}

// The pulse that fits the whole song best, close to a rough guess. Far finer than counting beats: a few hundredths of a BPM.
static double steadyTempo (const std::vector<float>& env, double rate, double rough)
{
    const int n = (int) env.size(); if (n < rate * 8) return rough;
    double best = -1, bpm = rough;
    auto fit = [&] (double from, double to, double step)
    {
        for (double b = from; b <= to; b += step)
        {
            double s = 0;
            for (int h : { 1, 2, 4 })
            {
                const std::complex<double> turn = std::polar (1.0, juce::MathConstants<double>::twoPi * h * b / 60 / rate); std::complex<double> z = 1, sum = 0;
                for (int i = 0; i < n; ++i) { sum += (double) env[(size_t) i] * z; z *= turn; }
                s += std::abs (sum);
            }
            if (s > best) { best = s; bpm = b; }
        }
    };
    const double step = 15.0 * rate / n;                             // a quarter of what this length can tell apart
    fit (rough * 0.97, rough * 1.03, step); fit (bpm - step, bpm + step, step / 8);
    return bpm;
}

std::shared_ptr<Analysis> analyse (const Pcm& p)
{
    auto a = std::make_shared<Analysis>();
    const auto f = onsetFlux (p);
    const auto env = normalise (f.all, (int) (f.rate * 0.4));
    const int n = (int) env.size();
    const double dur = p.frames() / kSongSR;

    const double bpm = steadyTempo (env, f.rate, roughTempo (env, f.rate));

    // Dynamic-programming beat tracker, so it can follow a live drummer.
    const double period = f.rate * 60 / bpm;
    std::vector<double> beats;
    if (n > period * 4)
    {
        std::vector<double> score ((size_t) n); std::vector<int> from ((size_t) n, -1);
        const int lo = (int) (period * 0.5), hi = (int) (period * 2);
        std::vector<double> pen ((size_t) hi + 1, 0.0);
        for (int l = lo; l <= hi; ++l) { const double q = std::log (l / period); pen[(size_t) l] = -100.0 * q * q; }
        for (int i = 0; i < n; ++i)
        {
            double b = 0; int k = -1;
            for (int l = lo; l <= juce::jmin (hi, i); ++l) { const double s = score[(size_t) (i - l)] + pen[(size_t) l]; if (s > b) { b = s; k = i - l; } }
            score[(size_t) i] = env[(size_t) i] + b; from[(size_t) i] = k;
        }
        int e = n - 1; for (int i = juce::jmax (0, n - (int) (period * 1.5)); i < n; ++i) if (score[(size_t) i] > score[(size_t) e]) e = i;
        for (int i = e; i >= 0; i = from[(size_t) i]) beats.push_back (i * kHop / kSongSR + 0.003);
        std::reverse (beats.begin(), beats.end());
    }
    if (beats.size() < 4) { beats.clear(); for (double t = 0; t < juce::jmax (dur, 240 / bpm); t += 60 / bpm) beats.push_back (t); }

    // If one unchanging pulse fits as well as the tracked beats do, the song was made to a click: use the exact grid.
    const int m = (int) beats.size();
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (int i = 0; i < m; ++i) { sx += i; sy += beats[(size_t) i]; sxx += (double) i * i; sxy += i * beats[(size_t) i]; }
    double slope = (m * sxy - sx * sy) / (m * sxx - sx * sx);
    auto hit = [&] (double t) { const int c = (int) std::lround ((t - 0.003) * kSongSR / kHop); float v = 0; for (int k = c - 1; k <= c + 1; ++k) if (k >= 0 && k < n) v = juce::jmax (v, env[(size_t) k]); return (double) v; };
    auto fitOf = [&] (double t0, double p) { double v = 0; int c = 0; for (double t = t0; t < dur; t += p, ++c) v += hit (t); return v / juce::jmax (1, c); };
    double tracked = 0; for (auto t : beats) tracked += hit (t) / m;
    const double beat = 60 / bpm; double phase = 0, grid = -1;
    for (double o = 0; o < beat; o += 0.003) if (const double v = fitOf (o, beat); v > grid) { grid = v; phase = o; }
    if (grid >= 0.7 * tracked)
    {
        double a = phase; while (a > phase - 0.006 && fitOf (a - 0.001, beat) >= grid) a -= 0.001;                       // middle of the best stretch
        double z = phase; while (z < phase + 0.006 && fitOf (z + 0.001, beat) >= grid) z += 0.001;
        slope = beat; beats.clear(); for (double t = 0.5 * (a + z); t < dur; t += beat) beats.push_back (t);
    }
    a->bpm = grid >= 0.5 * tracked ? bpm : 60.0 / slope;                             // a drummer who drifts: the average

    const double step0 = slope;
    while (beats.front() - step0 > -0.03) beats.insert (beats.begin(), beats.front() - step0);
    while (beats.back() + step0 < dur + step0) beats.push_back (beats.back() + step0);
    a->beats = std::move (beats);
    std::thread key ([&] { findKey (p, *a); });
    fillFeatures (p, *a, f); key.join();
    return a;
}

void rescaleTempo (Analysis& a, double factor)
{
    std::vector<double> b;
    if (factor > 1) for (size_t i = 0; i + 1 < a.beats.size(); ++i) { b.push_back (a.beats[i]); b.push_back (0.5 * (a.beats[i] + a.beats[i + 1])); }
    else for (size_t i = (size_t) (a.downbeat % 2); i < a.beats.size(); i += 2) b.push_back (a.beats[i]);
    if (b.size() < 4) return;
    a.beats = std::move (b); a.bpm *= factor;
}

std::shared_ptr<Analysis> withFeatures (const Pcm& p, Analysis a)
{
    auto r = std::make_shared<Analysis> (std::move (a));
    fillFeatures (p, *r, onsetFlux (p));
    return r;
}

// ---------------------------------------------------------------- choosing chops
// How well a stretch loops, 0 to 1: what follows it should sound like its start, and it shouldn't run across a change of section.
static double loopFit (const Analysis& a, int start, int len)
{
    const int n = (int) a.features.size(), look = juce::jmin (a.beatsPerBar, len); double same = 0, lo = 1e9, hi = 1e-6;
    for (int i = 0; i < look && start + len + i < n; ++i)
    {
        const auto& x = a.features[(size_t) (start + i)]; const auto& y = a.features[(size_t) (start + len + i)]; double xy = 0, xx = 1e-9, yy = 1e-9;
        for (size_t c = 0; c < 12; ++c) { xy += x.chroma[c] * y.chroma[c]; xx += x.chroma[c] * x.chroma[c]; yy += y.chroma[c] * y.chroma[c]; }
        auto alike = [] (float p, float q) { return juce::jmin (p, q) / (juce::jmax (p, q) + 1e-6f); };
        same += xy / std::sqrt (xx * yy) * (0.5 + 0.25 * alike (x.level, y.level) + 0.25 * alike (x.flux, y.flux)) / look;
    }
    for (int b = 0; b < len; b += look) { double e = 0; for (int i = b; i < juce::jmin (len, b + look); ++i) e = juce::jmax (e, (double) a.features[(size_t) (start + i)].level); lo = juce::jmin (lo, e); hi = juce::jmax (hi, e); }
    return same * (0.4 + 0.6 * lo / hi);
}

PadSpec pickChop (const Analysis& a, int kind, double beats, const std::vector<double>& avoid, juce::Random& rng)
{
    PadSpec s; s.kind = kind; s.beats = beats;
    const int n = (int) a.features.size(), len = juce::jmax (1, (int) std::ceil (beats));
    const int bar = a.beatsPerBar, grid = kind == PadSpec::Wild ? 1 : juce::jmin (bar, len);
    float maxLevel = 1e-6f, maxFlux = 1e-6f;
    for (auto& f : a.features) { maxLevel = juce::jmax (maxLevel, f.level); maxFlux = juce::jmax (maxFlux, f.flux); }
    double best = -1e9;
    for (int st = a.downbeat % grid; st + len < n; st += grid)
    {
        float level = 0, flux = 0; double near = 0;
        for (int i = st; i < st + len; ++i) { level += a.features[(size_t) i].level; flux += a.features[(size_t) i].flux; }
        level /= len * maxLevel; flux /= len * maxFlux;
        const double loop = loopFit (a, st, len);
        for (auto v : avoid) { const double d = std::abs (v - st); near += d < 1 ? 6.0 : 1.2 * std::exp (-d / (n * 0.06 + 1)); }
        const double quiet = level < 0.12f ? 3.0 : 0.0;
        const double sc = (kind == PadSpec::Break ? 2.4 * flux + 0.4 * level : 0.9 * level + 0.5 * flux + 1.6 * loop)
                        - near - quiet + rng.nextDouble() * (kind == PadSpec::Wild ? 2.5 : 0.5);
        if (sc > best) { best = sc; s.startBeat = st; }
    }
    if (kind == PadSpec::Break) s.stemMask = 1 << Drums;
    if (kind == PadSpec::Wild)  s.reverse = rng.nextInt (3) == 0;
    return s;
}

Pads autoChop (const Analysis& a, juce::Random& rng)
{
    Pads p; std::vector<double> used; std::vector<PadSpec> loops;
    const int n = (int) a.features.size();
    const double bar = a.beatsPerBar;
    for (double b : { bar * 4, bar * 2, bar * 2, bar, bar })
    {
        while (b > 1 && b * 3 > n) b /= 2;
        loops.push_back (pickChop (a, PadSpec::Loop, b, used, rng)); used.push_back (loops.back().startBeat);
    }
    std::sort (loops.begin(), loops.end(), [] (auto& x, auto& y) { return x.startBeat < y.startBeat; });
    for (int i = 0; i < 5; ++i) p[(size_t) i] = loops[(size_t) i];
    p[5] = pickChop (a, PadSpec::Break, n > 12 ? bar : 2, used, rng); used.push_back (p[5].startBeat);
    p[6] = pickChop (a, PadSpec::Wild, n > 12 ? 2 : 1, used, rng);
    return p;
}

// ---------------------------------------------------------------- built-in stem splitter
static float median (float* v, int n) { std::nth_element (v, v + n / 2, v + n); return v[n / 2]; }

bool quickStems (const Pcm& p, std::array<PcmPtr, kStems>& out, const Progress& progress)
{
    constexpr int order = 12, N = 1 << order, H = N / 4, B = N / 2 + 1, W = 8, LW = 40;
    const int n = p.frames(), frames = n / H + 5, block = 256;
    juce::dsp::FFT fft (order);
    std::vector<float> win = hann (N); for (auto& w : win) w = std::sqrt (w);
    std::array<std::vector<float>, kStems> acc; for (auto& a : acc) a.assign ((size_t) n * 2, 0.0f);

    struct Fr { std::vector<float> l, r, mag; };
    auto makeFrame = [&] (int idx)
    {
        Fr f { std::vector<float> (2 * N, 0.0f), std::vector<float> (2 * N, 0.0f), std::vector<float> ((size_t) B, 0.0f) };
        if (idx < 0 || idx >= frames) return f;
        const int s = (idx - 3) * H;
        for (int k = 0; k < N; ++k) { f.l[(size_t) k] = p.get (0, s + k) * win[(size_t) k]; f.r[(size_t) k] = p.get (1, s + k) * win[(size_t) k]; }
        fft.performRealOnlyForwardTransform (f.l.data(), true); fft.performRealOnlyForwardTransform (f.r.data(), true);
        for (int b = 0; b < B; ++b) { auto u = (size_t) b * 2; f.mag[(size_t) b] = std::sqrt (f.l[u]*f.l[u] + f.l[u+1]*f.l[u+1] + f.r[u]*f.r[u] + f.r[u+1]*f.r[u+1]); }
        return f;
    };
    std::vector<float> vb ((size_t) B), lb ((size_t) B);
    for (int b = 0; b < B; ++b)
    {
        const double hz = b * kSongSR / N;
        lb[(size_t) b] = (float) juce::jlimit (0.0, 1.0, (260.0 - hz) / 110.0);
        vb[(size_t) b] = (float) (juce::jlimit (0.0, 1.0, (hz - 170.0) / 130.0) * juce::jlimit (0.0, 1.0, (9000.0 - hz) / 3000.0));
    }
    // Each thread takes its own stretch of the song. They only share samples where two stretches meet.
    const int threads = juce::jlimit (1, 4, juce::SystemStats::getNumPhysicalCpus()), share = (frames + threads - 1) / threads; std::mutex seam; std::atomic<bool> stopped { false };
    auto work = [&] (int begin, int end)
    {
    std::deque<Fr> ring; int ringStart = begin - LW;                 // holds [ringStart, ringStart + ring.size())
    std::array<std::vector<float>, kStems> mask; for (auto& m : mask) m.resize ((size_t) B);
    std::vector<float> tmp ((size_t) (2 * LW + 1)), H1 ((size_t) B), H2 ((size_t) B), P ((size_t) B), t (2 * N);
    for (int b0 = begin; b0 < end; b0 += block)
    {
        if (begin == 0 && progress && ! progress ((float) b0 / (float) end)) stopped = true;
        if (stopped) return;
        const int need0 = b0 - LW, need1 = juce::jmin (end, b0 + block) + LW;
        while (! ring.empty() && ringStart < need0) { ring.pop_front(); ++ringStart; }
        if (ring.empty()) ringStart = need0;
        while (ringStart + (int) ring.size() < need1) ring.push_back (makeFrame (ringStart + (int) ring.size()));
        for (int i = b0; i < juce::jmin (end, b0 + block); ++i)
        {
            auto fr = [&] (int j) -> const Fr& { return ring[(size_t) (j - ringStart)]; };
            const auto& F = fr (i);
            for (int b = 0; b < B; ++b)
            {
                for (int j = -W; j <= W; ++j) tmp[(size_t) (j + W)] = fr (i + j).mag[(size_t) b];
                H1[(size_t) b] = median (tmp.data(), 2 * W + 1);
                int c = 0; if (lb[(size_t) b] < 1 && vb[(size_t) b] > 0) { for (int j = -LW; j < LW; j += 4) tmp[(size_t) c++] = fr (i + j).mag[(size_t) b]; H2[(size_t) b] = median (tmp.data(), c); } else H2[(size_t) b] = H1[(size_t) b];
                c = 0; for (int j = juce::jmax (0, b - W); j <= juce::jmin (B - 1, b + W); ++j) tmp[(size_t) c++] = F.mag[(size_t) j];
                P[(size_t) b] = median (tmp.data(), c);
            }
            for (int b = 0; b < B; ++b)
            {
                auto u = (size_t) b * 2; auto z = (size_t) b;
                const float pp = P[z] * P[z], hh = H1[z] * H1[z], perc = pp / (pp + hh + 1e-12f);
                const float e = F.mag[z] * F.mag[z] + 1e-12f, centre = juce::jlimit (0.0f, 1.0f, (2 * (F.l[u] * F.r[u] + F.l[u+1] * F.r[u+1]) / e - 0.5f) * 2.0f);
                const float moving = juce::jlimit (0.0f, 1.0f, 1.25f - 1.25f * H2[z] / (F.mag[z] + 1e-9f));       // changes note faster than the backing
                const float harm = 1 - perc, voc = (1 - lb[z]) * vb[z] * centre * (0.15f + 0.85f * moving);
                mask[Drums][z] = perc; mask[Bass][z] = harm * lb[z]; mask[Vocals][z] = harm * voc; mask[Music][z] = harm * (1 - lb[z] - voc);
            }
            const int s = (i - 3) * H; std::unique_lock<std::mutex> l (seam, std::defer_lock); if (i < begin + 4 || i >= end - 4) l.lock();
            for (int k = 0; k < kStems; ++k)
                for (int c = 0; c < 2; ++c)
                {
                    const auto& src = c == 0 ? F.l : F.r;
                    std::fill (t.begin(), t.end(), 0.0f);
                    for (int b = 0; b < B; ++b) { t[(size_t) b * 2] = src[(size_t) b * 2] * mask[(size_t) k][(size_t) b]; t[(size_t) b * 2 + 1] = src[(size_t) b * 2 + 1] * mask[(size_t) k][(size_t) b]; }
                    fft.performRealOnlyInverseTransform (t.data());
                    for (int q = 0; q < N; ++q) { const int at = s + q; if (at >= 0 && at < n) acc[(size_t) k][(size_t) at * 2 + (size_t) c] += t[(size_t) q] * win[(size_t) q] * 0.5f; }
                }
        }
    }
    };
    std::vector<std::thread> others; for (int k = 1; k < threads; ++k) others.emplace_back (work, juce::jmin (frames, k * share), juce::jmin (frames, (k + 1) * share));
    work (0, juce::jmin (frames, share)); for (auto& o : others) o.join(); if (stopped) return false;
    for (int k = 0; k < kStems; ++k)
    {
        out[(size_t) k] = std::make_shared<Pcm>(); auto& d = out[(size_t) k]->d; d.resize ((size_t) n * 2);
        for (size_t i = 0; i < d.size(); ++i) d[i] = acc[(size_t) k][i];
        std::vector<float>().swap (acc[(size_t) k]);
    }
    return true;
}

// ---------------------------------------------------------------- rendering a pad to the project
juce::String renderKey (const Song& s, const PadSpec& p, const RenderSettings& r)
{
    juce::String k; const double t0 = s.an->timeOfBeat (p.startBeat), t1 = s.an->timeOfBeat (p.startBeat + p.beats);
    k << s.info.id << '|' << s.info.file.getFullPathName() << '|' << s.stemQuality (t0, t1) << '|' << juce::String (t0, 5)
      << '|' << juce::String (t1, 5) << '|' << p.beats << '|' << p.semis + r.semitones << '|' << (int) p.reverse << '|' << (int) r.tape << '|' << juce::String (r.targetBpm, 3) << '|' << r.sampleRate;
    return k;
}

// The hit nearest a beat, so a chop starts right on it: musicians play a little early or late. Returns the beat itself if there is no clear hit.
double hitNear (const Pcm& p, double t)
{
    constexpr int step = 44, side = 45, before = 6, after = 4;                                   // 1 ms steps, up to 45 ms either way
    const int at = (int) std::lround (t * kSongSR), n = 2 * side + before + after; std::array<double, (size_t) (2 * side + before + after)> e {};
    for (int i = 0; i < n; ++i) { const int s = at + (i - side - before) * step; for (int k = 0; k < step; ++k) { const double v = p.get (0, s + k) + p.get (1, s + k); e[(size_t) i] += v * v; } }
    double loudest = 1e-9; for (int i = before; i + after <= n; ++i) { double z = 0; for (int k = 0; k < after; ++k) z += e[(size_t) (i + k)]; loudest = juce::jmax (loudest, z); }
    double best = 0; int found = -1;
    for (int i = before; i + after <= n; ++i)
    {
        double b = 1e-7 * step, z = 1e-7 * step; for (int k = 1; k <= before; ++k) b += e[(size_t) (i - k)] * after / before; for (int k = 0; k < after; ++k) z += e[(size_t) (i + k)];
        const double rise = std::log2 (z / b), off = (i - side - before) / 30.0, sc = rise * std::sqrt (z / loudest) * std::exp (-0.5 * off * off);
        if (rise > 1.5 && sc > best) { best = sc; found = i; }
    }
    if (found < 0) return t;
    while (found + 1 < n && e[(size_t) found] < 0.1 * *std::max_element (e.begin() + found, e.begin() + juce::jmin (n, found + after))) ++found;        // the first loud millisecond
    return (at + (found - side - before) * step) / kSongSR;
}

std::shared_ptr<RenderedPad> renderPad (const Song& s, const PadSpec& p, const RenderSettings& r)
{
    auto out = std::make_shared<RenderedPad>();
    out->key = renderKey (s, p, r); out->sampleRate = r.sampleRate; out->beats = p.beats; out->split = s.hasStems;
    double t0 = s.an->timeOfBeat (p.startBeat), t1 = s.an->timeOfBeat (p.startBeat + p.beats);
    if (p.beats >= 1)                                                               // from hit to hit, so it triggers tightly and loops without a stumble
    {
        const double h0 = hitNear (*s.full, t0), h1 = hitNear (*s.full, t1); const bool both = std::abs ((h1 - h0) / (t1 - t0) - 1) < 0.02;
        t1 = both ? h1 : t1 + h0 - t0; t0 = h0;
    }
    const double srcDur = juce::jmax (0.02, t1 - t0);
    const double semis = p.semis + r.semitones, factor = std::pow (2.0, semis / 12.0);
    double dstDur = r.targetBpm > 0 ? p.beats * 60.0 / r.targetBpm : srcDur;
    if (r.tape) dstDur /= factor;                                                   // tape: pitch and speed move together
    const double speed = srcDur / dstDur;                                           // source seconds per output second
    out->length = juce::jmax (16, juce::roundToInt (dstDur * r.sampleRate));
    out->tail = juce::jmin (out->length / 4, juce::roundToInt (0.012 * r.sampleRate));
    const int total = out->length + out->tail, parts = s.hasStems ? kStems : 1;
    const bool stretch = ! r.tape && (std::abs (speed - 1) > 0.0005 || semis != 0);
    const double pre = 0.002;                                                       // keep the very front of the transient

    std::vector<std::vector<float>> chans;
    const double start = (t0 - pre - (p.reverse ? out->tail / r.sampleRate * speed : 0)) * kSongSR;      // backwards, the loop blends into what came before the chop
    const int srcN = (int) std::ceil ((total / r.sampleRate) * speed * kSongSR) + 64;
    const int first = (int) std::floor (start) - 64;
    for (int k = 0; k < parts; ++k)
        for (int c = 0; c < 2; ++c)
        {
            const auto& pcm = s.hasStems ? *s.stems[(size_t) k] : *s.full;
            std::vector<float> v ((size_t) (srcN + 192));
            for (int i = 0; i < (int) v.size(); ++i) v[(size_t) i] = pcm.get (c, first + i);
            chans.push_back (std::move (v));
        }
    const double frac = start - first;

    if (stretch)
    {
        // All stems go through one stretcher so they stay phase-aligned with each other.
        const int skip = (int) std::lround (frac), inN = srcN, outN = juce::jmax (1, (int) std::lround (inN / speed));
        std::vector<std::vector<float>> o (chans.size(), std::vector<float> ((size_t) outN, 0.0f));
        std::vector<float*> ip, op; for (auto& c : chans) ip.push_back (c.data() + skip); for (auto& c : o) op.push_back (c.data());
        signalsmith::stretch::SignalsmithStretch<float> st (12345);
        const int blk = (int) (kSongSR * 0.10);
        st.configure ((int) chans.size(), blk, blk / 4);
        st.setTransposeSemitones ((float) semis, (float) (8000.0 / kSongSR));
        if (inN < st.outputSeekLength ((float) speed) + 32)                          // very short chops: resample instead
            for (size_t c = 0; c < chans.size(); ++c) o[c] = resample (ip[c], inN, 0, speed, outN);
        else st.exact (ip, inN, op, outN);
        for (size_t c = 0; c < chans.size(); ++c)
            chans[c] = std::abs (r.sampleRate - kSongSR) < 0.5 && outN >= total ? std::vector<float> (o[c].begin(), o[c].begin() + total)
                                                                               : resample (o[c].data(), outN, 0, kSongSR / r.sampleRate, total);
    }
    else
        for (auto& c : chans) c = resample (c.data(), (int) c.size(), frac, speed * kSongSR / r.sampleRate, total);

    for (int k = 0; k < parts; ++k)
    {
        auto& b = out->stem[(size_t) k]; b.setSize (2, total);
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, chans[(size_t) (k * 2 + c)].data(), total);
        if (p.reverse) for (int c = 0; c < 2; ++c) { auto* d = b.getWritePointer (c); std::reverse (d, d + total); }
    }
    return out;
}

// ---------------------------------------------------------------- sample to notes
std::vector<NoteEvent> bassNotes (const Pcm& p, const Analysis& a, double startBeat, double beats)
{
    const double t0 = a.timeOfBeat (startBeat), t1 = a.timeOfBeat (startBeat + beats);
    constexpr int D = 8, Wn = 384, hop = 48; const double sr = kSongSR / D;
    const int n = (int) ((t1 - t0) * kSongSR), pad = Wn * D * 2;
    std::vector<float> mono ((size_t) (n + pad)); for (int i = 0; i < n + pad; ++i) { const int s = (int) (t0 * kSongSR) + i; mono[(size_t) i] = 0.5f * (p.get (0, s) + p.get (1, s)); }
    auto x = resample (mono.data(), (int) mono.size(), 0, D, (int) mono.size() / D);
    const int minT = (int) (sr / 400), maxT = (int) (sr / 32), frames = juce::jmax (0, ((int) x.size() - Wn - maxT) / hop);
    std::vector<int> note ((size_t) frames, -1); std::vector<float> rms ((size_t) frames); float peak = 1e-6f;
    for (int f = 0; f < frames; ++f)
    {
        const float* q = x.data() + f * hop; float e = 0; for (int i = 0; i < Wn; ++i) e += q[i] * q[i];
        rms[(size_t) f] = std::sqrt (e / Wn); peak = juce::jmax (peak, rms[(size_t) f]);
        std::vector<float> d ((size_t) maxT + 1, 1.0f); double cum = 0;
        for (int t = 1; t <= maxT; ++t) { double s = 0; for (int i = 0; i < Wn; ++i) { const float u = q[i] - q[i + t]; s += u * u; } cum += s; d[(size_t) t] = (float) (s * t / (cum + 1e-12)); }
        for (int t = minT; t < maxT; ++t)
            if (d[(size_t) t] < 0.18f)
            {
                while (t + 1 < maxT && d[(size_t) t + 1] < d[(size_t) t]) ++t;
                const float l = d[(size_t) t - 1], m = d[(size_t) t], r = d[(size_t) t + 1];
                const double tt = t + 0.5 * (l - r) / (l - 2 * m + r + 1e-12);
                note[(size_t) f] = (int) std::lround (69 + 12 * std::log2 (sr / tt / 440.0)); break;
            }
    }
    std::vector<NoteEvent> out;
    if (peak < 0.004f) return out;
    auto med = note; for (int f = 2; f + 2 < frames; ++f) { int v[5] { note[(size_t) f-2], note[(size_t) f-1], note[(size_t) f], note[(size_t) f+1], note[(size_t) f+2] }; std::sort (v, v + 5); med[(size_t) f] = v[2]; }
    auto beatAt = [&] (int f) { return a.beatOfTime (t0 + (f * hop + Wn * 0.35) / sr) - startBeat; };
    for (int f = 0; f < frames;)
    {
        if (med[(size_t) f] < 0 || rms[(size_t) f] < peak * 0.12f) { ++f; continue; }
        int e = f + 1; float pk = rms[(size_t) f];
        while (e < frames && med[(size_t) e] == med[(size_t) f] && rms[(size_t) e] > peak * 0.1f)
        {
            if (e > f + 13 && rms[(size_t) e] > 1.6f * rms[(size_t) e - 5]) break;       // same note struck again
            pk = juce::jmax (pk, rms[(size_t) e]); ++e;
        }
        if (e - f >= 8) { NoteEvent v; v.beat = f == 0 ? 0.0 : juce::jmax (0.0, beatAt (f)); v.length = juce::jmax (0.06, juce::jmin (beats, beatAt (e)) - v.beat); v.note = med[(size_t) f]; v.vel = juce::jlimit (0.35f, 1.0f, 0.4f + 0.6f * pk / peak); v.channel = 1; if (v.beat < beats) out.push_back (v); }
        f = e;
    }
    return out;
}

std::vector<NoteEvent> drumNotes (const Pcm& p, const Analysis& a, double startBeat, double beats)
{
    const double t0 = a.timeOfBeat (startBeat), t1 = a.timeOfBeat (startBeat + beats);
    const int lead = 40, from = (int) (t0 * kSongSR) - lead * kHop, count = (int) ((t1 - t0) * kSongSR) + 2 * lead * kHop;
    const auto f = onsetFlux (p, from, count); const auto env = normalise (f.all, 30);
    std::vector<NoteEvent> out; const int n = (int) env.size(); float top = 0; for (auto v : f.all) top = juce::jmax (top, v);
    if (top < 0.02f) return out;
    juce::dsp::FFT fft (11); constexpr int N = 2048; static const auto win = hann (N); int last = -100;
    for (int i = 3; i + 3 < n; ++i)
    {
        bool isPeak = f.all[(size_t) i] > top * 0.14f && env[(size_t) i] > 1.0f; for (int j = -3; j <= 3 && isPeak; ++j) isPeak = env[(size_t) (i + j)] <= env[(size_t) i];
        if (! isPeak || i - last < 8) continue;
        last = i;
        // The flux peak can come a little early; anchor on the attack itself.
        int at = from + i * kHop; const int search = (int) (0.055 * kSongSR); float top2 = 0;
        for (int k = -128; k < search; ++k) top2 = juce::jmax (top2, std::abs (p.get (0, at + k) + p.get (1, at + k)));
        for (int k = -128; k < search; ++k) if (std::abs (p.get (0, at + k) + p.get (1, at + k)) >= 0.35f * top2) { at += k; break; }
        const double b = a.beatOfTime (at / kSongSR) - startBeat;
        if (b < -0.06 || b >= beats - 0.07) continue;
        std::vector<float> buf (2 * N, 0.0f); float pk = 0;
        for (int k = 0; k < N; ++k) { const float v = 0.5f * (p.get (0, at - 64 + k) + p.get (1, at - 64 + k)); pk = juce::jmax (pk, std::abs (v)); buf[(size_t) k] = v * win[(size_t) k]; }
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        double lo = 0, mid = 0, hi = 0; for (int k = 1; k < N / 2; ++k) { const double hz = k * kSongSR / N, e = buf[(size_t) k] * buf[(size_t) k]; (hz < 150 ? lo : hz < 5000 ? mid : hi) += e; }
        const double sum = lo + mid + hi + 1e-12; NoteEvent v; v.channel = 10; v.beat = juce::jmax (0.0, b); v.length = 0.2; v.vel = juce::jlimit (0.3f, 1.0f, 0.3f + pk);
        auto add = [&] (int note) { v.note = note; out.push_back (v); };
        const bool kick = lo / sum > 0.3 && lo > 0.6 * mid && lo > hi, snare = ! kick && mid / sum > 0.15, hat = ! kick && ! snare;
        if (kick) add (36);
        if (snare || (kick && mid / sum > 0.5)) add (38);
        if (hat) add (42);
    }
    // Splitters smear a little energy ahead of loud hits; drop those ghosts.
    std::array<float, 128> loud {}; for (auto& v : out) loud[(size_t) v.note] = juce::jmax (loud[(size_t) v.note], v.vel);
    out.erase (std::remove_if (out.begin(), out.end(), [&] (auto& v) { return v.note != 42 && v.vel - 0.3f < 0.4f * (loud[(size_t) v.note] - 0.3f); }), out.end());
    return out;
}

std::vector<NoteEvent> chordNotes (const Pcm& p, const Analysis& a, double startBeat, double beats)
{
    constexpr int order = 13, N = 1 << order; juce::dsp::FFT fft (order); static const auto win = hann (N);
    std::vector<NoteEvent> out; const double stepB = beats >= 2 ? 2.0 : beats; int prevRoot = -1, prevMinor = -1;
    for (double b = 0; b < beats - 1e-6; b += stepB)
    {
        std::array<double, 12> ch {}; double energy = 0; const double ta = a.timeOfBeat (startBeat + b), tb = a.timeOfBeat (startBeat + b + stepB);
        const int s0 = (int) (ta * kSongSR), span = juce::jmax (1, (int) ((tb - ta) * kSongSR) - N), hops = juce::jmax (1, span / (N / 2));
        std::vector<float> buf (2 * N);
        for (int h = 0; h < hops; ++h)
        {
            std::fill (buf.begin(), buf.end(), 0.0f); const int s = s0 + h * N / 2;
            for (int k = 0; k < N; ++k) { const float v = 0.5f * (p.get (0, s + k) + p.get (1, s + k)); energy += v * v; buf[(size_t) k] = v * win[(size_t) k]; }
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            for (int k = 15; k * kSongSR / N < 1600; ++k)
            {
                const float m = buf[(size_t) k], l = buf[(size_t) k - 1], r = buf[(size_t) k + 1]; if (m < l || m < r) continue;
                const double bin = k + 0.5 * (l - r) / (l - 2 * m + r - 1e-12f);
                ch[(size_t) (((int) std::lround (69 + 12 * std::log2 (bin * kSongSR / N / 440.0)) % 12 + 12) % 12)] += std::sqrt (m);
            }
        }
        double tot = 1e-9; for (auto v : ch) tot += v;
        if (energy / (hops * N) < 1e-6) { prevRoot = -1; continue; }
        double best = -1; int root = 0, minor = 0;
        for (int r = 0; r < 12; ++r) for (int m = 0; m < 2; ++m)
        { const double s = ch[(size_t) r] * 1.1 + ch[(size_t) ((r + (m ? 3 : 4)) % 12)] + ch[(size_t) ((r + 7) % 12)] - 0.6 * ch[(size_t) ((r + (m ? 4 : 3)) % 12)]; if (s > best) { best = s; root = r; minor = m; } }
        if (best / tot < 0.3) { prevRoot = -1; continue; }
        if (root == prevRoot && minor == prevMinor) { for (size_t i = out.size() - 3; i < out.size(); ++i) out[i].length += stepB; continue; }
        for (int iv : { 0, minor ? 3 : 4, 7 }) { NoteEvent v; v.beat = b; v.length = juce::jmin (stepB, beats - b); v.note = 55 + ((root + iv - 55) % 12 + 12) % 12; v.vel = 0.7f; v.channel = 2; out.push_back (v); }
        prevRoot = root; prevMinor = minor;
    }
    return out;
}
}
