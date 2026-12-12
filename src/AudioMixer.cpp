#include "AudioMixer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Pro.h"
#include "Render.h"

static bool needsChain(const Clip& c) { return ((c.denoise || c.enhance) && pro::unlocked()) || c.voiceFx != VoiceFx::None; }

void AudioMixer::mix(const Project& p, double t, int frames, float* out) {
    std::memset(out, 0, sizeof(float) * frames * 2);
    const double sr = kSampleRate;
    // a jump in time (seek, loop, new export) restarts every effect so nothing smears across the cut
    if (expectT_ < 0 || std::fabs(t - expectT_) > 0.002) { chains_.clear(); duckGain_ = 1; voiceEnv_ = 0; }
    expectT_ = t + frames / sr;

    voiceBus_.assign((size_t)frames * 2, 0.0f);
    duckBus_.assign((size_t)frames * 2, 0.0f);
    bool anyDuck = false;
    bool anySolo = false;
    for (auto& tr : p.tracks) if (tr.solo && tr.type != TrackType::Text) anySolo = true;

    for (auto& tr : p.tracks) {
        if (tr.muted || tr.type == TrackType::Text) continue;
        if (anySolo && !tr.solo) continue;  // solo: only the solo'd tracks play
#ifdef FBF_PRO
        bool ducked = tr.duck && tr.type == TrackType::Audio && pro::unlocked();  // auto-duck (Pro)
#else
        bool ducked = false;
#endif
        anyDuck |= ducked;
        float* bus = ducked ? duckBus_.data() : voiceBus_.data();
        for (auto& c : tr.clips) {
            if (c.muted || c.volume <= 0 || c.isStill()) continue;
            if (c.nested) {  // compound clip: mix its own timeline (at normal speed)
                int i0 = std::max(0, (int)std::ceil((c.start - t) * sr));
                int i1 = std::min(frames, (int)std::ceil((c.end() - t) * sr));
                if (i0 >= i1) continue;
                auto& sub = nested_[c.id];
                if (!sub) sub = std::make_unique<AudioMixer>();
                double local = t + i0 / sr - c.start;
                nestBuf_.assign((size_t)(i1 - i0) * 2, 0.0f);
                sub->mix(*c.nested, c.in + local, i1 - i0, nestBuf_.data());
                for (int i = i0; i < i1; ++i) {
                    double lt = t + i / sr - c.start;
                    float gain = tr.gain * c.volume * c.volumeAt(lt) * clipFadeFactor(c, lt);
                    bus[i * 2] += nestBuf_[(i - i0) * 2] * gain;
                    bus[i * 2 + 1] += nestBuf_[(i - i0) * 2 + 1] * gain;
                }
                continue;
            }
            const MediaItem* m = p.findMedia(c.mediaId);
            if (!m || !m->hasAudio) continue;
            int i0 = std::max(0, (int)std::ceil((c.start - t) * sr));
            int i1 = std::min(frames, (int)std::ceil((c.end() - t) * sr));
            if (i0 >= i1) continue;
            AudioReader* rd = pool_.audio(*m, c.id);
            if (!rd) continue;

            // source position of every output sample (handles speed, ramps and reverse)
            int n = i1 - i0;
            srcPos_.resize(n);
            double lo = 1e30, hi = -1e30;
            for (int i = 0; i < n; ++i) {
                double s = c.sourceTime(t + (i0 + i) / sr - c.start);
                srcPos_[i] = s;
                lo = std::min(lo, s);
                hi = std::max(hi, s);
            }
            if (hi < 0 || lo >= m->duration) continue;
            double readStart = std::max(0.0, lo);
            int need = (int)std::ceil((hi - readStart) * sr) + 3;
            tmp_.resize((size_t)need * 2);
            rd->read(readStart, tmp_.data(), need);

            clipBuf_.assign((size_t)n * 2, 0.0f);
            for (int i = 0; i < n; ++i) {
                double pos = (srcPos_[i] - readStart) * sr;
                if (pos < 0) continue;
                int j = (int)pos;
                if (j + 1 >= need) continue;
                float f = (float)(pos - j);
                clipBuf_[i * 2] = tmp_[j * 2] * (1 - f) + tmp_[(j + 1) * 2] * f;
                clipBuf_[i * 2 + 1] = tmp_[j * 2 + 1] * (1 - f) + tmp_[(j + 1) * 2 + 1] * f;
            }
            if (needsChain(c)) {
                auto& ch = chains_[c.id];
                if (!ch) ch = std::make_unique<afx::ClipChain>();
                ch->process(c, clipBuf_.data(), n, (float)sr);
            }
            for (int i = 0; i < n; ++i) {
                double localT = t + (i0 + i) / sr - c.start;
                float gain = tr.gain * c.volume * c.volumeAt(localT) * clipFadeFactor(c, localT);
                bus[(i0 + i) * 2] += clipBuf_[i * 2] * gain;
                bus[(i0 + i) * 2 + 1] += clipBuf_[i * 2 + 1] * gain;
            }
        }
    }

    // auto-ducking: music on "duck" tracks dips to ~25% while there is voice on the other tracks
    for (int i = 0; i < frames; ++i) {
        float v = std::max(std::fabs(voiceBus_[i * 2]), std::fabs(voiceBus_[i * 2 + 1]));
        voiceEnv_ += (v - voiceEnv_) * (v > voiceEnv_ ? 0.01f : 0.00008f);
        float target = (anyDuck && voiceEnv_ > 0.03f) ? 0.25f : 1.0f;
        duckGain_ += (target - duckGain_) * (target < duckGain_ ? 0.0006f : 0.00012f);  // ~40 ms down, ~200 ms back up
        out[i * 2] = voiceBus_[i * 2] + duckBus_[i * 2] * duckGain_;
        out[i * 2 + 1] = voiceBus_[i * 2 + 1] + duckBus_[i * 2 + 1] * duckGain_;
    }
    for (int i = 0; i < frames * 2; ++i) out[i] = std::clamp(out[i], -1.0f, 1.0f);
    // drop effect state of clips that are no longer playing
    if (chains_.size() > 32) chains_.clear();
}
