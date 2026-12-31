# Crate-VST

**Crate Seven 1.7.0** is a crate-digging sampler plugin. It finds or loads a song, splits it into vocals, drums, bass and music, and puts seven chops on playable pads in time with your project.

## Install on a Mac

1. Download a zip from [Compiled plugins](Compiled%20plugins) (VST3 for most hosts, Audio Unit for Logic and GarageBand) and open it. You get a folder with the plugin and a `Setup` folder. It works on Intel and Apple Silicon, with macOS 11 or newer.
2. The plugin and scripts aren't notarised by Apple, so macOS may block a downloaded copy. If it does, run this once in Terminal: `xattr -dr com.apple.quarantine ~/Downloads/"Crate Seven 1.7.0"*`
3. Move `Crate Seven.vst3` to `~/Library/Audio/Plug-Ins/VST3`, or `Crate Seven.component` to `~/Library/Audio/Plug-Ins/Components`.
4. Open the `Setup` folder and double-click the extras you want. Each is needed once:
   - **Studio stems - Mac** adds the fast whole-song split and studio-quality stems. It needs about 3 GB of space and [Python](https://www.python.org/downloads/) 3.9 to 3.12, and takes a few minutes. Keep `fast_stems.py` next to it.
   - **YouTube setup - Mac** adds YouTube search and grabbing. Songs found on Discogs need it too.
5. Rescan plugins in your music software.

How to use it, where to get a free Discogs token, and how to build it: [Crate Seven source/README.md](Crate%20Seven%20source/README.md).

## New in 1.7.0

- A whole song is split into usable stems in seconds: a 4-minute song took about 12 seconds on a 2020 Intel MacBook Pro. Studio stems follow in the background and replace them.
- On Intel processors, studio stems are made about one and a half times as fast, at the same quality.
- Both need the **Studio stems** script, which now comes with the download, in `Setup`. If you ran it before 1.7.0, run it once more.

Since the first upload: YouTube grab and slice, studio stem mixer with mute, solo and level, Discogs search and website links, Find official audio, time, beats, tempo and key for every song, tempo and key search in My folder, and tighter chops.
