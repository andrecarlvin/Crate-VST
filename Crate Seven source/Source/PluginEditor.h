#pragma once
#include "PluginProcessor.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace col
{
const juce::Colour bg { 0xff211a26 }, panel { 0xff2d2434 }, raised { 0xff3b3044 }, line { 0xff4c3e57 }, text { 0xfff5ede4 }, dim { 0xffb3a4b8 }, accent { 0xffff8a3c }, sleeve { 0xfff2e8d9 }, ink { 0xff2a1f30 }, bad { 0xffff9d91 };
const juce::Colour pad[kPads] { juce::Colour (0xffff8a3c), juce::Colour (0xfff2c14e), juce::Colour (0xff97c05c), juce::Colour (0xff46b5a2), juce::Colour (0xff5fb0ec), juce::Colour (0xffa890f0), juce::Colour (0xffee7b95) };
}

struct CrateLook : juce::LookAndFeel_V4
{
    CrateLook();
    juce::Typeface::Ptr regular, bold, display;
    juce::Font body (float h) const { return juce::Font (juce::FontOptions (regular).withHeight (h)); }
    juce::Font strong (float h) const { return juce::Font (juce::FontOptions (bold).withHeight (h)); }
    juce::Font head (float h) const { return juce::Font (juce::FontOptions (display).withHeight (h)); }
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override { return f.isBold() ? bold : regular; }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return strong (13.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return body (13.5f); }
    juce::Font getPopupMenuFont() override { return body (15.0f); }
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 7; }
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
};

// Drag it onto a track, or click it to save the file and show it in its folder.
struct DragChip : juce::Component, juce::SettableTooltipClient
{
    DragChip (juce::String n, std::function<juce::StringArray()> f, bool onLight = false) : make (std::move (f)), light (onLight) { setName (n); setTitle (n); setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override { started = false; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    std::function<juce::StringArray()> make; std::function<void (juce::String)> say; juce::String emptyMessage { "Nothing to drag yet. Load a record first." };
    bool light, started = false;
};

struct Switch : juce::TextButton
{
    Switch (juce::AudioProcessorValueTreeState& s, const juce::String& id, const juce::String& n, const juce::String& tip) : juce::TextButton (n), value (*s.getParameter (id)) { setClickingTogglesState (true); setTooltip (tip); att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (s, id, *this); setWantsKeyboardFocus (false); }
    // Automation changes the value before the button; a real click changes the button first.
    void clicked() override { byUser = (value.getValue() > 0.5f) != getToggleState(); }
    juce::RangedAudioParameter& value; bool byUser = false;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};
struct Knob : juce::Slider
{
    Knob (juce::AudioProcessorValueTreeState& s, const juce::String& id, const juce::String& tip) : juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox) { setTooltip (tip); att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, id, *this); setWantsKeyboardFocus (false); }
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};
struct Picker : juce::ComboBox
{
    Picker (juce::AudioProcessorValueTreeState& s, const juce::String& id, const juce::String& tip) { addItemList (s.getParameter (id)->getAllValueStrings(), 1); setTooltip (tip); att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, id, *this); setWantsKeyboardFocus (false); }
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

class CrateSevenEditor;

struct WaveView : juce::Component, juce::SettableTooltipClient
{
    explicit WaveView (CrateSevenEditor& e) : ed (e) { setTooltip ("Drag a marker to move a chop. Hold Shift to place it off the beat."); }
    void paint (juce::Graphics&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override;
    CrateSevenEditor& ed; int dragging = -1; double grab = 0;
    float xOf (double t) const; double tOf (float x) const;
};

struct PadView : juce::Component, juce::SettableTooltipClient
{
    PadView (CrateSevenEditor&, int);
    void paint (juce::Graphics&) override; void resized() override;
    void mouseDown (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    void menu(); void refresh();
    CrateSevenEditor& ed; int index; bool down = false; std::vector<float> peaks; RenderedPtr shown; DragChip wav, midi; juce::TextButton reroll { "New" }, more { "Edit" };
};

struct SeqView : juce::Component
{
    explicit SeqView (CrateSevenEditor& e) : ed (e) {}
    void paint (juce::Graphics&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; bool hit (juce::Point<int>, int&, int&) const;
    CrateSevenEditor& ed; bool setting = true;
};

struct StemRow : juce::Component
{
    StemRow (CrateSevenEditor&, int); void paint (juce::Graphics&) override; void resized() override;
    void refresh (float heard);
    int index; float shown = -1; Switch mute, solo; Knob level;
};

struct DigPanel : juce::Component, juce::ListBoxModel
{
    explicit DigPanel (CrateSevenEditor&);
    void paint (juce::Graphics&) override; void resized() override; void refresh(); void updateSource (int); bool needsToken() const;
    int getNumRows() override { return rows.size(); } void paintListBoxItem (int, juce::Graphics&, int, int, bool) override; void listBoxItemClicked (int, const juce::MouseEvent&) override;
    DigFilter filter() const; void digNow(); juce::String nextText() const;
    CrateSevenEditor& ed; int source = 0; bool showKept = false; juce::String typed[3];     // what is in the box for Discogs, YouTube and My folder
    int box() const { return source == 1 ? 0 : source == 3 ? 1 : 2; }
    juce::Array<RecordInfo> rows;
    juce::TextButton src[4] { juce::TextButton ("Free audio"), juce::TextButton ("Discogs"), juce::TextButton ("My folder"), juce::TextButton ("YouTube") }, paste { "Paste link and grab" }, next { "Next record" }, tabFound { "Found" }, tabKept { "Kept" }, back { "Back to records" }, choose { "Choose folder" }, match { "Match this song" }, site { "Open Discogs search" };
    juce::TextEditor query; juce::ComboBox style, country, from, to, rarity; juce::ListBox list { {}, this }; std::unique_ptr<juce::FileChooser> chooser;
};

struct SettingsPanel : juce::Component
{
    explicit SettingsPanel (CrateSevenEditor&); void paint (juce::Graphics&) override; void resized() override; void save();
    CrateSevenEditor& ed; juce::TextEditor token; juce::HyperlinkButton tokenLink { "Get a free token from Discogs", juce::URL ("https://www.discogs.com/settings/developers") };
    juce::ToggleButton safe { "Free audio: only records you may sample commercially" }, neural { "Use studio stems (Demucs) when installed" }, best { "Extra accurate studio stems (about 4 times slower)" }, tidy { "Tidy my pad performance to 1/16 notes when dragging it out" }; juce::TextButton close { "Done" }, folder { "Open exports folder" };
};

struct MainView : juce::Component
{
    explicit MainView (CrateSevenEditor&); void paint (juce::Graphics&) override; void resized() override; void refresh();
    CrateSevenEditor& ed; CrateSevenProcessor& p; juce::AudioProcessorValueTreeState& s;
    static constexpr int readout = 270; DigPanel dig; WaveView wave; SeqView seq; juce::OwnedArray<PadView> pads; juce::OwnedArray<StemRow> stems; SettingsPanel settings;
    juce::TextButton prev { "Back" }, fwd { "Forward" }, keep { "Keep" }, link { "Record page" }, video { "Listen" }, findFree { "Find free audio" }, official { "Find official audio" }, half { "/2" }, twice { "x2" }, shorter { "Shorter" }, longer { "Longer" }, fresh { "New chops" }, pagePads { "Pads" }, pageSeq { "Sequencer" }, gear { "Settings" }, play { "Play" }, clear { "Clear" };
    Switch sync, tape, loop, gate, choke, keysMode, lockStems, seqOn; Knob bpm, pitch, tilt, gain; Picker keylock, launch, seqRate;
    DragChip take, sequence, allPads, padStems, songStems; juce::TextButton saveAll { "Save all" }; bool kept = false, seqPage = false;
    juce::Rectangle<int> card, tempoBox, keyBox, pitchBox, stemBadge;
    void setPage (bool); void updateExtras();
};

class CrateSevenEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit CrateSevenEditor (CrateSevenProcessor&); ~CrateSevenEditor() override;
    void paint (juce::Graphics& g) override { g.fillAll (col::bg); } void paintOverChildren (juce::Graphics&) override; void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override; void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropping = true; repaint(); } void fileDragExit (const juce::StringArray&) override { dropping = false; repaint(); }
    bool keyPressed (const juce::KeyPress&) override; bool keyStateChanged (bool) override;
    void toast (const juce::String&);
    CrateSevenProcessor& proc; CrateLook look; SongPtr song; Pads pads; juce::String message; juce::uint32 messageUntil = 0;
    static constexpr int W = 1160, H = 740;
private:
    void timerCallback() override;
    int seen = -1; bool dropping = false; std::array<bool, kPads> keyDown {}; juce::Component content; std::unique_ptr<MainView> view; juce::TooltipWindow tips { nullptr, 500 };
};
