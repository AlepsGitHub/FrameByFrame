// FrameByFrame - text to speech (Windows voices via SAPI; espeak-ng on Linux if installed)
#pragma once
#include <string>
#include <vector>

namespace tts {

bool available();
std::vector<std::string> voices();  // installed voice names ("Microsoft Zira Desktop"...)
// Speaks `text` with the given voice (index into voices(), -1 = default) into a WAV file.
// rate: -10 (slow) .. 10 (fast)
bool speakToWav(const std::string& text, int voice, int rate, const std::string& wavPath, std::string& err);

}  // namespace tts
