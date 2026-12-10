#include "Render.h"
#include "Motion.h"
#include "BgRemove.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>
#include <map>
#include <memory>
#include <mutex>
#include <cctype>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// ------------------------------------------------------------------ fonts
namespace {
struct FontData {
    std::vector<uint8_t> bytes;
    stbtt_fontinfo info{};
    bool ok = false;
};
FontData g_fonts[4];
FontData g_fallback[2];  // extra letters (DejaVu Sans subset)  // regular, semibold, bold, extrabold

bool readFile(const std::string& path, std::vector<uint8_t>& out);
// custom fonts (any .ttf the user picks), loaded once and shared
std::mutex g_fontMx;
std::vector<std::unique_ptr<FontData>> g_custom;  // id = 4 + index
std::map<std::string, int> g_customIds;

int fontIdFor(const Clip& c) {
    if (c.fontFile.empty()) return std::clamp(c.fontWeight, 0, 3);
    std::lock_guard<std::mutex> l(g_fontMx);
    auto it = g_customIds.find(c.fontFile);
    if (it != g_customIds.end()) return it->second;
    auto f = std::make_unique<FontData>();
    int id = -1;
    if (readFile(c.fontFile, f->bytes) && !f->bytes.empty()) {
        int off = stbtt_GetFontOffsetForIndex(f->bytes.data(), 0);
        if (off >= 0 && stbtt_InitFont(&f->info, f->bytes.data(), off)) f->ok = true;
    }
    if (f->ok) { g_custom.push_back(std::move(f)); id = 4 + (int)g_custom.size() - 1; }
    else id = std::clamp(c.fontWeight, 0, 3);  // unreadable font: fall back to Poppins
    g_customIds[c.fontFile] = id;
    return id;
}
const FontData& fontById(int id) {
    if (id < 4) return g_fonts[std::clamp(id, 0, 3)];
    std::lock_guard<std::mutex> l(g_fontMx);
    return *g_custom[id - 4];
}

// ------------------------------------------------------------------ LUTs (.cube)
struct Lut3D { int n = 0; std::vector<float> d; };  // n*n*n RGB, red fastest
std::mutex g_lutMx;
std::map<std::string, std::shared_ptr<Lut3D>> g_luts;
std::shared_ptr<Lut3D> loadLut(const std::string& path) {
    if (path.empty()) return nullptr;
    std::lock_guard<std::mutex> l(g_lutMx);
    auto it = g_luts.find(path);
    if (it != g_luts.end()) return it->second;
    auto lut = std::make_shared<Lut3D>();
    std::ifstream f(std::filesystem::u8path(path));
    std::string line;
    while (f && std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        if (line.rfind("LUT_3D_SIZE", 0) == 0) { lut->n = std::atoi(line.c_str() + 11); lut->d.reserve((size_t)lut->n * lut->n * lut->n * 3); continue; }
        if (std::isalpha((unsigned char)line[0])) continue;
        float r, g, b;
        if (std::sscanf(line.c_str(), "%f %f %f", &r, &g, &b) == 3) { lut->d.push_back(r); lut->d.push_back(g); lut->d.push_back(b); }
    }
    if (lut->n < 2 || lut->d.size() != (size_t)lut->n * lut->n * lut->n * 3) lut = nullptr;
    g_luts[path] = lut;
    return lut;
}
inline void applyLut(const Lut3D& L, float& r, float& g, float& b, float amt) {
    int n = L.n;
    float fr = r / 255.0f * (n - 1), fg = g / 255.0f * (n - 1), fb = b / 255.0f * (n - 1);
    int r0 = std::min((int)fr, n - 2), g0 = std::min((int)fg, n - 2), b0 = std::min((int)fb, n - 2);
    float dr = fr - r0, dg = fg - g0, db = fb - b0;
    auto at = [&](int x, int y, int z, int ch) { return L.d[(((size_t)z * n + y) * n + x) * 3 + ch]; };
    float out[3];
    for (int ch = 0; ch < 3; ++ch) {
        float c00 = at(r0, g0, b0, ch) * (1 - dr) + at(r0 + 1, g0, b0, ch) * dr;
        float c10 = at(r0, g0 + 1, b0, ch) * (1 - dr) + at(r0 + 1, g0 + 1, b0, ch) * dr;
        float c01 = at(r0, g0, b0 + 1, ch) * (1 - dr) + at(r0 + 1, g0, b0 + 1, ch) * dr;
        float c11 = at(r0, g0 + 1, b0 + 1, ch) * (1 - dr) + at(r0 + 1, g0 + 1, b0 + 1, ch) * dr;
        out[ch] = ((c00 * (1 - dg) + c10 * dg) * (1 - db) + (c01 * (1 - dg) + c11 * dg) * db) * 255.0f;
    }
    r += (std::clamp(out[0], 0.0f, 255.0f) - r) * amt;
    g += (std::clamp(out[1], 0.0f, 255.0f) - g) * amt;
    b += (std::clamp(out[2], 0.0f, 255.0f) - b) * amt;
}

// monotone cubic curve through the points (Fritsch-Carlson) sampled into 256 steps
void curveTable(const std::vector<CurvePt>& pts, float out[256]) {
    std::vector<CurvePt> p = pts;
    std::sort(p.begin(), p.end(), [](const CurvePt& a, const CurvePt& b) { return a.x < b.x; });
    if (p.empty() || p.front().x > 0) p.insert(p.begin(), CurvePt{0, 0});
    if (p.back().x < 1) p.push_back({1, 1});
    size_t n = p.size();
    std::vector<float> m(n, 0), d(n - 1);
    for (size_t i = 0; i + 1 < n; ++i) d[i] = (p[i + 1].y - p[i].y) / std::max(1e-4f, p[i + 1].x - p[i].x);
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (size_t i = 1; i + 1 < n; ++i) m[i] = (d[i - 1] * d[i] <= 0) ? 0 : (d[i - 1] + d[i]) / 2;
    for (size_t i = 0; i + 1 < n; ++i) {
        if (d[i] == 0) { m[i] = m[i + 1] = 0; continue; }
        float a = m[i] / d[i], b = m[i + 1] / d[i], h = a * a + b * b;
        if (h > 9) { float t = 3 / std::sqrt(h); m[i] = t * a * d[i]; m[i + 1] = t * b * d[i]; }
    }
    size_t seg = 0;
    for (int k = 0; k < 256; ++k) {
        float x = k / 255.0f;
        while (seg + 2 < n && x > p[seg + 1].x) ++seg;
        float hgt = std::max(1e-4f, p[seg + 1].x - p[seg].x), t = std::clamp((x - p[seg].x) / hgt, 0.0f, 1.0f);
        float t2 = t * t, t3 = t2 * t;
        float y = (2 * t3 - 3 * t2 + 1) * p[seg].y + (t3 - 2 * t2 + t) * hgt * m[seg] + (-2 * t3 + 3 * t2) * p[seg + 1].y + (t3 - t2) * hgt * m[seg + 1];
        out[k] = std::clamp(y, 0.0f, 1.0f);
    }
}

bool readFile(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return !out.empty();
}

inline float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
inline float smooth(float x) { x = clamp01(x); return x * x * (3 - 2 * x); }
inline float easeOutBack(float x) {
    x = clamp01(x);
    const float c1 = 1.70158f, c3 = c1 + 1;
    return 1 + c3 * std::pow(x - 1, 3) + c1 * std::pow(x - 1, 2);
}

inline void blend(uint8_t* d, float r, float g, float b, float a) {
    if (a <= 0) return;
    if (a >= 1) { d[0] = (uint8_t)r; d[1] = (uint8_t)g; d[2] = (uint8_t)b; d[3] = 255; return; }
    if (d[3] == 255) {  // opaque canvas (the normal case)
        d[0] = (uint8_t)(d[0] + (r - d[0]) * a);
        d[1] = (uint8_t)(d[1] + (g - d[1]) * a);
        d[2] = (uint8_t)(d[2] + (b - d[2]) * a);
        return;
    }
    // see-through canvas (compound clips): proper "over" with straight alpha
    float da = d[3] / 255.0f, oa = a + da * (1 - a);
    if (oa <= 0) return;
    float k = da * (1 - a);
    d[0] = (uint8_t)std::clamp((r * a + d[0] * k) / oa, 0.0f, 255.0f);
    d[1] = (uint8_t)std::clamp((g * a + d[1] * k) / oa, 0.0f, 255.0f);
    d[2] = (uint8_t)std::clamp((b * a + d[2] * k) / oa, 0.0f, 255.0f);
    d[3] = (uint8_t)std::clamp(oa * 255.0f + 0.5f, 0.0f, 255.0f);
}

std::vector<uint32_t> utf8ToCodepoints(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        uint32_t cp;
        int n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
        else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; }
        else if ((c >> 3) == 30) { cp = c & 0x07; n = 4; }
        else { ++i; continue; }
        if (i + n > s.size()) break;
        for (int k = 1; k < n; ++k) cp = (cp << 6) | (s[i + k] & 0x3F);
        out.push_back(cp);
        i += n;
    }
    return out;
}

// ------------------------------------------------------------------ colour look
struct Look {
    uint8_t lr[256], lg[256], lb[256];
    float sat = 1;
    bool identity = true;
    bool hsl = false;
    float hH[8], hS[8], hL[8];
    std::shared_ptr<Lut3D> lut;
    float lutAmt = 1;
};

// 8 colour bands for HSL, by hue angle
static const float kBandHue[8] = {0, 30, 60, 120, 180, 240, 275, 315};
inline void applyHsl(const Look& L, float& r, float& g, float& b) {
    float mx = std::max({r, g, b}), mn = std::min({r, g, b});
    float l = (mx + mn) / 510.0f, dlt = (mx - mn) / 255.0f;
    if (dlt < 0.02f) return;  // grey: nothing to shift
    float s = dlt / (1 - std::fabs(2 * l - 1) + 1e-5f);
    float h;
    if (mx == r) h = 60 * std::fmod((g - b) / 255.0f / dlt + 6, 6.0f);
    else if (mx == g) h = 60 * ((b - r) / 255.0f / dlt + 2);
    else h = 60 * ((r - g) / 255.0f / dlt + 4);
    // weights of the two nearest bands
    float dh = 0, ds = 0, dl = 0;
    for (int i = 0; i < 8; ++i) {
        float c0 = kBandHue[i], c1 = i == 7 ? 360 : kBandHue[i + 1];
        if (h >= c0 && h < c1) {
            float t = (h - c0) / (c1 - c0);
            int j = (i + 1) % 8;
            dh = L.hH[i] * (1 - t) + L.hH[j] * t;
            ds = L.hS[i] * (1 - t) + L.hS[j] * t;
            dl = L.hL[i] * (1 - t) + L.hL[j] * t;
            break;
        }
    }
    h = std::fmod(h + dh * 30 + 360, 360.0f);
    s = std::clamp(s * (1 + ds), 0.0f, 1.0f);
    l = std::clamp(l + dl * 0.25f * s, 0.0f, 1.0f);
    float C = (1 - std::fabs(2 * l - 1)) * s, X = C * (1 - std::fabs(std::fmod(h / 60, 2.0f) - 1)), m = l - C / 2;
    float rr, gg, bb;
    if (h < 60) { rr = C; gg = X; bb = 0; } else if (h < 120) { rr = X; gg = C; bb = 0; } else if (h < 180) { rr = 0; gg = C; bb = X; }
    else if (h < 240) { rr = 0; gg = X; bb = C; } else if (h < 300) { rr = X; gg = 0; bb = C; } else { rr = C; gg = 0; bb = X; }
    r = (rr + m) * 255; g = (gg + m) * 255; b = (bb + m) * 255;
}

Look makeLook(const Clip& c) {
    float br = c.adj.brightness, co = c.adj.contrast, sa = c.adj.saturation, te = c.adj.temperature, lift = 0;
    float s = c.filterStrength;
    switch (c.filter) {
        case FilterPreset::Vivid: sa += 0.35f * s; co += 0.15f * s; break;
        case FilterPreset::Mono: sa -= 1.0f * s; break;
        case FilterPreset::Warm: te += 0.35f * s; sa += 0.05f * s; break;
        case FilterPreset::Cool: te -= 0.35f * s; break;
        case FilterPreset::Vintage: sa -= 0.3f * s; te += 0.25f * s; co -= 0.1f * s; lift += 0.08f * s; break;
        case FilterPreset::Fade: co -= 0.25f * s; lift += 0.12f * s; sa -= 0.1f * s; break;
        case FilterPreset::Noir: sa -= 1.0f * s; co += 0.45f * s; br -= 0.05f * s; break;
        default: break;
    }
    Look L;
    L.identity = br == 0 && co == 0 && sa == 0 && te == 0 && lift == 0;
    L.sat = std::max(0.0f, 1 + sa);
    float cf = std::max(0.0f, 1 + co);
    for (int i = 0; i < 256; ++i) {
        float v = i / 255.0f;
        auto tone = [&](float x, float shift) {
            x += br * 0.35f + shift;
            x = (x - 0.5f) * cf + 0.5f;
            x = lift + x * (1 - lift);
            return (uint8_t)(clamp01(x) * 255.0f + 0.5f);
        };
        L.lr[i] = tone(v, te * 0.10f);
        L.lg[i] = tone(v, te * 0.02f);
        L.lb[i] = tone(v, -te * 0.12f);
    }
    // curves on top of the basic adjustments
    bool anyCurve = false;
    for (int k = 0; k < 4; ++k) anyCurve |= !c.curve[k].empty();
    if (anyCurve) {
        float tm[256], tc[3][256];
        if (!c.curve[0].empty()) curveTable(c.curve[0], tm); else for (int i = 0; i < 256; ++i) tm[i] = i / 255.0f;
        for (int k = 0; k < 3; ++k) { if (!c.curve[k + 1].empty()) curveTable(c.curve[k + 1], tc[k]); else for (int i = 0; i < 256; ++i) tc[k][i] = i / 255.0f; }
        uint8_t* ch[3] = {L.lr, L.lg, L.lb};
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < 256; ++i) {
                float v = tm[ch[k][i]];
                ch[k][i] = (uint8_t)std::lround(tc[k][(int)std::lround(v * 255)] * 255);
            }
        L.identity = false;
    }
    for (int k = 0; k < 8; ++k) {
        L.hH[k] = c.hslHue[k]; L.hS[k] = c.hslSat[k]; L.hL[k] = c.hslLum[k];
        L.hsl |= c.hslHue[k] != 0 || c.hslSat[k] != 0 || c.hslLum[k] != 0;
    }
    if (!c.lutPath.empty()) { L.lut = loadLut(c.lutPath); L.lutAmt = std::clamp(c.lutAmount, 0.0f, 1.0f); }
    if (L.hsl || L.lut) L.identity = false;
    return L;
}

// Everything that changes how a layer's pixels are drawn.
struct LayerFx {
    const Look* look = nullptr;
    BlendMode blend = BlendMode::Normal;
    bool chroma = false;
    float keyCb = 0, keyCr = 0, keyTh = 0, keySoft = 0.05f;
    MaskType mask = MaskType::None;
    float mX = 0, mY = 0, mW = 0.5f, mH = 0.5f, mCos = 1, mSin = 0, mFeather = 0.05f;
    bool mInvert = false;
    float cropL = 0, cropT = 0, cropR = 0, cropB = 0;
    VideoEffect effect = VideoEffect::None;
    float amount = 0;
    uint32_t seed = 0;
    const Matte* matte = nullptr;  // AI cut-out
    double matteT = 0;
    const std::vector<CurvePt>* pen = nullptr;  // pen mask outline
};

// Pen mask: inside test (even-odd) + soft edge from the distance to the outline
inline float penMask(const std::vector<CurvePt>& P, float x, float y, float f) {
    size_t n = P.size();
    if (n < 3) return 1;
    bool in = false;
    float best = 1e9f;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        float xi = P[i].x, yi = P[i].y, xj = P[j].x, yj = P[j].y;
        if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi + 1e-12f) + xi)) in = !in;
        float ex = xj - xi, ey = yj - yi;
        float t = std::clamp(((x - xi) * ex + (y - yi) * ey) / (ex * ex + ey * ey + 1e-12f), 0.0f, 1.0f);
        float dx = x - (xi + ex * t), dy = y - (yi + ey * t);
        best = std::min(best, dx * dx + dy * dy);
    }
    float d = std::sqrt(best) * (in ? 1 : -1);  // + inside
    return smooth(0.5f + d / (2 * f));
}

inline uint32_t hash3(uint32_t x, uint32_t y, uint32_t z) {
    uint32_t h = x * 374761393u + y * 668265263u + z * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

inline float blendChannel(BlendMode m, float s, float d) {
    switch (m) {
        case BlendMode::Multiply: return s * d / 255.0f;
        case BlendMode::Screen: return 255.0f - (255.0f - s) * (255.0f - d) / 255.0f;
        case BlendMode::Overlay: return d < 128 ? 2 * s * d / 255.0f : 255.0f - 2 * (255.0f - s) * (255.0f - d) / 255.0f;
        case BlendMode::Add: return std::min(255.0f, s + d);
        case BlendMode::Darken: return std::min(s, d);
        case BlendMode::Lighten: return std::max(s, d);
        default: return s;
    }
}

inline float maskAlpha(const LayerFx& fx, float nx, float ny) {
    float px = nx - fx.mX, py = ny - fx.mY;
    float rx = px * fx.mCos + py * fx.mSin, ry = -px * fx.mSin + py * fx.mCos;
    float f = std::max(0.002f, fx.mFeather);
    float m = 1;
    switch (fx.mask) {
        case MaskType::Linear: m = clamp01(0.5f - ry / (2 * f)); break;
        case MaskType::Mirror: m = 1 - smooth((std::fabs(ry) - fx.mH + f) / (2 * f)); break;
        case MaskType::Circle: {
            float d = std::sqrt((rx * rx) / (fx.mW * fx.mW + 1e-6f) + (ry * ry) / (fx.mH * fx.mH + 1e-6f));
            m = 1 - smooth((d - 1 + f * 2) / (f * 4));
            break;
        }
        case MaskType::Rectangle: {
            float d = std::max(std::fabs(rx) / (fx.mW + 1e-6f), std::fabs(ry) / (fx.mH + 1e-6f));
            m = 1 - smooth((d - 1 + f * 2) / (f * 4));
            break;
        }
        case MaskType::Pen: m = fx.pen ? penMask(*fx.pen, nx, ny, f) : 1; break;
        default: break;
    }
    return fx.mInvert ? 1 - m : m;
}

// Runs fn(y0, y1) over row bands on several cores (single-threaded on the web).
void parallelRows(int y0, int y1, size_t pixels, const std::function<void(int, int)>& fn) {
#ifdef __EMSCRIPTEN__
    (void)pixels;
    fn(y0, y1);
#else
    static const int cores = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    int rows = y1 - y0;
    if (cores <= 1 || pixels < 120000 || rows < 32) { fn(y0, y1); return; }
    int n = std::min(cores, rows / 16);
    std::vector<std::thread> th;
    th.reserve(n - 1);
    int step = (rows + n - 1) / n;
    for (int i = 1; i < n; ++i) {
        int a = y0 + i * step, b = std::min(y1, a + step);
        if (a < b) th.emplace_back(fn, a, b);
    }
    fn(y0, std::min(y1, y0 + step));
    for (auto& t : th) t.join();
#endif
}

void drawImage(uint8_t* canvas, int cw, int ch, const RGBAImage& img, float cx, float cy, float dw, float dh,
               float rotDeg, float opacity, const LayerFx& fx, const Rect& clip) {
    if (opacity <= 0.001f || dw < 1 || dh < 1 || img.w <= 0) return;
    float rad = rotDeg * 3.14159265f / 180.0f;
    float cs = std::cos(rad), sn = std::sin(rad);
    float hw = dw / 2, hh = dh / 2;
    float ex = std::fabs(hw * cs) + std::fabs(hh * sn), ey = std::fabs(hw * sn) + std::fabs(hh * cs);
    int x0 = std::max((int)std::floor(std::max(clip.x0, cx - ex)), 0);
    int x1 = std::min((int)std::ceil(std::min(clip.x1, cx + ex)), cw);
    int y0 = std::max((int)std::floor(std::max(clip.y0, cy - ey)), 0);
    int y1 = std::min((int)std::ceil(std::min(clip.y1, cy + ey)), ch);
    if (x0 >= x1 || y0 >= y1) return;
    const float sx = img.w / dw, sy = img.h / dh;
    const uint8_t* src = img.px.data();
    const Look& look = *fx.look;
    const bool doSat = std::fabs(look.sat - 1) > 1e-3f;
    const int uMin = (int)(fx.cropL * img.w), uMax = img.w - (int)(fx.cropR * img.w);
    const int vMin = (int)(fx.cropT * img.h), vMax = img.h - (int)(fx.cropB * img.h);
    const bool masked = fx.mask != MaskType::None;
    const float amt = fx.amount;
    const int split = (fx.effect == VideoEffect::RGBSplit || fx.effect == VideoEffect::VHS)
                          ? std::max(1, (int)(img.w * (fx.effect == VideoEffect::VHS ? 0.006f : 0.02f) * amt + 0.5f)) : 0;

    parallelRows(y0, y1, (size_t)(x1 - x0) * (y1 - y0), [&](int ya, int yb) {
        for (int y = ya; y < yb; ++y) {
            float dy = y + 0.5f - cy;
            uint8_t* row = canvas + (size_t)y * cw * 4;
            float scan = (fx.effect == VideoEffect::VHS && (y & 2)) ? 1 - 0.18f * amt : 1.0f;
            for (int x = x0; x < x1; ++x) {
                float dx = x + 0.5f - cx;
                float lx = dx * cs + dy * sn + hw, ly = -dx * sn + dy * cs + hh;
                if (lx < 0 || ly < 0) continue;
                int u = (int)(lx * sx), v = (int)(ly * sy);
                if (u < uMin || v < vMin || u >= uMax || v >= vMax) continue;
                const uint8_t* s = src + ((size_t)v * img.w + u) * 4;
                float a = s[3] * (1.0f / 255.0f) * opacity;
                if (a <= 0) continue;
                float r = s[0], g = s[1], b = s[2];
                if (split) {
                    int ur = std::min(img.w - 1, u + split), ub = std::max(0, u - split);
                    r = src[((size_t)v * img.w + ur) * 4 + 0];
                    b = src[((size_t)v * img.w + ub) * 4 + 2];
                }
                if (fx.chroma) {
                    float cb = -0.1687f * r - 0.3313f * g + 0.5f * b, cr = 0.5f * r - 0.4187f * g - 0.0813f * b;
                    float d = std::sqrt((cb - fx.keyCb) * (cb - fx.keyCb) + (cr - fx.keyCr) * (cr - fx.keyCr)) / 255.0f;
                    float k = clamp01((d - fx.keyTh) / fx.keySoft);
                    if (k < 1) {  // reduce colour spill on semi-transparent edges
                        float l = 0.299f * r + 0.587f * g + 0.114f * b;
                        r = l + (r - l) * k; g = l + (g - l) * k; b = l + (b - l) * k;
                    }
                    a *= k;
                    if (a <= 0.002f) continue;
                }
                if (masked) {
                    a *= maskAlpha(fx, (u + 0.5f) / img.w * 2 - 1, (v + 0.5f) / img.h * 2 - 1);
                    if (a <= 0.002f) continue;
                }
                if (fx.matte) {
                    a *= fx.matte->sample(fx.matteT, (u + 0.5f) / img.w, (v + 0.5f) / img.h);
                    if (a <= 0.002f) continue;
                }
                if (!look.identity) {
                    r = look.lr[(int)r]; g = look.lg[(int)g]; b = look.lb[(int)b];
                    if (doSat) {
                        float l = 0.299f * r + 0.587f * g + 0.114f * b;
                        r = std::clamp(l + (r - l) * look.sat, 0.0f, 255.0f);
                        g = std::clamp(l + (g - l) * look.sat, 0.0f, 255.0f);
                        b = std::clamp(l + (b - l) * look.sat, 0.0f, 255.0f);
                    }
                    if (look.hsl) applyHsl(look, r, g, b);
                    if (look.lut) applyLut(*look.lut, r, g, b, look.lutAmt);
                }
                switch (fx.effect) {
                    case VideoEffect::Vignette: {
                        float nx = (u + 0.5f) / img.w * 2 - 1, ny = (v + 0.5f) / img.h * 2 - 1;
                        float vg = 1 - amt * smooth((nx * nx + ny * ny - 0.35f) / 1.3f);
                        r *= vg; g *= vg; b *= vg;
                        break;
                    }
                    case VideoEffect::Grain:
                    case VideoEffect::VHS: {
                        float n = ((hash3(x, y, fx.seed) & 255) - 127.5f) * amt * (fx.effect == VideoEffect::Grain ? 0.45f : 0.2f);
                        r = std::clamp(r * scan + n, 0.0f, 255.0f);
                        g = std::clamp(g * scan + n, 0.0f, 255.0f);
                        b = std::clamp(b * scan + n, 0.0f, 255.0f);
                        break;
                    }
                    default: break;
                }
                uint8_t* d = row + x * 4;
                if (fx.blend != BlendMode::Normal) {
                    r = blendChannel(fx.blend, r, d[0]);
                    g = blendChannel(fx.blend, g, d[1]);
                    b = blendChannel(fx.blend, b, d[2]);
                }
                blend(d, r, g, b, a);
            }
        }
    });
}

void boxBlur(RGBAImage& img, int radius) {
    if (radius < 1) return;
    std::vector<uint8_t> tmp(img.px.size());
    int w = img.w, h = img.h;
    auto pass = [&](const uint8_t* in, uint8_t* out, bool horiz) {
        int len = horiz ? w : h, lines = horiz ? h : w;
        for (int l = 0; l < lines; ++l) {
            int sum[4] = {0, 0, 0, 0};
            auto at = [&](int i) -> const uint8_t* {
                i = std::clamp(i, 0, len - 1);
                return horiz ? in + ((size_t)l * w + i) * 4 : in + ((size_t)i * w + l) * 4;
            };
            for (int i = -radius; i <= radius; ++i)
                for (int c = 0; c < 4; ++c) sum[c] += at(i)[c];
            int div = radius * 2 + 1;
            for (int i = 0; i < len; ++i) {
                uint8_t* o = horiz ? out + ((size_t)l * w + i) * 4 : out + ((size_t)i * w + l) * 4;
                for (int c = 0; c < 4; ++c) o[c] = (uint8_t)(sum[c] / div);
                const uint8_t* add = at(i + radius + 1);
                const uint8_t* sub = at(i - radius);
                for (int c = 0; c < 4; ++c) sum[c] += add[c] - sub[c];
            }
        }
    };
    pass(img.px.data(), tmp.data(), true);
    pass(tmp.data(), img.px.data(), false);
    pass(img.px.data(), tmp.data(), true);
    pass(tmp.data(), img.px.data(), false);
}

LayerFx makeFx(const Clip& c, const Look& look, double t) {
    LayerFx fx;
    fx.look = &look;
    fx.blend = c.blend;
    fx.chroma = c.chroma;
    if (c.chroma) {
        float r = c.chromaColor & 255, g = (c.chromaColor >> 8) & 255, b = (c.chromaColor >> 16) & 255;
        fx.keyCb = -0.1687f * r - 0.3313f * g + 0.5f * b;
        fx.keyCr = 0.5f * r - 0.4187f * g - 0.0813f * b;
        fx.keyTh = c.chromaStrength * 0.45f;
        fx.keySoft = std::max(0.005f, c.chromaSoft * 0.3f);
    }
    fx.mask = c.mask;
    fx.mX = c.maskX; fx.mY = c.maskY; fx.mW = std::max(0.01f, c.maskW); fx.mH = std::max(0.01f, c.maskH);
    float mr = c.maskRot * 3.14159265f / 180.0f;
    fx.mCos = std::cos(mr); fx.mSin = std::sin(mr);
    fx.mFeather = c.maskFeather;
    fx.mInvert = c.maskInvert;
    if (c.mask == MaskType::Pen) fx.pen = &c.maskPts;
    fx.cropL = std::clamp(c.cropL, 0.0f, 0.95f); fx.cropR = std::clamp(c.cropR, 0.0f, 0.95f - fx.cropL);
    fx.cropT = std::clamp(c.cropT, 0.0f, 0.95f); fx.cropB = std::clamp(c.cropB, 0.0f, 0.95f - fx.cropT);
    fx.effect = c.effect;
    fx.amount = std::clamp(c.effectAmount, 0.0f, 1.0f);
    fx.seed = (uint32_t)(t * 30.0) * 2654435761u + 17;
    return fx;
}
}  // namespace

bool loadTextFonts(const std::string& dir) {
    const char* fb[2] = {"DejaVuSans-Extra.ttf", "DejaVuSans-Extra-Bold.ttf"};
    for (int i = 0; i < 2; ++i) {
        FontData& f = g_fallback[i];
        if (!f.ok && readFile(dir + "/" + fb[i], f.bytes) && stbtt_InitFont(&f.info, f.bytes.data(), stbtt_GetFontOffsetForIndex(f.bytes.data(), 0))) f.ok = true;
    }
    const char* files[4] = {"Poppins-Regular.ttf", "Poppins-SemiBold.ttf", "Poppins-Bold.ttf", "Poppins-ExtraBold.ttf"};
    bool any = false;
    for (int i = 0; i < 4; ++i) {
        FontData& f = g_fonts[i];
        if (f.ok) { any = true; continue; }
        if (readFile(dir + "/" + files[i], f.bytes) &&
            stbtt_InitFont(&f.info, f.bytes.data(), stbtt_GetFontOffsetForIndex(f.bytes.data(), 0))) {
            f.ok = true;
            any = true;
        }
    }
    // fall back to any loaded weight
    for (int i = 0; i < 4; ++i)
        if (!g_fonts[i].ok)
            for (int j = 0; j < 4; ++j)
                if (g_fonts[j].ok) { g_fonts[i].info = g_fonts[j].info; g_fonts[i].ok = true; break; }
    return any;
}

void applyClipLook(const Clip& c, RGBAImage& img) {
    Look look = makeLook(c);
    RGBAImage src = img;
    std::fill(img.px.begin(), img.px.end(), 0);
    for (size_t i = 3; i < img.px.size(); i += 4) img.px[i] = 255;
    LayerFx fx = makeFx(c, look, 0);
    if (c.effect == VideoEffect::Blur) boxBlur(src, std::max(1, (int)(c.effectAmount * src.w / 45.0f)));
    drawImage(img.px.data(), img.w, img.h, src, img.w / 2.0f, img.h / 2.0f, (float)img.w, (float)img.h, 0, 1, fx,
              Rect{0, 0, (float)img.w, (float)img.h});
}

float clipFadeFactor(const Clip& c, double localT) {
    float f = 1;
    double dur = c.duration();
    if (c.fadeIn > 0) f *= clamp01((float)(localT / c.fadeIn));
    if (c.fadeOut > 0) f *= clamp01((float)((dur - localT) / c.fadeOut));
    return f;
}

// ------------------------------------------------------------------ text
const TextRenderer::Glyph& TextRenderer::glyph(int weight, int px, uint32_t cp) {
    uint64_t key = ((uint64_t)weight << 48) | ((uint64_t)px << 32) | cp;
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second;
    if (cache_.size() > 4000) cache_.clear();
    Glyph g;
    const FontData* fp = &fontById(weight);
    // letters Poppins lacks (Yoruba, Hausa, Igbo, Vietnamese...) come from the DejaVu fallback
    if (fp->ok && stbtt_FindGlyphIndex(&fp->info, (int)cp) == 0) {
        const FontData& fb = g_fallback[weight >= 2 ? 1 : 0].ok ? g_fallback[weight >= 2 ? 1 : 0] : g_fallback[0];
        if (fb.ok && stbtt_FindGlyphIndex(&fb.info, (int)cp) != 0) fp = &fb;
    }
    const FontData& f = *fp;
    if (f.ok) {
        float scale = stbtt_ScaleForPixelHeight(&f.info, (float)px);
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&f.info, (int)cp, &adv, &lsb);
        g.adv = adv * scale;
        unsigned char* bmp = stbtt_GetCodepointBitmap(&f.info, scale, scale, (int)cp, &g.w, &g.h, &g.xoff, &g.yoff);
        if (bmp) {
            g.bmp.assign(bmp, bmp + (size_t)g.w * g.h);
            stbtt_FreeBitmap(bmp, nullptr);
        }
    }
    return cache_.emplace(key, std::move(g)).first->second;
}

TextRenderer::Layout TextRenderer::layout(const Clip& c, float pxScale) {
    Layout L;
    L.weight = fontIdFor(c);
    L.px = std::max(4, (int)std::lround(c.fontSize * pxScale * c.scale));
    std::vector<uint32_t> cps = utf8ToCodepoints(c.text.empty() ? std::string(" ") : c.text);
    L.lines.emplace_back();
    for (uint32_t cp : cps) {
        if (cp == '\n') L.lines.emplace_back();
        else if (cp != '\r') L.lines.back().push_back(cp);
    }
    const FontData& f = fontById(L.weight);
    if (!f.ok) return L;
    L.scale = stbtt_ScaleForPixelHeight(&f.info, (float)L.px);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&f.info, &asc, &desc, &gap);
    L.ascent = asc * L.scale;
    L.lineH = (asc - desc + gap) * L.scale;
    for (auto& line : L.lines) {
        float w = 0;
        for (size_t i = 0; i < line.size(); ++i) {
            w += glyph(L.weight, L.px, line[i]).adv;
            if (i + 1 < line.size()) w += stbtt_GetCodepointKernAdvance(&f.info, (int)line[i], (int)line[i + 1]) * L.scale;
        }
        L.widths.push_back(w);
    }
    return L;
}

Rect TextRenderer::bounds(const Clip& c, int cw, int ch, float pxScale) {
    Layout L = layout(c, pxScale);
    float maxW = 0;
    for (float w : L.widths) maxW = std::max(maxW, w);
    float totalH = L.lineH * L.lines.size();
    float cx = cw * 0.5f + c.posX * cw * 0.5f, cy = ch * 0.5f + c.posY * ch * 0.5f;
    float pad = L.px * 0.25f;
    return {cx - maxW / 2 - pad, cy - totalH / 2 - pad, cx + maxW / 2 + pad, cy + totalH / 2 + pad};
}

// Index of the word being spoken at localT (-1 before the first). Uses the stored word timings,
// or spreads the words evenly when the text was edited and the counts no longer match.
static int countWords(const std::vector<uint32_t>& cps) {
    int n = 0;
    bool in = false;
    for (uint32_t cp : cps) { bool sp = cp == ' ' || cp == '\n' || cp == '\t'; if (!sp && !in) ++n; in = !sp; }
    return n;
}
static std::vector<WordTime> wordTimes(const Clip& c, int nWords) {
    if ((int)c.words.size() == nWords) return c.words;
    std::vector<WordTime> w(nWords);
    double d = std::max(0.1, c.duration());
    for (int i = 0; i < nWords; ++i) { w[i].t0 = (float)(d * i / nWords); w[i].t1 = (float)(d * (i + 1) / nWords); }
    return w;
}

static void fillRoundRect(uint8_t* canvas, int cw, int ch, float x0, float y0, float x1, float y1, float r, uint32_t abgr, float alpha) {
    float cr = abgr & 255, cg = (abgr >> 8) & 255, cb = (abgr >> 16) & 255;
    float ca = ((abgr >> 24) & 255) / 255.0f * alpha;
    r = std::min(r, std::min(x1 - x0, y1 - y0) * 0.5f);
    int ix0 = std::max(0, (int)std::floor(x0)), ix1 = std::min(cw, (int)std::ceil(x1));
    int iy0 = std::max(0, (int)std::floor(y0)), iy1 = std::min(ch, (int)std::ceil(y1));
    for (int y = iy0; y < iy1; ++y)
        for (int x = ix0; x < ix1; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float dx = std::max({x0 + r - px, 0.0f, px - (x1 - r)}), dy = std::max({y0 + r - py, 0.0f, py - (y1 - r)});
            float dist = std::sqrt(dx * dx + dy * dy) - r;
            float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0) blend(canvas + ((size_t)y * cw + x) * 4, cr, cg, cb, ca * cov);
        }
}

void TextRenderer::draw(uint8_t* canvas, int cw, int ch, const Clip& c, double localT, float opacity, float pxScale) {
    int activeWord = -1;
    float wordAge = 1;  // seconds since the active word started
    if (c.wordFx != WordFx::None) {
        std::vector<uint32_t> cps = utf8ToCodepoints(c.text);
        int n = countWords(cps);
        auto wt = wordTimes(c, n);
        for (int i = 0; i < n; ++i)
            if (localT >= wt[i].t0 - 0.03) { activeWord = i; wordAge = (float)(localT - wt[i].t0); }
        if (c.wordFx == WordFx::OneWord) {  // show only the word being spoken, popping in
            int idx = std::max(0, activeWord);
            int k = -1;
            bool in = false;
            std::string word;
            std::vector<uint32_t> cur;
            for (uint32_t cp : cps) {
                bool sp = cp == ' ' || cp == '\n' || cp == '\t';
                if (!sp && !in) ++k;
                in = !sp;
                if (k == idx && !sp) cur.push_back(cp);
            }
            for (uint32_t cp : cur) {  // back to utf-8
                if (cp < 0x80) word += (char)cp;
                else if (cp < 0x800) { word += (char)(0xC0 | (cp >> 6)); word += (char)(0x80 | (cp & 63)); }
                else if (cp < 0x10000) { word += (char)(0xE0 | (cp >> 12)); word += (char)(0x80 | ((cp >> 6) & 63)); word += (char)(0x80 | (cp & 63)); }
                else { word += (char)(0xF0 | (cp >> 18)); word += (char)(0x80 | ((cp >> 12) & 63)); word += (char)(0x80 | ((cp >> 6) & 63)); word += (char)(0x80 | (cp & 63)); }
            }
            Clip w = c;
            w.text = word;
            w.wordFx = WordFx::None;
            w.textAnim = TextAnim::None;
            w.words.clear();
            float pop = activeWord < 0 ? 1.0f : 0.75f + 0.25f * easeOutBack(clamp01(wordAge / 0.18f));
            w.scale *= 1.25f * pop;
            for (auto& kf : w.keyframes) kf.x.scale *= 1.25f * pop;
            draw(canvas, cw, ch, w, localT, opacity, pxScale);
            return;
        }
    }
    Clip cc = c;
    cc.setBase(c.xformAt(localT));
    float alpha = opacity * cc.opacity * clipFadeFactor(c, localT);
    float yOff = 0;
    size_t visible = SIZE_MAX;
    std::vector<uint32_t> all = utf8ToCodepoints(c.text);
    switch (c.textAnim) {
        case TextAnim::Pop: cc.scale *= 0.3f + 0.7f * easeOutBack((float)(localT / 0.35)); break;
        case TextAnim::SlideUp: {
            float e = smooth((float)(localT / 0.45));
            yOff = (1 - e) * 0.06f * ch;
            alpha *= e;
            break;
        }
        case TextAnim::Typewriter: {
            double dur = std::clamp(all.size() * 0.05, 0.3, 2.0);
            visible = (size_t)(all.size() * clamp01((float)(localT / dur)));
            break;
        }
        case TextAnim::Bounce: {
            float x = clamp01((float)(localT / 0.7));
            // ease-out bounce
            float b;
            if (x < 1 / 2.75f) b = 7.5625f * x * x;
            else if (x < 2 / 2.75f) { x -= 1.5f / 2.75f; b = 7.5625f * x * x + 0.75f; }
            else if (x < 2.5f / 2.75f) { x -= 2.25f / 2.75f; b = 7.5625f * x * x + 0.9375f; }
            else { x -= 2.625f / 2.75f; b = 7.5625f * x * x + 0.984375f; }
            yOff = -(1 - b) * 0.12f * ch;
            alpha *= clamp01((float)(localT / 0.15));
            break;
        }
        case TextAnim::WordByWord: {
            size_t words = 0, want = (size_t)(localT / 0.28) + 1;
            visible = 0;
            bool inWord = false;
            for (size_t i = 0; i < all.size(); ++i) {
                bool sp = all[i] == ' ' || all[i] == '\n';
                if (!sp && !inWord) { if (++words > want) break; }
                inWord = !sp;
                visible = i + 1;
            }
            break;
        }
        default: break;
    }
    if (alpha <= 0.001f) return;
    Layout L = layout(cc, pxScale);
    const FontData& f = fontById(L.weight);
    if (!f.ok) return;

    float maxW = 0;
    for (float w : L.widths) maxW = std::max(maxW, w);
    float totalH = L.lineH * L.lines.size();
    float cx = cw * 0.5f + cc.posX * cw * 0.5f, cy = ch * 0.5f + cc.posY * ch * 0.5f + yOff;

    if (c.background) {
        float pad = L.px * 0.25f;
        float ba = ((c.bgColor >> 24) & 255) / 255.0f * alpha;
        float br = c.bgColor & 255, bg = (c.bgColor >> 8) & 255, bb = (c.bgColor >> 16) & 255;
        int x0 = std::max(0, (int)(cx - maxW / 2 - pad)), x1 = std::min(cw, (int)(cx + maxW / 2 + pad));
        int y0 = std::max(0, (int)(cy - totalH / 2 - pad * 0.6f)), y1 = std::min(ch, (int)(cy + totalH / 2 + pad * 0.6f));
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) blend(canvas + ((size_t)y * cw + x) * 4, br, bg, bb, ba);
    }

    // where the active word sits (for the box and the pop)
    float awX0 = 0, awX1 = 0, awY = 0;
    size_t awLine = 0;
    bool awFound = false;
    if (activeWord >= 0) {
        int wi = -1;
        bool in = false;
        float y = cy - totalH / 2;
        for (size_t li = 0; li < L.lines.size() && !awFound; ++li) {
            auto& line = L.lines[li];
            float x = cx - L.widths[li] / 2;
            in = false;
            for (size_t i = 0; i < line.size(); ++i) {
                bool sp = line[i] == ' ' || line[i] == '\t';
                if (!sp && !in) ++wi;
                in = !sp;
                float adv = glyph(L.weight, L.px, line[i]).adv;
                if (wi == activeWord && !sp) {
                    if (!awFound) { awX0 = x; awY = y; awLine = li; awFound = true; }
                    awX1 = x + adv;
                }
                x += adv;
                if (i + 1 < line.size()) x += stbtt_GetCodepointKernAdvance(&f.info, (int)line[i], (int)line[i + 1]) * L.scale;
            }
            if (!awFound) { y += L.lineH; in = false; }
            // a new line also starts a new word
        }
    }
    float pop = clamp01(wordAge / 0.15f);
    if (awFound && c.wordFx == WordFx::Box) {
        float padX = L.px * 0.16f, padY = L.lineH * 0.04f;
        float grow = 0.85f + 0.15f * easeOutBack(pop);
        float mx = (awX0 + awX1) / 2, my = awY + L.lineH / 2, hw = (awX1 - awX0) / 2 + padX, hh = L.lineH / 2 - padY;
        fillRoundRect(canvas, cw, ch, mx - hw * grow, my - hh * grow, mx + hw * grow, my + hh * grow, L.px * 0.18f, c.highlightColor, alpha);
    }
    float hr = c.highlightColor & 255, hg = (c.highlightColor >> 8) & 255, hb = (c.highlightColor >> 16) & 255;
    float fr = c.color & 255, fg = (c.color >> 8) & 255, fb = (c.color >> 16) & 255;
    float fa = ((c.color >> 24) & 255) / 255.0f * alpha;
    float sr = c.strokeColor & 255, sg = (c.strokeColor >> 8) & 255, sb = (c.strokeColor >> 16) & 255;
    float sa = ((c.strokeColor >> 24) & 255) / 255.0f * alpha;
    int strokeR = std::max(1, (int)std::lround(L.px * 0.055f));

    auto drawGlyph = [&](const Glyph& g, int gx, int gy, float r, float gg, float b, float a) {
        for (int y = 0; y < g.h; ++y) {
            int py = gy + y;
            if (py < 0 || py >= ch) continue;
            for (int x = 0; x < g.w; ++x) {
                int pxl = gx + x;
                if (pxl < 0 || pxl >= cw) continue;
                uint8_t cov = g.bmp[(size_t)y * g.w + x];
                if (!cov) continue;
                blend(canvas + ((size_t)py * cw + pxl) * 4, r, gg, b, a * cov / 255.0f);
            }
        }
    };

    for (int pass = c.textShadow ? -1 : (c.stroke ? 0 : 1); pass < 2; ++pass) {
        if (pass == 0 && !c.stroke) continue;
        size_t shown = 0;
        int wi = -1;
        float y = cy - totalH / 2 + L.ascent;
        for (size_t li = 0; li < L.lines.size(); ++li) {
            auto& line = L.lines[li];
            float x = cx - L.widths[li] / 2;
            bool in = false;
            for (size_t i = 0; i < line.size(); ++i) {
                if (shown >= visible) break;
                ++shown;
                bool sp = line[i] == ' ' || line[i] == '\t';
                if (!sp && !in) ++wi;
                in = !sp;
                bool isActive = wi == activeWord && activeWord >= 0;
                float k = 1;
                if (isActive && c.wordFx == WordFx::Scale) k = 1.0f + 0.22f * easeOutBack(pop);
                int gpx = k > 1.001f ? (int)std::lround(L.px * k) : L.px;
                const Glyph& g = glyph(L.weight, gpx, line[i]);
                float gxF = x;
                if (k > 1.001f && awFound) { float mid = (awX0 + awX1) / 2; gxF = mid + (x - mid) * k; }
                if (c.wordFx == WordFx::Scale && awFound && li == awLine && !isActive) {
                    // make room for the grown word: push the rest of the line apart
                    float extra = (awX1 - awX0) * (0.22f * easeOutBack(pop)) * 0.5f;
                    gxF += wi < activeWord ? -extra : extra;
                }
                int gx = (int)std::lround(gxF) + g.xoff, gy = (int)std::lround(y) + g.yoff;
                bool hl = (isActive && (c.wordFx == WordFx::Color || c.wordFx == WordFx::Scale)) ||
                          (c.wordFx == WordFx::Karaoke && activeWord >= 0 && wi <= activeWord);
                float rr = hl ? hr : fr, rg = hl ? hg : fg, rb = hl ? hb : fb;
                if (!g.bmp.empty()) {
                    if (pass == -1) {
                        int so = std::max(2, (int)std::lround(L.px * 0.06f));
                        drawGlyph(g, gx + so, gy + so, 0, 0, 0, alpha * 0.55f);
                        if (c.stroke) drawGlyph(g, gx + so + strokeR, gy + so, 0, 0, 0, alpha * 0.4f);
                    } else if (pass == 0) {
                        for (int k = 0; k < 16; ++k) {
                            float ang = k * 3.14159265f / 8;
                            drawGlyph(g, gx + (int)std::lround(std::cos(ang) * strokeR),
                                      gy + (int)std::lround(std::sin(ang) * strokeR), sr, sg, sb, sa);
                        }
                    } else {
                        drawGlyph(g, gx, gy, rr, rg, rb, fa);
                    }
                }
                x += glyph(L.weight, L.px, line[i]).adv;
                if (i + 1 < line.size()) x += stbtt_GetCodepointKernAdvance(&f.info, (int)line[i], (int)line[i + 1]) * L.scale;
            }
            ++shown;  // newline counts as a character for typewriter
            y += L.lineH;
        }
    }
}

// ------------------------------------------------------------------ compositor
static const Clip* activeClip(const Track& t, double time) {
    for (auto& c : t.clips)
        if (time >= c.start && time < c.end()) return &c;
    return nullptr;
}

static const Clip* previousClip(const Track& t, const Clip& b) {
    const Clip* best = nullptr;
    for (auto& c : t.clips)
        if (c.id != b.id && std::fabs(c.end() - b.start) < 0.05) best = &c;
    return best;
}

// Fill a rectangle of an image from its surroundings (object / watermark removal).
static void inpaintRect(RGBAImage& img, int x0, int y0, int x1, int y1) {
    x0 = std::clamp(x0, 0, img.w); x1 = std::clamp(x1, 0, img.w);
    y0 = std::clamp(y0, 0, img.h); y1 = std::clamp(y1, 0, img.h);
    int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) return;
    // work area = rect + 1px ring of known pixels
    int ax0 = std::max(0, x0 - 1), ay0 = std::max(0, y0 - 1), ax1 = std::min(img.w, x1 + 1), ay1 = std::min(img.h, y1 + 1);
    int aw = ax1 - ax0, ah = ay1 - ay0;
    std::vector<uint8_t> known((size_t)aw * ah, 1);
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) known[(size_t)(y - ay0) * aw + (x - ax0)] = 0;
    // if the rect touches the image border there is no ring there: that's fine, fill from the other sides
    std::vector<std::pair<int, int>> front;
    for (int pass = 0; pass < w + h; ++pass) {
        front.clear();
        for (int y = 0; y < ah; ++y)
            for (int x = 0; x < aw; ++x) {
                if (known[(size_t)y * aw + x]) continue;
                int k = 0;
                for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                    int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && yy >= 0 && xx < aw && yy < ah && known[(size_t)yy * aw + xx]) ++k;
                }
                if (k >= 2) front.emplace_back(x, y);
            }
        if (front.empty()) break;
        for (auto& f : front) {
            float acc[3] = {0, 0, 0}, ws = 0;
            for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
                int xx = f.first + dx, yy = f.second + dy;
                if (xx < 0 || yy < 0 || xx >= aw || yy >= ah || !known[(size_t)yy * aw + xx]) continue;
                float wt = 1.0f / (dx * dx + dy * dy);
                const uint8_t* q = &img.px[((size_t)(yy + ay0) * img.w + xx + ax0) * 4];
                for (int c = 0; c < 3; ++c) acc[c] += q[c] * wt;
                ws += wt;
            }
            uint8_t* o = &img.px[((size_t)(f.second + ay0) * img.w + f.first + ax0) * 4];
            if (ws > 0) for (int c = 0; c < 3; ++c) o[c] = (uint8_t)(acc[c] / ws + 0.5f);
        }
        for (auto& f : front) known[(size_t)f.second * aw + f.first] = 1;
    }
    // soften the filled area so the peel lines disappear
    for (int it = 0; it < 2; ++it)
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                int acc[3] = {0, 0, 0}, n = 0;
                for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
                    int xx = std::clamp(x + dx, 0, img.w - 1), yy = std::clamp(y + dy, 0, img.h - 1);
                    const uint8_t* q = &img.px[((size_t)yy * img.w + xx) * 4];
                    for (int c = 0; c < 3; ++c) acc[c] += q[c];
                    ++n;
                }
                uint8_t* o = &img.px[((size_t)y * img.w + x) * 4];
                for (int c = 0; c < 3; ++c) o[c] = (uint8_t)(acc[c] / n);
            }
}

// Unsharp mask: img + amount * (img - blurred)
static void sharpen(RGBAImage& img, float amount, RGBAImage& tmp) {
    tmp = img;
    boxBlur(tmp, std::max(1, img.w / 600));
    float a = 0.4f + amount * 1.6f;
    for (size_t i = 0; i < img.px.size(); i += 4)
        for (int c = 0; c < 3; ++c) {
            float v = img.px[i + c] + a * (img.px[i + c] - (float)tmp.px[i + c]);
            img.px[i + c] = (uint8_t)std::clamp(v, 0.0f, 255.0f);
        }
}

// Canvas position (posX/posY units) of the object tracked in clip `tc` at timeline time tt.
static bool trackedCanvasPoint(const Project& p, const Clip& tc, double tt, float& nx, float& ny) {
    const MediaItem* m = p.findMedia(tc.mediaId);
    if (!m || m->width <= 0 || tc.trackPts.empty()) return false;
    double local = std::clamp(tt - tc.start, 0.0, tc.duration());
    float x, y;
    if (!motion::trackPoint(tc, tc.sourceTime(local), x, y)) return false;
    XForm xf = tc.xformAt(local);
    float W = (float)p.width, H = (float)p.height;
    float fit = std::min(W / m->width, H / m->height);
    float dw = m->width * fit * xf.scale, dh = m->height * fit * xf.scale;
    float lx = x * dw / 2, ly = y * dh / 2;
    float r = xf.rotation * 3.14159265f / 180.0f, cs = std::cos(r), sn = std::sin(r);
    float px = lx * cs - ly * sn, py = lx * sn + ly * cs;
    nx = (xf.posX * W / 2 + px) / (W / 2);
    ny = (xf.posY * H / 2 + py) / (H / 2);
    return true;
}

// Copy of the project with "follow a tracked object" offsets applied at time t (or null when nobody follows).
static std::unique_ptr<Project> withFollow(const Project& p, double t) {
    bool any = false;
    for (auto& tr : p.tracks) for (auto& c : tr.clips) if (c.followId >= 0) any = true;
    if (!any) return nullptr;
    auto q = std::make_unique<Project>(p);
    for (auto& tr : q->tracks)
        for (auto& c : tr.clips) {
            if (c.followId < 0) continue;
            const Clip* tc = p.findClip(c.followId);
            float ax, ay, bx, by;
            if (!tc || !trackedCanvasPoint(p, *tc, c.followAnchor, ax, ay) || !trackedCanvasPoint(p, *tc, t, bx, by)) continue;
            float ox = bx - ax, oy = by - ay;
            c.posX += ox; c.posY += oy;
            for (auto& k : c.keyframes) { k.x.posX += ox; k.x.posY += oy; }
        }
    return q;
}

Rect Compositor::clipRect(const Project& p0, const Clip& c00, int cw, int ch, double t) {
    auto fp = withFollow(p0, t);
    const Project& p = fp ? *fp : p0;
    const Clip* cf = fp ? fp->findClip(c00.id) : nullptr;
    const Clip& c0 = cf ? *cf : c00;
    Clip c = c0;
    c.setBase(c0.xformAt(t - c0.start));
    const Track* tr = nullptr;
    for (auto& tk : p.tracks)
        for (auto& cc : tk.clips) if (cc.id == c.id) tr = &tk;
    if (tr && tr->type == TrackType::Text) return text_.bounds(c, cw, ch, ch / (float)p.height);
    if (c.nested) {
        int nw = std::max(16, c.nested->width), nh = std::max(16, c.nested->height);
        float fit = std::min(cw / (float)nw, ch / (float)nh);
        float dw = nw * fit * c.scale, dh = nh * fit * c.scale;
        float cx = cw * 0.5f + c.posX * cw * 0.5f, cy = ch * 0.5f + c.posY * ch * 0.5f;
        return {cx - dw / 2 + dw * c.cropL, cy - dh / 2 + dh * c.cropT, cx + dw / 2 - dw * c.cropR, cy + dh / 2 - dh * c.cropB};
    }
    const MediaItem* m = p.findMedia(c.mediaId);
    if (!m || !m->hasVideo) return {};
    float fit = std::min(cw / (float)m->width, ch / (float)m->height);
    float dw = m->width * fit * c.scale, dh = m->height * fit * c.scale;
    float cx = cw * 0.5f + c.posX * cw * 0.5f, cy = ch * 0.5f + c.posY * ch * 0.5f;
    return {cx - dw / 2 + dw * c.cropL, cy - dh / 2 + dh * c.cropT, cx + dw / 2 - dw * c.cropR, cy + dh / 2 - dh * c.cropB};
}

void Compositor::drawVideoClip(const Project& p, uint8_t* canvas, int cw, int ch, const Clip& c, double t, float opMul,
                               float offX, float offY, float extraScale, const Rect& clip, bool fades) {
    if (c.nested) {  // compound clip: render its little timeline, then place it like a video
        double localT = t - c.start;
        XForm xf = c.xformAt(localT);
        double srcT = c.sourceTime(localT);
        NestedState& ns = nested_[c.id];
        if (!ns.comp) ns.comp = std::make_unique<Compositor>();
        int nw = std::max(16, c.nested->width), nh = std::max(16, c.nested->height);
        float fit = std::min(cw / (float)nw, ch / (float)nh);
        float sc = xf.scale * extraScale;
        float dw = nw * fit * sc, dh = nh * fit * sc;
        int rw = std::clamp((int)std::lround(nw * fit), 16, cw * 2), rh = std::clamp((int)std::lround(nh * fit), 16, ch * 2);
        ns.comp->render(*c.nested, srcT, rw, rh, ns.img.px, true);
        ns.img.w = rw; ns.img.h = rh;
        float op = xf.opacity * opMul * (fades ? clipFadeFactor(c, localT) : 1.0f);
        float cx = cw * 0.5f + xf.posX * cw * 0.5f + offX, cy = ch * 0.5f + xf.posY * ch * 0.5f + offY;
        Look look = makeLook(c);
        LayerFx fx = makeFx(c, look, t);
        drawImage(canvas, cw, ch, ns.img, cx, cy, dw, dh, xf.rotation, op, fx, clip);
        return;
    }
    const MediaItem* m = p.findMedia(c.mediaId);
    if (!m || !m->hasVideo || m->width <= 0) return;
    VideoDecoder* dec = pool_.video(*m, c.id);
    if (!dec) return;
    double localT = t - c.start;
    XForm xf = c.xformAt(localT);
    double srcT = std::clamp(c.sourceTime(localT), 0.0, std::max(0.0, m->sourceLimit() - 0.02));
    float amt = std::clamp(c.effectAmount, 0.0f, 1.0f);
    float sc = xf.scale * extraScale, rot = xf.rotation;
    if (c.effect == VideoEffect::Pulse) sc *= 1 + amt * 0.09f * (float)std::fabs(std::sin(localT * 3.14159265 * 2));
    if (c.effect == VideoEffect::Shake) {
        offX += amt * 0.03f * cw * (float)(std::sin(t * 47) + 0.5 * std::sin(t * 91));
        offY += amt * 0.03f * ch * (float)(std::cos(t * 39) + 0.5 * std::sin(t * 73));
        rot += amt * 2.0f * (float)std::sin(t * 31);
        sc *= 1.04f;
    }
    float stabDx = 0, stabDy = 0;
    if (c.stabilize > 0.001f && !c.isStill() && !m->isImage) {
        if (auto sd = motion::findShake(m->path)) {
            float dx, dy, dr, zm;
            if (sd->correction(srcT, c.stabilize, dx, dy, dr, zm)) { sc *= zm; rot += dr; stabDx = dx; stabDy = dy; }
        }
    }
    float fit = std::min(cw / (float)m->width, ch / (float)m->height);
    float dw = m->width * fit * sc, dh = m->height * fit * sc;
    if (stabDx != 0 || stabDy != 0) {  // shift (in picture units) turned with the clip's own rotation
        float r = xf.rotation * 3.14159265f / 180.0f;
        float sx = stabDx * dw, sy = stabDy * dh;
        offX += sx * std::cos(r) - sy * std::sin(r);
        offY += sx * std::sin(r) + sy * std::cos(r);
    }
    int rw = std::clamp((int)std::lround(dw), 2, std::min(cw * 2, std::max(2, m->width)));
    int rh = std::clamp((int)std::lround(dw > 0 ? rw * dh / dw : dh), 2, 8192);
    const RGBAImage* img = nullptr;
    // smooth slow-motion: build the frame between two real frames
    bool slow = false;
    if (c.smoothSlow && !c.isStill() && !c.reversed && !m->isImage && m->fps > 1) {
        float u = (float)std::clamp((srcT - c.in) / std::max(1e-6, c.out - c.in), 0.0, 1.0);
        slow = c.speed * c.rampAt(u) < 0.99;
    }
    if (slow) {
        double fps = m->fps;
        double fi = srcT * fps;
        double f0 = std::floor(fi);
        float w = (float)(fi - f0);
        if (w > 0.03f && w < 0.97f) {
            SlowCache& sc2 = slow_[c.id];
            double t0 = (f0 + 0.3) / fps, t1 = (f0 + 1.3) / fps;
            if (sc2.w != rw || sc2.h != rh) { sc2 = SlowCache(); sc2.w = rw; sc2.h = rh; }
            if (std::fabs(sc2.t1 - t0) < 1e-6) { std::swap(sc2.a, sc2.b); sc2.t0 = sc2.t1; sc2.t1 = -1; }
            if (std::fabs(sc2.t0 - t0) > 1e-6) {
                const RGBAImage* fa = dec->frameAt(t0, rw, rh);
                if (fa) { sc2.a = *fa; sc2.t0 = t0; }
            }
            if (std::fabs(sc2.t1 - t1) > 1e-6) {
                const RGBAImage* fb = dec->frameAt(t1, rw, rh);
                if (fb) { sc2.b = *fb; sc2.t1 = t1; }
            }
            if (std::fabs(sc2.t0 - t0) < 1e-6 && std::fabs(sc2.t1 - t1) < 1e-6) {
                motion::interpolate(sc2.a, sc2.b, w, sc2.out);
                img = &sc2.out;
            }
        }
    }
    dec->hq = c.sharpUp;
    if (!img) img = dec->frameAt(srcT, rw, rh, c.reversed && !c.isStill());
    if (!img) return;
    if (!c.erase.empty() || c.sharpUp) {  // per-frame picture fixes on a private copy
        fixTmp_ = *img;
        for (auto& b : c.erase) {
            float bx = b.x, by = b.y;
            if (b.follow) { float tx2, ty2; if (motion::trackPoint(c, srcT, tx2, ty2)) { bx = tx2; by = ty2; } }
            int x0 = (int)std::floor((bx - b.w + 1) / 2 * fixTmp_.w), x1 = (int)std::ceil((bx + b.w + 1) / 2 * fixTmp_.w);
            int y0 = (int)std::floor((by - b.h + 1) / 2 * fixTmp_.h), y1 = (int)std::ceil((by + b.h + 1) / 2 * fixTmp_.h);
            inpaintRect(fixTmp_, x0, y0, x1, y1);
        }
        if (c.sharpUp) sharpen(fixTmp_, c.sharpAmount, sharpTmp_);
        img = &fixTmp_;
    }
    if (c.effect == VideoEffect::Blur && amt > 0.01f) {
        blurTmp_ = *img;
        boxBlur(blurTmp_, std::max(1, (int)(amt * blurTmp_.w / 70.0f)));
        img = &blurTmp_;
    }
    float op = xf.opacity * opMul * (fades ? clipFadeFactor(c, localT) : 1.0f);
    float cx = cw * 0.5f + xf.posX * cw * 0.5f + offX, cy = ch * 0.5f + xf.posY * ch * 0.5f + offY;
    Look look = makeLook(c);
    LayerFx fx = makeFx(c, look, t);
    std::shared_ptr<Matte> matte;
    if (c.bgRemove) {
        matte = findMatte(m->path);
        if (matte && matte->ready) { fx.matte = matte.get(); fx.matteT = srcT; }
    }
    drawImage(canvas, cw, ch, *img, cx, cy, dw, dh, rot, op, fx, clip);
}

void Compositor::render(const Project& p0, double t, int cw, int ch, std::vector<uint8_t>& out, bool transparent) {
    auto fp = withFollow(p0, t);
    const Project& p = fp ? *fp : p0;
    out.resize((size_t)cw * ch * 4);
    uint8_t bg[4] = {(uint8_t)(p.bgColor & 255), (uint8_t)((p.bgColor >> 8) & 255), (uint8_t)((p.bgColor >> 16) & 255), 255};
    if (transparent) bg[0] = bg[1] = bg[2] = bg[3] = 0;
    for (size_t i = 0; i < (size_t)cw * ch; ++i) std::memcpy(&out[i * 4], bg, 4);
    uint8_t* canvas = out.data();
    Rect full{0, 0, (float)cw, (float)ch};
    float pxScale = ch / (float)p.height;

    for (int ti = (int)p.tracks.size() - 1; ti >= 0; --ti) {
        const Track& tr = p.tracks[ti];
        if (tr.hidden || tr.type == TrackType::Audio) continue;
        const Clip* b = activeClip(tr, t);
        if (!b) continue;
        if (tr.type == TrackType::Text) {
            text_.draw(canvas, cw, ch, *b, t - b->start, 1.0f, pxScale);
            continue;
        }
        if (b->adjustment) {  // re-grade everything drawn so far
            double lt = t - b->start;
            XForm xf = b->xformAt(lt);
            float op = xf.opacity * clipFadeFactor(*b, lt);
            if (op <= 0.001f) continue;
            adjTmp_.w = cw; adjTmp_.h = ch;
            adjTmp_.px.assign(out.begin(), out.end());
            float amt = std::clamp(b->effectAmount, 0.0f, 1.0f);
            if (b->effect == VideoEffect::Blur && amt > 0.01f) boxBlur(adjTmp_, std::max(1, (int)(amt * cw / 70.0f)));
            Look look = makeLook(*b);
            LayerFx fx = makeFx(*b, look, t);
            fx.cropL = fx.cropR = fx.cropT = fx.cropB = 0;
            float offX = 0, offY = 0, sc = 1, rot = 0;
            if (b->effect == VideoEffect::Shake) {
                offX = amt * 0.03f * cw * (float)(std::sin(t * 47) + 0.5 * std::sin(t * 91));
                offY = amt * 0.03f * ch * (float)(std::cos(t * 39) + 0.5 * std::sin(t * 73));
                rot = amt * 2.0f * (float)std::sin(t * 31);
                sc = 1.04f;
            }
            if (b->effect == VideoEffect::Pulse) sc *= 1 + amt * 0.09f * (float)std::fabs(std::sin(lt * 3.14159265 * 2));
            drawImage(canvas, cw, ch, adjTmp_, cw * 0.5f + offX, ch * 0.5f + offY, cw * sc, ch * sc, rot, op, fx, full);
            continue;
        }
        double into = t - b->start;
        double trDur = std::min<double>(b->transitionDur, b->duration());
        const Clip* a = (b->transition != TransitionType::None && into < trDur) ? previousClip(tr, *b) : nullptr;
        if (!a) {
            drawVideoClip(p, canvas, cw, ch, *b, t, 1.0f, 0, 0, 1.0f, full, true);
            continue;
        }
        float k = smooth((float)(into / std::max(0.01, trDur)));
        switch (b->transition) {
            case TransitionType::Dissolve:
                drawVideoClip(p, canvas, cw, ch, *a, t, 1, 0, 0, 1, full, false);
                drawVideoClip(p, canvas, cw, ch, *b, t, k, 0, 0, 1, full, false);
                break;
            case TransitionType::FadeBlack:
                if (k < 0.5f) drawVideoClip(p, canvas, cw, ch, *a, t, 1 - 2 * k, 0, 0, 1, full, false);
                else drawVideoClip(p, canvas, cw, ch, *b, t, 2 * k - 1, 0, 0, 1, full, false);
                break;
            case TransitionType::WipeLeft:
                drawVideoClip(p, canvas, cw, ch, *a, t, 1, 0, 0, 1, full, false);
                drawVideoClip(p, canvas, cw, ch, *b, t, 1, 0, 0, 1, Rect{cw * (1 - k), 0, (float)cw, (float)ch}, false);
                break;
            case TransitionType::WipeRight:
                drawVideoClip(p, canvas, cw, ch, *a, t, 1, 0, 0, 1, full, false);
                drawVideoClip(p, canvas, cw, ch, *b, t, 1, 0, 0, 1, Rect{0, 0, cw * k, (float)ch}, false);
                break;
            case TransitionType::SlideLeft:
                drawVideoClip(p, canvas, cw, ch, *a, t, 1, -k * cw, 0, 1, full, false);
                drawVideoClip(p, canvas, cw, ch, *b, t, 1, (1 - k) * cw, 0, 1, full, false);
                break;
            case TransitionType::SlideUp:
                drawVideoClip(p, canvas, cw, ch, *a, t, 1, 0, -k * ch, 1, full, false);
                drawVideoClip(p, canvas, cw, ch, *b, t, 1, 0, (1 - k) * ch, 1, full, false);
                break;
            case TransitionType::ZoomIn:
                drawVideoClip(p, canvas, cw, ch, *a, t, 1, 0, 0, 1 + 0.3f * k, full, false);
                drawVideoClip(p, canvas, cw, ch, *b, t, k, 0, 0, 0.6f + 0.4f * k, full, false);
                break;
            default:
                drawVideoClip(p, canvas, cw, ch, *b, t, 1, 0, 0, 1, full, true);
        }
    }
}
