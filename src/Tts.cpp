#include "Tts.h"

#include "Pro.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <sapi.h>
#endif

namespace tts {

// Free version: text to speech is a Pro feature.
bool available() { return false; }
std::vector<std::string> voices() { return {}; }
bool speakToWav(const std::string&, int, int, const std::string&, std::string& err) {
    err = "Text to speech is a FrameByFrame Pro feature";
    return false;
}

}  // namespace tts
