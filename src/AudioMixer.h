// FrameByFrame - timeline audio mixing (preview + export)
#pragma once
#include <map>
#include <memory>
#include <vector>

#include "AudioFx.h"
#include "Media.h"
#include "Project.h"

class AudioMixer {
public:
    // Mix `frames` stereo frames of timeline audio starting at time t (interleaved float, 48 kHz).
    void mix(const Project& p, double t, int frames, float* out);
    void reset() { pool_.clear(); chains_.clear(); nested_.clear(); expectT_ = -1; }

private:
    DecoderPool pool_;
    std::vector<float> tmp_, clipBuf_, voiceBus_, duckBus_;
    std::vector<double> srcPos_;
    std::map<int, std::unique_ptr<afx::ClipChain>> chains_;  // effect state per clip
    std::map<int, std::unique_ptr<AudioMixer>> nested_;     // compound clips
    std::vector<float> nestBuf_;
    double expectT_ = -1;   // where the next block should start (detects seeks)
    float duckGain_ = 1, voiceEnv_ = 0;
};
