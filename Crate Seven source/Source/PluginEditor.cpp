#include "PluginEditor.h"
#include "HqStems.h"
#include <BinaryData.h>
using juce::Colour; using juce::Justification;
static const char* padKeys = "ASDFGHJ"; static const char* padNotes[kPads] { "C", "D", "E", "F", "G", "A", "B" };

static CrateLook& lookOf (juce::Component& c) { return static_cast<CrateLook&> (c.getLookAndFeel()); }
static juce::String lengthText (double beats, int bar)
{
    if (beats >= bar) { const double b = beats / bar; return juce::String (b, b == std::floor (b) ? 0 : 1) + (b == 1 ? " bar" : " bars"); }
    return beats == 1 ? "1 beat" : beats == 0.5 ? "1/2 beat" : beats == 0.25 ? "1/4 beat" : juce::String (beats, beats == std::floor (beats) ? 0 : 1) + " beats";
}

// ---------------------------------------------------------------- look
CrateLook::CrateLook()
{
    regular = juce::Typeface::createSystemTypefaceFor (BinaryData::DMSansRegular_ttf, BinaryData::DMSansRegular_ttfSize);
    bold = juce::Typeface::createSystemTypefaceFor (BinaryData::DMSansBold_ttf, BinaryData::DMSansBold_ttfSize);
    display = juce::Typeface::createSystemTypefaceFor (BinaryData::ArchivoBlackRegular_ttf, BinaryData::ArchivoBlackRegular_ttfSize);
    setDefaultSansSerifTypeface (regular);
    setColour (juce::ComboBox::backgroundColourId, col::raised); setColour (juce::ComboBox::textColourId, col::text); setColour (juce::ComboBox::outlineColourId, col::line);
    setColour (juce::PopupMenu::backgroundColourId, col::raised); setColour (juce::PopupMenu::textColourId, col::text); setColour (juce::PopupMenu::highlightedBackgroundColourId, col::accent); setColour (juce::PopupMenu::highlightedTextColourId, col::ink);
    setColour (juce::TextEditor::backgroundColourId, col::bg); setColour (juce::TextEditor::textColourId, col::text); setColour (juce::TextEditor::outlineColourId, col::line); setColour (juce::TextEditor::focusedOutlineColourId, col::accent);
    setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack); setColour (juce::ScrollBar::thumbColourId, col::line);
    setColour (juce::ToggleButton::textColourId, col::text); setColour (juce::ToggleButton::tickColourId, col::accent); setColour (juce::ToggleButton::tickDisabledColourId, col::dim); setColour (juce::HyperlinkButton::textColourId, col::accent);
}
void CrateLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f); const bool primary = b.getComponentID() == "primary", on = b.getToggleState();
    Colour c = primary ? col::accent : on ? col::text : b.getComponentID() == "light" ? col::sleeve.darker (0.08f) : col::raised;
    if (! b.isEnabled()) c = c.withMultipliedAlpha (0.4f); if (over) c = c.brighter (0.12f); if (down) c = c.darker (0.15f);
    g.setColour (c); g.fillRoundedRectangle (r, 5);
}
void CrateLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool primary = b.getComponentID() == "primary", light = b.getComponentID() == "light", dark = primary || light || b.getToggleState();
    g.setColour ((dark ? col::ink : col::text).withAlpha (b.isEnabled() ? 1.0f : 0.45f)); g.setFont (primary ? strong (18) : strong (light ? 12.0f : 13.0f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 1), Justification::centred, 1, 0.85f);
}
void CrateLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    juce::Rectangle<float> box (1, (float) b.getHeight() * 0.5f - 9, 18, 18); g.setColour (b.getToggleState() ? col::accent : over ? col::line : col::raised); g.fillRoundedRectangle (box, 4);
    if (b.getToggleState()) { juce::Path p; p.startNewSubPath (box.getX() + 4.5f, box.getCentreY()); p.lineTo (box.getX() + 8, box.getCentreY() + 4); p.lineTo (box.getRight() - 4, box.getCentreY() - 4); g.setColour (col::ink); g.strokePath (p, juce::PathStrokeType (2.2f)); }
    g.setColour (col::text); g.setFont (body (15)); g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (32), Justification::centredLeft, 1, 0.9f);
}
void CrateLook::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& b)
{
    g.setColour (col::raised.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f)); g.fillRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 5);
    juce::Path p; const float x = (float) w - 14, y = (float) h * 0.5f; p.startNewSubPath (x - 4, y - 2); p.lineTo (x, y + 2.5f); p.lineTo (x + 4, y - 2); g.setColour (col::dim); g.strokePath (p, juce::PathStrokeType (1.6f));
}
void CrateLook::positionComboBoxText (juce::ComboBox& b, juce::Label& l) { l.setBounds (4, 1, b.getWidth() - 24, b.getHeight() - 2); l.setFont (body (13.5f)); }
void CrateLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const float cy = (float) y + (float) h * 0.5f; g.setColour (col::line); g.fillRoundedRectangle ((float) x, cy - 2, (float) w, 4, 2);
    const float zero = s.getMinimum() < 0 && s.getMaximum() > 0 ? (float) s.getPositionOfValue (0) : (float) x; g.setColour (col::accent); g.fillRect (juce::jmin (zero, pos), cy - 2, std::abs (pos - zero), 4.0f);
    g.setColour (s.isMouseOverOrDragging() ? juce::Colours::white : col::text); g.fillRoundedRectangle (pos - 4, cy - 8, 8, 16, 3);
}
static juce::TextLayout tipLayout (const CrateLook& l, const juce::String& t) { juce::AttributedString a; a.append (t, l.body (14), col::ink); juce::TextLayout tl; tl.createLayout (a, 280); return tl; }
void CrateLook::drawTooltip (juce::Graphics& g, const juce::String& t, int w, int h) { g.fillAll (col::sleeve); tipLayout (*this, t).draw (g, juce::Rectangle<int> (w, h).reduced (9, 6).toFloat()); }
juce::Rectangle<int> CrateLook::getTooltipBounds (const juce::String& t, juce::Point<int> p, juce::Rectangle<int> area) { const auto l = tipLayout (*this, t); const int w = (int) l.getWidth() + 20, h = (int) l.getHeight() + 14; return juce::Rectangle<int> (p.x > area.getCentreX() ? p.x - w - 12 : p.x + 18, p.y > area.getCentreY() ? p.y - h - 6 : p.y + 10, w, h).constrainedWithin (area); }

// ---------------------------------------------------------------- drag chips
void DragChip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f); const bool over = isMouseOver(); auto& l = lookOf (*this);
    g.setColour (light ? (over ? col::ink : col::ink.withAlpha (0.88f)) : (over ? col::accent : col::panel)); g.fillRoundedRectangle (r, 5);
    if (! light && ! over) { g.setColour (col::accent.withAlpha (0.75f)); g.drawRoundedRectangle (r, 5, 1.2f); }
    const Colour fg = light ? col::sleeve : over ? col::ink : col::text; g.setColour (fg.withAlpha (0.65f)); const float gx = light ? 7.0f : 10.0f;
    for (int y = -1; y <= 1; ++y) for (int x = 0; x < 2; ++x) g.fillEllipse (gx + (float) x * 4, r.getCentreY() + (float) y * 4 - 1, 2, 2);
    g.setColour (fg); g.setFont (l.strong (light ? 11.5f : 13.0f)); g.drawFittedText (getName(), getLocalBounds().withTrimmedLeft ((int) gx + 9).withTrimmedRight (3), Justification::centred, 1, 0.8f);
}
void DragChip::mouseDrag (const juce::MouseEvent& e)
{
    if (started || e.getDistanceFromDragStart() < 5) return;
    started = true; const auto f = make(); if (f.isEmpty()) { if (say) say (emptyMessage); return; }
    juce::DragAndDropContainer::performExternalDragDropOfFiles (f, false, this);
}
void DragChip::mouseUp (const juce::MouseEvent& e)
{
    if (started || ! getLocalBounds().contains (e.getPosition())) return;
    const auto f = make(); if (f.isEmpty()) { if (say) say (emptyMessage); return; }
    if (say) say ("Saved " + juce::File (f[0]).getFileName()); juce::File (f[0]).revealToUser();
}

// ---------------------------------------------------------------- waveform
float WaveView::xOf (double t) const { return (float) (t / juce::jmax (0.1, ed.song ? ed.song->seconds() : 1.0) * getWidth()); }
double WaveView::tOf (float x) const { return x / juce::jmax (1.0f, (float) getWidth()) * (ed.song ? ed.song->seconds() : 1.0); }
void WaveView::paint (juce::Graphics& g)
{
    auto& l = lookOf (*this); g.setColour (col::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
    if (! ed.song) { g.setColour (col::dim); g.setFont (l.body (15)); g.drawText ("Drop a song here, or press Next record", getLocalBounds(), Justification::centred); return; }
    const auto& s = *ed.song; const int n = (int) s.overview.size(), w = getWidth(); const float mid = 18 + (float) (getHeight() - 18) * 0.5f, amp = (float) (getHeight() - 24) * 0.5f;
    std::vector<Colour> tint ((size_t) w, col::dim.withAlpha (0.55f));
    for (int i = kPads; --i >= 0;) { const auto& p = ed.pads[(size_t) i]; for (int x = juce::jmax (0, (int) xOf (s.an->timeOfBeat (p.startBeat))); x < juce::jmin (w, (int) xOf (s.an->timeOfBeat (p.startBeat + p.beats)) + 1); ++x) tint[(size_t) x] = col::pad[i]; }
    for (int x = 0; x < w; x += 2) { const float v = s.overview[(size_t) juce::jlimit (0, n - 1, x * n / w)]; g.setColour (tint[(size_t) x]); g.fillRect ((float) x, mid - v * amp, 1.4f, juce::jmax (1.0f, v * amp * 2)); }
    for (int i = kPads; --i >= 0;)
    {
        const float x = juce::jlimit (0.0f, (float) w - 18, xOf (s.an->timeOfBeat (ed.pads[(size_t) i].startBeat))); const bool sel = ed.proc.selected == i;
        g.setColour (col::pad[i]); g.fillRect (x, 2.0f, sel ? 2.0f : 1.0f, (float) getHeight() - 4); g.fillRoundedRectangle (x, 2, 18, 16, 3); g.setColour (col::ink); g.setFont (l.strong (12)); g.drawText (juce::String (i + 1), juce::Rectangle<float> (x, 2, 18, 16), Justification::centred);
        const float pp = ed.proc.padPlay[(size_t) i]; if (pp >= 0) { const auto& p = ed.pads[(size_t) i]; const float px = xOf (s.an->timeOfBeat (p.startBeat + (p.reverse ? 1 - pp : pp) * p.beats)); g.setColour (juce::Colours::white); g.fillRect (px, 18.0f, 1.5f, (float) getHeight() - 20); }
    }
    g.setColour (col::dim); g.setFont (l.body (12)); const int sec = (int) s.seconds(); g.drawText (juce::String (sec / 60) + ":" + juce::String (sec % 60).paddedLeft ('0', 2), getLocalBounds().reduced (6, 2), Justification::bottomRight);
}
void WaveView::mouseDown (const juce::MouseEvent& e)
{
    dragging = -1; if (! ed.song) return; float best = 20;
    for (int i = 0; i < kPads; ++i) { const float x = xOf (ed.song->an->timeOfBeat (ed.pads[(size_t) i].startBeat)), d = e.position.x - x; if (d > -6 && d < best) { best = d; dragging = i; } }
    if (dragging >= 0) { ed.proc.selected = dragging; grab = ed.song->an->beatOfTime (tOf (e.position.x)) - ed.pads[(size_t) dragging].startBeat; }
}
void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0 || ! ed.song) return; auto p = ed.proc.pads()[(size_t) dragging]; double b = ed.song->an->beatOfTime (tOf (e.position.x)) - grab; if (! e.mods.isShiftDown()) b = std::round (b);
    b = juce::jlimit (0.0, juce::jmax (0.0, (double) ed.song->an->beats.size() - 1 - p.beats), b); if (b != p.startBeat) { p.startBeat = b; ed.proc.setPad (dragging, p); }
}

// ---------------------------------------------------------------- pads, drawn as seven piano keys
PadView::PadView (CrateSevenEditor& e, int i) : ed (e), index (i), wav ("WAV", [&e, i] { return e.proc.exportPadWav (i); }, true), midi ("MIDI", [&e, i] { return e.proc.exportPadMidi (i); }, true)
{
    setTitle ("Pad " + juce::String (i + 1)); setTooltip ("Click to play. Right-click to edit.");
    wav.setTooltip ("Drag this chop onto an audio track, as you hear it. Click to save it to a folder."); midi.setTooltip ("Drag the notes found in this chop (bass, chords, drums) onto a MIDI track.");
    midi.emptyMessage = "No clear notes found in this chop."; for (auto* c : { &wav, &midi }) { c->say = [&e] (juce::String s) { e.toast (s); }; addAndMakeVisible (c); }
    for (auto* b : { &reroll, &more }) { b->setComponentID ("light"); b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    reroll.setTooltip ("Pick a different chop for this pad"); reroll.onClick = [this] { ed.proc.selected = index; ed.proc.newChop (index); }; more.setTooltip ("Length, pitch, level, reverse and stems for this pad"); more.onClick = [this] { menu(); };
}
void PadView::resized()
{
    auto r = getLocalBounds().reduced (7).withTrimmedBottom (2); auto a = r.removeFromBottom (26); wav.setBounds (a.removeFromLeft (a.getWidth() / 2 - 2)); midi.setBounds (a.withTrimmedLeft (4));
    r.removeFromBottom (4); auto b = r.removeFromBottom (22); reroll.setBounds (b.removeFromLeft (b.getWidth() / 2 - 2)); more.setBounds (b.withTrimmedLeft (4));
}
void PadView::refresh()
{
    const auto r = ed.proc.kitSnapshot()[(size_t) index]; if (r == shown) { repaint(); return; } shown = r; peaks.assign (56, 0.0f);
    if (r) for (size_t c = 0; c < peaks.size(); ++c) { const int a = (int) ((juce::int64) r->length * (int) c / (int) peaks.size()), b = (int) ((juce::int64) r->length * ((int) c + 1) / (int) peaks.size()); float m = 0; for (int i = a; i < b; i += 8) { float v = 0; for (int k = 0; k < (r->split ? kStems : 1); ++k) if (! r->split || ((ed.pads[(size_t) index].stemMask >> k) & 1)) v += r->stem[(size_t) k].getSample (0, i) + r->stem[(size_t) k].getSample (1, i); m = juce::jmax (m, std::abs (v) * 0.5f); } peaks[c] = m; }
    repaint();
}
void PadView::paint (juce::Graphics& g)
{
    auto& l = lookOf (*this); const auto& p = ed.pads[(size_t) index]; const float play = ed.proc.padPlay[(size_t) index]; const bool on = play >= 0 || down, sel = ed.proc.selected == index; const auto c = col::pad[index];
    auto r = getLocalBounds().toFloat().reduced (1.5f); juce::Path body; body.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 9, 9, false, false, true, true);
    g.setColour (on ? col::sleeve.interpolatedWith (c, 0.35f) : col::sleeve); g.fillPath (body); g.setColour (c); g.fillRect (r.removeFromTop (on ? 14.0f : 9.0f));
    if (sel) { g.setColour (c); g.strokePath (body, juce::PathStrokeType (3)); }
    auto top = r.reduced (9, 6); auto line = top.removeFromTop (28); g.setColour (col::ink); g.setFont (l.head (26)); g.drawText (juce::String (index + 1), line, Justification::centredLeft);
    g.setFont (l.strong (13)); g.drawText (padNotes[index], line, Justification::topRight); g.setColour (col::ink.withAlpha (0.65f)); g.setFont (l.body (11.5f)); g.drawText (juce::String ("key ") + juce::String::charToString (padKeys[index]), line, Justification::bottomRight);
    auto info = top.removeFromTop (18); g.setColour (col::ink.withAlpha (0.8f)); g.setFont (l.body (12.5f));
    juce::String t = lengthText (p.beats, ed.song ? ed.song->an->beatsPerBar : 4); if (p.kind == PadSpec::Break) t = "Break, " + t; if (p.kind == PadSpec::Wild) t = "Wild, " + t; g.drawFittedText (ed.song ? t : juce::String(), info.toNearestInt(), Justification::centredLeft, 1, 0.85f);
    auto tags = top.removeFromTop (16); juce::StringArray tg; if (p.reverse) tg.add ("reversed"); if (p.semis) tg.add ((p.semis > 0 ? "+" : "") + juce::String (p.semis) + " st"); if (p.stemMask != 15) { juce::StringArray sm; for (int k = 0; k < kStems; ++k) if ((p.stemMask >> k) & 1) sm.add (juce::String (stemName (k)).toLowerCase()); tg.add (sm.isEmpty() ? "no stems" : sm.joinIntoString ("+")); }
    g.setFont (l.body (11.5f)); if (ed.song) g.drawFittedText (tg.joinIntoString (", "), tags.toNearestInt(), Justification::centredLeft, 1, 0.75f);
    auto w = top.withTrimmedBottom (62); if (! ed.song || peaks.empty()) return; const float step = w.getWidth() / (float) peaks.size(), scale = juce::Decibels::decibelsToGain (p.gainDb);
    for (size_t i = 0; i < peaks.size(); ++i) { const float h = juce::jlimit (1.5f, w.getHeight(), peaks[i] * scale * w.getHeight()); g.setColour (play >= 0 && (float) i / (float) peaks.size() <= play ? c.darker (0.5f) : col::ink.withAlpha (0.75f)); g.fillRect (w.getX() + (float) i * step, w.getCentreY() - h * 0.5f, step * 0.62f, h); }
}
void PadView::mouseDown (const juce::MouseEvent& e) { if (e.mods.isPopupMenu()) { menu(); return; } down = true; ed.proc.auditionPad (index, true); ed.repaint(); }
void PadView::mouseUp (const juce::MouseEvent&) { if (down) { down = false; ed.proc.auditionPad (index, false); repaint(); } }
void PadView::menu()
{
    ed.proc.selected = index; auto p = ed.pads[(size_t) index]; juce::PopupMenu m, len, pit, lev, st; int id = 100; const int bar = ed.song ? ed.song->an->beatsPerBar : 4;
    for (double b : { 0.25, 0.5, 1.0, 2.0, bar * 1.0, bar * 2.0, bar * 4.0, bar * 8.0 }) len.addItem (id++, lengthText (b, bar), true, p.beats == b); for (int s = 12; s >= -12; --s) pit.addItem (200 + s, (s > 0 ? "+" : "") + juce::String (s), true, p.semis == s);
    for (int d = 6; d >= -24; d -= 3) lev.addItem (300 + d, (d > 0 ? "+" : "") + juce::String (d) + " dB", true, std::abs (p.gainDb - (float) d) < 0.1f); for (int k = 0; k < kStems; ++k) st.addItem (400 + k, stemName (k), true, (p.stemMask >> k) & 1);
    m.addSubMenu ("Length", len); m.addSubMenu ("Pitch (semitones)", pit); m.addSubMenu ("Level", lev); m.addSubMenu ("Stems in this pad", st); m.addItem (1, "Reverse", true, p.reverse); m.addSeparator(); m.addItem (2, "Start one beat earlier"); m.addItem (3, "Start one beat later");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (more), [this, bar, wp = juce::Component::SafePointer<PadView> (this)] (int r)
    {
        if (! wp || r == 0) return; auto q = ed.proc.pads()[(size_t) index]; const double ls[] { 0.25, 0.5, 1, 2, bar * 1.0, bar * 2.0, bar * 4.0, bar * 8.0 };
        if (r == 1) q.reverse = ! q.reverse; else if (r == 2) q.startBeat = juce::jmax (0.0, q.startBeat - 1); else if (r == 3) q.startBeat += 1; else if (r >= 100 && r < 108) q.beats = ls[r - 100]; else if (r >= 188 && r <= 212) q.semis = r - 200; else if (r >= 276 && r <= 306) q.gainDb = (float) (r - 300); else if (r >= 400) { q.stemMask ^= 1 << (r - 400); shown = nullptr; }
        ed.proc.setPad (index, q);
    });
}

// ---------------------------------------------------------------- sequencer
bool SeqView::hit (juce::Point<int> p, int& row, int& c) const { const int left = 64; row = p.y * kPads / juce::jmax (1, getHeight()); c = (p.x - left) * kSteps / juce::jmax (1, getWidth() - left); return p.x >= left && c >= 0 && c < kSteps && row >= 0 && row < kPads; }
void SeqView::paint (juce::Graphics& g)
{
    auto& l = lookOf (*this); const float left = 64, cw = ((float) getWidth() - left) / kSteps, rh = (float) getHeight() / kPads; const int now = ed.proc.seqStep;
    for (int r = 0; r < kPads; ++r)
    {
        juce::Rectangle<float> tag (0, (float) r * rh + 2, left - 8, rh - 4); g.setColour (col::pad[r]); g.fillRoundedRectangle (tag, 4); g.setColour (col::ink); g.setFont (l.strong (14)); g.drawText ("Pad " + juce::String (r + 1), tag, Justification::centred);
        for (int c = 0; c < kSteps; ++c) { const bool on = (ed.proc.seqRow[(size_t) r].load() >> c) & 1; juce::Rectangle<float> q (left + (float) c * cw + 2, (float) r * rh + 2, cw - 4, rh - 4); g.setColour (on ? col::pad[r] : (c / 4) % 2 ? col::panel : col::raised); g.fillRoundedRectangle (q, 4); if (c == now) { g.setColour (juce::Colours::white.withAlpha (on ? 0.45f : 0.16f)); g.fillRoundedRectangle (q, 4); } }
    }
}
void SeqView::mouseDown (const juce::MouseEvent& e) { int r, c; if (hit (e.getPosition(), r, c)) { setting = ! ((ed.proc.seqRow[(size_t) r].load() >> c) & 1); mouseDrag (e); } else if (e.x < 64) ed.proc.selected = juce::jlimit (0, kPads - 1, e.y * kPads / juce::jmax (1, getHeight())); }
void SeqView::mouseDrag (const juce::MouseEvent& e) { int r, c; if (hit (e.getPosition(), r, c)) { auto& v = ed.proc.seqRow[(size_t) r]; if (setting) v.fetch_or (1 << c); else v.fetch_and (~(1 << c)); repaint(); } }

// ---------------------------------------------------------------- stems
static juce::String sid (const char* a, int i) { return juce::String (a) + stemName (i); }
StemRow::StemRow (CrateSevenEditor& e, int i) : index (i), mute (e.proc.apvts, sid ("mute", i), "Mute", "Silence the " + juce::String (stemName (i)).toLowerCase() + " completely"), solo (e.proc.apvts, sid ("solo", i), "Solo", "Hear only the " + juce::String (stemName (i)).toLowerCase() + ". Solo more than one to hear them together."), level (e.proc.apvts, sid ("lvl", i), juce::String (stemName (i)) + " level. Double-click for 0 dB.")
{
    addAndMakeVisible (mute); addAndMakeVisible (solo); addAndMakeVisible (level);
    // Mute always wins, so pressing one of these releases the other and the result is what you'd expect.
    mute.onClick = [this] { if (mute.byUser && mute.getToggleState() && solo.getToggleState()) solo.setToggleState (false, juce::sendNotificationSync); };
    solo.onClick = [this] { if (solo.byUser && solo.getToggleState() && mute.getToggleState()) mute.setToggleState (false, juce::sendNotificationSync); };
    level.onValueChange = [this] { repaint(); };
}
void StemRow::refresh (float heard) { if (heard != shown) { shown = heard; level.setAlpha (heard > 0 ? 1.0f : 0.4f); repaint(); } }
void StemRow::paint (juce::Graphics& g)
{
    auto& l = lookOf (*this); g.setColour (col::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
    g.setColour (shown == 0.0f ? col::dim : col::text); g.setFont (l.strong (14)); g.drawText (stemName (index), 10, 5, 90, 22, Justification::centredLeft);
    const double v = level.getValue(), db = juce::Decibels::gainToDecibels (v); g.setColour (col::dim); g.setFont (l.body (12));
    g.drawText (shown == 0.0f ? juce::String ("Silent") : (db > 0.05 ? "+" : "") + juce::String (std::abs (db) < 0.05 ? 0.0 : db, 1) + " dB", getWidth() - 58, 29, 50, 22, Justification::centredRight);
}
void StemRow::resized() { auto r = getLocalBounds().reduced (8, 5); auto t = r.removeFromTop (22); solo.setBounds (t.removeFromRight (42)); t.removeFromRight (4); mute.setBounds (t.removeFromRight (42)); level.setBounds (r.withTrimmedTop (2).withTrimmedRight (52)); }

// ---------------------------------------------------------------- digging
static const char* styles[] { "Funk", "Soul", "Jazz", "Jazz-Funk", "Soul-Jazz", "Disco", "Boogie", "Rhythm & Blues", "Gospel", "Psychedelic Rock", "Prog Rock", "Folk", "Bossa Nova", "Samba", "MPB", "Latin Jazz", "Salsa", "Cumbia", "Afrobeat", "Highlife", "Reggae", "Dub", "Library Music", "Soundtrack", "Easy Listening", "Classical", "Ambient", "Krautrock", "Synth-pop", "Hip Hop", "Boom Bap", "House", "Techno", "Breakbeat", "Blues", "Country", "Experimental" };
static const char* countries[] { "US", "UK", "Brazil", "Japan", "France", "Italy", "Germany", "Spain", "Netherlands", "Sweden", "Poland", "Hungary", "Yugoslavia", "USSR", "Turkey", "Greece", "India", "Nigeria", "Ghana", "South Africa", "Ethiopia", "Jamaica", "Mexico", "Colombia", "Argentina", "Peru", "Cuba", "Canada", "Australia", "South Korea", "Philippines", "Indonesia", "Thailand", "Lebanon", "Iran", "Israel" };
DigPanel::DigPanel (CrateSevenEditor& e) : ed (e)
{
    for (int i = 0; i < 4; ++i) { src[i].onClick = [this, i] { updateSource (i); }; addAndMakeVisible (src[i]); }
    src[0].setTooltip ("Openly licensed recordings on the Internet Archive. They load straight onto the pads."); src[1].setTooltip ("Search the full Discogs catalogue, open a record, and load its songs from YouTube."); src[2].setTooltip ("Pull random songs from a folder on this computer."); src[3].setTooltip ("Grab the audio from a YouTube video, up to 15 minutes long, and chop it.");
    query.setFont (lookOf (ed).body (14)); query.setInputRestrictions (2000); query.setJustification (Justification::centredLeft); query.setSelectAllWhenFocused (true); query.onTextChange = [this] { typed[box()] = query.getText(); next.setButtonText (nextText()); }; query.onReturnKey = [this] { digNow(); }; query.onEscapeKey = [this] { ed.grabKeyboardFocus(); }; addChildComponent (query);
    site.setTooltip ("Opens discogs.com in your browser with this search filled in. Copy a search or record link there, then press Paste link."); site.onClick = [this] { discogsPage (filter()).launchInDefaultBrowser(); }; site.setWantsKeyboardFocus (false); addChildComponent (site);
    paste.onClick = [this] { query.setText (juce::SystemClipboard::getTextFromClipboard().trim().upToFirstOccurrenceOf ("\n", false, false), false); digNow(); }; paste.setWantsKeyboardFocus (false); addChildComponent (paste);
    style.addItem ("Any style", 1); for (int i = 0; i < (int) std::size (styles); ++i) style.addItem (styles[i], i + 2); country.addItem ("Anywhere", 1); for (int i = 0; i < (int) std::size (countries); ++i) country.addItem (countries[i], i + 2);
    from.addItem ("From any year", 1); to.addItem ("To any year", 1); for (int y = 1920; y <= juce::Time::getCurrentTime().getYear(); y += 10) { from.addItem ("From " + juce::String (y) + "s", y); to.addItem ("To " + juce::String (y) + "s", y + 9); } rarity.addItemList ({ "Hits and obscure", "Hits", "Obscure" }, 1);
    auto& p = *ed.proc.prefs; int k = 0; for (auto* c : { &style, &country, &from, &to, &rarity }) { const juce::String key ("filter" + juce::String (k++)); addAndMakeVisible (c); c->setSelectedId (juce::jmax (1, p.getIntValue (key, 1)), juce::dontSendNotification); if (c->getSelectedId() == 0) c->setSelectedId (1, juce::dontSendNotification); c->onChange = [this, c, key] { ed.proc.prefs->setValue (key, c->getSelectedId()); }; c->setWantsKeyboardFocus (false); }
    next.setComponentID ("primary"); next.setTooltip ("Find another record and chop it"); next.onClick = [this] { digNow(); }; addAndMakeVisible (next);
    back.onClick = [this] { ed.proc.closeSongs(); refresh(); }; back.setWantsKeyboardFocus (false); addChildComponent (back); tabFound.onClick = [this] { showKept = false; refresh(); }; tabKept.onClick = [this] { showKept = true; refresh(); }; addAndMakeVisible (tabFound); addAndMakeVisible (tabKept);
    choose.onClick = [this] { chooser = std::make_unique<juce::FileChooser> ("Choose a folder of music", juce::File (ed.proc.prefs->getValue ("folder", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getFullPathName()))); chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c) { if (c.getResult().isDirectory()) { ed.proc.prefs->setValue ("folder", c.getResult().getFullPathName()); digNow(); } }); }; addChildComponent (choose);
    match.setTooltip ("Find songs in your folder that mix with the one loaded: the same or a neighbouring key, and a close tempo"); match.onClick = [this] { if (! ed.song) { ed.toast ("Load a song first."); return; } query.setText (keyName (ed.song->an->keyIndex()) + " " + juce::String (juce::roundToInt (ed.song->an->bpm)) + " bpm", false); digNow(); }; match.setWantsKeyboardFocus (false); addChildComponent (match);
    list.setRowHeight (42); addAndMakeVisible (list); for (auto* b : { &src[0], &src[1], &src[2], &src[3], &next, &tabFound, &tabKept, &choose }) b->setWantsKeyboardFocus (false); updateSource (juce::jlimit (0, 3, p.getIntValue ("source", 0)));
}
DigFilter DigPanel::filter() const { DigFilter f; if (style.getSelectedId() > 1) f.style = style.getText(); if (country.getSelectedId() > 1) f.country = country.getText(); if (from.getSelectedId() > 1) f.yearFrom = from.getSelectedId(); if (to.getSelectedId() > 1) f.yearTo = to.getSelectedId(); f.rarity = rarity.getSelectedId() - 1; f.sampleSafe = ed.proc.prefs->getBoolValue ("sampleSafe", true); if (source == 1) f.text = typed[0].trim(); if (source == 2) readSearch (typed[2], f); return f; }
juce::String DigPanel::nextText() const { return source == 3 ? "Grab or search" : needsToken() ? "Add your Discogs token" : source == 1 && readDiscogsLink (typed[0]).isLink ? "Open Discogs link" : source == 1 && typed[0].trim().isNotEmpty() ? "Search Discogs" : source == 2 && typed[2].trim().isNotEmpty() ? "Search my folder" : "Next record"; }
bool DigPanel::needsToken() const { return source == 1 && ed.proc.prefs->getValue ("discogsToken").trim().isEmpty(); }
void DigPanel::digNow() { showKept = false; if (source > 0) typed[box()] = query.getText(); next.setButtonText (nextText()); if (needsToken()) { if (auto* m = findParentComponentOfClass<MainView>()) { m->settings.setVisible (true); m->settings.toFront (true); m->settings.token.grabKeyboardFocus(); } return; } if (source == 3) { ed.proc.grabYouTube (query.getText()); if (query.hasKeyboardFocus (true)) ed.grabKeyboardFocus(); refresh(); return; } ed.proc.dig ((DigSource) source, filter()); if (query.hasKeyboardFocus (true)) ed.grabKeyboardFocus(); }
void DigPanel::updateSource (int s) { source = s; ed.proc.prefs->setValue ("source", s); for (int i = 0; i < 4; ++i) src[i].setToggleState (i == s, juce::dontSendNotification); country.setVisible (s == 1); for (auto* c : { &style, &from, &to, &rarity }) c->setVisible (s < 2); choose.setVisible (s == 2); query.setVisible (s > 0); site.setVisible (s == 1); paste.setVisible (s == 1 || s == 3); paste.setButtonText (s == 1 ? "Paste link" : "Paste link and grab"); paste.setTooltip (s == 1 ? "Open the Discogs search or record link you just copied" : "Grab the YouTube link you just copied"); match.setVisible (s == 2);
    if (s > 0) { const juce::String hint (s == 1 ? "Artist, record, song or Discogs link" : s == 3 ? "YouTube link or search words" : "Tempo, key or words: 120 Am, 8A"); query.setTextToShowWhenEmpty (hint, col::dim); query.setTitle (hint); query.setText (typed[box()], false); }
    next.setButtonText (nextText());
    next.setTooltip (s == 3 ? "A link goes straight onto the pads. Search words fill the list below." : s == 2 ? "Search by tempo, key or name, or leave the box empty for a surprise. A key also finds the keys that mix with it." : s == 1 ? "Type something to search for it, or leave the box empty for a surprise." : "Find another record and chop it"); refresh(); resized(); repaint(); }
void DigPanel::resized()
{
    auto r = getLocalBounds().reduced (12); auto t = r.removeFromTop (28); const int w = t.getWidth() / 4; for (int i = 0; i < 4; ++i) src[i].setBounds (i < 3 ? t.removeFromLeft (w).withTrimmedRight (3) : t); r.removeFromTop (8);
    auto f = r.removeFromTop (source == 1 ? 166 : 98); if (source == 1) { query.setBounds (f.removeFromTop (28)); f.removeFromTop (6); auto a = f.removeFromTop (28); site.setBounds (a.removeFromLeft (a.getWidth() * 3 / 5)); paste.setBounds (a.withTrimmedLeft (6)); f.removeFromTop (6); } if (source == 2) { query.setBounds (f.removeFromTop (28)); f.removeFromTop (6); match.setBounds (f.removeFromTop (28)); f.removeFromTop (6); choose.setBounds (f.removeFromTop (28)); } else if (source == 3) { query.setBounds (f.removeFromTop (28)); f.removeFromTop (6); paste.setBounds (f.removeFromTop (28)); } else { auto a = f.removeFromTop (28); if (source == 1) { style.setBounds (a.removeFromLeft (a.getWidth() / 2 - 3)); country.setBounds (a.withTrimmedLeft (6)); } else style.setBounds (a); f.removeFromTop (6); a = f.removeFromTop (28); from.setBounds (a.removeFromLeft (a.getWidth() / 2 - 3)); to.setBounds (a.withTrimmedLeft (6)); f.removeFromTop (6); rarity.setBounds (f.removeFromTop (28)); }
    r.removeFromTop (8); next.setBounds (r.removeFromTop (46)); r.removeFromTop (12); auto b = r.removeFromTop (26); tabFound.setBounds (b.removeFromLeft (58)); b.removeFromLeft (4); tabKept.setBounds (b.removeFromLeft (52)); b.removeFromLeft (4); back.setBounds (b); r.removeFromTop (6); list.setBounds (r);
}
void DigPanel::refresh() { const auto songs = source == 1 && ! showKept ? ed.proc.songs() : juce::Array<RecordInfo>(); if (source == 2) { const auto f = ed.proc.prefs->getValue ("folder"); choose.setButtonText (juce::File::isAbsolutePath (f) ? "Folder: " + juce::File (f).getFileName() : juce::String ("Choose folder")); } back.setVisible (! songs.isEmpty()); rows = showKept ? ed.proc.keptRecords() : songs.isEmpty() ? ed.proc.results() : songs; tabFound.setToggleState (! showKept, juce::dontSendNotification); tabKept.setToggleState (showKept, juce::dontSendNotification); list.updateContent(); list.repaint(); repaint(); }
void DigPanel::paint (juce::Graphics& g)
{
    g.setColour (col::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8); auto& l = lookOf (*this); g.setColour (col::dim); g.setFont (l.body (13));
    if (source == 3) { g.setFont (l.body (12)); g.drawFittedText ("Clear the rights before you release a sample.", 14, 118, getWidth() - 28, 20, Justification::centredLeft, 1); g.setFont (l.body (13)); }
    if (rows.isEmpty()) g.drawFittedText (showKept ? "Records you keep show up here." : source == 3 ? "Copy a YouTube link and press Paste link and grab, or search and pick a result." : needsToken() ? "Discogs needs a free token before it can be searched. Settings has the link to get one." : source == 1 ? "Search for a record, or leave the box empty and press Next record for a surprise." : source == 2 ? "Type a tempo and key, like 120 Am or 8A, to find songs that mix together." : "Pick a style and years, then press Next record.", list.getBounds().withHeight (60), Justification::topLeft, 3);
}
void DigPanel::paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool)
{
    if (i >= rows.size()) return; const auto& r = rows.getReference (i); auto& l = lookOf (*this); const bool isSong = r.source == "Discogs song", cur = ed.song && (isSong ? ed.song->info.release == r.release && ed.song->info.title == r.title : ed.song->info.id == r.id); if (cur) { g.setColour (col::raised); g.fillRoundedRectangle (0, 1, (float) w, (float) h - 2, 5); }
    g.setColour (col::text); g.setFont (l.strong (13)); g.drawText (r.title, 8, 4, w - 16, 17, Justification::centredLeft); juce::StringArray s;
    if (isSong)
    {
        bool linked = false; for (auto& v : r.videos) linked = linked || yt::matchScore (v, r) >= 4;
        if (r.seconds > 0) s.add (juce::String (r.seconds / 60) + ":" + juce::String (r.seconds % 60).paddedLeft ('0', 2)); s.add (cur ? "Loaded" : r.missing ? "Not found on YouTube" : linked ? "On YouTube, click to load" : "Click to find on YouTube");
    }
    else for (auto& x : { r.artist, r.year, r.country, r.licence }) if (x.isNotEmpty()) s.add (x); if (r.bpm > 0) s.insert (0, juce::String (juce::roundToInt (r.bpm)) + " BPM"); if (r.key >= 0) s.insert (0, keyName (r.key) + " " + wheelName (r.key)); if (s.isEmpty() || (r.source == "YouTube" && r.release.isEmpty() && r.style.isNotEmpty())) s.add (r.style); g.setColour (col::dim); g.setFont (l.body (12)); g.drawText (s.joinIntoString (", "), 8, 21, w - 16, 16, Justification::centredLeft);
}
void DigPanel::listBoxItemClicked (int i, const juce::MouseEvent&) { if (i < rows.size()) ed.proc.openResult (rows[i]); }

// ---------------------------------------------------------------- settings
SettingsPanel::SettingsPanel (CrateSevenEditor& e) : ed (e)
{
    auto& p = *ed.proc.prefs; token.setPasswordCharacter ((juce::juce_wchar) 0x2022); token.setText (p.getValue ("discogsToken"), false); token.setTextToShowWhenEmpty ("Paste your Discogs token", col::dim); token.setFont (ed.look.body (15)); token.setTitle ("Discogs token"); token.setIndents (8, 6); tokenLink.setFont (ed.look.strong (14), false, Justification::centredLeft);
    safe.setToggleState (p.getBoolValue ("sampleSafe", true), juce::dontSendNotification); neural.setToggleState (p.getBoolValue ("neural", true), juce::dontSendNotification); best.setToggleState (p.getBoolValue ("stemsBest", false), juce::dontSendNotification); tidy.setToggleState (p.getBoolValue ("tidyTake", true), juce::dontSendNotification);
    close.onClick = [this] { save(); setVisible (false); if (auto* m = findParentComponentOfClass<MainView>()) m->dig.updateSource (m->dig.source); }; folder.onClick = [] { exporter::folder().createDirectory(); exporter::folder().revealToUser(); }; for (auto* c : std::initializer_list<juce::Component*> { &token, &tokenLink, &safe, &neural, &best, &tidy, &close, &folder }) addAndMakeVisible (c);
}
void SettingsPanel::save() { auto& p = *ed.proc.prefs; p.setValue ("discogsToken", token.getText().trim()); p.setValue ("sampleSafe", safe.getToggleState()); const bool changed = p.getBoolValue ("neural", true) != neural.getToggleState() || p.getBoolValue ("stemsBest", false) != best.getToggleState(); p.setValue ("neural", neural.getToggleState()); p.setValue ("stemsBest", best.getToggleState()); p.setValue ("tidyTake", tidy.getToggleState()); p.saveIfNeeded(); if (changed) ed.proc.remakeStems(); }
void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (col::bg.withAlpha (0.82f)); auto b = getLocalBounds().withSizeKeepingCentre (560, 420); g.setColour (col::panel); g.fillRoundedRectangle (b.toFloat(), 10); auto& l = lookOf (*this); g.setColour (col::text); g.setFont (l.head (22)); g.drawText ("Settings", b.reduced (28, 22).removeFromTop (28), Justification::centredLeft);
    g.setFont (l.strong (14)); g.drawText ("Discogs access token", b.getX() + 28, b.getY() + 66, 300, 20, Justification::centredLeft); g.setColour (col::dim); g.setFont (l.body (13)); const bool have = hq::findDemucs() != juce::File();
    g.drawFittedText (have ? "Demucs is installed. Studio stems replace the quick ones a few minutes after a record loads, and are kept for next time." : "Demucs isn't installed, so the quick built-in splitter is used. Run the setup script that came with the plugin to add it.", b.getX() + 60, b.getY() + 226, 470, 38, Justification::topLeft, 2);
}
void SettingsPanel::resized() { auto b = getLocalBounds().withSizeKeepingCentre (560, 420); const int x = b.getX() + 28, w = 504; token.setBounds (x, b.getY() + 90, w, 32); tokenLink.setBounds (x, b.getY() + 126, 240, 24); safe.setBounds (x, b.getY() + 160, w, 28); neural.setBounds (x, b.getY() + 196, w, 28); best.setBounds (x, b.getY() + 268, w, 28); tidy.setBounds (x, b.getY() + 304, w, 28); close.setBounds (b.getRight() - 128, b.getBottom() - 60, 100, 32); folder.setBounds (x, b.getBottom() - 60, 170, 32); }

// ---------------------------------------------------------------- main view
MainView::MainView (CrateSevenEditor& e) : ed (e), p (e.proc), s (e.proc.apvts), dig (e), wave (e), seq (e), settings (e),
    sync (s, "sync", "Lock to project", "On: chops follow your project's tempo. Off: they play at the record's own tempo."), tape (s, "tape", "Tape", "Pitch and speed move together, like a turntable"), loop (s, "loop", "Loop", "On: pads repeat. Off: pads play once."), gate (s, "gate", "Gate", "On: pads stop when you let go. Off: they keep going."), choke (s, "choke", "Choke", "Each pad cuts off the one before it"),
    keysMode (s, "keys", "Keys mode", "Play the selected pad up and down the whole keyboard. Middle C is its own pitch."), lockStems (s, "lockStems", "Keep mix", "Keep these mutes and solos when the next record loads"), seqOn (s, "seqOn", "On", "Run the sequencer with your project"), bpm (s, "bpm", "Tempo when your DAW doesn't send one"), pitch (s, "pitch", "Pitch, in semitones"), tilt (s, "tilt", "Tilt: darker to the left, brighter to the right"), gain (s, "gain", "Output level"), keylock (s, "keylock", "Shift every record to this key"), launch (s, "launch", "Wait for the next grid line before a pad starts"), seqRate (s, "seqRate", "Length of one step"),
    take ("My performance", [this] { return p.exportTake(); }), sequence ("Sequence MIDI", [this] { return p.exportSequence(); }), allPads ("All 7 pads", [this] { return p.exportAllPads(); }), padStems ("Pad stems", [this] { return p.exportPadStems (p.selected); }), songStems ("Song stems", [this] { return p.exportSongStems(); })
{
    for (int i = 0; i < kPads; ++i) addAndMakeVisible (pads.add (new PadView (e, i))); for (int i = 0; i < kStems; ++i) addAndMakeVisible (stems.add (new StemRow (e, i)));
    for (auto* c : std::initializer_list<juce::Component*> { &dig, &wave, &prev, &fwd, &keep, &half, &twice, &shorter, &longer, &fresh, &pagePads, &pageSeq, &gear, &sync, &tape, &loop, &gate, &choke, &keysMode, &lockStems, &bpm, &pitch, &tilt, &gain, &keylock, &launch, &take, &allPads, &padStems, &songStems, &saveAll }) addAndMakeVisible (c);
    for (auto* c : std::initializer_list<juce::Component*> { &seq, &seqOn, &seqRate, &play, &clear, &sequence, &link, &video, &findFree, &official, &settings }) addChildComponent (c);
    for (auto* b : { &prev, &fwd, &keep, &link, &video, &findFree, &official, &half, &twice, &shorter, &longer, &fresh, &pagePads, &pageSeq, &gear, &play, &clear, &saveAll }) b->setWantsKeyboardFocus (false);
    prev.onClick = [this] { p.previousRecord(); }; fwd.onClick = [this] { p.nextInHistory(); }; keep.onClick = [this] { p.toggleKeep(); }; half.onClick = [this] { p.rescaleTempo (0.5); }; twice.onClick = [this] { p.rescaleTempo (2); }; shorter.onClick = [this] { p.scaleLengths (0.5); }; longer.onClick = [this] { p.scaleLengths (2); }; fresh.onClick = [this] { p.newChops(); };
    half.setTooltip ("The detected tempo is twice too fast"); twice.setTooltip ("The detected tempo is half too slow"); shorter.setTooltip ("Halve every pad's length"); longer.setTooltip ("Double every pad's length"); keep.setTooltip ("Save this record to your Kept list");
    link.onClick = [this] { const auto l = p.lead(); const auto u = l.title.isNotEmpty() ? l.pageUrl : ed.song ? ed.song->info.pageUrl : juce::String(); if (u.startsWith ("https://")) juce::URL (u).launchInDefaultBrowser(); }; video.onClick = [this] { const auto u = p.lead().videoUrl; if (u.startsWith ("https://")) juce::URL (u).launchInDefaultBrowser(); }; findFree.onClick = [this] { p.findFreeAudio (p.lead()); }; official.onClick = [this] { p.findOfficial(); }; official.setTooltip ("Look for the record label's own upload of this recording. It is usually cleaner than a copy somebody else uploaded."); findFree.setTooltip ("Look for this record among free recordings on the Internet Archive");
    pagePads.onClick = [this] { setPage (false); }; pageSeq.onClick = [this] { setPage (true); }; gear.onClick = [this] { settings.setVisible (true); settings.toFront (true); }; play.onClick = [this] { p.seqPlay = ! p.seqPlay; }; clear.onClick = [this] { for (auto& r : p.seqRow) r = 0; seq.repaint(); }; saveAll.onClick = [this] { p.exportEverything(); }; saveAll.setTooltip ("Save every pad, stem and MIDI file to Documents / Crate Seven");
    take.setTooltip ("Drag the pads you just played as a MIDI clip. Put it on this plugin's track to edit and rearrange it."); take.emptyMessage = "Play some pads first, then drag this."; sequence.setTooltip ("Drag the sequencer pattern as a MIDI clip"); sequence.emptyMessage = "The sequencer is empty."; allPads.setTooltip ("Drag all seven chops as WAV files"); padStems.setTooltip ("Drag the selected pad as four separate stems"); songStems.setTooltip ("Drag the whole record as four stems, at its own tempo"); for (auto* c : { &padStems, &songStems }) c->emptyMessage = "Stems aren't ready yet.";
    for (auto* c : { &take, &sequence, &allPads, &padStems, &songStems }) c->say = [this] (juce::String m) { ed.toast (m); }; setPage (false);
}
void MainView::setPage (bool sq) { seqPage = sq; for (auto* v : pads) v->setVisible (! sq); for (auto* c : std::initializer_list<juce::Component*> { &seq, &seqOn, &seqRate, &play, &clear, &sequence }) c->setVisible (sq); for (auto* c : std::initializer_list<juce::Component*> { &shorter, &longer, &fresh, &allPads }) c->setVisible (! sq); pagePads.setToggleState (! sq, juce::dontSendNotification); pageSeq.setToggleState (sq, juce::dontSendNotification); }
void MainView::resized()
{
    settings.setBounds (getLocalBounds()); auto r = getLocalBounds().reduced (14); auto top = r.removeFromTop (34); gear.setBounds (top.removeFromRight (84)); r.removeFromTop (10); dig.setBounds (r.removeFromLeft (276)); r.removeFromLeft (12);
    auto info = r.removeFromTop (104); tempoBox = info.removeFromRight (410); info.removeFromRight (10); card = info; auto cb = card.reduced (12, 10).removeFromBottom (26); prev.setBounds (cb.removeFromLeft (52)); cb.removeFromLeft (4); fwd.setBounds (cb.removeFromLeft (64)); cb.removeFromLeft (4); keep.setBounds (cb.removeFromLeft (52)); cb.removeFromLeft (4); link.setBounds (cb.removeFromLeft (88)); cb.removeFromLeft (4); video.setBounds (cb.removeFromLeft (56)); 
    auto t = tempoBox.reduced (12, 10); auto a = t.removeFromTop (40); sync.setBounds (a.removeFromRight (112).withSizeKeepingCentre (112, 28)); a.removeFromRight (6); twice.setBounds (a.removeFromRight (34).withSizeKeepingCentre (34, 28)); a.removeFromRight (4); half.setBounds (a.removeFromRight (34).withSizeKeepingCentre (34, 28)); a.removeFromRight (6); bpm.setBounds (a.removeFromRight (60)); t.removeFromTop (12); tape.setBounds (t.removeFromRight (54).withHeight (28)); t.removeFromRight (8); pitchBox = t.removeFromRight (156).withHeight (28); pitch.setBounds (pitchBox.withTrimmedLeft (62)); t.removeFromRight (8); keyBox = t.withHeight (28); keylock.setBounds (keyBox.withTrimmedLeft (66));
    r.removeFromTop (10); wave.setBounds (r.removeFromTop (92)); r.removeFromTop (10); auto st = r.removeFromTop (56); auto side = st.removeFromRight (78); lockStems.setBounds (side.removeFromTop (32)); stemBadge = side.withTrimmedTop (4); st.removeFromRight (8); const int sw = st.getWidth() / 4; for (int i = 0; i < 4; ++i) stems[i]->setBounds (st.removeFromLeft (sw).withTrimmedRight (i < 3 ? 8 : 0));
    r.removeFromTop (10); auto bar = r.removeFromTop (30); pagePads.setBounds (bar.removeFromLeft (62)); bar.removeFromLeft (4); pageSeq.setBounds (bar.removeFromLeft (92)); bar.removeFromLeft (16); auto b2 = bar;
    fresh.setBounds (bar.removeFromLeft (92)); bar.removeFromLeft (4); shorter.setBounds (bar.removeFromLeft (70)); bar.removeFromLeft (4); longer.setBounds (bar.removeFromLeft (70)); seqOn.setBounds (b2.removeFromLeft (44)); b2.removeFromLeft (4); play.setBounds (b2.removeFromLeft (56)); b2.removeFromLeft (4); seqRate.setBounds (b2.removeFromLeft (76)); b2.removeFromLeft (4); clear.setBounds (b2.removeFromLeft (56));
    launch.setBounds (bar.removeFromRight (76)); bar.removeFromRight (62); keysMode.setBounds (bar.removeFromRight (90)); bar.removeFromRight (4); choke.setBounds (bar.removeFromRight (58)); bar.removeFromRight (4); gate.setBounds (bar.removeFromRight (50)); bar.removeFromRight (4); loop.setBounds (bar.removeFromRight (50));
    auto foot = r.removeFromBottom (34); r.removeFromBottom (10); foot.removeFromLeft (62); take.setBounds (foot.removeFromLeft (140)); foot.removeFromLeft (6); auto f2 = foot.removeFromLeft (124); allPads.setBounds (f2); sequence.setBounds (f2); foot.removeFromLeft (6); padStems.setBounds (foot.removeFromLeft (100)); foot.removeFromLeft (6); songStems.setBounds (foot.removeFromLeft (108)); foot.removeFromLeft (6); saveAll.setBounds (foot.removeFromLeft (76)); foot.removeFromLeft (44); tilt.setBounds (foot.removeFromLeft (foot.getWidth() / 2 - 18)); foot.removeFromLeft (36); gain.setBounds (foot);
    r.removeFromTop (8); seq.setBounds (r); const int pw = r.getWidth() / kPads; for (int i = 0; i < kPads; ++i) pads[i]->setBounds (r.getX() + i * pw, r.getY(), i == kPads - 1 ? r.getRight() - r.getX() - i * pw : pw, r.getHeight());
    findFree.setBounds (card.reduced (12, 10).removeFromBottom (26).removeFromRight (0)); updateExtras();
}
void MainView::updateExtras()
{
    const auto l = p.lead(); const bool leading = l.title.isNotEmpty(); link.setVisible (leading ? l.pageUrl.isNotEmpty() : ed.song && ed.song->info.pageUrl.isNotEmpty()); video.setVisible (leading && l.videoUrl.isNotEmpty()); findFree.setVisible (leading); official.setVisible (! leading && ed.song && ed.song->info.source == "YouTube" && ed.song->info.release.isEmpty()); keep.setVisible (! leading); auto b = card.reduced (12, 10).removeFromBottom (26); b.removeFromLeft (124);
    for (auto* c : { &keep, &link, &video, &findFree, &official }) if (c->isVisible()) { c->setBounds (b.removeFromLeft (c == &keep ? 52 : c == &link ? 90 : c == &video ? 56 : c == &official ? 124 : 104)); b.removeFromLeft (4); }
}
void MainView::refresh() { prev.setEnabled (p.canGoBack()); fwd.setEnabled (p.canGoForward()); keep.setEnabled (ed.song != nullptr); kept = p.isKept(); keep.setToggleState (kept, juce::dontSendNotification); keep.setButtonText (kept ? "Kept" : "Keep"); for (auto* v : pads) v->refresh(); dig.refresh(); updateExtras(); repaint(); }
void MainView::paint (juce::Graphics& g)
{
    auto& l = ed.look; g.setColour (col::text); g.setFont (l.head (25)); g.drawText ("Crate Seven", 16, 14, 200, 34, Justification::centredLeft);
    const bool toast = juce::Time::getMillisecondCounter() < ed.messageUntil; g.setFont (l.body (14)); g.setColour (! toast && p.statusIsError() ? col::bad : col::dim); g.drawFittedText (toast ? ed.message : p.status(), 304, 14, getWidth() - 420 - (ed.song ? readout : 0), 34, Justification::centredLeft, 1, 0.8f);
    if (ed.song)                                                                                 // time, tempo and key of the song, at the top right
    {
        const auto& an = *ed.song->an; const int secs = juce::roundToInt (juce::jmax (ed.song->seconds(), ed.song->full->fileSeconds)); auto r = juce::Rectangle<int> (getWidth() - 110 - readout, 9, readout, 36);
        const std::pair<const char*, juce::String> items[] { { "Time", juce::String (secs / 60) + ":" + juce::String (secs % 60).paddedLeft ('0', 2) }, { "Beats", juce::String (an.beatsPerBar) + "/4" }, { "Tempo", juce::String (an.bpm, 1) }, { "Key", keyName (an.keyIndex()) + "  " + wheelName (an.keyIndex()) } }; const int wide[] { 58, 48, 66, 98 };
        for (int i = 0; i < 4; ++i) { auto b = r.removeFromLeft (wide[i]); g.setColour (col::dim); g.setFont (l.body (11)); g.drawText (items[i].first, b.removeFromTop (13), Justification::centredLeft); g.setColour (i == 3 ? col::accent : col::text); g.setFont (l.strong (17)); g.drawText (items[i].second, b, Justification::centredLeft); }
    }
    const float pr = p.busy ? p.progress.load() : p.neuralProgress.load(); if (p.busy || p.neuralBusy) { juce::Rectangle<float> b (304, 46, (float) getWidth() - 318, 3); g.setColour (col::raised); g.fillRect (b); g.setColour (col::accent); if (pr > 0) g.fillRect (b.withWidth (b.getWidth() * juce::jlimit (0.0f, 1.0f, pr))); else { const float x = (float) (juce::Time::getMillisecondCounter() % 1600) / 1600.0f; g.fillRect (b.getX() + x * (b.getWidth() - 120), b.getY(), 120.0f, 3.0f); } }
    g.setColour (col::panel); g.fillRoundedRectangle (card.toFloat(), 8); g.fillRoundedRectangle (tempoBox.toFloat(), 8);
    const auto lead = p.lead(); const RecordInfo* r = lead.title.isNotEmpty() ? &lead : ed.song ? &ed.song->info : nullptr; auto c = card.reduced (14, 9);
    if (r)
    {
        g.setColour (col::text); g.setFont (l.strong (18)); g.drawFittedText (r->title, c.removeFromTop (24), Justification::centredLeft, 1, 0.8f); juce::StringArray m; for (auto& x : { r->artist, r->year, r->country, r->licence }) if (x.isNotEmpty()) m.add (x); m.add (r->source == "YouTube" && r->release.isNotEmpty() ? "Discogs and YouTube" : r->source); if (r == &lead && r->have + r->want > 0) m.add (juce::String (r->have) + " own it"); g.setColour (col::dim); g.setFont (l.body (13)); g.drawFittedText (m.joinIntoString (", "), c.removeFromTop (20), Justification::centredLeft, 1, 0.8f);
    }
    else { g.setColour (col::dim); g.setFont (l.body (14)); g.drawText ("No record loaded", c.removeFromTop (24), Justification::centredLeft); }
    if (ed.song && ed.song->hasStems)
    {
        const bool studio = ed.song->neuralStems; g.setFont (l.strong (12)); g.setColour (studio ? col::pad[3] : col::dim);
        g.drawFittedText (p.neuralBusy ? "Studio " + juce::String (juce::roundToInt (p.neuralProgress * 100)) + "%" : juce::String (ed.song->bestStems ? "Studio +" : studio ? "Studio stems" : "Quick stems"), stemBadge, Justification::centred, 1, 0.8f);
    }
    auto t = tempoBox.reduced (12, 10).removeFromTop (40); g.setColour (col::text); g.setFont (l.head (24)); g.drawText (juce::String (p.targetBpm(), 1), t.removeFromLeft (76), Justification::centredLeft); g.setColour (col::dim); g.setFont (l.body (12)); g.drawFittedText (ed.song ? "BPM\nrecord " + juce::String (ed.song->an->bpm, 1) : juce::String ("BPM"), t.removeFromLeft (70), Justification::centredLeft, 2);
    g.setColour (col::text); g.setFont (l.strong (13)); g.drawFittedText (ed.song ? "Key " + keyName (ed.song->an->keyIndex()) + " to" : "Key lock", keyBox.withWidth (62), Justification::centredLeft, 1, 0.8f); const int pv = juce::roundToInt (pitch.getValue()); g.drawText ("Pitch " + juce::String (pv > 0 ? "+" : "") + juce::String (pv), pitchBox.withWidth (62), Justification::centredLeft);
    g.setColour (col::dim); g.setFont (l.body (13)); g.drawText ("Launch", launch.getX() - 52, launch.getY(), 48, launch.getHeight(), Justification::centredLeft); g.drawText ("Drag out", take.getX() - 62, take.getY(), 60, take.getHeight(), Justification::centredLeft); g.drawText ("Tilt", tilt.getX() - 28, tilt.getY(), 28, tilt.getHeight(), Justification::centredLeft); g.drawText ("Out", gain.getX() - 28, gain.getY(), 28, gain.getHeight(), Justification::centredLeft);
}

// ---------------------------------------------------------------- editor shell
CrateSevenEditor::CrateSevenEditor (CrateSevenProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&look); juce::LookAndFeel::setDefaultLookAndFeel (nullptr); tips.setLookAndFeel (&look); song = p.song(); pads = p.pads(); view = std::make_unique<MainView> (*this); addAndMakeVisible (content); content.addAndMakeVisible (*view); setWantsKeyboardFocus (true);
    setResizable (true, true); getConstrainer()->setFixedAspectRatio ((double) W / H); setResizeLimits (W * 7 / 10, H * 7 / 10, W * 2, H * 2); const double z = juce::jlimit (0.7, 2.0, proc.prefs->getDoubleValue ("zoom", 1.0)); setSize ((int) (W * z), (int) (H * z)); startTimerHz (30);
    proc.keepStemsReady();
}
CrateSevenEditor::~CrateSevenEditor() { stopTimer(); proc.prefs->setValue ("zoom", getWidth() / (double) W); proc.prefs->saveIfNeeded(); for (int i = 0; i < kPads; ++i) if (keyDown[(size_t) i]) proc.auditionPad (i, false); tips.setLookAndFeel (nullptr); view.reset(); setLookAndFeel (nullptr); }
void CrateSevenEditor::resized() { const float z = (float) getWidth() / W; content.setBounds (0, 0, W, H); view->setBounds (0, 0, W, H); content.setTransform (juce::AffineTransform::scale (z)); }
void CrateSevenEditor::toast (const juce::String& s) { message = s; messageUntil = juce::Time::getMillisecondCounter() + 4000; view->repaint(); }
void CrateSevenEditor::timerCallback()
{
    const int v = proc.version; if (v != seen) { seen = v; song = proc.song(); pads = proc.pads(); view->refresh(); }
    view->play.setButtonText (proc.seqPlay ? "Stop" : "Play"); view->play.setEnabled (! proc.hostPlaying); view->bpm.setVisible (proc.hostBpm.load() <= 0);
    view->wave.repaint(); if (view->seqPage) view->seq.repaint(); else for (auto* p : view->pads) p->repaint(); view->repaint (300, 0, W, 170); view->repaint (view->stemBadge); { const auto g = proc.stemGains(); for (int i = 0; i < kStems; ++i) view->stems[i]->refresh (g[(size_t) i]); }
}
bool CrateSevenEditor::isInterestedInFileDrag (const juce::StringArray& f) { return f.size() > 0 && juce::File (f[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;m4a") && ! f[0].contains (juce::File::getSeparatorString() + "Exports" + juce::File::getSeparatorString()); }
void CrateSevenEditor::filesDropped (const juce::StringArray& f, int, int) { dropping = false; repaint(); proc.loadFile (juce::File (f[0])); }
void CrateSevenEditor::paintOverChildren (juce::Graphics& g) { if (! dropping) return; g.fillAll (col::bg.withAlpha (0.75f)); g.setColour (col::accent); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (10), 12, 3); g.setFont (look.head (30)); g.drawText ("Drop it to chop it", getLocalBounds(), Justification::centred); }
bool CrateSevenEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::spaceKey) { proc.stopAll(); if (*proc.apvts.getRawParameterValue ("seqOn") > 0.5f) proc.seqPlay = ! proc.seqPlay; return true; }
    return k.getModifiers().isAnyModifierKeyDown() ? false : juce::String (padKeys).containsIgnoreCase (juce::String::charToString (k.getTextCharacter()));
}
bool CrateSevenEditor::keyStateChanged (bool)
{
    if (dynamic_cast<juce::TextEditor*> (getCurrentlyFocusedComponent()) || juce::ModifierKeys::currentModifiers.isCommandDown()) return false;
    bool used = false; for (int i = 0; i < kPads; ++i) { const bool d = juce::KeyPress::isKeyCurrentlyDown (padKeys[i]); if (d != keyDown[(size_t) i]) { keyDown[(size_t) i] = d; proc.auditionPad (i, d); used = true; } } return used;
}
