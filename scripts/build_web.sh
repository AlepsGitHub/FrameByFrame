#!/usr/bin/env bash
# Build the browser (WebAssembly) version of FrameByFrame into web/dist/.
# Needs Emscripten plus SDL2, x264, zlib and FFmpeg built with emcc into $WASM_PREFIX (see web/README-web.md).
set -euo pipefail
cd "$(dirname "$0")/.."
P=${WASM_PREFIX:-$HOME/wasm/prefix}
PRO=${FBF_PRO:-1}  # Pro features (auto captions, audio AI, 4K/HEVC)
WB=${WHISPER_WASM_BUILD:-$HOME/wasm/whisper-build}   # whisper.cpp built with emcmake, WHISPER_WASM_PTHREAD=OFF
OUT=web/dist
OBJ=build-web
mkdir -p "$OUT" "$OBJ"
I="third_party/imgui"
CXXFLAGS="-O3 -msimd128 -std=c++17 -include emscripten.h -DSDL_MAIN_HANDLED -DIMGUI_IMPL_OPENGL_ES3 -I$P/include -I$P/include/SDL2 -Ithird_party/miniz -Ithird_party/onnxruntime/include -I$I -I$I/backends -I$I/misc/cpp -Wno-deprecated-declarations"
SRC="src/main.cpp src/Editor.cpp src/FileBrowser.cpp src/Formats.cpp src/Library.cpp src/Project.cpp src/Media.cpp src/Render.cpp src/AudioMixer.cpp src/Exporter.cpp src/Captions.cpp src/WebIO.cpp src/FbfFile.cpp src/UiKit.cpp src/AudioFx.cpp src/Tts.cpp src/Pro.cpp src/BgRemove.cpp src/Motion.cpp src/Proxy.cpp src/Translate.cpp src/I18n.cpp
     $I/imgui.cpp $I/imgui_draw.cpp $I/imgui_tables.cpp $I/imgui_widgets.cpp $I/backends/imgui_impl_sdl2.cpp
     $I/backends/imgui_impl_opengl3.cpp $I/misc/cpp/imgui_stdlib.cpp"
PROLIBS=""
if [ "$PRO" = 1 ]; then
  CXXFLAGS="$CXXFLAGS -DFBF_PRO=1 -Ithird_party/whisper/include -Ithird_party/whisper/ggml/include -Ithird_party/rnnoise/include"
  PROLIBS="$WB/src/libwhisper.a $WB/ggml/src/libggml.a $WB/ggml/src/libggml-cpu.a $WB/ggml/src/libggml-base.a"
fi
OBJS=""
pids=()
for f in $SRC; do
  o="$OBJ/$(echo "$f" | tr '/' '_').o"
  OBJS="$OBJS $o"
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ src/Editor.h -nt "$o" ] || [ src/Project.h -nt "$o" ] || [ src/Media.h -nt "$o" ] || [ src/Exporter.h -nt "$o" ] || [ src/Render.h -nt "$o" ] || [ src/Captions.h -nt "$o" ] || [ src/FbfFile.h -nt "$o" ] || [ src/Library.h -nt "$o" ] || [ src/Motion.h -nt "$o" ] || [ src/UiKit.h -nt "$o" ] || [ src/Icons.h -nt "$o" ] || [ src/Proxy.h -nt "$o" ] || [ src/I18n.h -nt "$o" ] || [ src/Translate.h -nt "$o" ]; then
    em++ $CXXFLAGS -c "$f" -o "$o" & pids+=($!)
  fi
done
if [ ! -f "$OBJ/miniz.o" ]; then emcc -O3 -c third_party/miniz/miniz.c -o "$OBJ/miniz.o" & pids+=($!); fi
OBJS="$OBJS $OBJ/miniz.o"
if [ "$PRO" = 1 ]; then
for f in third_party/rnnoise/src/*.c; do
  o="$OBJ/rnn_$(basename "$f" .c).o"
  [ -f "$o" ] || { emcc -O3 -Ithird_party/rnnoise/include -Ithird_party/rnnoise/src -c "$f" -o "$o" & pids+=($!); }
  OBJS="$OBJS $o"
done
fi
for p in "${pids[@]}"; do wait "$p"; done
rm -rf "$OBJ/assets" && mkdir -p "$OBJ/assets/fonts" && cp assets/fonts/*.ttf "$OBJ/assets/fonts/" && cp -r assets/lang assets/templates assets/sounds "$OBJ/assets/"
em++ -O3 $OBJS -o "$OUT/framebyframe.js" \
  -L$P/lib -lavformat -lavcodec -lswscale -lswresample -lavutil -lx264 -ldav1d -lz -lSDL2 \
  $PROLIBS \
  -sUSE_WEBGL2=1 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
  -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=268435456 -sMAXIMUM_MEMORY=4294967296 -sTOTAL_STACK=16777216 \
  -sFORCE_FILESYSTEM=1 -sENVIRONMENT=web \
  -sEXPORTED_FUNCTIONS=_rf_main,_rf_file_ready,_rf_loading,_rf_probe,_rf_library_ready,_rf_sync_library -lidbfs.js -sINVOKE_RUN=0 -sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE='["$autoResumeAudioContext","$dynCall"]' -sEXPORTED_RUNTIME_METHODS=ccall,FS,UTF8ToString
sed 's#{{{ SCRIPT }}}#<script async src="framebyframe.js"></script>#' web/shell.html > "$OUT/index.html"
cp assets/icon.png "$OUT/icon.png"
mkdir -p "$OUT/assets/luts" && cp assets/logo.png "$OUT/assets/logo.png" && for f in assets/luts/*.cube; do cp "$f" "$OUT/assets/luts/$(basename "$f").txt"; done
mkdir -p "$OUT/assets/fonts" "$OUT/assets/stickers" && cp assets/fonts/*.ttf "$OUT/assets/fonts/"
cp assets/stickers/*.png "$OUT/assets/stickers/"
(cd assets/stickers && ls *.png | python3 -c 'import sys,json; print(json.dumps([l.strip() for l in sys.stdin if l.strip()]))') > "$OUT/assets/stickers/list.json"
cp -r assets/lang assets/templates assets/sounds "$OUT/assets/"
# the web host serves .mp4 but not .m4a (same MP4 audio container): host them as .mp4
find "$OUT/assets/sounds" -name "*.m4a" -exec sh -c 'mv "$1" "${1%.m4a}.mp4"' _ {} \;
(cd assets && find lang templates sounds -type f | sort | python3 -c 'import sys,json; print(json.dumps([l.strip() for l in sys.stdin if l.strip()]))') > "$OUT/assets/extra.json"
rm -f "$OUT/framebyframe.data"
ls -la "$OUT"
