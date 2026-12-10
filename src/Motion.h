// FrameByFrame - motion analysis: video stabilization, object tracking, in-between frames
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Media.h"
#include "Project.h"

namespace motion {

// Camera path of one video file (content position per sample, in analysis pixels).
struct ShakeData {
    std::string path;
    double t0 = 0, rate = 30;  // source time of sample 0, samples per second
    int w = 0, h = 0;          // analysis size
    std::vector<float> x, y, a;  // accumulated content motion (px, px, radians)
    std::atomic<float> progress{0};
    std::atomic<bool> ready{false};
    // Correction for a source time: shift (fractions of the picture), rotation (degrees) and zoom that hides the edges.
    bool correction(double srcT, float strength, float& dx, float& dy, float& rotDeg, float& zoom);

private:
    std::mutex m_;
    float cachedStrength_ = -1;
    std::vector<float> cx_, cy_, ca_;
    float zoom_ = 1;
};
std::shared_ptr<ShakeData> findShake(const std::string& path);

// Tracks a box through a video (forward from t0). Points are box centres in picture space (-1..1).
struct TrackResult {
    std::vector<CurvePt> pts;
    double t0 = 0, rate = 15;
};
bool trackPoint(const Clip& c, double srcT, float& x, float& y);  // position of the tracked object at srcT

// Background job (one at a time) for either analysis.
class Job {
public:
    ~Job();
    bool startStabilize(const std::string& path, const std::string& cacheDir, std::string& err);
    bool startTrack(const std::string& path, double t0, double t1, float bx, float by, float bw, float bh, std::string& err);
    // Best moments between source times t0..t1 adding up to about `target` seconds. peaks: audio level, 100 per second.
    bool startHighlights(const std::string& path, std::vector<float> peaks, double t0, double t1, double target, std::string& err);
    bool isHighlights() const { return highlights_; }
    std::vector<std::pair<double, double>> takeHighlights() { std::lock_guard<std::mutex> l(m_); return std::move(hlOut_); }
    void cancel() { cancel_ = true; }
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    float progress() const { return progress_; }
    bool isTrack() const { return track_; }
    std::string media() const { return media_; }
    std::string error() const { std::lock_guard<std::mutex> l(m_); return err_; }
    TrackResult takeTrack() { std::lock_guard<std::mutex> l(m_); return std::move(trackOut_); }
    void reset();

private:
    std::thread th_;
    std::atomic<bool> running_{false}, finished_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    bool track_ = false, highlights_ = false;
    std::vector<std::pair<double, double>> hlOut_;
    mutable std::mutex m_;
    std::string err_, media_;
    TrackResult trackOut_;
};

// Pure scoring step (testable): per-window scores -> chosen segments (sorted by time).
std::vector<std::pair<double, double>> pickHighlights(const std::vector<float>& score, double winSec, double t0, double target, double segLen);

// Motion-compensated in-between frame: w = 0 gives a, 1 gives b. Images must be the same size.
void interpolate(const RGBAImage& a, const RGBAImage& b, float w, RGBAImage& out);

}  // namespace motion
