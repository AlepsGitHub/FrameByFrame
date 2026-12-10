#include "Captions.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>

#include "AudioMixer.h"
#include "Pro.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <urlmon.h>
#endif

namespace fs = std::filesystem;

const std::vector<CaptionModel>& captionModels() {
    static const std::vector<CaptionModel> m = {
        {"ggml-base.bin", "Base - accurate, many languages", "142 MB"},
        {"ggml-tiny.bin", "Tiny - fastest, many languages", "75 MB"},
        {"ggml-small.bin", "Small - best for Yoruba, Hausa & accents", "466 MB"},
    };
    return m;
}

std::string captionModelUrl(const std::string& file) {
    return "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/" + file;
}

std::string captionModelDir() {
#ifdef __EMSCRIPTEN__
    return "/models";
#elif defined(_WIN32)
    if (const wchar_t* p = _wgetenv(L"LOCALAPPDATA")) return (fs::path(p) / "FrameByFrame" / "models").u8string();
    return "models";
#elif defined(__APPLE__)
    const char* h = std::getenv("HOME");
    return std::string(h ? h : ".") + "/Library/Application Support/FrameByFrame/models";
#else
    const char* x = std::getenv("XDG_DATA_HOME");
    if (x && *x) return std::string(x) + "/FrameByFrame/models";
    const char* h = std::getenv("HOME");
    return std::string(h ? h : ".") + "/.local/share/FrameByFrame/models";
#endif
}

std::string findCaptionModel() {
    std::error_code ec;
    for (auto& m : captionModels()) {
        fs::path p = fs::u8path(captionModelDir()) / m.id;
        if (fs::exists(p, ec) && fs::file_size(p, ec) > 1000000) return p.u8string();
    }
    // any other ggml model the user dropped into the folder
    for (fs::directory_iterator it(fs::u8path(captionModelDir()), ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = it->path().filename().u8string();
        if (n.rfind("ggml-", 0) == 0 && it->path().extension() == ".bin" && it->file_size(ec) > 1000000) return it->path().u8string();
    }
    return "";
}

std::vector<float> timelineAudio16k(const Project& p) {
    AudioMixer mixer;
    double dur = p.duration();
    const int chunk = 4800;  // 0.1 s at 48 kHz
    std::vector<float> buf(chunk * 2), out;
    out.reserve((size_t)(dur * 16000) + 16000);
    for (double t = 0; t < dur; t += chunk / (double)kSampleRate) {
        mixer.mix(p, t, chunk, buf.data());
        for (int i = 0; i + 2 < chunk; i += 3) {  // 48k stereo -> 16k mono (average of 3 frames)
            float s = 0;
            for (int k = 0; k < 3; ++k) s += buf[(i + k) * 2] + buf[(i + k) * 2 + 1];
            out.push_back(s / 6.0f);
        }
    }
    return out;
}

// ------------------------------------------------------------------ languages
static const std::pair<const char*, const char*> kLangs[] = {
    {"af", "Afrikaans"}, {"ar", "Arabic"}, {"zh", "Chinese"}, {"nl", "Dutch"}, {"en", "English"}, {"fr", "French"}, {"de", "German"},
    {"ha", "Hausa"}, {"hi", "Hindi"}, {"ig", "Igbo"}, {"it", "Italian"}, {"ja", "Japanese"}, {"ko", "Korean"}, {"pt", "Portuguese"},
    {"ru", "Russian"}, {"es", "Spanish"}, {"sw", "Swahili"}, {"tr", "Turkish"}, {"yo", "Yoruba"}, {"zu", "Zulu"}};
std::vector<std::pair<std::string, std::string>> captionLanguages() {
    std::vector<std::pair<std::string, std::string>> v;
    for (auto& l : kLangs) v.push_back({l.first, l.second});
    return v;
}
std::string captionLanguageName(const std::string& code) {
    for (auto& l : kLangs) if (code == l.first) return l.second;
    return code;
}

DetectedLanguage CaptionJob::detected() const {
    std::lock_guard<std::mutex> l(m_);
    return detected_;
}

// Free version: auto captions are a Pro feature.
CaptionJob::~CaptionJob() { cancel_ = true; if (th_.joinable()) th_.join(); }
std::string CaptionJob::error() const { std::lock_guard<std::mutex> l(m_); return error_; }
std::vector<CaptionSegment> CaptionJob::takeResults() { std::lock_guard<std::mutex> l(m_); std::vector<CaptionSegment> r; r.swap(results_); return r; }
bool CaptionJob::start(const std::string&, std::vector<float>, const CaptionOptions&, std::string& err) {
    err = "Auto captions are a FrameByFrame Pro feature";
    return false;
}
void CaptionJob::pump(double) {}

// ------------------------------------------------------------------ downloader
ModelDownloader::~ModelDownloader() {
    if (th_.joinable()) th_.detach();  // let a long download finish on its own
}

void ModelDownloader::reset() {
    if (th_.joinable() && !running_) th_.join();
    finished_ = ok_ = false;
}

void ModelDownloader::start(const std::string& url, const std::string& dest, long long minBytes) {
    if (running_) return;
    reset();
    dest_ = dest;
    running_ = true;
    th_ = std::thread([this, url, dest, minBytes]() {
        std::error_code ec;
        fs::create_directories(fs::u8path(dest).parent_path(), ec);
        std::string tmp = dest + ".part";
        bool ok = false;
#if defined(__EMSCRIPTEN__)
        (void)url;
#elif defined(_WIN32)
        std::wstring wurl(url.begin(), url.end());
        ok = URLDownloadToFileW(nullptr, wurl.c_str(), fs::u8path(tmp).wstring().c_str(), 0, nullptr) == S_OK;
#else
        std::string cmd = "curl -L --fail --silent --show-error -o '" + tmp + "' '" + url + "'";
        ok = std::system(cmd.c_str()) == 0;
#endif
        if (ok && (long long)fs::file_size(fs::u8path(tmp), ec) >= minBytes) {
            fs::rename(fs::u8path(tmp), fs::u8path(dest), ec);
            ok = !ec;
        } else {
            ok = false;
            fs::remove(fs::u8path(tmp), ec);
        }
        ok_ = ok;
        finished_ = true;
        running_ = false;
    });
}
