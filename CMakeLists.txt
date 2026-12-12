cmake_minimum_required(VERSION 3.16)
project(FrameByFrame VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------- dependencies
find_package(OpenGL REQUIRED)

# SDL2: CMake config package (vcpkg / MSYS2 / Homebrew) or pkg-config
find_package(SDL2 CONFIG QUIET)
find_package(PkgConfig QUIET)
if(TARGET SDL2::SDL2)
  set(RF_SDL_LIBS SDL2::SDL2)
  if(TARGET SDL2::SDL2main)
    list(PREPEND RF_SDL_LIBS SDL2::SDL2main)
  endif()
elseif(PKG_CONFIG_FOUND)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
  set(RF_SDL_LIBS PkgConfig::SDL2)
else()
  message(FATAL_ERROR "SDL2 not found")
endif()

# FFmpeg: explicit prebuilt folder (e.g. BtbN Windows build), pkg-config (Linux / macOS / MSYS2) or vcpkg's FindFFMPEG
set(RF_FFMPEG_DIR "" CACHE PATH "Folder with include/ and lib/ of a prebuilt FFmpeg (optional)")
if(RF_FFMPEG_DIR)
  set(FFMPEG_FOUND TRUE)
  include_directories(${RF_FFMPEG_DIR}/include)
  foreach(l avformat avcodec avutil swscale swresample)
    list(APPEND RF_FFMPEG_LIBS ${RF_FFMPEG_DIR}/lib/lib${l}.dll.a)
  endforeach()
elseif(PKG_CONFIG_FOUND)
  pkg_check_modules(FFMPEG IMPORTED_TARGET libavformat libavcodec libavutil libswscale libswresample)
endif()
if(RF_FFMPEG_DIR)
  # already set
elseif(FFMPEG_FOUND)
  set(RF_FFMPEG_LIBS PkgConfig::FFMPEG)
else()
  find_package(FFMPEG REQUIRED)
  set(RF_FFMPEG_LIBS ${FFMPEG_LIBRARIES})
  include_directories(${FFMPEG_INCLUDE_DIRS})
  link_directories(${FFMPEG_LIBRARY_DIRS})
endif()

find_package(Threads REQUIRED)

# ---------------------------------------------------------------- Pro features
# FBF_PRO: auto captions, 2K/4K/HEVC/graphics-card export, noise reduction, voice enhance, TTS, auto-duck.
option(FBF_PRO "Build the Pro features" ON)
set(FBF_PRO_LIBS "")
if(FBF_PRO)
# ---------------------------------------------------------------- whisper.cpp (auto-captions)
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
  # portable but fast: any PC from ~2013 onwards (Haswell / AMD Excavator)
  set(GGML_AVX ON CACHE BOOL "" FORCE)
  set(GGML_AVX2 ON CACHE BOOL "" FORCE)
  set(GGML_FMA ON CACHE BOOL "" FORCE)
  set(GGML_F16C ON CACHE BOOL "" FORCE)
endif()
add_subdirectory(third_party/whisper EXCLUDE_FROM_ALL)
if(MINGW)
  target_compile_options(ggml-cpu PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/cmake/mingw_compat.h)
endif()
file(GLOB RNNOISE_SRC third_party/rnnoise/src/*.c)
add_library(rnnoise STATIC ${RNNOISE_SRC})
target_include_directories(rnnoise PUBLIC third_party/rnnoise/include PRIVATE third_party/rnnoise/src)
set_target_properties(rnnoise PROPERTIES C_STANDARD 99)
target_compile_definitions(rnnoise PRIVATE _USE_MATH_DEFINES)
set(FBF_PRO_LIBS rnnoise whisper)
add_compile_definitions(FBF_PRO=1)
endif()

# ---------------------------------------------------------------- Dear ImGui
set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
add_library(imgui STATIC
  ${IMGUI_DIR}/imgui.cpp
  ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/imgui_demo.cpp
  ${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp
  ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
  ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp)
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends ${IMGUI_DIR}/misc/cpp)
target_link_libraries(imgui PUBLIC ${RF_SDL_LIBS} OpenGL::GL)

# ---------------------------------------------------------------- app
add_executable(FrameByFrame WIN32
  src/main.cpp
  src/Motion.cpp
  src/I18n.cpp
  src/Translate.cpp
  src/Proxy.cpp
  src/Editor.cpp
  src/FileBrowser.cpp
  src/Formats.cpp
  src/Library.cpp
  src/Project.cpp
  src/Media.cpp
  src/Render.cpp
  src/AudioMixer.cpp
  src/Exporter.cpp
  src/Captions.cpp
  src/FbfFile.cpp
  src/UiKit.cpp
  src/AudioFx.cpp
  src/Tts.cpp
  src/Pro.cpp
  src/BgRemove.cpp)
add_library(miniz STATIC third_party/miniz/miniz.c)
target_include_directories(miniz PUBLIC third_party/miniz)
target_include_directories(FrameByFrame PRIVATE third_party/onnxruntime/include)
target_link_libraries(FrameByFrame PRIVATE ${FBF_PRO_LIBS} miniz ${CMAKE_DL_LIBS} imgui ${RF_FFMPEG_LIBS} Threads::Threads)
if(WIN32)
  target_link_libraries(FrameByFrame PRIVATE urlmon ole32)
endif()
if(WIN32)
  target_sources(FrameByFrame PRIVATE src/app.rc)
endif()
if(MINGW)
  # no libgcc / libstdc++ / winpthread DLLs needed next to the exe
  target_link_options(FrameByFrame PRIVATE -static-libgcc -static-libstdc++ -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic)
endif()
if(MSVC)
  target_compile_options(FrameByFrame PRIVATE /W3 /utf-8)
else()
  target_compile_options(FrameByFrame PRIVATE -Wall -Wno-unused-parameter)
endif()

# copy fonts next to the executable
add_custom_command(TARGET FrameByFrame POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:FrameByFrame>/assets)

# ---------------------------------------------------------------- .fbf format tests
if(NOT MINGW AND NOT EMSCRIPTEN)
  add_executable(fbf_tests EXCLUDE_FROM_ALL tests/fbf_tests.cpp src/FbfFile.cpp src/Project.cpp)
  target_link_libraries(fbf_tests PRIVATE miniz)
endif()
if(NOT EMSCRIPTEN AND NOT WIN32)
  add_executable(feature_tests EXCLUDE_FROM_ALL tests/feature_tests.cpp src/Motion.cpp src/Proxy.cpp src/Translate.cpp src/Exporter.cpp src/Render.cpp src/Media.cpp src/Project.cpp src/BgRemove.cpp src/Formats.cpp src/FbfFile.cpp src/Library.cpp src/AudioMixer.cpp src/AudioFx.cpp src/Pro.cpp)
  target_include_directories(feature_tests PRIVATE src third_party/onnxruntime/include)
  target_compile_definitions(feature_tests PRIVATE FBF_TESTS=1)
  target_link_libraries(feature_tests PRIVATE ${FBF_PRO_LIBS} miniz ${CMAKE_DL_LIBS} imgui ${RF_FFMPEG_LIBS} Threads::Threads)
endif()
