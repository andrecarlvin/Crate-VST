# Crate-VST

**Crate Seven 1.6.0** is a crate-digging sampler plugin. It finds or loads a song, splits it into vocals, drums, bass and music, and puts seven chops on playable pads in time with your project.

## Install on a Mac

1. Download a zip from [Compiled plugins](Compiled%20plugins) (VST3 for most hosts, Audio Unit for Logic and GarageBand) and open it. Both are built for Intel and Apple Silicon.
2. Move `Crate Seven.vst3` to `~/Library/Audio/Plug-Ins/VST3`, or `Crate Seven.component` to `~/Library/Audio/Plug-Ins/Components`.
3. The plugins aren't notarised by Apple, so macOS may block a downloaded copy. If it does, run this once in Terminal: `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/*/"Crate Seven".*`
4. Rescan plugins in your music software.

How to use it, the optional studio stems and YouTube setup, and how to build it: [Crate Seven source/README.md](Crate%20Seven%20source/README.md).

## New in 1.6.0

- **Discogs website link**: open your search on discogs.com from the plugin, filter it there, then paste the page's link back to list the same records. Links to a single record work too.
- **Find official audio** swaps a YouTube grab for the record label's own upload of the same recording, when there is one.
- Audio stays in 32-bit floating point inside the plugin and is saved at 24-bit. The four studio stems now add up exactly to the original song, and drums and music are separated a little more cleanly.
- Songs from YouTube load a little faster, and the first studio pad arrives sooner when the plugin window has been open for a moment.
- Fixes: a pad waiting for the beat no longer cuts the others off early, sequencer MIDI ends its notes, reversed loops don't click, and turning studio stems off takes effect at once.

Since the first upload: YouTube grab and slice, studio stem mixer with mute, solo and level, Discogs search by decade, time, beats, tempo and key for every song, tempo and key search in My folder, and tighter chops.
