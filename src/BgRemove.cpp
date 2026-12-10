#include "BgRemove.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

#include "Media.h"
#include "miniz.h"
#include "onnxruntime_c_api.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

// ------------------------------------------------------------------ matte registry
static std::mutex g_mx;
static std::map<std::string, std::shared_ptr<Matte>> g_mattes;

std::shared_ptr<Matte> findMatte(const std::string& p) {
    std::lock_guard<std::mutex> l(g_mx);
    auto it = g_mattes.find(p);
    return it == g_mattes.end() ? nullptr : it->second;
}
std::shared_ptr<Matte> createMatte(const std::string& p) {
    std::lock_guard<std::mutex> l(g_mx);
    auto m = std::make_shared<Matte>();
    g_mattes[p] = m;
    return m;
}

float Matte::sample(double t, float u, float v) const {
    if (!ready || frames.empty() || w <= 0) return 1;
    double fi = (t - start) * fps;
    int a = std::clamp((int)std::floor(fi), 0, (int)frames.size() - 1), b = std::min(a + 1, (int)frames.size() - 1);
    float k = (float)std::clamp(fi - a, 0.0, 1.0);
    float x = std::clamp(u * w - 0.5f, 0.0f, (float)w - 1.001f), y = std::clamp(v * h - 0.5f, 0.0f, (float)h - 1.001f);
    int x0 = (int)x, y0 = (int)y;
    float fx = x - x0, fy = y - y0;
    auto px = [&](const std::vector<uint8_t>& f) {
        const uint8_t* r0 = &f[(size_t)y0 * w + x0];
        const uint8_t* r1 = r0 + w;
        float top = r0[0] * (1 - fx) + r0[1] * fx, bot = r1[0] * (1 - fx) + r1[1] * fx;
        return (top * (1 - fy) + bot * fy) / 255.0f;
    };
    float m = px(frames[a]) * (1 - k) + px(frames[b]) * k;
    // tighten the soft edge a little (smoothstep 0.3..0.7)
    m = std::clamp((m - 0.3f) / 0.4f, 0.0f, 1.0f);
    return m * m * (3 - 2 * m);
}

namespace bgr {

static std::string g_modelDir;
void setModelDir(const std::string& d) { g_modelDir = d; }
static std::string modelPath() { return g_modelDir + "/u2netp.onnx"; }

// ------------------------------------------------------------------ ONNX Runtime (loaded on demand)
static const OrtApi* g_ort = nullptr;
static bool g_tried = false;
static std::string g_why;

static const OrtApi* ort() {
    if (g_tried) return g_ort;
    g_tried = true;
#ifdef __EMSCRIPTEN__
    g_why = "Background removal works in the Windows app";
    return nullptr;
#else
    typedef const OrtApiBase*(ORT_API_CALL * GetBase)(void);
    GetBase fn = nullptr;
#ifdef _WIN32
    HMODULE h = LoadLibraryW(L"onnxruntime.dll");
    if (h) fn = (GetBase)(void*)GetProcAddress(h, "OrtGetApiBase");
#else
    void* h = dlopen("libonnxruntime.so", RTLD_NOW);
    if (!h) h = dlopen("libonnxruntime.so.1", RTLD_NOW);
    if (!h) {  // next to the executable
        Dl_info info;
        if (dladdr((void*)&ort, &info) && info.dli_fname) {
            std::string p = (fs::path(info.dli_fname).parent_path() / "libonnxruntime.so.1").string();
            h = dlopen(p.c_str(), RTLD_NOW);
        }
    }
    if (h) fn = (GetBase)dlsym(h, "OrtGetApiBase");
#endif
    if (!fn) { g_why = "The AI runtime (onnxruntime) isn't installed next to FrameByFrame"; return nullptr; }
    // ask for an older API level so any ONNX Runtime from 1.17 on works
    for (int v : {17, 16, 15, 14}) {
        g_ort = fn()->GetApi(v);
        if (g_ort) break;
    }
    if (!g_ort) g_why = "The installed onnxruntime is too old";
    return g_ort;
#endif
}

bool available(std::string* why) {
    if (!ort()) { if (why) *why = g_why; return false; }
    std::error_code ec;
    if (!fs::exists(fs::u8path(modelPath()), ec)) { if (why) *why = "The cut-out model (u2netp.onnx) is missing"; return false; }
    return true;
}

namespace {
struct Session {
    const OrtApi* api = nullptr;
    OrtEnv* env = nullptr;
    OrtSession* s = nullptr;
    OrtMemoryInfo* mem = nullptr;
    std::string inName, outName;
    std::string err;
    bool check(OrtStatus* st) {
        if (!st) return true;
        err = api->GetErrorMessage(st);
        api->ReleaseStatus(st);
        return false;
    }
    bool open(const std::string& model) {
        api = ort();
        if (!api) { err = g_why; return false; }
        if (!check(api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "fbf", &env))) return false;
        OrtSessionOptions* so = nullptr;
        if (!check(api->CreateSessionOptions(&so))) return false;
        api->SetIntraOpNumThreads(so, (int)std::max(1u, std::min(8u, std::thread::hardware_concurrency())));
        api->SetSessionGraphOptimizationLevel(so, ORT_ENABLE_ALL);
#ifdef _WIN32
        std::wstring wp = fs::u8path(model).wstring();
        bool ok = check(api->CreateSession(env, wp.c_str(), so, &s));
#else
        bool ok = check(api->CreateSession(env, model.c_str(), so, &s));
#endif
        api->ReleaseSessionOptions(so);
        if (!ok) return false;
        OrtAllocator* al = nullptr;
        api->GetAllocatorWithDefaultOptions(&al);
        char* n = nullptr;
        if (check(api->SessionGetInputName(s, 0, al, &n)) && n) { inName = n; api->AllocatorFree(al, n); }
        if (check(api->SessionGetOutputName(s, 0, al, &n)) && n) { outName = n; api->AllocatorFree(al, n); }
        return check(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mem));
    }
    // 320x320 RGBA in -> 320x320 mask (0..255) out
    bool run(const uint8_t* rgba, std::vector<uint8_t>& mask) {
        const int S = 320;
        std::vector<float> in((size_t)3 * S * S);
        const float mean[3] = {0.485f, 0.456f, 0.406f}, sd[3] = {0.229f, 0.224f, 0.225f};
        uint8_t mx = 1;
        for (size_t i = 0; i < (size_t)S * S; ++i) mx = std::max({mx, rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]});
        for (int c = 0; c < 3; ++c)
            for (size_t i = 0; i < (size_t)S * S; ++i) in[c * S * S + i] = (rgba[i * 4 + c] / (float)mx - mean[c]) / sd[c];
        int64_t shape[4] = {1, 3, S, S};
        OrtValue* inV = nullptr;
        if (!check(api->CreateTensorWithDataAsOrtValue(mem, in.data(), in.size() * sizeof(float), shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inV))) return false;
        const char* inN[1] = {inName.c_str()};
        const char* outN[1] = {outName.c_str()};
        OrtValue* outV = nullptr;
        bool ok = check(api->Run(s, nullptr, inN, (const OrtValue* const*)&inV, 1, outN, 1, &outV));
        api->ReleaseValue(inV);
        if (!ok) return false;
        float* d = nullptr;
        ok = check(api->GetTensorMutableData(outV, (void**)&d));
        if (ok) {
            float lo = 1e9f, hi = -1e9f;
            for (int i = 0; i < S * S; ++i) { lo = std::min(lo, d[i]); hi = std::max(hi, d[i]); }
            mask.resize((size_t)S * S);
            float k = hi > lo ? 255.0f / (hi - lo) : 0;
            for (int i = 0; i < S * S; ++i) mask[i] = (uint8_t)std::clamp((d[i] - lo) * k, 0.0f, 255.0f);
        }
        api->ReleaseValue(outV);
        return ok;
    }
    ~Session() {
        if (!api) return;
        if (mem) api->ReleaseMemoryInfo(mem);
        if (s) api->ReleaseSession(s);
        if (env) api->ReleaseEnv(env);
    }
};

// matte cache on disk so a project reopens without re-analysing
std::string cacheName(const std::string& media, double t0, double t1) {
    std::error_code ec;
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) { for (size_t i = 0; i < n; ++i) h = (h ^ ((const uint8_t*)p)[i]) * 1099511628211ull; };
    mix(media.data(), media.size());
    uint64_t sz = (uint64_t)fs::file_size(fs::u8path(media), ec);
    mix(&sz, 8);
    mix(&t0, 8);
    mix(&t1, 8);
    char b[40];
    std::snprintf(b, sizeof b, "%016llx.matte", (unsigned long long)h);
    return b;
}
bool loadCache(const std::string& path, Matte& m) {
    std::ifstream f(fs::u8path(path), std::ios::binary);
    if (!f) return false;
    int32_t hd[3];
    double st;
    float fps;
    if (!f.read((char*)hd, sizeof hd) || !f.read((char*)&st, 8) || !f.read((char*)&fps, 4)) return false;
    m.w = hd[0]; m.h = hd[1]; m.start = st; m.fps = fps;
    for (int i = 0; i < hd[2]; ++i) {
        uint32_t n;
        if (!f.read((char*)&n, 4) || n > (1u << 24)) return false;
        std::vector<uint8_t> c(n);
        if (!f.read((char*)c.data(), n)) return false;
        std::vector<uint8_t> raw((size_t)m.w * m.h);
        mz_ulong rl = (mz_ulong)raw.size();
        if (mz_uncompress(raw.data(), &rl, c.data(), n) != MZ_OK) return false;
        m.frames.push_back(std::move(raw));
    }
    return !m.frames.empty();
}
void saveCache(const std::string& path, const Matte& m) {
    std::ofstream f(fs::u8path(path), std::ios::binary);
    int32_t hd[3] = {m.w, m.h, (int32_t)m.frames.size()};
    f.write((const char*)hd, sizeof hd);
    f.write((const char*)&m.start, 8);
    f.write((const char*)&m.fps, 4);
    for (auto& fr : m.frames) {
        mz_ulong n = mz_compressBound((mz_ulong)fr.size());
        std::vector<uint8_t> c(n);
        mz_compress2(c.data(), &n, fr.data(), (mz_ulong)fr.size(), 6);
        uint32_t n32 = (uint32_t)n;
        f.write((const char*)&n32, 4);
        f.write((const char*)c.data(), n);
    }
}
}  // namespace

// ------------------------------------------------------------------ job
Job::~Job() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
}

void Job::reset() {
    if (th_.joinable()) th_.join();
    running_ = finished_ = cancel_ = false;
    std::lock_guard<std::mutex> l(m_);
    err_.clear();
}

bool Job::start(const std::string& media, double t0, double t1, const std::string& cacheDir, std::string& err) {
    if (running_) { err = "Already removing a background"; return false; }
    reset();
    if (!available(&err)) return false;
    media_ = media;
    matte_ = createMatte(media);
    running_ = true;
    std::string cachePath = cacheDir.empty() ? "" : (fs::u8path(cacheDir) / cacheName(media, t0, t1)).u8string();
    std::shared_ptr<Matte> mt = matte_;
    th_ = std::thread([this, media, t0, t1, cachePath, mt]() {
        std::string e;
        if (!cachePath.empty() && loadCache(cachePath, *mt)) {
            mt->progress = 1;
            mt->ready = true;
        } else {
            Session ses;
            if (!ses.open(modelPath())) e = "Couldn't start the AI model: " + ses.err;
            else {
                VideoDecoder dec;
                if (!dec.open(media)) e = "Couldn't read the video";
                else {
                    const int S = 320;
                    mt->w = mt->h = S;
                    mt->fps = 15;
                    mt->start = t0;
                    int n = std::max(1, (int)std::ceil((t1 - t0) * mt->fps) + 1);
                    std::vector<uint8_t> mask;
                    for (int i = 0; i < n && !cancel_; ++i) {
                        const RGBAImage* f = dec.frameAt(t0 + i / mt->fps, S, S);
                        if (!f || !ses.run(f->px.data(), mask)) {
                            if (!f) mask.assign((size_t)S * S, 255);
                            else { e = "The AI model failed: " + ses.err; break; }
                        }
                        mt->frames.push_back(mask);
                        mt->progress = (i + 1) / (float)n;
                    }
                    if (cancel_) e = "Cancelled";
                    else if (e.empty()) {
                        mt->ready = true;
                        if (!cachePath.empty()) {
                            std::error_code ec;
                            fs::create_directories(fs::u8path(cachePath).parent_path(), ec);
                            saveCache(cachePath, *mt);
                        }
                    }
                }
            }
        }
        {
            std::lock_guard<std::mutex> l(m_);
            err_ = e;
        }
        finished_ = true;
        running_ = false;
    });
    return true;
}

}  // namespace bgr
