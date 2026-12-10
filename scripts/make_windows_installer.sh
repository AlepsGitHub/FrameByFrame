#!/usr/bin/env bash
# Cross-build FrameByFrame for Windows on Linux (Ubuntu/Debian) and produce FrameByFrame-Setup-x.y.z.exe
# Needs: sudo apt install g++-mingw-w64-x86-64-posix mingw-w64-tools nsis cmake curl unzip
set -euo pipefail
cd "$(dirname "$0")/.."
LIBS=${LIBS:-$PWD/winlibs}
mkdir -p "$LIBS"
if [ ! -d "$LIBS/SDL2-2.30.9" ]; then
  curl -sSL https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-devel-2.30.9-mingw.tar.gz | tar xz -C "$LIBS"
fi
if [ ! -d "$LIBS/ffmpeg-master-latest-win64-gpl-shared" ]; then
  curl -sSL -o "$LIBS/ffmpeg.zip" https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl-shared.zip
  unzip -q -o "$LIBS/ffmpeg.zip" -d "$LIBS"
fi
FF="$LIBS/ffmpeg-master-latest-win64-gpl-shared"
cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake-mingw64.cmake -DCMAKE_BUILD_TYPE=Release \
  -DRF_FFMPEG_DIR="$FF" -DSDL2_DIR="$LIBS/SDL2-2.30.9/cmake"
cmake --build build-win --parallel
D=dist-win/FrameByFrame
rm -rf dist-win && mkdir -p "$D"
cp build-win/FrameByFrame.exe "$D/" && x86_64-w64-mingw32-strip "$D/FrameByFrame.exe"
cp -r build-win/assets "$D/"
cp "$FF"/bin/avcodec-*.dll "$FF"/bin/avformat-*.dll "$FF"/bin/avutil-*.dll "$FF"/bin/swresample-*.dll "$FF"/bin/swscale-*.dll "$D/"
cp "$LIBS/SDL2-2.30.9/x86_64-w64-mingw32/bin/SDL2.dll" "$D/"
cp "$FF/LICENSE.txt" "$D/FFmpeg-LICENSE.txt"
# AI background removal runtime (MIT) - loaded on demand
cp "$LIBS/onnxruntime/onnxruntime.dll" "$LIBS/onnxruntime/onnxruntime_providers_shared.dll" "$D/"
cp third_party/onnxruntime/LICENSE-onnxruntime.txt "$D/"
(cd installer && makensis -V2 -DSRCDIR=../dist-win/FrameByFrame -DOUTFILE=../dist-win/FrameByFrame-Setup-4.5.0.exe FrameByFrame.nsi)
(cd dist-win && zip -qr FrameByFrame-4.5.0-portable.zip FrameByFrame)
echo "Done: dist-win/FrameByFrame-Setup-4.5.0.exe and dist-win/FrameByFrame-4.5.0-portable.zip"
