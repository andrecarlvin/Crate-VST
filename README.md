# Crate-VST

**Crate Seven 1.4.0** is a crate-digging sampler plugin. It finds or loads a song, splits it into vocals, drums, bass and music, and puts seven chops on playable pads in time with your project.

## Install on a Mac

1. Download a zip from [Compiled plugins](Compiled%20plugins) (VST3 for most hosts, Audio Unit for Logic and GarageBand) and open it. Both are built for Intel and Apple Silicon.
2. Move `Crate Seven.vst3` to `~/Library/Audio/Plug-Ins/VST3`, or `Crate Seven.component` to `~/Library/Audio/Plug-Ins/Components`.
3. The plugins aren't notarised by Apple, so macOS may block a downloaded copy. If it does, run this once in Terminal: `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/*/"Crate Seven".*`
4. Rescan plugins in your music software.

How to use it, the optional studio stems and YouTube setup, and how to build it: [Crate Seven source/README.md](Crate%20Seven%20source/README.md).

## New in 1.4.0

- Studio stems reach the pads first, then the rest of the song is finished in the background.
- The quick splitter uses several processor cores.
- Year search goes by decade, from the 1920s to now.
- Fixed a rare clash between the screen and the stem job reading settings at the same time.

Since the first upload: YouTube grab and slice, studio stem mixer with mute, solo and level, and Discogs search.
