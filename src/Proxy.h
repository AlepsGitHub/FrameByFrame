// FrameByFrame - proxy media: small editing copies of big videos for smooth preview (exports use originals)
#pragma once
#include <string>

namespace proxy {

void setCacheDir(const std::string& dir);
// Ask for a proxy of this video (queued, made in the background). Safe to call every frame.
void request(const std::string& path);
// Path of a finished proxy, or "" if none yet.
std::string readyPath(const std::string& path);
// 0..1 while being made, -1 if not queued, 2 when ready.
float status(const std::string& path);
// Increments whenever a proxy finishes (so the preview can reopen its decoders).
int generation();
// Whether a video is big enough to benefit (above 1280x720).
bool worthIt(int w, int h);
// Delete every proxy file. Returns bytes freed.
long long clearAll();
long long diskUsage();
bool busy();

}  // namespace proxy
