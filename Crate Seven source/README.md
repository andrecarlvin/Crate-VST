# Crate Seven

A crate-digging sampler plugin (VST3 for Windows and Mac, plus AU for Mac). It finds a record, works out its tempo and key, splits it into four stems, and puts seven chops on playable pads in time with your project.

## Get the plugin

This folder is source code. It has to be built once for your computer. The easy way needs no coding tools:

1. Make a free account at github.com and create a new, empty repository.
2. Upload everything in this folder to it, including the hidden `.github` folder. (GitHub Desktop is the simplest way, because browsers can skip hidden folders.)
3. Open the **Actions** tab and wait for **Build Crate Seven** to finish.
4. Open the finished run and download **Crate-Seven-Windows** or **Crate-Seven-macOS**.

To build on your own computer instead, install CMake and Visual Studio (Windows) or Xcode (Mac), then run:

    cmake -S . -B build
    cmake --build build --config Release

The plugin ends up in `build/CrateSeven_artefacts/Release/VST3`.

## Install

| Computer | Copy `Crate Seven.vst3` to |
| --- | --- |
| Windows | `C:\Program Files\Common Files\VST3` |
| Mac | `/Library/Audio/Plug-Ins/VST3` |

For Logic or GarageBand, copy `Crate Seven.component` to `/Library/Audio/Plug-Ins/Components`.

Then rescan plugins in your DAW and add Crate Seven as an **instrument**.

The build isn't signed by Apple, so a Mac may refuse to open it. If you trust the copy you built, run this in Terminal:

    xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/Crate Seven.vst3"

## Dig

- **Free audio** pulls openly licensed recordings from the Internet Archive straight onto the pads.
- **Discogs** searches the Discogs catalogue by style, country, year and rarity. Discogs lists records but has no audio, so listen through the link, then drop in your own copy. It needs a free token, which you add in Settings.
- **My folder** picks random songs from a folder on your computer.
- You can also drop any WAV, AIFF, FLAC, OGG or MP3 on the window.

**Keep** saves a record to your Kept list.

## Play

- Pads 1 to 7 are the white keys C D E F G A B, in every octave. On a computer keyboard, use A S D F G H J.
- Pads 1 to 5 are loops, pad 6 is a drum break, and pad 7 is a wild card.
- **Keys mode** plays the selected pad up and down the whole keyboard. Middle C is its own pitch.
- **Loop**, **Gate** and **Choke** set whether pads repeat, stop on release, and cut each other off.
- **Launch** makes pads wait for the next 1/16, beat or bar.
- **New** picks another chop. **Edit** changes length, pitch, level, reverse and stems. You can also drag the numbered markers on the waveform.
- If the tempo is read at half or double speed, press **x2** or **/2**.

## Get it into your song

Drag these onto a track. Clicking one saves the file and shows it in its folder.

| Drag | You get |
| --- | --- |
| WAV on a pad | That chop as you hear it, at your project's tempo |
| MIDI on a pad | The bass, chords and drums found in that chop, as notes |
| My performance | The pads you just played, as a MIDI clip |
| Sequence MIDI | The sequencer pattern, as a MIDI clip |
| All 7 pads | Seven WAV files |
| Pad stems | Vocals, drums, bass and music for the selected pad |
| Song stems | The whole record as four stems |

To rearrange a performance, drag **My performance** onto the Crate Seven track itself and move the notes around.

Files are kept in `Documents/Crate Seven`.

## Better stems

The built-in splitter is quick but rough, and weakest on vocals. For studio-quality stems, run the **Studio stems** script in `Scripts` once. It adds Demucs, a free splitter that runs on your own computer. The plugin then uses it automatically: you can play straight away, and the better stems swap in when they're ready.

## Rights

The licence shown on a free record is what its uploader stated, so check the record page before you release anything. Some licences ask for credit. Sampling a commercial record needs clearance from its owners.

This project uses JUCE 8 (AGPLv3 or a JUCE licence), Signalsmith Stretch and Linear (their licences are in `ThirdParty`), and the DM Sans and Archivo Black fonts (SIL Open Font License). If you plan to sell or share the built plugin, check JUCE's terms at juce.com first.

## Tests

    cmake -S . -B build -DCRATE_BUILD_TESTS=ON

builds `EngineTest`, `PluginTest` and `HostTest`.
