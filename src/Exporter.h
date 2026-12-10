// FrameByFrame - MP4 (H.264 + AAC) export
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "Project.h"

enum class ExportFormat : int { MP4_H264 = 0, MP4_HEVC, GIF, AudioM4A, AudioMP3, AudioWAV, Count };
const char* exportFormatName(ExportFormat f);
const char* exportFormatExt(ExportFormat f);
inline bool exportIsAudio(ExportFormat f) { return f == ExportFormat::AudioM4A || f == ExportFormat::AudioMP3 || f == ExportFormat::AudioWAV; }

struct ExportSettings {
    std::string path;
    int shortSide = 1080;  // 480 / 720 / 1080 / 1440 / 2160
    int fps = 30;
    int crf = 20;          // quality (lower = better)
    const char* preset = "veryfast";
    ExportFormat format = ExportFormat::MP4_H264;
    double rangeStart = 0, rangeEnd = -1;  // export only this part (In to Out); -1 = to the end
    bool hardware = true;  // try the graphics card's encoder first (NVIDIA / AMD / Intel / Windows)
    std::shared_ptr<std::string> encoderUsed = std::make_shared<std::string>();
};

// Resumable export: begin() once, step() until it returns true, then finish().
class ExportJob;

class Exporter {
public:
    Exporter();
    ~Exporter();
    void start(const Project& p, const ExportSettings& s);
    void cancel() { cancel_ = true; }
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    float progress() const { return progress_; }
    std::string error() const { std::lock_guard<std::mutex> l(m_); return error_; }
    std::string outputPath() const { return settings_.path; }
    void reset();
    // Single-threaded builds (web): advance the export for about budgetMs. No-op on desktop.
    void pump(double budgetMs);

    // Synchronous export (command line mode and the desktop worker thread).
    static bool run(const Project& p, const ExportSettings& s, std::atomic<float>& progress, std::atomic<bool>& cancel,
                    std::string& err);

private:
    void done(bool ok, const std::string& err);
    std::thread th_;
    std::unique_ptr<ExportJob> job_;
    std::atomic<bool> running_{false}, finished_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    mutable std::mutex m_;
    std::string error_;
    ExportSettings settings_;
};

void exportDimensions(const Project& p, int shortSide, int& w, int& h);
