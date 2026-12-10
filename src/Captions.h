// FrameByFrame - automatic captions (speech-to-text with whisper.cpp)
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Project.h"

struct CaptionWord {
    std::string text;
    double t0 = 0, t1 = 0;  // seconds on the timeline
};
struct CaptionSegment {
    double t0 = 0, t1 = 0;
    std::string text;
    std::vector<CaptionWord> words;  // word-level timing (for highlight templates)
};

struct CaptionOptions {
    std::string language = "auto";  // "auto" or a Whisper language code ("en", "yo", "ha", "fr"...)
    bool translate = false;          // translate speech into English
    int maxChars = 32;               // max characters per caption line
    bool mixedLanguages = false;     // auto: detect again for every 30-second section
};

// What auto-detect found.
struct DetectedLanguage {
    std::string code;                 // "yo"
    std::string name;                 // "Yoruba"
    float confidence = 0;             // 0..1
    std::vector<std::string> others;  // other languages heard (mixed mode)
};

// Full list of languages the speech model knows: {code, English name}, sorted by name.
std::vector<std::pair<std::string, std::string>> captionLanguages();
std::string captionLanguageName(const std::string& code);

struct CaptionModel {
    const char* id;     // file name, e.g. "ggml-base.bin"
    const char* label;
    const char* size;
};
const std::vector<CaptionModel>& captionModels();
std::string captionModelUrl(const std::string& file);
std::string captionModelDir();                       // where downloaded models are kept
std::string findCaptionModel();                      // first model present on disk, or ""

// Mixes the timeline's audio down to 16 kHz mono (what Whisper expects).
std::vector<float> timelineAudio16k(const Project& p);

class CaptionJob {
public:
    ~CaptionJob();
    bool start(const std::string& modelPath, std::vector<float> pcm16k, const CaptionOptions& opt, std::string& err);
    void pump(double budgetMs);  // single-threaded builds: process the next chunk
    void cancel() { cancel_ = true; }
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    float progress() const { return progress_; }
    std::string error() const;
    std::vector<CaptionSegment> takeResults();
    DetectedLanguage detected() const;

private:
    void runChunk(size_t from, size_t count, const char* lang);
    void detectLanguage();      // picks the language from the speech-heavy parts of the audio
    void runAll();
    void done(const std::string& err);
    struct whisper_context* ctx_ = nullptr;
    std::vector<float> pcm_;
    CaptionOptions opt_;
    size_t pos_ = 0, curCount_ = 0;
    std::thread th_;
    std::atomic<bool> running_{false}, finished_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    mutable std::mutex m_;
    std::string error_;
    std::vector<CaptionSegment> results_;
    std::string lang_ = "en";   // language used for transcription
    bool detectDone_ = false;
    DetectedLanguage detected_;
    std::vector<int> chunkLangs_;
};

// Downloads a model file in the background (desktop builds).
class ModelDownloader {
public:
    ~ModelDownloader();
    void start(const std::string& url, const std::string& dest, long long minBytes = 1000000);
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    bool ok() const { return ok_; }
    std::string dest() const { return dest_; }
    void reset();

private:
    std::thread th_;
    std::atomic<bool> running_{false}, finished_{false}, ok_{false};
    std::string dest_;
};
