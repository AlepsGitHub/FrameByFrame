#include "Formats.h"

#include <algorithm>
#include <filesystem>

const std::vector<std::string>& videoExtensions() {
    static const std::vector<std::string> v = {
        ".mp4", ".mov", ".m4v", ".mkv", ".webm", ".avi", ".wmv", ".asf", ".flv", ".f4v", ".3gp", ".3g2",
        ".mpg", ".mpeg", ".mpe", ".m1v", ".m2v", ".vob", ".ts", ".mts", ".m2ts", ".mod", ".tod", ".ogv",
        ".mxf", ".dv", ".divx", ".xvid", ".rm", ".rmvb", ".gif", ".apng", ".y4m", ".h264", ".264", ".h265",
        ".hevc", ".ivf", ".obu", ".nut", ".qt", ".mjpeg", ".mjpg"};
    return v;
}
const std::vector<std::string>& imageExtensions() {
    static const std::vector<std::string> v = {
        ".png", ".jpg", ".jpeg", ".jfif", ".webp", ".bmp", ".tif", ".tiff", ".tga", ".heic", ".heif", ".avif",
        ".jp2", ".j2k", ".ppm", ".pgm", ".pbm", ".pam", ".pcx", ".sgi", ".qoi", ".dpx", ".exr", ".xbm", ".ico"};
    return v;
}
const std::vector<std::string>& audioExtensions() {
    static const std::vector<std::string> v = {
        ".mp3", ".wav", ".m4a", ".aac", ".ogg", ".oga", ".opus", ".flac", ".wma", ".aiff", ".aif", ".aifc",
        ".amr", ".3ga", ".ac3", ".eac3", ".dts", ".mka", ".wv", ".ape", ".mp2", ".mpa", ".m4b", ".caf",
        ".alac", ".au", ".snd", ".weba", ".gsm", ".ra", ".tta"};
    return v;
}

std::string lowerExt(const std::string& path) {
    std::string e = std::filesystem::u8path(path).extension().u8string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return e;
}
static bool in(const std::vector<std::string>& v, const std::string& e) { return std::find(v.begin(), v.end(), e) != v.end(); }
bool isVideoExt(const std::string& e) { return in(videoExtensions(), e); }
bool isImageExt(const std::string& e) { return in(imageExtensions(), e); }
bool isAudioExt(const std::string& e) { return in(audioExtensions(), e); }
bool isMediaExt(const std::string& e) { return isVideoExt(e) || isImageExt(e) || isAudioExt(e); }

std::string mediaAcceptList() {
    std::string s = "video/*,audio/*,image/*";
    for (auto* list : {&videoExtensions(), &imageExtensions(), &audioExtensions()})
        for (auto& e : *list) s += "," + e;
    return s;
}
