// FrameByFrame - AI background removal (U^2-Net portable via ONNX Runtime, loaded at runtime)
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Per-frame cut-out masks for one media file.
struct Matte {
    int w = 0, h = 0;      // mask size
    float fps = 15;        // masks per second of source
    double start = 0;      // source time of frame 0
    std::vector<std::vector<uint8_t>> frames;
    std::atomic<bool> ready{false};
    std::atomic<float> progress{0};
    // mask value (0..1) at normalized source position (u,v) and source time t
    float sample(double t, float u, float v) const;
};

// Shared registry (the compositor reads, the job writes). Keyed by media path.
std::shared_ptr<Matte> findMatte(const std::string& mediaPath);
std::shared_ptr<Matte> createMatte(const std::string& mediaPath);

namespace bgr {

bool available(std::string* why = nullptr);  // ONNX Runtime + model found

// Analyses `mediaPath` from source time t0 to t1 in the background, filling a Matte.
class Job {
public:
    ~Job();
    bool start(const std::string& mediaPath, double t0, double t1, const std::string& cacheDir, std::string& err);
    void cancel() { cancel_ = true; }
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    float progress() const { return matte_ ? matte_->progress.load() : 0.0f; }
    std::string error() const { std::lock_guard<std::mutex> l(m_); return err_; }
    std::string media() const { return media_; }
    void reset();

private:
    std::thread th_;
    std::shared_ptr<Matte> matte_;
    std::atomic<bool> running_{false}, finished_{false}, cancel_{false};
    mutable std::mutex m_;
    std::string err_, media_;
};

void setModelDir(const std::string& dir);  // where u2netp.onnx lives

}  // namespace bgr
