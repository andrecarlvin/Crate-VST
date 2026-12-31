#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;
static const char* levelIds[kStems] { "lvlVocals", "lvlDrums", "lvlBass", "lvlMusic" };
static const char* muteIds[kStems]  { "muteVocals", "muteDrums", "muteBass", "muteMusic" };
static const char* soloIds[kStems]  { "soloVocals", "soloDrums", "soloBass", "soloMusic" };

APVTS::ParameterLayout CrateSevenProcessor::layout()
{
    APVTS::ParameterLayout l;
    auto b = [&] (const char* id, const char* n, bool d) { l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (id, 1), n, d)); };
    auto f = [&] (const char* id, const char* n, float lo, float hi, float step, float d, const char* u) { l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (id, 1), n, juce::NormalisableRange<float> (lo, hi, step), d, juce::AudioParameterFloatAttributes().withLabel (u))); };
    auto c = [&] (const char* id, const char* n, juce::StringArray s, int d) { l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (id, 1), n, s, d)); };
    b ("sync", "Lock to project tempo", true); f ("bpm", "Tempo (no host)", 50, 200, 0.1f, 120, "BPM");
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID ("pitch", 1), "Pitch", -12, 12, 0));
    c ("keylock", "Key lock", { "Off", "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }, 0);
    b ("tape", "Tape mode", false); f ("tilt", "Tilt", -1, 1, 0.01f, 0, ""); f ("gain", "Output", -24, 12, 0.1f, 0, "dB");
    b ("loop", "Loop", true); b ("gate", "Gate", true); b ("choke", "Choke", true); b ("keys", "Keys mode", false);
    c ("launch", "Launch on", { "Now", "1/16", "Beat", "Bar" }, 0); f ("release", "Release", 3, 1500, 1, 15, "ms");
    b ("lockStems", "Keep stem mix", false); b ("seqOn", "Sequencer", false); c ("seqRate", "Step length", { "1/16", "1/8", "1/4", "1 bar" }, 1);
    for (int i = 0; i < kStems; ++i)
    {
        const juce::String n (stemName (i));
        f (levelIds[i], (n + " level").toRawUTF8(), 0, 2.0f, 0.01f, 1, ""); b (muteIds[i], (n + " mute").toRawUTF8(), false); b (soloIds[i], (n + " solo").toRawUTF8(), false);
    }
    return l;
}

CrateSevenProcessor::CrateSevenProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)), apvts (*this, nullptr, "PARAMS", layout())
{
    for (auto& p : padPlay) p = -1.0f;
    for (auto& r : seqRow) r = 0;
    for (auto& m : padMask) m = 15;
    for (auto& g : padGain) g = 1.0f;
    capOn.fill (-1); capVel.fill (0);
    loadPrefs(); juce::WeakReference<CrateSevenProcessor> makeSharedPointerNow (this);
    renderThread.startThread (juce::Thread::Priority::normal);
    startTimerHz (20);
}

CrateSevenProcessor::~CrateSevenProcessor()
{
    stopTimer(); quitting = true; ++jobId; ++digId;
    renderThread.signalThreadShouldExit(); renderWake.signal(); renderThread.stopThread (20000);
}

void CrateSevenProcessor::loadPrefs()
{
    juce::PropertiesFile::Options o; o.applicationName = "Crate Seven"; o.filenameSuffix = ".settings"; o.folderName = "Crate Seven"; o.osxLibrarySubFolder = "Application Support";
    prefs = std::make_unique<juce::PropertiesFile> (o);
}

// ---------------------------------------------------------------- audio
int CrateSevenProcessor::padForNote (int note) { static const int m[12] { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 }; return m[((note % 12) + 12) % 12]; }

void CrateSevenProcessor::prepareToPlay (double rate, int) { sr = rate; renderRate = rate; for (auto& v : voices) v.on = false; clock = 0; lastSeq = -1; seqOff.fill (-1); played.ensureSize (4096); tiltLp[0] = tiltLp[1] = 0; renderWake.signal(); }

void CrateSevenProcessor::startVoice (int index, int note, float vel, double inc, bool fromSeq, int delay, juce::int64 length)
{
    const auto& rp = kit[(size_t) index]; if (rp == nullptr) return;
    const bool keysMode = param ("keys") > 0.5f && ! fromSeq, gate = param ("gate") > 0.5f, loop = param ("loop") > 0.5f;
    if (! gate && loop && ! fromSeq)                              // latched loops: a second press stops the pad
    {
        bool stopped = false;
        for (auto& v : voices) if (v.on && v.held && v.index == index && v.note == note) { v.held = false; stopped = true; }
        if (stopped) return;
    }
    if (param ("choke") > 0.5f && ! keysMode) for (auto& v : voices) if (v.on) { if (delay <= 0) v.held = false; else v.offAt = v.offAt < 0 ? clock + delay : juce::jmin (v.offAt, clock + delay); }      // a pad waiting for the grid cuts the others off when it starts, not before
    Voice* pick = &voices[0];
    for (auto& v : voices) { if (! v.on) { pick = &v; break; } if (v.age < pick->age) pick = &v; }
    auto& v = *pick;
    v.pad = rp; v.index = index; v.note = note; v.delay = juce::jmax (0, delay); v.inc = inc; v.pos = delay < 0 ? juce::jmin (-delay * inc, rp->length - 1.0) : 0.0;
    v.vel = vel; v.env = 0; v.on = v.held = true; v.wrapped = false; v.fresh = true; v.seq = fromSeq; v.age = ++ageCounter; v.offAt = length > 0 ? clock + delay + length : -1;
}

void CrateSevenProcessor::releaseNote (int note) { if (param ("gate") > 0.5f) for (auto& v : voices) if (v.on && v.note == note && ! v.seq) v.held = false; }

std::array<float, kStems> CrateSevenProcessor::stemGains() const
{
    std::array<float, kStems> g {}; bool solo = false;
    for (auto* s : soloIds) solo |= param (s) > 0.5f;
    for (int i = 0; i < kStems; ++i) g[(size_t) i] = param (muteIds[i]) < 0.5f && (! solo || param (soloIds[i]) > 0.5f) ? param (levelIds[i]) : 0.0f;
    return g;
}

float CrateSevenProcessor::unsplitGain (const std::array<float, kStems>& g)
{
    float sum = 0; for (auto x : g) { if (x <= 0) return 0; sum += x; } return sum / (float) kStems;
}

void CrateSevenProcessor::renderVoices (juce::AudioBuffer<float>& out, int start, int n)
{
    const auto global = stemGains(); const bool loop = param ("loop") > 0.5f;
    const float att = (float) (1.0 / (0.001 * sr)), rel = (float) (1.0 / (0.001 * param ("release") * sr)), smooth = (float) (1.0 - std::exp (-1.0 / (0.004 * sr)));
    float* o[2] { out.getWritePointer (0), out.getWritePointer (1) };
    for (auto& v : voices)
    {
        if (! v.on) continue;
        const auto& r = *v.pad; const int parts = r.split ? kStems : 1, L = r.length, F = juce::jmin (r.tail, 512); std::array<float, kStems> target {};
        for (int k = 0; k < kStems; ++k) target[(size_t) k] = ((padMask[(size_t) v.index].load() >> k) & 1) ? global[(size_t) k] : 0.0f;
        if (! r.split) target[0] = unsplitGain (global);          // a pad's own stem choice waits for the split
        if (v.fresh) { v.gain = target; v.fresh = false; }
        const float* src[kStems][2]; for (int k = 0; k < parts; ++k) for (int c = 0; c < 2; ++c) src[k][c] = r.stem[(size_t) k].getReadPointer (c);
        const float g = v.vel * padGain[(size_t) v.index].load(); const int size = r.stem[0].getNumSamples();
        for (int i = 0; i < n; ++i)
        {
            if (v.delay > 0) { --v.delay; if (! v.held) { v.on = false; break; } continue; }
            if (v.offAt >= 0 && clock + i >= v.offAt) v.held = false;
            const bool fading = ! v.held || (! loop && v.pos >= L - 1 - 0.002 * sr);
            v.env = fading ? v.env - (v.held ? (float) (1.0 / (0.002 * sr)) : rel) : juce::jmin (1.0f, v.env + att);
            if (v.env <= 0) { v.on = false; break; }
            const int p = (int) v.pos; const float x = (float) (v.pos - p);
            for (int k = 0; k < parts; ++k)
            {
                auto& kg = v.gain[(size_t) k]; kg += smooth * (target[(size_t) k] - kg); if (kg < 1e-5f && target[(size_t) k] == 0) continue;
                for (int c = 0; c < 2; ++c)
                {
                    const float* d = src[k][c]; auto at = [&] (int q) { return d[juce::jmin (q, size - 1)]; };
                    float s = x == 0 ? at (p) : at (p) + x * (at (p + 1) - at (p));
                    if (v.wrapped && p < F) { const float m = (float) p / (float) F; s = s * m + at (L + p) * (1 - m); }      // seamless loop point
                    o[c][start + i] += s * kg * g * v.env;
                }
            }
            v.pos += v.inc;
            if (v.pos >= L) { if (loop) { v.pos -= L; v.wrapped = true; } else { v.on = false; break; } }
        }
    }
}

void CrateSevenProcessor::processBlock (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd; const int n = out.getNumSamples(); out.clear(); if (n == 0 || out.getNumChannels() < 2) return;
    if (kitChanged.load()) { const juce::SpinLock::ScopedTryLockType l (kitLock); if (l.isLocked()) { kit = pendingKit; kitChanged = false; } }

    double bpm = 0, ppq = 0; bool playing = false;
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) { bpm = pos->getBpm().orFallback (0.0); playing = pos->getIsPlaying(); ppq = pos->getPpqPosition().orFallback (freeBeat); }
    hostBpm = bpm; hostPlaying = playing; const double tempo = bpm > 0 ? bpm : (double) param ("bpm");
    const bool seqRun = param ("seqOn") > 0.5f && (playing || seqPlay.load());
    if (! playing) ppq = freeBeat;
    const double perSample = tempo / 60.0 / sr;
    if ((wasPlaying && ! playing) || panic.exchange (false)) { for (auto& v : voices) v.held = false; }
    if (playing != wasPlaying) lastSeq = -1;
    wasPlaying = playing;

    keys.processNextMidiBuffer (midi, 0, n, true);

    // Sequencer: turn steps that start inside this block into timed events.
    struct Hit { int at, pad; juce::int64 len; }; std::array<Hit, 64> hits; int numHits = 0;
    if (seqRun)
    {
        static const double rates[4] { 0.25, 0.5, 1.0, 4.0 }; const double step = rates[(int) param ("seqRate")];
        const auto firstStep = (juce::int64) std::ceil (ppq / step - 1e-6), endStep = (juce::int64) std::ceil ((ppq + n * perSample) / step - 1e-6);
        for (auto s = firstStep; s < endStep; ++s)
        {
            if (s < 0 || s == lastSeq) continue;
            lastSeq = s; const int col = (int) (s % kSteps); seqStep = col;
            int run = 1; auto any = [&] (int c) { for (auto& r : seqRow) if ((r.load() >> c) & 1) return true; return false; };
            while (run < kSteps && ! any ((col + run) % kSteps)) ++run;
            for (int p = 0; p < kPads && numHits < 64; ++p) if ((seqRow[(size_t) p].load() >> col) & 1)
                hits[(size_t) numHits++] = { juce::jlimit (0, n - 1, (int) ((s * step - ppq) / perSample)), p, (juce::int64) (run * step / perSample) };
        }
    }
    else { seqStep = -1; lastSeq = -1; }

    played.clear(); auto cap = [&] (int at, int note, float vel, bool on)
    {
        played.addEvent (on ? juce::MidiMessage::noteOn (1, note, vel) : juce::MidiMessage::noteOff (1, note), at);
        const auto w = capFifo.write (1); if (w.blockSize1 > 0) capBuf[(size_t) w.startIndex1] = { ppq + at * perSample, note, vel, on };
    };
    static const double grids[4] { 0, 0.25, 1, 4 }; const double grid = grids[(int) param ("launch")];
    const bool keysMode = param ("keys") > 0.5f; const int sel = selected.load();
    int done = 0; const juce::int64 blockStart = clock;
    auto it = midi.cbegin(); int h = 0;
    while (done < n || it != midi.cend())
    {
        const int nm = it != midi.cend() ? juce::jlimit (0, n - 1, (*it).samplePosition) : n, nh = h < numHits ? hits[(size_t) h].at : n, next = juce::jmin (nm, nh);
        if (next > done) { renderVoices (out, done, next - done); clock += next - done; done = next; }
        if (next >= n) break;
        if (nh <= nm)
        {
            // Hits on the same step sound together: silence the old notes once, then start them all.
            const bool choke = param ("choke") > 0.5f; const int at = nh;
            if (choke) for (auto& v : voices) if (v.on) v.held = false;
            while (h < numHits && hits[(size_t) h].at == at)
            {
                const auto& q = hits[(size_t) h++]; if (kit[(size_t) q.pad] == nullptr) continue;
                Voice* pick = &voices[0]; for (auto& v : voices) { if (! v.on) { pick = &v; break; } if (v.age < pick->age) pick = &v; }
                *pick = Voice(); auto& v = *pick; v.pad = kit[(size_t) q.pad]; v.index = q.pad; v.note = noteForPad (q.pad); v.vel = 0.9f; v.on = v.held = v.seq = true; v.age = ++ageCounter; v.offAt = clock + q.len;
            }
            continue;
        }
        const auto in = it; const auto m = (*it).getMessage(); ++it;
        if (m.isNoteOn())
        {
            const int note = m.getNoteNumber(); cap (nm, note, m.getFloatVelocity(), true);
            int delay = 0;
            if (grid > 0)
            {
                const double b = ppq + nm * perSample, late = b - std::floor (b / grid + 1e-6) * grid, tol = juce::jmin (0.12, grid * 0.25);
                delay = late <= tol ? -(int) (juce::jmax (0.0, late) / perSample) : (int) ((grid - late) / perSample);   // a touch late: catch up. Early: wait.
            }
            const float vel = 0.25f + 0.75f * m.getFloatVelocity();
            if (keysMode) startVoice (sel, note, vel, std::pow (2.0, (note - 60) / 12.0), false, delay, -1);
            else if (const int p = padForNote (note); p >= 0) startVoice (p, note, vel, 1.0, false, delay, -1);
        }
        else if (m.isNoteOff()) { cap (nm, m.getNoteNumber(), 0, false); releaseNote (m.getNoteNumber()); }
        else { if (m.isAllNotesOff() || m.isAllSoundOff()) for (auto& v : voices) v.held = false; played.addEvent ((*in).data, (*in).numBytes, nm); }
    }
    clock = blockStart + n;
    // The sequencer's notes, each with its end.
    auto endSeq = [&] (int p, juce::int64 at) { played.addEvent (juce::MidiMessage::noteOff (1, noteForPad (p)), juce::jlimit (0, n - 1, (int) (at - blockStart))); seqOff[(size_t) p] = -1; };
    const bool chokeSeq = param ("choke") > 0.5f;
    for (int i = 0; i < numHits; ++i)
    {
        const auto& q = hits[(size_t) i]; const auto now = blockStart + q.at; const bool firstOfStep = i == 0 || hits[(size_t) i - 1].at != q.at;
        for (int p = 0; p < kPads; ++p) if (const auto off = seqOff[(size_t) p]; off >= 0 && (off <= now || p == q.pad || (chokeSeq && firstOfStep))) endSeq (p, juce::jmin (off, now));
        played.addEvent (juce::MidiMessage::noteOn (1, noteForPad (q.pad), 0.9f), q.at); seqOff[(size_t) q.pad] = now + juce::jmax ((juce::int64) 1, q.len);
    }
    for (int p = 0; p < kPads; ++p) if (const auto off = seqOff[(size_t) p]; off >= 0 && (! seqRun || off < blockStart + n)) endSeq (p, seqRun ? off : blockStart);
    midi.swapWith (played);

    // Tilt and output level.
    const float tilt = param ("tilt"), gl = juce::Decibels::decibelsToGain (-tilt * 7.0f), gh = juce::Decibels::decibelsToGain (tilt * 7.0f), a = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 800.0 / sr));
    const float want = juce::Decibels::decibelsToGain (param ("gain"));
    for (int i = 0; i < n; ++i)
    {
        outGain += 0.002f * (want - outGain);
        for (int c = 0; c < 2; ++c) { auto& s = *out.getWritePointer (c, i); tiltLp[c] += a * (s - tiltLp[c]); s = (tilt == 0 ? s : tiltLp[c] * gl + (s - tiltLp[c]) * gh) * outGain; }
    }
    std::array<float, kPads> pos; pos.fill (-1);
    for (auto& v : voices) if (v.on && v.delay == 0) pos[(size_t) v.index] = (float) (v.pos / v.pad->length);
    for (int i = 0; i < kPads; ++i) padPlay[(size_t) i] = pos[(size_t) i];
    freeBeat = ppq + n * perSample;
}

void CrateSevenProcessor::auditionPad (int pad, bool down)
{
    const int note = param ("keys") > 0.5f ? 60 : noteForPad (pad);
    if (down) { selected = pad; keys.noteOn (1, note, 0.85f); } else keys.noteOff (1, note, 0);
}

// ---------------------------------------------------------------- capture, tempo watching (message thread)
void CrateSevenProcessor::timerCallback()
{
    {
        const juce::ScopedLock l (takeLock); const auto r = capFifo.read (capFifo.getNumReady());
        r.forEach ([&] (int i)
        {
            const auto& c = capBuf[(size_t) i]; const auto z = (size_t) c.note;
            if (c.on)
            {
                if (c.beat > lastCap + 16 || c.beat < lastCap - 0.5) { take.clear(); capOn.fill (-1); }       // four quiet bars, or the song jumped back: new take
                capOn[z] = c.beat; capVel[z] = c.vel;
            }
            else if (capOn[z] >= 0 || capVel[z] > 0)
            { if (c.beat > capOn[z]) take.push_back ({ capOn[z], c.beat - capOn[z], c.note, capVel[z], 1 }); capOn[z] = -1; capVel[z] = 0; if (take.size() > 4000) take.erase (take.begin()); }
            lastCap = c.beat;
        });
    }
    renderWake.signal();                                          // the render thread compares settings and does nothing if they match
}

double CrateSevenProcessor::targetBpm() const
{
    if (param ("sync") > 0.5f) { const double h = hostBpm.load(); return h > 0 ? h : (double) param ("bpm"); }
    const juce::ScopedLock l (lock); return songPtr && songPtr->an ? songPtr->an->bpm : 120.0;
}

dsp7::RenderSettings CrateSevenProcessor::renderSettings (const Song& s) const
{
    dsp7::RenderSettings r; r.sampleRate = renderRate; r.tape = param ("tape") > 0.5f; r.semitones = (int) std::lround (param ("pitch"));
    r.targetBpm = param ("sync") > 0.5f ? targetBpm() : 0.0;
    if (const int lockKey = (int) param ("keylock"); lockKey > 0) { int d = (((lockKey - 1) - s.an->key) % 12 + 12) % 12; if (d > 6) d -= 12; r.semitones += d; }
    return r;
}

void CrateSevenProcessor::renderLoop()
{
    dsp7::RenderSettings last; bool settling = false;
    while (! renderThread.threadShouldExit())
    {
        renderWake.wait (300); if (renderThread.threadShouldExit()) return;
        SongPtr s; Pads p; std::array<RenderedPtr, kPads> cur;
        { const juce::ScopedLock l (lock); s = songPtr; p = padSpecs; cur = latestKit; }
        for (int i = 0; i < kPads; ++i) { padMask[(size_t) i] = p[(size_t) i].stemMask; padGain[(size_t) i] = juce::Decibels::decibelsToGain (p[(size_t) i].gainDb); }
        keepAlive.erase (std::remove_if (keepAlive.begin(), keepAlive.end(), [] (auto& r) { return r.use_count() == 1; }), keepAlive.end());
        if (! s || ! s->an) continue;
        const auto rs = renderSettings (*s);
        if (std::abs (rs.targetBpm - last.targetBpm) > 1e-3 || rs.semitones != last.semitones) { if (settling || last.targetBpm != 0 || last.semitones != 0) { last = rs; settling = true; juce::Thread::sleep (120); renderWake.signal(); continue; } last = rs; }   // wait for a knob or tempo ramp to settle
        settling = false;
        const int first = selected.load();
        for (int k = 0; k < kPads && ! renderThread.threadShouldExit(); ++k)
        {
            const int i = (first + k) % kPads; const auto& spec = p[(size_t) i];
            if (cur[(size_t) i] && cur[(size_t) i]->key == dsp7::renderKey (*s, spec, rs)) continue;
            RenderedPtr r = dsp7::renderPad (*s, spec, rs); keepAlive.push_back (r);
            {
                const juce::ScopedLock l (lock); if (songPtr != s) break;
                latestKit[(size_t) i] = r; const juce::SpinLock::ScopedLockType sl (kitLock); pendingKit = latestKit; kitChanged = true;
            }
            ++version;
            const auto now = renderSettings (*s); if (std::abs (now.targetBpm - rs.targetBpm) > 1e-3 || now.semitones != rs.semitones) break;
        }
    }
}

// ---------------------------------------------------------------- records
void CrateSevenProcessor::setStatus (const juce::String& s, bool e) { { const juce::ScopedLock l (lock); statusText = s; } statusError = e; ++version; }

void CrateSevenProcessor::publish (SongPtr s)
{
    { const juce::ScopedLock l (lock); songPtr = s; }
    ++version; renderWake.signal();
}

void CrateSevenProcessor::addHistory (const RecordInfo& r)
{
    const juce::ScopedLock l (lock);
    while (history.size() > historyPos + 1) history.removeLast();
    history.add (r); if (history.size() > 50) history.remove (0); historyPos = history.size() - 1;
}

void CrateSevenProcessor::loadFile (const juce::File& f)
{
    RecordInfo r; const auto l = lead();                          // a file dropped while a Discogs record is showing belongs to it
    if (l.title.isNotEmpty() && l.source == "Discogs") { r = l; r.licence = {}; } else { r.title = f.getFileNameWithoutExtension(); r.source = "Your file"; }
    r.id = f.getFullPathName(); r.file = f; loadRecord (r);
}

void CrateSevenProcessor::loadRecord (const RecordInfo& r, bool add)
{
    const int id = ++jobId; ++digId; if (add) addHistory (r);
    { const juce::ScopedLock l (lock); leadRecord = {}; }
    if (param ("lockStems") < 0.5f) for (int i = 0; i < kStems; ++i) for (auto* p : { muteIds[i], soloIds[i] }) if (param (p) > 0.5f) apvts.getParameter (p)->setValueNotifyingHost (0);
    busy = true; fetching = true; loader.post ([this, r, id] { loadJob (r, id, nullptr, 1.0); });
}

void CrateSevenProcessor::loadJob (RecordInfo r, int id, std::shared_ptr<Pads> restore, double scale)
{
    if (cancelled (id)) return;
    std::shared_ptr<hq::Engine> engine;
    struct Done { CrateSevenProcessor& p; int id; std::shared_ptr<hq::Engine>& engine; ~Done() { if (engine.use_count() == 1) hq::giveBack (engine); if (id == p.jobId.load()) { p.busy = false; p.fetching = false; p.progress = -1; ++p.version; } } } done { *this, id, engine };
    if (prefs->getBoolValue ("neural", true)) engine = hq::warmUp (hq::findDemucs(), prefs->getBoolValue ("stemsBest", false));
    const auto asked = r.id; Digger digger; busy = true; juce::String e; juce::Random rnd (juce::Time::currentTimeMillis());
    if (! r.file.existsAsFile() && r.source == "YouTube")
    {
        setStatus ("Grabbing from YouTube"); progress = 0;
        auto tries = r.videos; if (tries.isEmpty()) { VideoRef v; v.id = r.id; tries.add (v); }
        bool ok = false;                                                 // a match can turn out to be blocked or gone, so go on to the next
        for (auto& v : tries) { r.id = v.id; e.clear(); progress = 0; ok = yt::grab (r, exporter::folder().getChildFile ("Records"), e, [&] (float p) { progress = p; return ! cancelled (id); }, v.details); if (ok || cancelled (id)) break; }
        if (cancelled (id)) return; if (! ok) { setStatus (e, true); return; }
        r.videoUrl = yt::pageFor (r.id); r.videos.clear();
    }
    if (! r.file.existsAsFile())
    {
        if (r.source != "Internet Archive") { setStatus (r.file == juce::File() ? "No audio for that record yet. Drop your copy here." : "Can't find " + r.file.getFileName() + ". Drop it here to reconnect it.", true); return; }
        setStatus ("Downloading " + r.display()); progress = 0;
        if (r.audioUrl.isEmpty() && ! digger.archiveDetails (r, e, rnd)) { if (! cancelled (id)) setStatus (e, true); return; }
        if (! digger.download (r, exporter::folder().getChildFile ("Records"), e, [&] (float p) { progress = p; return ! cancelled (id); })) { if (! cancelled (id)) setStatus (e, true); return; }
    }
    setStatus ("Finding tempo and key"); progress = 0.0f;
    auto pcm = dsp7::decode (r.file, e); if (cancelled (id)) return; if (! pcm) { setStatus (e, true); return; }
    auto an = dsp7::analyse (*pcm); if (cancelled (id)) return;
    if (scale != 1.0) { auto a = *an; for (double f = scale; f > 1.5; f /= 2) dsp7::rescaleTempo (a, 2); for (double f = scale; f < 0.75; f *= 2) dsp7::rescaleTempo (a, 0.5); an = dsp7::withFeatures (*pcm, a); }
    r.bpm = an->bpm; r.key = an->keyIndex(); Digger::remember (songIndex(), r);
    auto s = std::make_shared<Song>(); s->info = r; s->full = pcm; s->an = an; s->overview = dsp7::overview (*pcm, 1400);
    const auto chops = restore ? *restore : dsp7::autoChop (*an, rnd);
    {
        const juce::ScopedLock l (lock); if (cancelled (id)) return;
        songPtr = s; padSpecs = chops; tempoScale = scale; fetching = false;
        const int h = historyPos; if (h >= 0 && h < history.size() && history[h].id == asked) history.set (h, r);
    }
    ++version; renderWake.signal(); splitJob (s, id, engine);
}

void CrateSevenProcessor::splitJob (std::shared_ptr<const Song> s, int id, std::shared_ptr<hq::Engine> engine)
{
    const auto key = juce::String::toHexString ((s->info.file.getFullPathName() + juce::String (s->info.file.getSize()) + juce::String (s->frames())).hashCode64());
    const bool best = prefs->getBoolValue ("stemsBest", false), wantNeural = prefs->getBoolValue ("neural", true);
    auto with = [s] (std::array<PcmPtr, kStems> st, bool neural, bool finest) { auto n = std::make_shared<Song> (*s); n->stems = st; n->ready.clear(); n->hasStems = true; n->neuralStems = neural; n->bestStems = finest; n->fastStems = false; return n; };
    std::array<PcmPtr, kStems> st;
    // The tempo may have been corrected meanwhile, so keep the current analysis.
    auto put = [&, id] (std::shared_ptr<Song> n) { { const juce::ScopedLock l (lock); if (cancelled (id)) return; if (songPtr) n->an = songPtr->an; songPtr = n; } ++version; renderWake.signal(); };
    if (wantNeural && hq::loadCached (key, best, *s->full, st)) { put (with (st, true, best)); setStatus ("Ready, with studio stems"); return; }
    const auto demucs = hq::findDemucs(); const bool studio = demucs != juce::File() && wantNeural;
    if (studio)      // alongside the quick stems
    {
        // What the pads play comes first, with a little room around it.
        hq::Spans spans; for (auto& p : pads()) spans.push_back ({ juce::jlimit (0, s->frames(), (int) ((s->an->timeOfBeat (p.startBeat) - 0.5) * kSongSR)), juce::jlimit (0, s->frames(), (int) ((s->an->timeOfBeat (p.startBeat + p.beats) + 0.5) * kSongSR)) });
        std::sort (spans.begin(), spans.end()); hq::Spans first; for (auto& p : spans) { if (p.second <= p.first) continue; if (! first.empty() && p.first <= first.back().second) first.back().second = juce::jmax (first.back().second, p.second); else first.push_back (p); }
        splitter.post ([this, s, id, key, demucs, with, best, first, engine]
        {
            if (cancelled (id)) return;
            auto swapIn = [&] (std::shared_ptr<Song> n) { { const juce::ScopedLock l (lock); if (cancelled (id)) return false; if (songPtr) n->an = songPtr->an; songPtr = n; } ++version; renderWake.signal(); return true; };
            std::array<PcmPtr, kStems> n; juce::String e; if (hq::loadCached (key, best, *s->full, n)) { if (swapIn (with (n, true, best))) setStatus ("Ready, with studio stems"); return; }
            neuralProgress = 0; neuralBusy = true; ++version;
            const bool ok = hq::separate (demucs, engine, *s->full, best, n, e, [&] (float f) { neuralProgress = f; return ! cancelled (id); }, first, [&] (int which, const std::array<PcmPtr, kStems>& pieces)
            {
                auto now = song(); while (! cancelled (id) && ! (now && now->hasStems)) { juce::Thread::sleep (30); now = song(); }      // the quick stems fill in around it
                if (cancelled (id)) return;
                if (which < 0)
                {
                    if (now->neuralStems) return;                          // it has better ones
                    auto all = with (pieces, false, false); all->fastStems = true; if (swapIn (all)) setStatus ("The whole song is split. Making studio stems in the background."); return;
                }
                auto part = std::make_shared<Song> (*now); part->readyQuality = best ? 3 : 2; const auto [from, to] = first[(size_t) which];
                part->ready.push_back ({ from / kSongSR, to / kSongSR });
                for (size_t k = 0; k < kStems; ++k)
                {
                    auto p = std::make_shared<Pcm> (*now->stems[k]); const float* in = pieces[k]->d.data(); constexpr int fade = 441;
                    for (int i = from; i < to; ++i, in += 2)
                    {
                        const float g = juce::jmin (1.0f, (float) juce::jmin (i - from, to - i) / (float) fade);      // no click where the two meet
                        for (int c = 0; c < 2; ++c) { auto& x = p->d[(size_t) i * 2 + (size_t) c]; x += g * (in[c] - x); }
                    }
                    part->stems[k] = p;
                }
                if (swapIn (part)) setStatus (part->ready.size() < first.size() ? "Studio stems are reaching your pads" : "Studio stems are on your pads. Finishing the rest of the song.");
            });
            neuralBusy = false;
            if (ok) { if (swapIn (with (n, true, best))) { setStatus ("Ready, with studio stems"); hq::saveCached (key, best, n); hq::keepReady (best); } }
            else if (! cancelled (id)) setStatus (e, true);
            ++version;
        });
    }
    if (best && wantNeural && hq::loadCached (key, false, *s->full, st)) put (with (st, true, false));      // good stems now, finer ones shortly
    else if (! s->hasStems || (! wantNeural && s->neuralStems))
    {
        setStatus ("Splitting stems"); progress = 0;
        if (! dsp7::quickStems (*s->full, st, [&] (float p) { progress = p; return ! cancelled (id); })) return;
        { const juce::ScopedLock l (lock); if (songPtr && songPtr->neuralStems && songPtr->full == s->full) return; }      // the studio ones got there first
        put (with (st, false, false));
    }
    setStatus (studio ? "Playable now. Making studio stems in the background." : "Ready");
}

void CrateSevenProcessor::keepStemsReady()
{
    splitter.post ([this] { if (! quitting && prefs->getBoolValue ("neural", true)) hq::keepReady (prefs->getBoolValue ("stemsBest", false)); });
}
void CrateSevenProcessor::remakeStems()
{
    const auto s = song(); if (! s || ! s->hasStems || busy) return;
    const int id = ++jobId; busy = true;
    loader.post ([this, s, id] { if (cancelled (id)) return; splitJob (s, id); if (id == jobId.load()) { busy = false; progress = -1; ++version; } });
}

juce::File CrateSevenProcessor::songIndex() const { return prefs->getFile().getSiblingFile ("Songs.index"); }

void CrateSevenProcessor::dig (DigSource src, const DigFilter& f)
{
    if (const auto link = readDiscogsLink (f.text); src == DigSource::Discogs && link.isLink && ! link.isSearch)
    {
        if (link.record.isEmpty()) { setStatus ("Paste a link to a Discogs search or record.", true); return; }
        RecordInfo r; r.source = "Discogs"; r.id = r.release = link.record; openResult (r); return;
    }
    const int id = ++digId; busy = true; const auto token = prefs->getValue ("discogsToken");
    const auto folder = prefs->getValue ("folder");
    setStatus (src == DigSource::FreeAudio ? "Digging the Internet Archive" : src == DigSource::Discogs ? "Digging Discogs" : "Digging your folder");
    digThread.post ([this, id, src, f, folder, token]
    {
        Digger digger; digger.discogsToken = token; digger.discogsBase = discogsBase;
        if (digCancelled (id)) return;
        juce::String e; juce::Random rnd (juce::Time::currentTimeMillis()); juce::Array<RecordInfo> list;
        if (src == DigSource::FreeAudio) list = digger.searchArchive (f, e, rnd);
        else if (src == DigSource::Discogs) list = digger.searchDiscogs (f, e, rnd);
        else if (juce::File::isAbsolutePath (folder) && (! f.keys.isEmpty() || f.bpmTo > 0 || f.text.isNotEmpty()))
        {
            list = Digger::searchFolder (juce::File (folder), songIndex(), f, [&] (int n) { setStatus ("Looking through your folder: " + juce::String (n) + " songs"); return ! digCancelled (id); });
            if (digCancelled (id)) return;
            { const juce::ScopedLock l (lock); resultList = list; songList.clear(); } busy = false; ++version;
            if (list.isEmpty()) setStatus ("No songs matched. A song needs a tempo or key tag, or to have been loaded here once.", true); else setStatus (juce::String (list.size()) + (list.size() == 1 ? " song matches." : " songs match.") + " Pick one to load it."); return;
        }
        else { if (juce::File::isAbsolutePath (folder)) list = Digger::scanFolder (juce::File (folder), rnd); if (list.isEmpty()) e = folder.isEmpty() ? "Choose a folder of music first." : "No audio files in that folder."; }
        if (digCancelled (id)) return;
        { const juce::ScopedLock l (lock); if (! list.isEmpty()) { resultList = list; songList.clear(); } }
        ++version;
        if (list.isEmpty()) { busy = false; setStatus (e, true); return; }
        if (src == DigSource::Discogs && f.text.trim().isNotEmpty()) { busy = false; setStatus ("Pick a record to see its songs."); return; }
        // Load the first record that works; skip ones with no usable track.
        for (int i = 0; i < juce::jmin (4, list.size()); ++i)
        {
            auto r = list[i];
            if (src == DigSource::Discogs) { juce::MessageManager::callAsync ([wp = juce::WeakReference<CrateSevenProcessor> (this), r, id] { if (wp && ! wp->digCancelled (id)) wp->openResult (r); }); return; }
            if (src == DigSource::FreeAudio) { e = {}; if (! digger.archiveDetails (r, e, rnd)) { if (digCancelled (id)) return; continue; } }
            juce::MessageManager::callAsync ([wp = juce::WeakReference<CrateSevenProcessor> (this), r, id] { if (wp && ! wp->digCancelled (id)) wp->loadRecord (r); }); return;
        }
        busy = false; setStatus (e, true);
    });
}

void CrateSevenProcessor::grabYouTube (const juce::String& input)
{
    const auto t = input.trim(); if (t.isEmpty()) { setStatus ("Paste a YouTube link, or type what to search for.", true); return; }
    if (yt::looksLikeLink (t))
    {
        const auto vid = yt::videoId (t); if (vid.isEmpty()) { setStatus ("That isn't a link to a YouTube video.", true); return; }
        loadRecord (yt::recordFor (vid)); return;
    }
    const int id = ++digId; busy = true; setStatus ("Searching YouTube");
    digThread.post ([this, id, t]
    {
        if (digCancelled (id)) return;
        juce::String e; const auto list = yt::search (t, e, [&] { return digCancelled (id); });
        if (digCancelled (id)) return;
        if (! list.isEmpty()) { const juce::ScopedLock l (lock); resultList = list; songList.clear(); }
        busy = false; setStatus (list.isEmpty() ? e : "Pick a result to grab it.", list.isEmpty()); ++version;
    });
}

void CrateSevenProcessor::openResult (const RecordInfo& r)
{
    if (r.source == "Discogs song") { loadSong (r); return; }
    if (r.source != "Discogs" || r.file.existsAsFile()) { loadRecord (r); return; }
    const int id = ++digId; { const juce::ScopedLock l (lock); leadRecord = r; songList.clear(); } busy = true; setStatus ("Opening " + (r.title.isEmpty() ? juce::String ("the Discogs link") : r.display()));
    digThread.post ([this, r, id, token = prefs->getValue ("discogsToken")]
    {
        if (digCancelled (id)) return;
        Digger digger; digger.discogsToken = token; digger.discogsBase = discogsBase; auto x = r; juce::String e; juce::Array<RecordInfo> songs; const bool ok = digger.discogsDetails (x, e, &songs);
        if (digCancelled (id)) return;
        if (ok) { const juce::ScopedLock l (lock); leadRecord = x; songList = songs; }
        busy = false; setStatus (! ok ? e : songs.isEmpty() ? "Discogs doesn't list this record's songs. Drop your copy here instead." : "Pick a song to load it from YouTube.", ! ok); ++version;
    });
}

// Finds a song from a Discogs record on YouTube and loads it.
// A video someone uploaded has often been compressed more than once. The label's own upload of the same recording is cleaner.
void CrateSevenProcessor::findOfficial()
{
    const auto s = song(); if (! s || s->info.source != "YouTube") return;
    auto r = s->info; r.seconds = juce::roundToInt (s->full->fileSeconds); r.videos.clear(); r.file = juce::File();
    auto tidy = [] (const juce::String& t) { auto w = juce::StringArray::fromTokens (t, " ", ""); for (auto* x : { "official", "music", "video", "audio", "lyrics", "lyric", "visualizer", "hd", "hq", "4k" }) if (w.size() > 1) w.removeString (x, true); return w.joinIntoString (" "); };
    r.title = tidy (r.title); r.artist = tidy (r.artist.replace (" - Topic", "").replace ("VEVO", "", true)); loadSong (r, true);
}

void CrateSevenProcessor::loadSong (const RecordInfo& r, bool officialOnly)
{
    const int id = ++digId; if (fetching.exchange (false)) { ++jobId; progress = -1; }      // drop a grab that is still going, but not the stems of a song that is playing
    busy = true; setStatus ("Looking for " + r.display() + " on YouTube");
    digThread.post ([this, r, id, officialOnly]
    {
        if (digCancelled (id)) return;
        juce::String e; auto found = yt::findSong (r, e, [&] { return digCancelled (id); }, officialOnly);
        if (digCancelled (id)) return;
        if (officialOnly)
        {
            for (int i = found.size(); --i >= 0;) if (! found[i].official || yt::matchScore (found[i], r) < 9) found.remove (i);      // the same recording, not just the same song
            if (found.isEmpty() || found[0].id == r.id) { busy = false; setStatus (e.isNotEmpty() ? e : juce::String (found.isEmpty() ? "No official upload of this exact recording was found. Keeping this one." : "This is already the official upload."), e.isNotEmpty()); ++version; return; }
        }
        if (found.isEmpty())
        {
            if (e.isEmpty()) { const juce::ScopedLock l (lock); for (auto& s : songList) if (s.id == r.id) s.missing = true; }
            busy = false; setStatus (e.isNotEmpty() ? e : juce::String ("No close match for that song on YouTube. Try another one, or drop your own copy here."), true); ++version; return;
        }
        auto x = r; x.source = "YouTube"; x.videos = found; x.id = found[0].id;
        juce::MessageManager::callAsync ([wp = juce::WeakReference<CrateSevenProcessor> (this), x, id] { if (wp && ! wp->digCancelled (id)) wp->loadRecord (x); });
    });
}

void CrateSevenProcessor::findFreeAudio (const RecordInfo& r) { DigFilter f; f.text = r.artist + " " + r.title; f.sampleSafe = false; dig (DigSource::FreeAudio, f); }
void CrateSevenProcessor::previousRecord() { if (canGoBack()) { RecordInfo r; { const juce::ScopedLock l (lock); r = history[--historyPos]; } loadRecord (r, false); } }
void CrateSevenProcessor::nextInHistory()  { if (canGoForward()) { RecordInfo r; { const juce::ScopedLock l (lock); r = history[++historyPos]; } loadRecord (r, false); } }

juce::Array<RecordInfo> CrateSevenProcessor::keptRecords() const
{
    juce::Array<RecordInfo> a; { const juce::ScopedLock l (prefs->getLock()); prefs->saveIfNeeded(); prefs->reload(); }      // reload() doesn't lock, and the loader reads these too
    if (auto x = prefs->getXmlValue ("crate")) for (const auto& c : juce::ValueTree::fromXml (*x)) a.add (RecordInfo::fromTree (c)); return a;
}
bool CrateSevenProcessor::isKept() const { const auto s = song(); if (! s) return false; for (auto& r : keptRecords()) if (r.id == s->info.id && r.title == s->info.title) return true; return false; }
void CrateSevenProcessor::toggleKeep()
{
    const auto s = song(); if (! s) return; juce::ValueTree t ("CRATE"); bool had = false;
    for (auto& r : keptRecords()) { if (r.id == s->info.id && r.title == s->info.title) had = true; else t.appendChild (r.toTree(), nullptr); }
    if (! had) t.addChild (s->info.toTree(), 0, nullptr);
    prefs->setValue ("crate", t.createXml().get()); prefs->saveIfNeeded(); ++version;
}

// ---------------------------------------------------------------- chops
void CrateSevenProcessor::setPad (int i, const PadSpec& p) { { const juce::ScopedLock l (lock); padSpecs[(size_t) i] = p; } ++version; renderWake.signal(); }
void CrateSevenProcessor::newChop (int i)
{
    const auto s = song(); if (! s) return; auto p = pads(); std::vector<double> used; for (auto& q : p) used.push_back (q.startBeat);
    auto n = dsp7::pickChop (*s->an, p[(size_t) i].kind, p[(size_t) i].beats, used, rng); n.stemMask = p[(size_t) i].stemMask; n.semis = p[(size_t) i].semis; n.gainDb = p[(size_t) i].gainDb; setPad (i, n);
}
void CrateSevenProcessor::newChops() { const auto s = song(); if (! s) return; { const auto p = dsp7::autoChop (*s->an, rng); const juce::ScopedLock l (lock); padSpecs = p; } ++version; renderWake.signal(); }
void CrateSevenProcessor::scaleLengths (double f) { { const juce::ScopedLock l (lock); for (auto& p : padSpecs) p.beats = juce::jlimit (0.25, 32.0, p.beats * f); } ++version; renderWake.signal(); }
void CrateSevenProcessor::rescaleTempo (double f)
{
    const auto s = song(); if (! s || (f > 1 && s->an->bpm > 150) || (f < 1 && s->an->bpm < 55)) return; const int id = jobId.load();
    loader.post ([this, s, f, id]
    {
        if (cancelled (id)) return; auto a = *s->an; const auto old = a; dsp7::rescaleTempo (a, f); auto an = dsp7::withFeatures (*s->full, a);
        const juce::ScopedLock l (lock); if (cancelled (id) || ! songPtr) return;
        auto n = std::make_shared<Song> (*songPtr); n->an = an; for (auto& p : padSpecs) p.startBeat = std::round (an->beatOfTime (old.timeOfBeat (p.startBeat)));   // same moments, same length in bars
        songPtr = n; tempoScale *= f; ++version; renderWake.signal();
    });
}

// ---------------------------------------------------------------- dragging out
static juce::String padTag (int i, double bpm) { return "Pad " + juce::String (i + 1) + " " + juce::String (juce::roundToInt (bpm)) + "bpm"; }
static double outBpm (const RenderedPad& r) { return r.beats * 60.0 * r.sampleRate / r.length; }

juce::StringArray CrateSevenProcessor::exportPadWav (int i)
{
    const auto s = song(); const auto r = kitSnapshot()[(size_t) i]; if (! s || ! r) return {}; const auto p = pads()[(size_t) i]; auto g = stemGains(); for (int k = 0; k < kStems; ++k) if (! ((p.stemMask >> k) & 1)) g[(size_t) k] = 0;
    const auto f = exporter::exportsFor (s->info).getNonexistentChildFile (padTag (i, outBpm (*r)), ".wav", false);
    return exporter::writeWav (f, exporter::mixPad (*r, g, juce::Decibels::decibelsToGain (p.gainDb) * (r->split ? 1.0f : unsplitGain (stemGains()))), r->length, r->sampleRate, outBpm (*r), r->beats) ? juce::StringArray (f.getFullPathName()) : juce::StringArray();
}
juce::StringArray CrateSevenProcessor::exportPadStems (int i)
{
    juce::StringArray out; const auto s = song(); const auto r = kitSnapshot()[(size_t) i]; if (! s || ! r || ! r->split) return out;
    for (int k = 0; k < kStems; ++k)
    {
        std::array<float, kStems> g {}; g[(size_t) k] = 1; const auto f = exporter::exportsFor (s->info).getNonexistentChildFile (padTag (i, outBpm (*r)) + " " + stemName (k), ".wav", false);
        if (exporter::writeWav (f, exporter::mixPad (*r, g, 1), r->length, r->sampleRate, outBpm (*r), r->beats)) out.add (f.getFullPathName());
    }
    return out;
}
juce::StringArray CrateSevenProcessor::exportAllPads() { juce::StringArray a; for (int i = 0; i < kPads; ++i) a.addArray (exportPadWav (i)); return a; }

juce::StringArray CrateSevenProcessor::exportPadMidi (int i)
{
    const auto s = song(); if (! s) return {}; const auto p = pads()[(size_t) i]; const int shift = renderSettings (*s).semitones + p.semis; const auto g = stemGains();
    auto want = [&] (int k) { return ((p.stemMask >> k) & 1) && (! s->hasStems || g[(size_t) k] > 0); };
    std::vector<NoteEvent> bass, drums, chords;
    if (want (Bass))  bass   = dsp7::bassNotes  (s->hasStems ? *s->stems[Bass]  : *s->full, *s->an, p.startBeat, p.beats);
    if (want (Drums)) drums  = dsp7::drumNotes  (s->hasStems ? *s->stems[Drums] : *s->full, *s->an, p.startBeat, p.beats);
    if (want (Music)) chords = dsp7::chordNotes (s->hasStems ? *s->stems[Music] : *s->full, *s->an, p.startBeat, p.beats);
    for (auto* v : { &bass, &chords }) for (auto& n : *v) n.note += shift;
    if (p.reverse) for (auto* v : { &bass, &drums, &chords }) for (auto& n : *v) n.beat = juce::jmax (0.0, p.beats - n.beat - n.length);
    const auto f = exporter::exportsFor (s->info).getNonexistentChildFile (padTag (i, targetBpm()) + " notes", ".mid", false);
    return exporter::writeMidi (f, { { "Bass", bass }, { "Chords", chords }, { "Drums", drums } }, targetBpm(), p.beats) ? juce::StringArray (f.getFullPathName()) : juce::StringArray();
}

juce::StringArray CrateSevenProcessor::exportTake()
{
    const auto s = song(); std::vector<NoteEvent> t; { const juce::ScopedLock l (takeLock); t = take; } if (t.empty()) return {};
    double a = 1e18, z = 0; for (auto& n : t) a = juce::jmin (a, n.beat); a = std::floor (a / 4 + 1e-6) * 4;
    const double q = prefs->getBoolValue ("tidyTake", true) ? 0.25 : 0; for (auto& n : t) { n.beat -= a; if (q > 0) n.beat = std::round (n.beat / q) * q; z = juce::jmax (z, n.beat + n.length); }
    const auto f = exporter::exportsFor (s ? s->info : RecordInfo { "Untitled" }).getNonexistentChildFile ("Pad performance", ".mid", false);
    return exporter::writeMidi (f, { { "Crate Seven pads", t } }, targetBpm(), std::ceil (z / 4) * 4) ? juce::StringArray (f.getFullPathName()) : juce::StringArray();
}

std::vector<NoteEvent> CrateSevenProcessor::sequenceNotes() const
{
    static const double rates[4] { 0.25, 0.5, 1.0, 4.0 }; const double step = rates[(int) param ("seqRate")]; std::vector<NoteEvent> v;
    auto any = [&] (int c) { for (auto& r : seqRow) if ((r.load() >> c) & 1) return true; return false; };
    for (int c = 0; c < kSteps; ++c) { int run = 1; while (c + run < kSteps && ! any (c + run)) ++run; for (int p = 0; p < kPads; ++p) if ((seqRow[(size_t) p].load() >> c) & 1) v.push_back ({ c * step, run * step, noteForPad (p), 0.9f, 1 }); }
    return v;
}
juce::StringArray CrateSevenProcessor::exportSequence()
{
    static const double rates[4] { 0.25, 0.5, 1.0, 4.0 }; const auto s = song(); const auto v = sequenceNotes(); if (v.empty()) return {};
    const auto f = exporter::exportsFor (s ? s->info : RecordInfo { "Untitled" }).getNonexistentChildFile ("Pad sequence", ".mid", false);
    return exporter::writeMidi (f, { { "Crate Seven pads", v } }, targetBpm(), kSteps * rates[(int) param ("seqRate")]) ? juce::StringArray (f.getFullPathName()) : juce::StringArray();
}
juce::StringArray CrateSevenProcessor::exportSongStems()
{
    juce::StringArray out; const auto s = song(); if (! s || ! s->hasStems) return out;
    for (int k = 0; k < kStems; ++k)
    {
        const auto f = exporter::exportsFor (s->info).getChildFile ("Full song " + juce::String (juce::roundToInt (s->an->bpm)) + "bpm " + stemName (k) + (s->bestStems ? " studio extra" : s->neuralStems ? " studio" : "") + ".wav");
        if (! f.existsAsFile()) { juce::AudioBuffer<float> b (2, s->frames()); for (int c = 0; c < 2; ++c) { auto* d = b.getWritePointer (c); for (int i = 0; i < s->frames(); ++i) d[i] = s->stems[(size_t) k]->get (c, i); } if (! exporter::writeWav (f, b, s->frames(), kSongSR, 0, 0)) continue; }
        out.add (f.getFullPathName());
    }
    return out;
}
void CrateSevenProcessor::exportEverything()
{
    const auto s = song(); if (! s) return; setStatus ("Saving everything");
    exportAllPads(); for (int i = 0; i < kPads; ++i) { exportPadMidi (i); exportPadStems (i); } exportTake(); exportSequence(); exportSongStems(); setStatus ("Saved to " + exporter::exportsFor (s->info).getFullPathName()); exporter::exportsFor (s->info).revealToUser();
}

// ---------------------------------------------------------------- saving with the project
void CrateSevenProcessor::getStateInformation (juce::MemoryBlock& mb)
{
    juce::ValueTree t ("CRATESEVEN"); t.setProperty ("version", 1, nullptr); t.appendChild (apvts.copyState(), nullptr);
    juce::ValueTree ps ("PADS"); for (auto& p : pads()) ps.appendChild (p.toTree(), nullptr); t.appendChild (ps, nullptr);
    juce::ValueTree sq ("SEQ"); for (int i = 0; i < kPads; ++i) sq.setProperty ("r" + juce::String (i), seqRow[(size_t) i].load(), nullptr); t.appendChild (sq, nullptr);
    t.setProperty ("selected", selected.load(), nullptr);
    { const juce::ScopedLock l (lock); t.setProperty ("tempoScale", tempoScale, nullptr); if (songPtr) t.appendChild (songPtr->info.toTree(), nullptr); else if (pendingRecord.isValid()) t.appendChild (pendingRecord.createCopy(), nullptr); }
    if (auto x = t.createXml()) copyXmlToBinary (*x, mb);
}
void CrateSevenProcessor::setStateInformation (const void* d, int n)
{
    auto x = getXmlFromBinary (d, n); if (! x) return; const auto t = juce::ValueTree::fromXml (*x); if (! t.hasType ("CRATESEVEN")) return;
    if (auto p = t.getChildWithName ("PARAMS"); p.isValid()) apvts.replaceState (p.createCopy());
    const auto sq = t.getChildWithName ("SEQ"); for (int i = 0; i < kPads; ++i) seqRow[(size_t) i] = (int) sq.getProperty ("r" + juce::String (i), 0);
    selected = juce::jlimit (0, kPads - 1, (int) t.getProperty ("selected", 0));
    const auto rec = t.getChildWithName ("RECORD"); if (! rec.isValid()) { ++version; return; }
    auto ps = std::make_shared<Pads>(); const auto pt = t.getChildWithName ("PADS"); for (int i = 0; i < kPads; ++i) (*ps)[(size_t) i] = PadSpec::fromTree (pt.getChild (i));
    const double scale = juce::jlimit (0.125, 8.0, (double) t.getProperty ("tempoScale", 1.0));
    { const juce::ScopedLock l (lock); padSpecs = *ps; pendingRecord = rec.createCopy(); tempoScale = scale; }
    const int id = ++jobId; const auto r = RecordInfo::fromTree (rec); busy = true;
    loader.post ([this, r, id, ps, scale] { loadJob (r, id, ps, scale); });
}

juce::AudioProcessorEditor* CrateSevenProcessor::createEditor() { return new CrateSevenEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CrateSevenProcessor(); }
