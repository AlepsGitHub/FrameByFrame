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
#ifdef FBF_PRO
#include "whisper.h"
#endif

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
#ifdef FBF_PRO
static std::string titleCase(std::string s) {
    bool up = true;
    for (auto& c : s) { if (up && c >= 'a' && c <= 'z') c = (char)(c - 32); up = (c == ' ' || c == '-'); }
    return s;
}

std::vector<std::pair<std::string, std::string>> captionLanguages() {
    std::vector<std::pair<std::string, std::string>> v;
    for (int i = 0; i <= whisper_lang_max_id(); ++i) v.push_back({whisper_lang_str(i), titleCase(whisper_lang_str_full(i))});
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second < b.second; });
    return v;
}

std::string captionLanguageName(const std::string& code) {
    int id = whisper_lang_id(code.c_str());
    return id < 0 ? code : titleCase(whisper_lang_str_full(id));
}

#else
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
#endif

DetectedLanguage CaptionJob::detected() const {
    std::lock_guard<std::mutex> l(m_);
    return detected_;
}

#ifdef FBF_PRO
static int threadsToUse() {
#ifdef __EMSCRIPTEN__
    return 1;
#else
    return (int)std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
#endif
}

// Listening to only the first 30 seconds (Whisper's default) guesses wrong when a video opens with
// music or silence. Instead: score every second by loudness, take the strongest 30-second windows,
// detect the language in each and add up the probabilities.
void CaptionJob::detectLanguage() {
    detectDone_ = true;
    if (!whisper_is_multilingual(ctx_)) {  // English-only model
        lang_ = "en";
        std::lock_guard<std::mutex> l(m_);
        detected_ = {"en", "English", 1.0f, {}};
        return;
    }
    const size_t sec = 16000, win = 30 * sec;
    size_t nsec = pcm_.size() / sec;
    std::vector<double> energy(std::max<size_t>(nsec, 1), 0);
    for (size_t i = 0; i < nsec; ++i) {
        double e = 0;
        for (size_t k = 0; k < sec; k += 4) { float v = pcm_[i * sec + k]; e += v * v; }
        energy[i] = std::sqrt(e / (sec / 4));
    }
    // a second counts as "active" when it is clearly above the quiet floor
    std::vector<double> sorted = energy;
    std::sort(sorted.begin(), sorted.end());
    double floor = sorted[sorted.size() / 5] * 2.0 + 1e-4;
    struct Cand { size_t start; double score; };
    std::vector<Cand> cands;
    size_t winSec = 30;
    if (nsec <= winSec) cands.push_back({0, 1});
    else
        for (size_t s0 = 0; s0 + winSec <= nsec; s0 += 5) {
            double sc = 0;
            for (size_t i = s0; i < s0 + winSec; ++i) if (energy[i] > floor) sc += 1;
            cands.push_back({s0, sc});
        }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });
#ifdef __EMSCRIPTEN__
    const size_t maxWin = 2;
#else
    const size_t maxWin = 3;
#endif
    std::vector<size_t> picked;
    for (auto& c : cands) {
        bool overlap = false;
        for (size_t p : picked) if (c.start < p + winSec && p < c.start + winSec) overlap = true;
        if (!overlap) picked.push_back(c.start);
        if (picked.size() >= maxWin) break;
    }
    int nl = whisper_lang_max_id() + 1;
    std::vector<float> total(nl, 0), probs(nl, 0);
    int used = 0;
    for (size_t p : picked) {
        if (cancel_) return;
        size_t from = p * sec, n = std::min(win, pcm_.size() - from);
        if (whisper_pcm_to_mel(ctx_, pcm_.data() + from, (int)n, threadsToUse()) != 0) continue;
        if (whisper_lang_auto_detect(ctx_, 0, threadsToUse(), probs.data()) < 0) continue;
        for (int i = 0; i < nl; ++i) total[i] += probs[i];
        ++used;
    }
    int best = 0;
    for (int i = 1; i < nl; ++i) if (total[i] > total[best]) best = i;
    lang_ = used ? whisper_lang_str(best) : "en";
    std::lock_guard<std::mutex> l(m_);
    detected_.code = lang_;
    detected_.name = captionLanguageName(lang_);
    detected_.confidence = used ? total[best] / (float)used : 0;
    std::printf("[captions] detected %s (%.0f%%) from %d section(s)\n", lang_.c_str(), detected_.confidence * 100, used);
}

void CaptionJob::runAll() {
    if (opt_.language == "auto" && !opt_.mixedLanguages) detectLanguage();
    else if (opt_.language != "auto") { lang_ = opt_.language; std::lock_guard<std::mutex> l(m_); detected_ = {lang_, captionLanguageName(lang_), 1.0f, {}}; }
    if (cancel_) return;
    if (opt_.language == "auto" && opt_.mixedLanguages) {
        const size_t chunk = 16000 * 30;
        while (pos_ < pcm_.size() && !cancel_) {
            size_t n = std::min(chunk, pcm_.size() - pos_);
            runChunk(pos_, n, "auto");
            pos_ += n;
            progress_ = pos_ / (float)pcm_.size();
        }
    } else {
        runChunk(0, pcm_.size(), lang_.c_str());
        pos_ = pcm_.size();
    }
}

// ------------------------------------------------------------------ job
CaptionJob::~CaptionJob() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
    if (ctx_) whisper_free(ctx_);
}

std::string CaptionJob::error() const {
    std::lock_guard<std::mutex> l(m_);
    return error_;
}

std::vector<CaptionSegment> CaptionJob::takeResults() {
    std::lock_guard<std::mutex> l(m_);
    std::vector<CaptionSegment> r;
    r.swap(results_);
    return r;
}

void CaptionJob::done(const std::string& err) {
    {
        std::lock_guard<std::mutex> l(m_);
        error_ = err;
    }
    if (ctx_) { whisper_free(ctx_); ctx_ = nullptr; }
    progress_ = 1;
    finished_ = true;
    running_ = false;
}

void CaptionJob::runChunk(size_t from, size_t count, const char* lang) {
    whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    wp.n_threads = threadsToUse();
    wp.language = lang;
    wp.detect_language = false;
    wp.translate = opt_.translate;
    wp.print_progress = wp.print_realtime = wp.print_timestamps = wp.print_special = false;
    wp.token_timestamps = true;
    wp.max_len = std::max(8, opt_.maxChars);
    wp.split_on_word = true;
    wp.suppress_blank = true;
    wp.no_context = true;
    wp.abort_callback = [](void* d) { return ((CaptionJob*)d)->cancel_.load(); };
    wp.abort_callback_user_data = this;
    wp.progress_callback = [](whisper_context*, whisper_state*, int pct, void* d) {
        CaptionJob* j = (CaptionJob*)d;
        if (j->pcm_.empty()) return;
        float base = j->pos_ / (float)j->pcm_.size();
        j->progress_ = std::min(0.99f, base + pct / 100.0f * (float)j->curCount_ / j->pcm_.size());
    };
    wp.progress_callback_user_data = this;
    curCount_ = count;
    if (whisper_full(ctx_, wp, pcm_.data() + from, (int)count) != 0) return;
    int n = whisper_full_n_segments(ctx_);
    if (std::string(lang) == "auto" && n > 0) {  // mixed mode: remember what each section was
        int id = whisper_full_lang_id(ctx_);
        if (id >= 0) {
            std::lock_guard<std::mutex> l(m_);
            chunkLangs_.push_back(id);
            std::map<int, int> count;
            for (int c : chunkLangs_) count[c]++;
            int best = chunkLangs_.front();
            for (auto& kv : count) if (kv.second > count[best]) best = kv.first;
            detected_.code = whisper_lang_str(best);
            detected_.name = captionLanguageName(detected_.code);
            detected_.confidence = count[best] / (float)chunkLangs_.size();
            detected_.others.clear();
            for (auto& kv : count) if (kv.first != best) detected_.others.push_back(captionLanguageName(whisper_lang_str(kv.first)));
        }
    }
    std::vector<CaptionSegment> segs;
    double off = from / 16000.0;
    for (int i = 0; i < n; ++i) {
        std::string text = whisper_full_get_segment_text(ctx_, i);
        size_t a = text.find_first_not_of(" \t\n"), b = text.find_last_not_of(" \t\n");
        if (a == std::string::npos) continue;
        text = text.substr(a, b - a + 1);
        if (text.empty() || text[0] == '[' || text[0] == '(') continue;  // [Music], (applause) ...
        CaptionSegment s;
        s.t0 = off + whisper_full_get_segment_t0(ctx_, i) / 100.0;
        s.t1 = off + whisper_full_get_segment_t1(ctx_, i) / 100.0;
        if (s.t1 <= s.t0) s.t1 = s.t0 + 0.6;
        s.text = text;
        // word timings: tokens that start with a space begin a new word
        whisper_token eot = whisper_token_eot(ctx_);
        int nt = whisper_full_n_tokens(ctx_, i);
        for (int k = 0; k < nt; ++k) {
            whisper_token_data td = whisper_full_get_token_data(ctx_, i, k);
            if (td.id >= eot) continue;  // timestamps and other special tokens
            std::string piece = whisper_full_get_token_text(ctx_, i, k);
            if (piece.empty()) continue;
            double t0 = off + td.t0 / 100.0, t1 = off + td.t1 / 100.0;
            bool startsWord = piece[0] == ' ' || s.words.empty();
            size_t a2 = piece.find_first_not_of(' ');
            if (a2 == std::string::npos) continue;
            piece = piece.substr(a2);
            if (startsWord) s.words.push_back({piece, t0, t1});
            else { s.words.back().text += piece; s.words.back().t1 = t1; }
        }
        for (auto& w : s.words) {
            w.t0 = std::clamp(w.t0, s.t0, s.t1);
            w.t1 = std::clamp(std::max(w.t1, w.t0 + 0.05), s.t0, s.t1);
        }
        segs.push_back(s);
    }
    std::lock_guard<std::mutex> l(m_);
    results_.insert(results_.end(), segs.begin(), segs.end());
}

bool CaptionJob::start(const std::string& modelPath, std::vector<float> pcm16k, const CaptionOptions& opt, std::string& err) {
    if (!pro::unlocked()) { err = "Auto captions are a FrameByFrame Pro feature"; return false; }
    if (running_) { err = "Captions are already being generated"; return false; }
    if (th_.joinable()) th_.join();
    finished_ = cancel_ = false;
    progress_ = 0;
    { std::lock_guard<std::mutex> l(m_); error_.clear(); results_.clear(); detected_ = DetectedLanguage(); chunkLangs_.clear(); }
    detectDone_ = false;
    if (pcm16k.size() < 16000) { err = "The timeline has less than a second of audio"; return false; }
    whisper_log_set([](enum ggml_log_level, const char*, void*) {}, nullptr);
    whisper_context_params cp = whisper_context_default_params();
    cp.use_gpu = false;
    ctx_ = whisper_init_from_file_with_params(modelPath.c_str(), cp);
    if (!ctx_) { err = "Could not load the caption model"; return false; }
    pcm_ = std::move(pcm16k);
    opt_ = opt;
    pos_ = 0;
    running_ = true;
#ifndef __EMSCRIPTEN__
    th_ = std::thread([this]() {
        runAll();
        done(cancel_ ? "Cancelled" : "");
    });
#endif
    return true;
}

void CaptionJob::pump(double budgetMs) {
#ifdef __EMSCRIPTEN__
    if (!running_ || !ctx_) return;
    auto t0 = std::chrono::steady_clock::now();
    const size_t chunk = 16000 * 30;
    bool mixed = opt_.language == "auto" && opt_.mixedLanguages;
    if (!detectDone_) {
        if (opt_.language == "auto" && !mixed) detectLanguage();
        else { detectDone_ = true; lang_ = opt_.language; if (!mixed) { std::lock_guard<std::mutex> l(m_); detected_ = {lang_, captionLanguageName(lang_), 1.0f, {}}; } }
        return;  // give the page a frame before transcribing
    }
    while (pos_ < pcm_.size() && !cancel_) {
        size_t n = std::min(chunk, pcm_.size() - pos_);
        runChunk(pos_, n, mixed ? "auto" : lang_.c_str());
        pos_ += n;
        progress_ = pos_ / (float)pcm_.size();
        if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > budgetMs) return;
    }
    done(cancel_ ? "Cancelled" : "");
#else
    (void)budgetMs;
#endif
}

#else
// Free version: auto captions are a Pro feature.
CaptionJob::~CaptionJob() { cancel_ = true; if (th_.joinable()) th_.join(); }
std::string CaptionJob::error() const { std::lock_guard<std::mutex> l(m_); return error_; }
std::vector<CaptionSegment> CaptionJob::takeResults() { std::lock_guard<std::mutex> l(m_); std::vector<CaptionSegment> r; r.swap(results_); return r; }
bool CaptionJob::start(const std::string&, std::vector<float>, const CaptionOptions&, std::string& err) {
    err = "Auto captions are a FrameByFrame Pro feature";
    return false;
}
void CaptionJob::pump(double) {}
#endif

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
