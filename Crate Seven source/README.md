# Crate Seven

A crate-digging sampler plugin (VST3 for Windows and Mac, plus AU for Mac). It finds a record, works out its length, time signature, tempo and key, splits it into four stems, and puts seven chops on playable pads in time with your project.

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
- **Discogs** searches the Discogs catalogue. Type an artist, record or song and press **Search Discogs**, or leave the box empty and press **Next record** for a surprise. Style, country, decade (1920s to now) and rarity narrow it down. Click a record to see its songs, then click a song: the plugin finds it on YouTube, loads it onto the pads and keeps the Discogs details. It looks for the record label's own upload first, and skips covers, live versions and remixes unless that's what is on the record. Songs without a close match say so. The first load of a song takes around 15 to 20 seconds, partly because YouTube makes every download wait a moment; after that its audio is kept, so it loads quickly. You can also use the full search page on discogs.com: **Open Discogs search** opens it in your browser with your search filled in. Pick any filters there, copy the page's link, and press **Paste link** to list the same records here. A link to one record opens its songs. (The website's "Trending" order isn't available to other programs, so those come in Discogs's normal order.) It needs a free Discogs token, which you add in Settings, and the YouTube setup below.
- **YouTube** grabs the audio of a video up to 15 minutes long (as with any song, the first 7 minutes are used). Paste a link to load it straight onto the pads, or type a search and pick a result. It needs a one-time setup: run **YouTube setup** in `Scripts`. Run it again to update if grabs stop working. On a Mac it takes YouTube's best stereo stream and saves it as FLAC, so nothing more is lost. YouTube compresses everything, so a CD or lossless file of the same song is still better. **Find official audio** looks for the record label's own upload of the recording you grabbed and swaps it in, because a copy somebody else uploaded has often been compressed more than once. It only swaps when artist, title and length agree, and it makes new chops. YouTube's terms restrict downloading, so use it for videos you own or have permission to use.
- **My folder** uses a folder of music on your computer. Leave the box empty for a random song, or search by tempo, key and words together, such as `120 Am`, `8A`, `90-100 bpm soul`. A key also finds the keys that mix with it (the same or next number on the key wheel), and a tempo also finds songs at half or double speed. Closest matches come first, up to 500. **Match this song** fills the search in from the song that's loaded. The first search of a big folder reads every song's tags, about a minute for 34,000 songs; after that a search takes a couple of seconds. A song needs a tempo or key tag, or to have been loaded here once. Tempo and key search only covers this folder, because the other sources don't list them.
- You can also drop any WAV, AIFF, FLAC, OGG or MP3 on the window.

**Keep** saves a record to your Kept list.

The top right shows the loaded song's **Time**, **Beats** (4/4 or 3/4), **Tempo** and **Key**, with its key wheel code such as 8A for A minor. Detection is a careful estimate, not a certainty: on 1,000 tagged songs it hadn't seen, the key agreed exactly with the tag about 65% of the time, and about half or more of the misses were closely related keys. Trust your ears when it matters.

## Play

- Pads 1 to 7 are the white keys C D E F G A B, in every octave. On a computer keyboard, use A S D F G H J.
- Pads 1 to 5 are loops, pad 6 is a drum break, and pad 7 is a wild card. Chops start on the bar, snap to the actual hit, and favour passages that repeat cleanly.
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

The built-in splitter is quick but rough, and weakest on vocals, so muted parts can still be heard faintly in the others. For studio-quality stems, run the **Studio stems** script in `Scripts` once. It adds Demucs, a free splitter that runs on your own computer. The plugin then uses it automatically: you can play straight away, and the better stems swap in when they're ready. The label next to the stem mixer shows which ones you're hearing and how far along the studio stems are. They're saved, so a record is only split once.

The script also adds two extras that make it quicker. **Spleeter** (free, from Deezer) splits the whole song in seconds. It sounds much better than the quick stems, though not as clean as the studio ones, which follow. **OpenVINO** runs the studio splitter about one and a half times as fast on Intel processors. If you set up studio stems before version 1.7, run the script again to add them. The first time the plugin window opens after that, it spends about a minute getting them ready.

While the plugin window is open, or after a split has finished, the splitter stays loaded for up to 15 minutes so the next song starts sooner. That uses about 800 MB of memory, once, however many copies of the plugin are open. With all four studio stems on, a pad is exactly the original song.

Turn on **Extra accurate studio stems** in Settings for slightly cleaner parts that take about four times as long.

## Stem mixer

Vocals, drums, bass and music each have **Mute**, **Solo** and a level from silent to +6 dB (double-click for 0 dB). Mute always wins over Solo, and you can solo several parts together. **Keep mix** carries the mutes and solos over to the next record.

## Sound quality

Audio is kept in 32-bit floating point inside the plugin and saved as 24-bit WAV or FLAC, at 44.1 kHz (the rate the stem splitter works at). A song can only be as good as its source: for the cleanest result, drop in a WAV, AIFF or FLAC.

## Rights

The licence shown on a free record is what its uploader stated, so check the record page before you release anything. Some licences ask for credit. Sampling a commercial record, or audio from someone else's YouTube video, needs clearance from its owners.

This project uses JUCE 8 (AGPLv3 or a JUCE licence), Signalsmith Stretch and Linear (their licences are in `ThirdParty`), and the DM Sans and Archivo Black fonts (SIL Open Font License). If you plan to sell or share the built plugin, check JUCE's terms at juce.com first.

## Tests

    cmake -S . -B build -DCRATE_BUILD_TESTS=ON

builds `EngineTest`, `PluginTest`, `YouTubeTest`, `DiscogsTest`, `StemTest` and `HostTest`.
