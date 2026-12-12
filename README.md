# FrameByFrame

**The open-source edition of FrameByFrame, a video editor for Windows written in C++.** Cut, caption, colour-grade and export videos with the kind of tools you'd expect from CapCut and Premiere Pro, all running on your own computer. Every feature is included and nothing is locked.

> **Want the best FrameByFrame?** Get the **main FrameByFrame app**: the official installer, automatic updates, new features first and support from the developer. Look for **Get the main app** on the home screen or in the File menu.

*Every moment has a story.*

![FrameByFrame editor](docs/screenshot.png)

## Features

**Editing**
- Magnetic main track plus overlay, text and audio tracks; a spare lane where anything you drop becomes a new track
- Selection, Razor and Hand tools; split, ripple delete, duplicate, freeze frame, reverse, markers and snapping
- In/Out range (I / O) and export of just that part; clickable timecode (HH:MM:SS:FF); zoom scrollbar
- Compound clips (Ctrl+G), adjustment layers, multi-select, unlimited undo
- Keyframes with 8 motion curves (linear, smooth, ease in/out, overshoot, bounce, elastic, hold)
- Speed 0.1x–10x, speed curves, and smooth slow motion with motion-compensated in-between frames

**Picture**
- Filters, brightness/contrast/saturation/temperature, curves, HSL, 3D LUTs (.cube)
- Masks (linear, mirror, circle, rectangle and a free pen mask), blend modes, crop, chroma key
- AI background removal (U²-Net, runs offline), stabilization, motion tracking with "follow" for text and stickers
- Object/watermark removal, sharp upscale, auto-reframe for vertical video
- Scopes: waveform, RGB parade, vectorscope with skin-tone line, histogram

**Audio**
- Noise reduction (RNNoise), voice enhance, voice changer, remove pauses, beat detection
- Volume line (draw volume over time), auto-ducking under speech, audio mixer with faders, Mute and Solo
- Live L/R meters with peak hold and clipping lights; voice-over recording; text-to-speech

**Text and captions**
- Text templates and animations, custom fonts, stickers
- Auto captions with whisper.cpp (offline), language auto-detect, word-by-word highlight styles like CapCut
- Caption list editor, SRT export, caption translation

**Workflow**
- Workspaces: Edit, Color, Audio, Captions
- Templates, a built-in sound-effects and music library, proxies for smooth 4K editing
- Own `.fbf` project format: compressed, versioned, with automatic backups and "package with media"
- Export MP4 (H.264 / HEVC), GIF, M4A/MP3/WAV, from 480p to 4K, with hardware encoders (NVIDIA, AMD, Intel) when available
- Interface languages: English, French, Nigerian Pidgin, Yorùbá, Hausa, Igbo (drafts; contributions welcome)

## Download

The ready-to-install main app is available from the developer (see **Get the main app** in the app). To use this edition, build it from source with the steps below.

## Building from source

FrameByFrame uses CMake and needs **SDL2**, **FFmpeg** (libavformat, libavcodec, libavutil, libswscale, libswresample) and OpenGL. Dear ImGui, whisper.cpp, RNNoise and miniz are included in `third_party/`.

### Linux

```bash
sudo apt install build-essential cmake pkg-config libsdl2-dev \
     libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/FrameByFrame
```

### Windows (cross-compiled from Linux)

```bash
sudo apt install g++-mingw-w64-x86-64-posix mingw-w64-tools nsis cmake curl unzip
bash scripts/make_windows_installer.sh   # downloads SDL2 + FFmpeg, builds, makes dist-win/FrameByFrame-Setup-x.y.z.exe
```

### Browser (WebAssembly)

`scripts/build_web.sh` builds a browser version into `web/dist/`. It needs Emscripten plus SDL2, x264, zlib and FFmpeg built with `emcc` into `$WASM_PREFIX`, and whisper.cpp built with `emcmake` into `$WHISPER_WASM_BUILD`.

### Tests

```bash
bash tests/make_test_media.sh            # makes small test videos in /tmp/fbf-test (needs ffmpeg)
cmake --build build --target fbf_tests feature_tests
./build/fbf_tests && ./build/feature_tests
```

## The .fbf project key

`.fbf` project files are scrambled and signed with a key. The main FrameByFrame app uses a private key kept outside this repository (`src/FbfSecret.local.h`, listed in `.gitignore`). Builds made from this repository use a placeholder key: they save and open their own `.fbf` files normally, but can't open files saved by the main app, and the other way round. To use your own key, create `src/FbfSecret.local.h` containing:

```cpp
#pragma once
const char kSecret[] = "your-own-long-random-key";
```

## Project layout

| Folder | What's inside |
|---|---|
| `src/` | The app: editor UI (`Editor.cpp`), renderer, audio mixer, exporter, captions, motion analysis, .fbf format |
| `assets/` | Fonts, icons, stickers, LUTs, sounds, templates, languages, the background-removal model |
| `third_party/` | Dear ImGui, whisper.cpp, RNNoise, miniz, ONNX Runtime headers |
| `installer/` | NSIS script for the Windows installer |
| `scripts/` | Windows and web build scripts, and the generators for the sound library and translations |
| `tests/` | File-format and feature tests |

## Links

The "Get the main app" and "See more of my work" buttons use the links in `src/Links.h`.

## Contributing

Bug reports, translations and pull requests are welcome. For a new interface language, copy `assets/lang/fr.txt`, translate the right-hand side of each line, and set the `#name` line.

## Licence

FrameByFrame is released under the [MIT licence](LICENSE). Third-party code, fonts and models keep their own licences; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). If you build it with a GPL build of FFmpeg (for example one with x264/x265), the resulting binary as a whole is covered by the GPL.
