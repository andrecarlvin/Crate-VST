#include "Exporter.h"

namespace exporter
{
juce::File folder() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Crate Seven"); }
juce::File exportsFor (const RecordInfo& r)
{
    auto f = folder().getChildFile ("Exports").getChildFile (juce::File::createLegalFileName (r.display()).substring (0, 60).trim());
    f.createDirectory(); return f;
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& b, int frames, double sr, double bpm, double beats)
{
    file.deleteFile();
    auto out = file.createOutputStream(); if (out == nullptr) return false;
    juce::StringPairArray meta;                          // ACID tags let hosts read the tempo and length
    if (bpm > 0 && beats >= 1)
    {
        meta.set (juce::WavAudioFormat::acidOneShot, "0"); meta.set (juce::WavAudioFormat::acidStretch, "1");
        meta.set (juce::WavAudioFormat::acidDiskBased, "1"); meta.set (juce::WavAudioFormat::acidizerFlag, "1");
        meta.set (juce::WavAudioFormat::acidBeats, juce::String (juce::roundToInt (beats)));
        meta.set (juce::WavAudioFormat::acidNumerator, "4"); meta.set (juce::WavAudioFormat::acidDenominator, "4");
        meta.set (juce::WavAudioFormat::acidTempo, juce::String (bpm, 4));
    }
    juce::WavAudioFormat wav;                            // 24-bit, or floating point where 24-bit would clip
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out.get(), sr, (unsigned int) b.getNumChannels(), b.getMagnitude (0, frames) > 1.0f ? 32 : 24, meta, 0));
    if (w == nullptr) return false;
    out.release();
    return w->writeFromAudioSampleBuffer (b, 0, frames);
}

juce::AudioBuffer<float> mixPad (const RenderedPad& p, const std::array<float, kStems>& gains, float gain)
{
    juce::AudioBuffer<float> b (2, p.length); b.clear();
    for (int k = 0; k < (p.split ? kStems : 1); ++k)
        for (int c = 0; c < 2; ++c) b.addFrom (c, 0, p.stem[(size_t) k], c, 0, p.length, gain * (p.split ? gains[(size_t) k] : 1.0f));
    const int fade = juce::jmin (p.length / 8, (int) (0.0015 * p.sampleRate));       // no clicks at the ends
    b.applyGainRamp (0, juce::jmin (fade, 32), 0, 1); b.applyGainRamp (p.length - fade, fade, 1, 0);
    const float pk = b.getMagnitude (0, p.length); if (pk > 0.999f) b.applyGain (0.999f / pk);
    return b;
}

bool writeMidi (const juce::File& file, const std::vector<Track>& tracks, double bpm, double lengthBeats)
{
    constexpr int ppq = 960;
    juce::MidiFile mf; mf.setTicksPerQuarterNote (ppq);
    juce::MidiMessageSequence head;
    head.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4)); head.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60.0e6 / bpm)));
    auto end = juce::MidiMessage::endOfTrack(); end.setTimeStamp (lengthBeats * ppq); head.addEvent (end); mf.addTrack (head);
    int written = 0;
    for (auto& t : tracks)
    {
        if (t.notes.empty()) continue;
        juce::MidiMessageSequence s; s.addEvent (juce::MidiMessage::textMetaEvent (3, t.name));
        for (auto& n : t.notes)
        {
            const double a = std::round (juce::jmax (0.0, n.beat) * ppq), b = juce::jmax (a + 20, std::round ((n.beat + n.length) * ppq) - 1);
            if (n.note < 0 || n.note > 127) continue;
            s.addEvent (juce::MidiMessage::noteOn (n.channel, n.note, juce::jlimit (0.01f, 1.0f, n.vel)), a);
            s.addEvent (juce::MidiMessage::noteOff (n.channel, n.note), b);
        }
        s.sort(); s.updateMatchedPairs();
        auto e = juce::MidiMessage::endOfTrack(); e.setTimeStamp (juce::jmax (s.getEndTime(), lengthBeats * ppq)); s.addEvent (e);
        mf.addTrack (s); ++written;
    }
    if (written == 0) return false;
    file.deleteFile(); juce::FileOutputStream o (file);
    return o.openedOk() && mf.writeTo (o, 1);
}
}
