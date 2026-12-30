# Crate-VST

**Crate Seven 1.5.0** is a crate-digging sampler plugin. It finds or loads a song, splits it into vocals, drums, bass and music, and puts seven chops on playable pads in time with your project.

## Install on a Mac

1. Download a zip from [Compiled plugins](Compiled%20plugins) (VST3 for most hosts, Audio Unit for Logic and GarageBand) and open it. Both are built for Intel and Apple Silicon.
2. Move `Crate Seven.vst3` to `~/Library/Audio/Plug-Ins/VST3`, or `Crate Seven.component` to `~/Library/Audio/Plug-Ins/Components`.
3. The plugins aren't notarised by Apple, so macOS may block a downloaded copy. If it does, run this once in Terminal: `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/*/"Crate Seven".*`
4. Rescan plugins in your music software.

How to use it, the optional studio stems and YouTube setup, and how to build it: [Crate Seven source/README.md](Crate%20Seven%20source/README.md).

## New in 1.5.0

- Shows each song's time, beats (4/4 or 3/4), tempo and key, with its key wheel code (8A, 8B and so on). Key and tempo detection are rebuilt and much more accurate.
- **My folder** can be searched by tempo, key and words, and finds keys that mix. **Match this song** does it from the song that's loaded.
- Chops start on the bar, snap to the actual hit and favour passages that repeat cleanly.
- Studio stems reach the first pads several times sooner.

Since the first upload: YouTube grab and slice, studio stem mixer with mute, solo and level, Discogs search by decade, and studio stems that reach the pads first.
