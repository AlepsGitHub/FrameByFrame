// FrameByFrame - motion analysis: video stabilization, object tracking, in-between frames
#include "Motion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>

namespace fs = std::filesystem;

namespace motion {
namespace {

struct Gray {
    int w = 0, h = 0;
    std::vector<uint8_t> p;
    uint8_t at(int x, int y) const { return p[(size_t)std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1)]; }
};

void toGray(const RGBAImage& img, Gray& g) {
    g.w = img.w; g.h = img.h;
    g.p.resize((size_t)g.w * g.h);
    const uint8_t* s = img.px.data();
    for (size_t i = 0; i < g.p.size(); ++i, s += 4) g.p[i] = (uint8_t)((s[0] * 77 + s[1] * 150 + s[2] * 29) >> 8);
}

// Best shift of block (bx,by,bs) of `a` inside `b` within +-R. Returns SAD per pixel.
float matchBlock(const Gray& a, const Gray& b, int bx, int by, int bs, int R, int cx, int cy, int& outDx, int& outDy) {
    long best = -1;
    outDx = outDy = 0;
    for (int dy = -R; dy <= R; ++dy)
        for (int dx = -R; dx <= R; ++dx) {
            int sx = bx + cx + dx, sy = by + cy + dy;
            if (sx < 0 || sy < 0 || sx + bs > b.w || sy + bs > b.h) continue;
            long sad = 0;
            for (int y = 0; y < bs && (best < 0 || sad <= best); ++y) {
                const uint8_t* pa = &a.p[(size_t)(by + y) * a.w + bx];
                const uint8_t* pb = &b.p[(size_t)(sy + y) * b.w + sx];
                for (int x = 0; x < bs; ++x) sad += std::abs((int)pa[x] - (int)pb[x]);
            }
            if (best < 0 || sad < best || (sad == best && std::abs(cx + dx) + std::abs(cy + dy) < std::abs(outDx) + std::abs(outDy))) { best = sad; outDx = cx + dx; outDy = cy + dy; }
        }
    return best < 0 ? 1e9f : best / float(bs * bs);
}

// SAD of block at a given integer shift (or a big number when outside)
float sadAt(const Gray& a, const Gray& b, int bx, int by, int bs, int dx, int dy) {
    int sx = bx + dx, sy = by + dy;
    if (sx < 0 || sy < 0 || sx + bs > b.w || sy + bs > b.h) return 1e9f;
    long sad = 0;
    for (int y = 0; y < bs; ++y) {
        const uint8_t* pa = &a.p[(size_t)(by + y) * a.w + bx];
        const uint8_t* pb = &b.p[(size_t)(sy + y) * b.w + sx];
        for (int x = 0; x < bs; ++x) sad += std::abs((int)pa[x] - (int)pb[x]);
    }
    return (float)sad;
}
// Sub-pixel refinement around an integer best match (parabola through the neighbours)
void refine(const Gray& a, const Gray& b, int bx, int by, int bs, int dx, int dy, float& fx, float& fy) {
    float c = sadAt(a, b, bx, by, bs, dx, dy);
    float l = sadAt(a, b, bx, by, bs, dx - 1, dy), r = sadAt(a, b, bx, by, bs, dx + 1, dy);
    float u = sadAt(a, b, bx, by, bs, dx, dy - 1), d = sadAt(a, b, bx, by, bs, dx, dy + 1);
    fx = (float)dx; fy = (float)dy;
    float den = l - 2 * c + r;
    if (l < 1e8f && r < 1e8f && den > 1e-3f) fx += std::clamp(0.5f * (l - r) / den, -0.5f, 0.5f);
    den = u - 2 * c + d;
    if (u < 1e8f && d < 1e8f && den > 1e-3f) fy += std::clamp(0.5f * (u - d) / den, -0.5f, 0.5f);
}

// Texture of a block (blocks of flat sky or wall give unreliable motion)
// (needs detail both across and down, or the match slides along stripes)
float blockTexture(const Gray& a, int bx, int by, int bs) {
    long sh = 0, sv = 0;
    for (int y = 1; y < bs; ++y)
        for (int x = 1; x < bs; ++x) {
            int v = a.p[(size_t)(by + y) * a.w + bx + x];
            sh += std::abs(v - (int)a.p[(size_t)(by + y) * a.w + bx + x - 1]);
            sv += std::abs(v - (int)a.p[(size_t)(by + y - 1) * a.w + bx + x]);
        }
    return std::min(sh, sv) / float(bs * bs);
}

std::mutex g_shakeM;
std::map<std::string, std::shared_ptr<ShakeData>> g_shakes;

std::string cacheName(const std::string& path) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : path) h = (h ^ c) * 1099511628211ull;
    std::error_code ec;
    auto sz = fs::file_size(fs::u8path(path), ec);
    h = (h ^ (uint64_t)sz) * 1099511628211ull;
    char b[32];
    std::snprintf(b, sizeof b, "%016llx.shake", (unsigned long long)h);
    return b;
}

void gaussSmooth(const std::vector<float>& in, std::vector<float>& out, float sigma) {
    int n = (int)in.size();
    out.assign(n, 0);
    int R = std::max(1, (int)std::ceil(sigma * 2.5f));
    std::vector<float> k(2 * R + 1);
    for (int i = -R; i <= R; ++i) k[i + R] = std::exp(-0.5f * i * i / (sigma * sigma));
    for (int i = 0; i < n; ++i) {
        float s = 0, ws = 0;
        for (int j = -R; j <= R; ++j) {
            int q = std::clamp(i + j, 0, n - 1);
            s += in[q] * k[j + R];
            ws += k[j + R];
        }
        out[i] = s / ws;
    }
}

}  // namespace

std::shared_ptr<ShakeData> findShake(const std::string& path) {
    std::lock_guard<std::mutex> l(g_shakeM);
    auto it = g_shakes.find(path);
    return it == g_shakes.end() ? nullptr : it->second;
}

bool ShakeData::correction(double srcT, float strength, float& dx, float& dy, float& rotDeg, float& zoom) {
    if (!ready || x.size() < 2) return false;
    std::lock_guard<std::mutex> l(m_);
    if (std::fabs(cachedStrength_ - strength) > 1e-4f) {
        float sigma = 3 + strength * strength * 40;  // samples
        std::vector<float> sx, sy, sa;
        gaussSmooth(x, sx, sigma);
        gaussSmooth(y, sy, sigma);
        gaussSmooth(a, sa, sigma);
        size_t n = x.size();
        cx_.resize(n); cy_.resize(n); ca_.resize(n);
        float mx = 0, my = 0, ma = 0;
        for (size_t i = 0; i < n; ++i) {
            cx_[i] = (sx[i] - x[i]) / w;
            cy_[i] = (sy[i] - y[i]) / h;
            ca_[i] = sa[i] - a[i];
            mx = std::max(mx, std::fabs(cx_[i]));
            my = std::max(my, std::fabs(cy_[i]));
            ma = std::max(ma, std::fabs(ca_[i]));
        }
        // enough zoom that the moved, rotated frame still covers the canvas (95th percentile, capped)
        std::vector<float> need(n);
        for (size_t i = 0; i < n; ++i) need[i] = 2 * std::max(std::fabs(cx_[i]), std::fabs(cy_[i])) + std::fabs(ca_[i]) * 1.2f;
        std::sort(need.begin(), need.end());
        zoom_ = std::clamp(1.0f + need[(size_t)(n * 0.95)] , 1.0f, 1.35f);
        cachedStrength_ = strength;
    }
    // the frame on screen at srcT is sample floor(srcT * rate): correct exactly that frame
    int n = (int)cx_.size();
    int i0 = std::clamp((int)std::floor((srcT - t0) * rate + 1e-4), 0, n - 1);
    dx = cx_[i0];
    dy = cy_[i0];
    rotDeg = ca_[i0] * 57.29578f;
    zoom = zoom_;
    return true;
}

bool trackPoint(const Clip& c, double srcT, float& x, float& y) {
    const auto& P = c.trackPts;
    if (P.empty()) return false;
    double fi = (srcT - c.trackT0) * c.trackRate;
    int n = (int)P.size();
    if (fi <= 0) { x = P[0].x; y = P[0].y; return true; }
    int i0 = std::min((int)std::floor(fi), n - 1), i1 = std::min(i0 + 1, n - 1);
    float k = (float)std::clamp(fi - i0, 0.0, 1.0);
    x = P[i0].x + (P[i1].x - P[i0].x) * k;
    y = P[i0].y + (P[i1].y - P[i0].y) * k;
    return true;
}

Job::~Job() { cancel_ = true; if (th_.joinable()) th_.join(); }
void Job::reset() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
    cancel_ = false;
    running_ = false;
    finished_ = false;
    progress_ = 0;
    std::lock_guard<std::mutex> l(m_);
    err_.clear();
}

static void runOrThread(std::thread& th, std::function<void()> fn) {
#ifdef __EMSCRIPTEN__
    fn();  // no worker threads in the browser build
#else
    th = std::thread(std::move(fn));
#endif
}

bool Job::startStabilize(const std::string& path, const std::string& cacheDir, std::string& err) {
    if (running_) { err = "Another analysis is running"; return false; }
    reset();
    track_ = false;
    highlights_ = false;
    media_ = path;
    auto sd = std::make_shared<ShakeData>();
    sd->path = path;
    {
        std::lock_guard<std::mutex> l(g_shakeM);
        g_shakes[path] = sd;
    }
    running_ = true;
    runOrThread(th_, [this, sd, path, cacheDir]() {
        std::string cfile = cacheDir.empty() ? "" : (fs::u8path(cacheDir) / cacheName(path)).u8string();
        // cached result?
        if (!cfile.empty()) {
            std::ifstream f(fs::u8path(cfile), std::ios::binary);
            uint32_t n = 0;
            if (f && f.read((char*)&n, 4) && n > 0 && n < 10000000) {
                f.read((char*)&sd->t0, 8); f.read((char*)&sd->rate, 8); f.read((char*)&sd->w, 4); f.read((char*)&sd->h, 4);
                sd->x.resize(n); sd->y.resize(n); sd->a.resize(n);
                f.read((char*)sd->x.data(), n * 4); f.read((char*)sd->y.data(), n * 4); f.read((char*)sd->a.data(), n * 4);
                if (f) { sd->progress = 1; sd->ready = true; progress_ = 1; finished_ = true; running_ = false; return; }
                sd->x.clear(); sd->y.clear(); sd->a.clear();
            }
        }
        MediaItem m;
        m.path = path;
        std::string e;
        if (!probeMedia(m, e) || !m.hasVideo) {
            std::lock_guard<std::mutex> l(m_);
            err_ = e.empty() ? "This file has no video" : e;
            running_ = false;
            finished_ = true;
            return;
        }
        VideoDecoder dec;
        if (!dec.open(path)) {
            std::lock_guard<std::mutex> l(m_);
            err_ = "Could not open the video";
            running_ = false;
            finished_ = true;
            return;
        }
        int W = 192, H = std::max(32, (int)std::lround(192.0 * m.height / std::max(1, m.width))) & ~1;
        double rate = std::clamp(m.fps, 10.0, 60.0);
        int n = std::max(2, (int)(m.duration * rate));
        const double into = 0.3 / rate;  // sample inside each frame, never on its boundary
        Gray prev, cur;
        float X = 0, Y = 0, A = 0;
        std::vector<float> xs, ys, as;
        const int bs = 16, R = 8;
        for (int i = 0; i < n && !cancel_; ++i) {
            const RGBAImage* img = dec.frameAt(i / rate + into, W, H);
            if (!img) break;
            toGray(*img, cur);
            if (i > 0) {
                std::vector<float> dxs, dys;
                std::vector<std::array<float, 4>> vecs;  // px, py, dx, dy
                for (int by = R; by + bs + R <= H; by += bs + 4)
                    for (int bx = R; bx + bs + R <= W; bx += bs + 4) {
                        if (blockTexture(prev, bx, by, bs) < 4) continue;
                        int dx, dy;
                        matchBlock(prev, cur, bx, by, bs, R, 0, 0, dx, dy);
                        float fx, fy;
                        refine(prev, cur, bx, by, bs, dx, dy, fx, fy);
                        dxs.push_back(fx); dys.push_back(fy);
                        vecs.push_back({bx + bs / 2.0f - W / 2.0f, by + bs / 2.0f - H / 2.0f, fx, fy});
                    }
                float mdx = 0, mdy = 0, ang = 0;
                if (dxs.size() >= 4) {
                    auto med = [](std::vector<float> v) { std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
                    mdx = med(dxs); mdy = med(dys);
                    // rotation: only when most of the picture agrees on it (moving subjects fake a turn)
                    double num = 0, den = 0;
                    int inl = 0;
                    for (auto& v : vecs) {
                        float rx = v[2] - mdx, ry = v[3] - mdy;
                        if (std::fabs(rx) > 2 || std::fabs(ry) > 2) continue;  // moving subject, not the camera
                        num += v[0] * ry - v[1] * rx;
                        den += v[0] * v[0] + v[1] * v[1];
                        ++inl;
                    }
                    if (den > 0 && inl >= (int)vecs.size() * 2 / 3 && inl >= 12) {
                        double est = num / den;
                        // residual check: does the turn explain the vectors better than no turn?
                        double e0 = 0, e1 = 0;
                        for (auto& v : vecs) {
                            float rx = v[2] - mdx, ry = v[3] - mdy;
                            if (std::fabs(rx) > 2 || std::fabs(ry) > 2) continue;
                            e0 += rx * rx + ry * ry;
                            double px = -est * v[1], py = est * v[0];
                            e1 += (rx - px) * (rx - px) + (ry - py) * (ry - py);
                        }
                        if (e1 < e0 * 0.7) ang = (float)std::clamp(est, -0.03, 0.03);
                    }
                }
                X += mdx; Y += mdy; A += ang;
            }
            xs.push_back(X); ys.push_back(Y); as.push_back(A);
            std::swap(prev, cur);
            progress_ = sd->progress = (i + 1) / float(n);
        }
        if (cancel_) { running_ = false; finished_ = true; return; }
        sd->t0 = 0; sd->rate = rate; sd->w = W; sd->h = H;
        sd->x = std::move(xs); sd->y = std::move(ys); sd->a = std::move(as);
        sd->ready = true;
        if (!cfile.empty() && !sd->x.empty()) {
            std::error_code ec;
            fs::create_directories(fs::u8path(cacheDir), ec);
            std::ofstream f(fs::u8path(cfile), std::ios::binary);
            uint32_t cnt = (uint32_t)sd->x.size();
            f.write((const char*)&cnt, 4); f.write((const char*)&sd->t0, 8); f.write((const char*)&sd->rate, 8);
            f.write((const char*)&sd->w, 4); f.write((const char*)&sd->h, 4);
            f.write((const char*)sd->x.data(), cnt * 4); f.write((const char*)sd->y.data(), cnt * 4); f.write((const char*)sd->a.data(), cnt * 4);
        }
        progress_ = 1;
        finished_ = true;
        running_ = false;
    });
    return true;
}

bool Job::startTrack(const std::string& path, double t0, double t1, float bx, float by, float bw, float bh, std::string& err) {
    if (running_) { err = "Another analysis is running"; return false; }
    reset();
    track_ = true;
    highlights_ = false;
    media_ = path;
    running_ = true;
    runOrThread(th_, [=]() {
        MediaItem m;
        m.path = path;
        std::string e;
        VideoDecoder dec;
        if (!probeMedia(m, e) || !m.hasVideo || !dec.open(path)) {
            std::lock_guard<std::mutex> l(m_);
            err_ = "Could not open the video";
            running_ = false;
            finished_ = true;
            return;
        }
        // analysis size chosen so the template is at most ~64 px wide
        float bwN = std::clamp(bw, 0.02f, 1.0f), bhN = std::clamp(bh, 0.02f, 1.0f);
        int W = std::clamp((int)(64 / bwN), 160, 640) & ~1;
        int H = std::max(32, (int)std::lround((double)W * m.height / std::max(1, m.width))) & ~1;
        int tw = std::max(8, (int)(bwN * W)), th = std::max(8, (int)(bhN * H));  // the whole box (bw, bh are fractions of the picture)
        tw = std::min(tw, 96); th = std::min(th, 96);
        double rate = 15;
        TrackResult out;
        out.t0 = t0;
        out.rate = rate;
        float px = (bx + 1) / 2 * W, py = (by + 1) / 2 * H;  // box centre in analysis px
        float vx = 0, vy = 0;
        Gray g;
        std::vector<float> tmpl;  // mean-removed template
        auto grab = [&](const Gray& img, float cx, float cy, std::vector<float>& t) {
            t.resize((size_t)tw * th);
            float mean = 0;
            for (int y = 0; y < th; ++y)
                for (int x = 0; x < tw; ++x) { float v = img.at((int)(cx - tw / 2 + x), (int)(cy - th / 2 + y)); t[(size_t)y * tw + x] = v; mean += v; }
            mean /= t.size();
            for (auto& v : t) v -= mean;
        };
        int n = std::max(1, (int)((t1 - t0) * rate) + 1);
        for (int i = 0; i < n && !cancel_; ++i) {
            const RGBAImage* img = dec.frameAt(t0 + i / rate + 0.25 / std::max(10.0, m.fps), W, H);
            if (!img) break;
            toGray(*img, g);
            if (i == 0) grab(g, px, py, tmpl);
            else {
                float ex = px + vx, ey = py + vy;
                int R = std::max(10, (int)(std::max(tw, th) * 0.6f));
                float best = 1e30f, bxp = ex, byp = ey;
                std::vector<float> cand;
                auto score = [&](float cx, float cy) {
                    grab(g, cx, cy, cand);
                    float s = 0;
                    for (size_t k = 0; k < cand.size(); ++k) { float d = cand[k] - tmpl[k]; s += d * d; }
                    return s;
                };
                for (int dy = -R; dy <= R; dy += 2)
                    for (int dx = -R; dx <= R; dx += 2) {
                        float s = score(ex + dx, ey + dy);
                        if (s < best) { best = s; bxp = ex + dx; byp = ey + dy; }
                    }
                float cx0 = bxp, cy0 = byp;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        float s = score(cx0 + dx, cy0 + dy);
                        if (s < best) { best = s; bxp = cx0 + dx; byp = cy0 + dy; }
                    }
                vx = (bxp - px) * 0.7f; vy = (byp - py) * 0.7f;
                px = std::clamp(bxp, 0.0f, (float)W); py = std::clamp(byp, 0.0f, (float)H);
                // adapt slowly to changes in look
                std::vector<float> now;
                grab(g, px, py, now);
                for (size_t k = 0; k < tmpl.size(); ++k) tmpl[k] = tmpl[k] * 0.88f + now[k] * 0.12f;
            }
            out.pts.push_back(CurvePt{px / W * 2 - 1, py / H * 2 - 1});
            progress_ = (i + 1) / float(n);
        }
        {
            std::lock_guard<std::mutex> l(m_);
            trackOut_ = std::move(out);
        }
        progress_ = 1;
        finished_ = true;
        running_ = false;
    });
    return true;
}

std::vector<std::pair<double, double>> pickHighlights(const std::vector<float>& score, double winSec, double t0, double target, double segLen) {
    std::vector<std::pair<double, double>> out;
    int n = (int)score.size();
    int L = std::max(1, (int)std::lround(segLen / winSec));
    if (n == 0) return out;
    if (n <= L) { out.emplace_back(t0, t0 + n * winSec); return out; }
    std::vector<float> sum(n - L + 1, 0);
    for (int i = 0; i + L <= n; ++i) for (int k = 0; k < L; ++k) sum[i] += score[i + k];
    std::vector<uint8_t> used(n, 0);
    double total = 0;
    int gap = std::max(1, (int)(1.0 / winSec));
    while (total + segLen * 0.5 < target) {
        int best = -1;
        for (int i = 0; i + L <= n; ++i) {
            bool free = true;
            for (int k = std::max(0, i - gap); k < std::min(n, i + L + gap) && free; ++k) if (used[k]) free = false;
            if (free && (best < 0 || sum[i] > sum[best])) best = i;
        }
        if (best < 0) break;
        for (int k = best; k < best + L; ++k) used[k] = 1;
        out.emplace_back(t0 + best * winSec, t0 + (best + L) * winSec);
        total += segLen;
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool Job::startHighlights(const std::string& path, std::vector<float> peaks, double t0, double t1, double target, std::string& err) {
    if (running_) { err = "Another analysis is running"; return false; }
    reset();
    track_ = false;
    highlights_ = true;
    media_ = path;
    running_ = true;
    runOrThread(th_, [=]() {
        const double win = 0.5;
        int n = std::max(1, (int)((t1 - t0) / win));
        std::vector<float> loud(n, 0), onset(n, 0), mot(n, 0);
        for (int i = 0; i < n; ++i) {  // loudness from the waveform
            int a = (int)((t0 + i * win) * 100), b = (int)((t0 + (i + 1) * win) * 100);
            float s = 0; int c = 0;
            for (int k = std::max(0, a); k < std::min((int)peaks.size(), b); ++k) { s += peaks[k]; ++c; }
            loud[i] = c ? s / c : 0;
        }
        for (int i = 1; i < n; ++i) onset[i] = std::max(0.0f, loud[i] - loud[i - 1]);
        MediaItem m;
        m.path = path;
        std::string e;
        VideoDecoder dec;
        if (probeMedia(m, e) && m.hasVideo && !m.isImage && dec.open(path)) {  // motion: picture change between samples
            Gray prev, cur;
            for (int i = 0; i < n && !cancel_; ++i) {
                const RGBAImage* img = dec.frameAt(t0 + (i + 0.5) * win, 96, 54);
                if (!img) break;
                toGray(*img, cur);
                if (!prev.p.empty() && prev.p.size() == cur.p.size()) {
                    long d = 0;
                    for (size_t k = 0; k < cur.p.size(); ++k) d += std::abs((int)cur.p[k] - (int)prev.p[k]);
                    mot[i] = d / (float)cur.p.size();
                }
                std::swap(prev, cur);
                progress_ = 0.95f * (i + 1) / n;
            }
        }
        auto norm = [](std::vector<float>& v) {
            float mean = 0, sd = 0;
            for (float x : v) mean += x;
            mean /= std::max<size_t>(1, v.size());
            for (float x : v) sd += (x - mean) * (x - mean);
            sd = std::sqrt(sd / std::max<size_t>(1, v.size())) + 1e-6f;
            for (float& x : v) x = (x - mean) / sd;
        };
        norm(loud); norm(onset); norm(mot);
        std::vector<float> score(n);
        for (int i = 0; i < n; ++i) score[i] = 1.0f * loud[i] + 0.6f * onset[i] + 0.8f * mot[i];
        double segLen = target <= 20 ? 2.5 : target <= 40 ? 3.0 : 4.0;
        auto res = pickHighlights(score, win, t0, target, segLen);
        {
            std::lock_guard<std::mutex> l(m_);
            hlOut_ = std::move(res);
        }
        progress_ = 1;
        finished_ = true;
        running_ = false;
    });
    return true;
}

void interpolate(const RGBAImage& a, const RGBAImage& b, float w, RGBAImage& out) {
    out.w = a.w; out.h = a.h;
    out.px.resize(a.px.size());
    if (a.w != b.w || a.h != b.h || a.w < 8) { out.px = w < 0.5f ? a.px : b.px; return; }
    // 1) block motion at quarter size
    RGBAImage dummy;
    int sw = std::max(16, a.w / 4), sh = std::max(16, a.h / 4);
    Gray ga, gb;
    ga.w = gb.w = sw; ga.h = gb.h = sh;
    ga.p.resize((size_t)sw * sh); gb.p.resize((size_t)sw * sh);
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x) {
            size_t s = ((size_t)(y * a.h / sh) * a.w + (x * a.w / sw)) * 4;
            ga.p[(size_t)y * sw + x] = (uint8_t)((a.px[s] * 77 + a.px[s + 1] * 150 + a.px[s + 2] * 29) >> 8);
            gb.p[(size_t)y * sw + x] = (uint8_t)((b.px[s] * 77 + b.px[s + 1] * 150 + b.px[s + 2] * 29) >> 8);
        }
    const int bs = 8, R = 6;
    int nbx = std::max(1, sw / bs), nby = std::max(1, sh / bs);
    std::vector<float> fx((size_t)nbx * nby), fy((size_t)nbx * nby);
    for (int j = 0; j < nby; ++j)
        for (int i = 0; i < nbx; ++i) {
            int bx = std::min(i * bs, sw - bs), by = std::min(j * bs, sh - bs);
            int dx = 0, dy = 0;
            if (bx >= 0 && by >= 0) matchBlock(ga, gb, bx, by, bs, R, 0, 0, dx, dy);
            fx[(size_t)j * nbx + i] = dx * (float)a.w / sw;
            fy[(size_t)j * nbx + i] = dy * (float)a.h / sh;
        }
    // smooth the field a little (3x3 median-ish mean)
    std::vector<float> sfx = fx, sfy = fy;
    for (int j = 0; j < nby; ++j)
        for (int i = 0; i < nbx; ++i) {
            float sx = 0, sy = 0; int c = 0;
            for (int q = -1; q <= 1; ++q)
                for (int r = -1; r <= 1; ++r) {
                    int ii = i + r, jj = j + q;
                    if (ii < 0 || jj < 0 || ii >= nbx || jj >= nby) continue;
                    sx += fx[(size_t)jj * nbx + ii]; sy += fy[(size_t)jj * nbx + ii]; ++c;
                }
            sfx[(size_t)j * nbx + i] = 0.5f * fx[(size_t)j * nbx + i] + 0.5f * sx / c;
            sfy[(size_t)j * nbx + i] = 0.5f * fy[(size_t)j * nbx + i] + 0.5f * sy / c;
        }
    // 2) warp both frames to time w and blend
    float bwx = (float)a.w / nbx, bwy = (float)a.h / nby;
    auto sample = [](const RGBAImage& im, float x, float y, float o[3]) {
        x = std::clamp(x, 0.0f, im.w - 1.001f); y = std::clamp(y, 0.0f, im.h - 1.001f);
        int x0 = (int)x, y0 = (int)y;
        float kx = x - x0, ky = y - y0;
        const uint8_t* p00 = &im.px[((size_t)y0 * im.w + x0) * 4];
        const uint8_t* p10 = p00 + 4;
        const uint8_t* p01 = p00 + (size_t)im.w * 4;
        const uint8_t* p11 = p01 + 4;
        for (int c = 0; c < 3; ++c)
            o[c] = (p00[c] * (1 - kx) + p10[c] * kx) * (1 - ky) + (p01[c] * (1 - kx) + p11[c] * kx) * ky;
    };
    for (int y = 0; y < a.h; ++y) {
        float gy = std::clamp(y / bwy - 0.5f, 0.0f, nby - 1.0f);
        int j0 = (int)gy, j1 = std::min(j0 + 1, nby - 1);
        float ky = gy - j0;
        for (int x = 0; x < a.w; ++x) {
            float gx = std::clamp(x / bwx - 0.5f, 0.0f, nbx - 1.0f);
            int i0 = (int)gx, i1 = std::min(i0 + 1, nbx - 1);
            float kx = gx - i0;
            auto F = [&](const std::vector<float>& f) {
                return (f[(size_t)j0 * nbx + i0] * (1 - kx) + f[(size_t)j0 * nbx + i1] * kx) * (1 - ky) +
                       (f[(size_t)j1 * nbx + i0] * (1 - kx) + f[(size_t)j1 * nbx + i1] * kx) * ky;
            };
            float vx = F(sfx), vy = F(sfy);
            float ca[3], cb[3];
            sample(a, x - vx * w, y - vy * w, ca);
            sample(b, x + vx * (1 - w), y + vy * (1 - w), cb);
            uint8_t* o = &out.px[((size_t)y * a.w + x) * 4];
            for (int c = 0; c < 3; ++c) o[c] = (uint8_t)std::clamp(ca[c] * (1 - w) + cb[c] * w + 0.5f, 0.0f, 255.0f);
            o[3] = 255;
        }
    }
}

}  // namespace motion
