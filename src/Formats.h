// FrameByFrame - which file types can be imported (one list for the file browser, web picker and drag & drop)
#pragma once
#include <string>
#include <vector>

const std::vector<std::string>& videoExtensions();
const std::vector<std::string>& imageExtensions();
const std::vector<std::string>& audioExtensions();

std::string lowerExt(const std::string& path);  // ".mp4"
bool isVideoExt(const std::string& ext);
bool isImageExt(const std::string& ext);
bool isAudioExt(const std::string& ext);
bool isMediaExt(const std::string& ext);
std::string mediaAcceptList();  // ".mp4,.mov,..." for HTML file inputs
