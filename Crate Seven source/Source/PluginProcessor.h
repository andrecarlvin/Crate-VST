#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Song.h"
#include "Dsp.h"
#include "Digger.h"
#include "YouTube.h"
#include "Exporter.h"
#include "HqStems.h"
#include <atomic>
#include <deque>

// Runs queued jobs one after another, off the message thread.
class JobThread : public juce::Thread
{
public:
    explicit JobThread (const juce::String& n) : juce::Thread (n) { startThread (juce::Thread::Priority::low); }
    ~JobThread() override { signalThreadShouldExit(); notify(); stopThread (30000); }
    void post (std::function<void()> f) { { const juce::ScopedLock l (lock); jobs.push_back (std::move (f)); } notify(); }
    void run() override
    {
        while (! threadShouldExit())
        {
            std::function<void()> f;
            { const juce::ScopedLock l (lock); if (! jobs.empty()) { f = std::move (jobs.front()); jobs.pop_front(); } }
            if (f) f(); else wait (500);
        }
    }
private:
    juce::CriticalSection lock; std::deque<std::function<void()>> jobs;
};

constexpr int kSteps = 16;
enum class DigSource { FreeAudio = 0, Discogs, Folder, YouTube };

class CrateSevenProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    CrateSevenProcessor();
    ~CrateSevenProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Crate Seven"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- records (message thread)
    void loadRecord (const RecordInfo&, bool addToHistory = true);
    void loadFile (const juce::File&);
    void dig (DigSource, const DigFilter&);
    juce::File songIndex() const;                 // tempo and key of every song seen so far
    void grabYouTube (const juce::String& linkOrWords);         // a link loads at once, words fill the results list
    void openResult (const RecordInfo&);
    void findFreeAudio (const RecordInfo&);
    void previousRecord(); void nextInHistory();
    bool canGoBack() const { const juce::ScopedLock l (lock); return historyPos > 0; }
    bool canGoForward() const { const juce::ScopedLock l (lock); return historyPos + 1 < history.size(); }
    void toggleKeep(); bool isKept() const; juce::Array<RecordInfo> keptRecords() const;
    
    // ---- snapshots for the editor
    SongPtr song() const { const juce::ScopedLock l (lock); return songPtr; }
    Pads pads() const { const juce::ScopedLock l (lock); return padSpecs; }
    void setPad (int, const PadSpec&);
    void newChop (int pad); void newChops();
    void scaleLengths (double factor); void rescaleTempo (double factor);
    juce::Array<RecordInfo> results() const { const juce::ScopedLock l (lock); return resultList; }
    juce::Array<RecordInfo> songs() const { const juce::ScopedLock l (lock); return songList; }        // the songs on the Discogs record that is open
    void closeSongs() { { const juce::ScopedLock l (lock); songList.clear(); } ++version; }
    juce::String discogsBase { "https://api.discogs.com" };                                          // the tests point this at a stand-in
    RecordInfo lead() const { const juce::ScopedLock l (lock); return leadRecord; }
    juce::String status() const { const juce::ScopedLock l (lock); return statusText; }
    bool statusIsError() const { return statusError; }
    std::atomic<float> neuralProgress { 0.0f };                 // 0..1 while studio stems are being made
    std::atomic<float> progress { -1.0f };                      // -1 = idle
    std::atomic<int> version { 0 };                             // bumped whenever a snapshot changes
    std::atomic<bool> busy { false }, neuralBusy { false };
    std::array<RenderedPtr, kPads> kitSnapshot() const { const juce::ScopedLock l (lock); return latestKit; }
    std::array<std::atomic<float>, kPads> padPlay;              // 0..1 play position, -1 = silent
    std::atomic<int> selected { 0 };
    double targetBpm() const;                                   // tempo pads are rendered at
    std::array<float, kStems> stemGains() const;                // what is heard: mute always wins, then solo, then level
    static float unsplitGain (const std::array<float, kStems>&);// before the stems are ready, a mix with anything muted stays silent
    void findOfficial();                                        // swaps a YouTube grab for the label's own upload of it
    void keepStemsReady();                                      // the window is open: a song is probably coming
    void remakeStems();                                         // after the stem settings change

    // ---- playing
    juce::MidiKeyboardState keys;
    void auditionPad (int pad, bool down);
    void stopAll() { panic = true; }
    std::array<std::atomic<int>, kPads> seqRow;                 // bit n = step n
    std::atomic<int> seqStep { -1 }; std::atomic<bool> seqPlay { false }, hostPlaying { false };
    std::atomic<double> hostBpm { 0.0 };
    int captured() const { const juce::ScopedLock l (takeLock); return (int) take.size(); }

    // ---- dragging out. Each returns the files it made.
    juce::StringArray exportPadWav (int pad), exportPadMidi (int pad), exportPadStems (int pad), exportAllPads(), exportTake(), exportSequence(), exportSongStems();
    void exportEverything();

    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<juce::PropertiesFile> prefs;
    static int padForNote (int note);                           // white keys C..B = pads 0..6, any octave
    static int noteForPad (int pad) { static const int n[] { 0, 2, 4, 5, 7, 9, 11 }; return 60 + n[pad]; }
    juce::Random rng;

private:
    struct Voice
    {
        std::shared_ptr<const RenderedPad> pad; int index = 0, note = -1, delay = 0; double pos = 0, inc = 1; float vel = 1, env = 0; bool on = false, held = false, wrapped = false, seq = false; juce::uint32 age = 0;
        std::array<float, kStems> gain {}; bool fresh = true; juce::int64 offAt = -1;
    };
    void timerCallback() override;
    void startVoice (int pad, int note, float vel, double inc, bool fromSeq, int delay, juce::int64 length);
    void releaseNote (int note);
    void renderVoices (juce::AudioBuffer<float>&, int start, int n);
    void renderLoop();
    void setStatus (const juce::String&, bool error = false);
    void loadJob (RecordInfo, int id, std::shared_ptr<Pads> restore, double tempoScale);
    void splitJob (std::shared_ptr<const Song>, int id, std::shared_ptr<hq::Engine> = {});
    void publish (SongPtr);
    void addHistory (const RecordInfo&);
    void loadSong (const RecordInfo&, bool officialOnly = false);
    void loadPrefs();
    bool cancelled (int id) const { return id != jobId.load() || quitting; }
    bool digCancelled (int id) const { return id != digId.load() || quitting; }
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    dsp7::RenderSettings renderSettings (const Song&) const;
    std::vector<NoteEvent> sequenceNotes() const;
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();

    juce::CriticalSection lock, takeLock;
    SongPtr songPtr; Pads padSpecs; juce::Array<RecordInfo> resultList, songList; RecordInfo leadRecord; juce::String statusText { "Dig for a record, or drop a song here." }; std::atomic<bool> statusError { false };
    std::array<RenderedPtr, kPads> latestKit;
    juce::Array<RecordInfo> history; int historyPos = -1;
    std::atomic<int> jobId { 0 }, digId { 0 }; std::atomic<bool> quitting { false }, fetching { false };
    double tempoScale = 1;
    std::vector<NoteEvent> take;

    // audio thread
    juce::SpinLock kitLock; std::array<RenderedPtr, kPads> pendingKit; std::array<RenderedPtr, kPads> kit; std::atomic<bool> kitChanged { false };
    std::vector<RenderedPtr> keepAlive;                          // render thread frees pads, never the audio thread
    std::array<Voice, 24> voices; juce::uint32 ageCounter = 0; std::atomic<bool> panic { false };
    double sr = 44100, freeBeat = 0; juce::int64 clock = 0; bool wasPlaying = false; juce::int64 lastSeq = -1; float tiltLp[2] {}, outGain = 1;
    std::array<juce::int64, kPads> seqOff {}; juce::MidiBuffer played;      // when each sequenced note ends; what goes out as MIDI
    struct Cap { double beat; int note; float vel; bool on; };
    juce::AbstractFifo capFifo { 1024 }; std::array<Cap, 1024> capBuf; std::array<double, 128> capOn; std::array<float, 128> capVel; double lastCap = -1e9;
    std::atomic<double> renderRate { 44100 };

    juce::WaitableEvent renderWake;
    std::array<std::atomic<int>, kPads> padMask; std::array<std::atomic<float>, kPads> padGain; juce::ValueTree pendingRecord;
    struct RenderThread : juce::Thread { CrateSevenProcessor& p; explicit RenderThread (CrateSevenProcessor& o) : juce::Thread ("Crate Seven render"), p (o) {} void run() override { p.renderLoop(); } } renderThread { *this };
    struct Living { Living() { ++count(); } ~Living() { if (--count() == 0) hq::releaseSpare(); } static std::atomic<int>& count() { static std::atomic<int> n { 0 }; return n; } } living;      // before the threads, so it goes after them
    JobThread digThread { "Crate Seven digger" }, loader { "Crate Seven loader" }, splitter { "Crate Seven splitter" };
    JUCE_DECLARE_WEAK_REFERENCEABLE (CrateSevenProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrateSevenProcessor)
};
