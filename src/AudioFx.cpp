#include "AudioFx.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "Pro.h"

#ifdef FBF_PRO
extern "C" {
#include "rnnoise.h"
}
#endif

namespace afx {

static constexpr float kPi = 3.14159265358979f;

// ------------------------------------------------------------------ biquads (RBJ cookbook)
static void norm(Biquad& b, float b0, float b1, float b2, float a0, float a1, float a2) {
    b.b0 = b0 / a0; b.b1 = b1 / a0; b.b2 = b2 / a0; b.a1 = a1 / a0; b.a2 = a2 / a0;
}
void Biquad::highpass(float fc, float q, float sr) {
    float w = 2 * kPi * fc / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
    norm(*this, (1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
}
void Biquad::lowpass(float fc, float q, float sr) {
    float w = 2 * kPi * fc / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
    norm(*this, (1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
}
void Biquad::peak(float fc, float q, float gainDb, float sr) {
    float A = std::pow(10.0f, gainDb / 40), w = 2 * kPi * fc / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
    norm(*this, 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
}
void Biquad::highShelf(float fc, float gainDb, float sr) {
    float A = std::pow(10.0f, gainDb / 40), w = 2 * kPi * fc / sr, c = std::cos(w), s = std::sin(w);
    float al = s / 2 * std::sqrt(2.0f), sq = 2 * std::sqrt(A) * al;
    norm(*this, A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
         (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
}

// ------------------------------------------------------------------ chain
ClipChain::ClipChain() {}
ClipChain::~ClipChain() {
#ifdef FBF_PRO
    for (auto*& d : dn_) if (d) { rnnoise_destroy(d); d = nullptr; }
#endif
}

void ClipChain::setup(const Clip& c, float sr) {
    for (int ch = 0; ch < 2; ++ch) {
        hp_[ch].highpass(90, 0.707f, sr);
        pres_[ch].peak(3200, 0.9f, 4.0f, sr);
        air_[ch].highShelf(9000, 2.5f, sr);
        switch (c.voiceFx) {
            case VoiceFx::Telephone: bp1_[ch].highpass(400, 0.7f, sr); bp2_[ch].lowpass(3200, 0.7f, sr); break;
            case VoiceFx::Megaphone: bp1_[ch].highpass(650, 0.8f, sr); bp2_[ch].lowpass(4200, 0.9f, sr); break;
            default: bp1_[ch] = Biquad(); bp2_[ch] = Biquad(); break;
        }
        delay_[ch].assign((size_t)(sr * 0.6f), 0.0f);
    }
    dpos_ = 0;
    fx_ = (int)c.voiceFx;
    ready_ = true;
}

void ClipChain::process(const Clip& c, float* buf, int frames, float sr) {
    if (!ready_ || fx_ != (int)c.voiceFx) setup(c, sr);

#ifdef FBF_PRO
    // ---- AI noise reduction (RNNoise works on 480-sample frames at 48 kHz, so it adds 10 ms of latency)
    if (c.denoise && pro::unlocked()) {
        const int F = 480;
        for (int ch = 0; ch < 2; ++ch) {
            if (!dn_[ch]) { dn_[ch] = rnnoise_create(nullptr); dnOut_[ch].assign(F, 0.0f); dnIn_[ch].clear(); }
            for (int i = 0; i < frames; ++i) {
                dnIn_[ch].push_back(buf[i * 2 + ch] * 32768.0f);
                if ((int)dnIn_[ch].size() == F) {
                    float out[F];
                    rnnoise_process_frame(dn_[ch], out, dnIn_[ch].data());
                    dnIn_[ch].clear();
                    dnOut_[ch].insert(dnOut_[ch].end(), out, out + F);
                }
                buf[i * 2 + ch] = dnOut_[ch].empty() ? 0.0f : dnOut_[ch].front() / 32768.0f;
                if (!dnOut_[ch].empty()) dnOut_[ch].pop_front();
            }
        }
    }

    // ---- voice enhance: cut rumble, add presence and air, then a gentle compressor
    if (c.enhance && pro::unlocked()) {
        for (int i = 0; i < frames; ++i) {
            float l = air_[0].run(pres_[0].run(hp_[0].run(buf[i * 2])));
            float r = air_[1].run(pres_[1].run(hp_[1].run(buf[i * 2 + 1])));
            float lvl = std::max(std::fabs(l), std::fabs(r));
            float coef = lvl > compEnv_ ? 0.02f : 0.0004f;  // fast attack, slow release
            compEnv_ += (lvl - compEnv_) * coef;
            const float thr = 0.12f, ratio = 3.0f;
            float gain = 1;
            if (compEnv_ > thr) gain = std::pow(compEnv_ / thr, 1 / ratio - 1);
            gain *= 1.7f;  // make-up
            buf[i * 2] = l * gain;
            buf[i * 2 + 1] = r * gain;
        }
    }
#endif

    // ---- voice changer
    VoiceFx fx = c.voiceFx;
    if (fx == VoiceFx::None) return;
    float pitch = fx == VoiceFx::Chipmunk ? 1.6f : fx == VoiceFx::Deep ? 0.78f : fx == VoiceFx::Monster ? 0.6f : 1.0f;
    size_t dlen = delay_[0].size();
    const float W = sr * 0.045f;  // pitch-shift window
    for (int i = 0; i < frames; ++i) {
        float in[2] = {buf[i * 2], buf[i * 2 + 1]};
        float out[2] = {in[0], in[1]};
        if (pitch != 1.0f) {
            // two crossfading taps on a delay line whose delay sweeps at (1 - pitch) samples per sample
            pitchPhase_ += (1.0 - pitch) / W;
            pitchPhase_ -= std::floor(pitchPhase_);
            double p2 = pitchPhase_ + 0.5;
            p2 -= std::floor(p2);
            float g1 = 0.5f - 0.5f * std::cos(2 * kPi * (float)pitchPhase_), g2 = 0.5f - 0.5f * std::cos(2 * kPi * (float)p2);
            for (int ch = 0; ch < 2; ++ch) {
                delay_[ch][dpos_] = in[ch];
                auto tap = [&](double d) {
                    double rp = (double)dpos_ - d - 2;
                    while (rp < 0) rp += dlen;
                    size_t a = (size_t)rp % dlen, b = (a + 1) % dlen;
                    float f = (float)(rp - std::floor(rp));
                    return delay_[ch][a] * (1 - f) + delay_[ch][b] * f;
                };
                out[ch] = tap(pitchPhase_ * W) * g1 + tap(p2 * W) * g2;
            }
            if (fx == VoiceFx::Monster) {  // a little grit
                for (float& o : out) o = std::tanh(o * 1.8f) * 0.8f;
            }
        }
        switch (fx) {
            case VoiceFx::Robot: {
                phase_ += 2 * kPi * 55 / sr;
                if (phase_ > 2 * kPi) phase_ -= 2 * kPi;
                float m = std::sin((float)phase_);
                for (int ch = 0; ch < 2; ++ch) out[ch] = in[ch] * (0.35f + 0.9f * m);
                break;
            }
            case VoiceFx::Telephone:
                for (int ch = 0; ch < 2; ++ch) out[ch] = std::tanh(bp2_[ch].run(bp1_[ch].run(in[ch])) * 2.2f) * 0.7f;
                break;
            case VoiceFx::Megaphone:
                for (int ch = 0; ch < 2; ++ch) out[ch] = std::tanh(bp2_[ch].run(bp1_[ch].run(in[ch])) * 4.0f) * 0.6f;
                break;
            case VoiceFx::Echo: {
                size_t d = (size_t)(sr * 0.28f) % dlen;
                for (int ch = 0; ch < 2; ++ch) {
                    size_t rp = (dpos_ + dlen - d) % dlen;
                    float e = delay_[ch][rp];
                    delay_[ch][dpos_] = in[ch] + e * 0.38f;
                    out[ch] = in[ch] + e * 0.45f;
                }
                break;
            }
            default: break;
        }
        buf[i * 2] = out[0];
        buf[i * 2 + 1] = out[1];
        dpos_ = (dpos_ + 1) % dlen;
    }
}

// ------------------------------------------------------------------ beats
std::vector<double> detectBeats(const std::vector<float>& env, float rate, float* bpmOut) {
    std::vector<double> beats;
    if (bpmOut) *bpmOut = 0;
    size_t n = env.size();
    if (n < (size_t)(rate * 4)) return beats;
    // onset strength: rise of log-loudness, minus its local average
    std::vector<float> lg(n), on(n, 0);
    for (size_t i = 0; i < n; ++i) lg[i] = std::log1p(100.0f * env[i]);
    for (size_t i = 1; i < n; ++i) on[i] = std::max(0.0f, lg[i] - lg[i - 1]);
    int avgW = (int)(rate * 0.25f);
    std::vector<float> o2(n, 0);
    double run = 0;
    for (size_t i = 0; i < n; ++i) {
        run += on[i];
        if (i >= (size_t)avgW) run -= on[i - avgW];
        o2[i] = std::max(0.0f, on[i] - (float)(run / avgW) * 1.2f);
    }
    // tempo: autocorrelation between 70 and 180 BPM, gently preferring ~118 BPM
    int lagMin = (int)(rate * 60 / 180), lagMax = (int)(rate * 60 / 70);
    double best = -1;
    int bestLag = lagMin;
    for (int L = lagMin; L <= lagMax; ++L) {
        double s = 0;
        for (size_t i = L; i < n; ++i) s += o2[i] * o2[i - L];
        double bpm = 60.0 * rate / L;
        double w = std::exp(-0.5 * std::pow(std::log2(bpm / 118.0) / 0.9, 2));
        s *= w;
        if (s > best) { best = s; bestLag = L; }
    }
    // phase: which offset lines up with the most onsets
    double bestP = -1;
    int off = 0;
    for (int p = 0; p < bestLag; ++p) {
        double s = 0;
        for (size_t i = p; i < n; i += bestLag) {
            float m = o2[i];
            if (i > 0) m = std::max(m, o2[i - 1]);
            if (i + 1 < n) m = std::max(m, o2[i + 1]);
            s += m;
        }
        if (s > bestP) { bestP = s; off = p; }
    }
    for (size_t i = off; i < n; i += bestLag) {
        size_t bi = i;  // snap each beat to the nearest local peak
        for (int d = -2; d <= 2; ++d)
            if ((long)i + d >= 0 && i + d < n && o2[i + d] > o2[bi]) bi = i + d;
        beats.push_back(bi / (double)rate);
    }
    if (bpmOut) *bpmOut = (float)(60.0 * rate / bestLag);
    return beats;
}

// ------------------------------------------------------------------ wav
bool writeWav(const std::string& path, const std::vector<float>& mono, int sr) {
    std::ofstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) return false;
    auto u32 = [&](uint32_t v) { f.write((const char*)&v, 4); };
    auto u16 = [&](uint16_t v) { f.write((const char*)&v, 2); };
    uint32_t data = (uint32_t)mono.size() * 2;
    f.write("RIFF", 4); u32(36 + data); f.write("WAVE", 4);
    f.write("fmt ", 4); u32(16); u16(1); u16(1); u32(sr); u32(sr * 2); u16(2); u16(16);
    f.write("data", 4); u32(data);
    for (float v : mono) {
        int16_t s = (int16_t)std::lround(std::clamp(v, -1.0f, 1.0f) * 32767);
        f.write((const char*)&s, 2);
    }
    return (bool)f;
}

}  // namespace afx
