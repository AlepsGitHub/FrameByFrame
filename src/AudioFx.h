// FrameByFrame - audio processing: noise reduction, voice enhance, voice changer, ducking, beats
#pragma once
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "Project.h"

struct DenoiseState;

namespace afx {

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void highpass(float fc, float q, float sr);
    void lowpass(float fc, float q, float sr);
    void peak(float fc, float q, float gainDb, float sr);
    void highShelf(float fc, float gainDb, float sr);
    float run(float x) {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// Per-clip, per-channel processing chain with state that lives across mixer blocks.
class ClipChain {
public:
    ClipChain();
    ~ClipChain();
    ClipChain(const ClipChain&) = delete;
    ClipChain& operator=(const ClipChain&) = delete;
    // Processes interleaved stereo in place.
    void process(const Clip& c, float* buf, int frames, float sr);

private:
    void setup(const Clip& c, float sr);
    // noise reduction
    DenoiseState* dn_[2] = {nullptr, nullptr};
    std::vector<float> dnIn_[2];
    std::deque<float> dnOut_[2];
    // enhance
    Biquad hp_[2], pres_[2], air_[2];
    float compEnv_ = 0;
    // voice changer
    Biquad bp1_[2], bp2_[2];
    std::vector<float> delay_[2];
    size_t dpos_ = 0;
    double phase_ = 0, pitchPhase_ = 0;
    int fx_ = -1;
    bool ready_ = false;
};

// Beat detection from a loudness envelope sampled at `rate` values per second.
// Returns beat times in seconds and the tempo in BPM.
std::vector<double> detectBeats(const std::vector<float>& envelope, float rate, float* bpmOut);

// 16-bit PCM WAV writer
bool writeWav(const std::string& path, const std::vector<float>& mono, int sampleRate);

}  // namespace afx
