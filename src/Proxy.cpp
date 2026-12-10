// FrameByFrame - proxy media: small editing copies of big videos for smooth preview (exports use originals)
#include "Proxy.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <thread>

#include "Media.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace fs = std::filesystem;

namespace proxy {
namespace {
// never destroyed: the worker thread may still be waiting on them while the program exits
std::mutex& g_m = *new std::mutex;
std::condition_variable& g_cv = *new std::condition_variable;
std::string& g_dir = *new std::string;
std::deque<std::string>& g_queue = *new std::deque<std::string>;
std::map<std::string, float>& g_status = *new std::map<std::string, float>;  // path -> progress (2 = ready)
std::map<std::string, std::string>& g_ready = *new std::map<std::string, std::string>;
std::atomic<int> g_gen{0};
std::atomic<bool> g_busy{false};
std::thread g_worker;
bool g_started = false;

std::string proxyFile(const std::string& path) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : path) h = (h ^ c) * 1099511628211ull;
    std::error_code ec;
    h = (h ^ (uint64_t)fs::file_size(fs::u8path(path), ec)) * 1099511628211ull;
    char b[40];
    std::snprintf(b, sizeof b, "%016llx-540p.mp4", (unsigned long long)h);
    return (fs::u8path(g_dir) / b).u8string();
}

bool encode(const std::string& src, const std::string& dst) {
#ifdef __EMSCRIPTEN__
    (void)src; (void)dst;
    return false;
#else
    MediaItem m;
    m.path = src;
    std::string err;
    if (!probeMedia(m, err) || !m.hasVideo || m.isImage) return false;
    VideoDecoder dec;
    if (!dec.open(src)) return false;
    int H = std::min(540, m.height) & ~1, W = (int)std::lround((double)H * m.width / std::max(1, m.height)) & ~1;
    double fps = std::clamp(m.fps, 10.0, 60.0);
    int n = std::max(1, (int)(m.duration * fps));
    std::string part = dst + ".part";
    AVFormatContext* oc = nullptr;
    avformat_alloc_output_context2(&oc, nullptr, "mp4", part.c_str());
    if (!oc) return false;
    const AVCodec* codec = avcodec_find_encoder_by_name("libx264");
    if (!codec) codec = avcodec_find_encoder(AV_CODEC_ID_MPEG4);
    if (!codec) { avformat_free_context(oc); return false; }
    AVStream* st = avformat_new_stream(oc, nullptr);
    AVCodecContext* enc = avcodec_alloc_context3(codec);
    enc->width = W; enc->height = H;
    enc->pix_fmt = AV_PIX_FMT_YUV420P;
    int fr = (int)std::lround(fps * 1000);
    enc->time_base = AVRational{1000, fr};
    enc->framerate = AVRational{fr, 1000};
    enc->gop_size = 10;  // frequent keyframes: fast scrubbing
    enc->max_b_frames = 0;
    if (oc->oformat->flags & AVFMT_GLOBALHEADER) enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (std::string(codec->name) == "libx264") {
        av_opt_set(enc->priv_data, "preset", "veryfast", 0);
        av_opt_set(enc->priv_data, "tune", "fastdecode", 0);
        av_opt_set(enc->priv_data, "crf", "26", 0);
    } else enc->bit_rate = 2500000;
    bool ok = avcodec_open2(enc, codec, nullptr) >= 0;
    if (ok) {
        avcodec_parameters_from_context(st->codecpar, enc);
        st->time_base = enc->time_base;
        ok = avio_open(&oc->pb, part.c_str(), AVIO_FLAG_WRITE) >= 0 && avformat_write_header(oc, nullptr) >= 0;
    }
    SwsContext* sws = sws_getContext(W, H, AV_PIX_FMT_RGBA, W, H, AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
    AVFrame* fr2 = av_frame_alloc();
    fr2->format = AV_PIX_FMT_YUV420P; fr2->width = W; fr2->height = H;
    av_frame_get_buffer(fr2, 0);
    AVPacket* pkt = av_packet_alloc();
    auto drain = [&]() {
        while (avcodec_receive_packet(enc, pkt) >= 0) {
            av_packet_rescale_ts(pkt, enc->time_base, st->time_base);
            pkt->stream_index = st->index;
            av_interleaved_write_frame(oc, pkt);
        }
    };
    for (int i = 0; ok && i < n; ++i) {
        const RGBAImage* img = dec.frameAt((i + 0.25) / fps, W, H);
        if (!img || img->w != W || img->h != H) break;
        av_frame_make_writable(fr2);
        const uint8_t* srcp[1] = {img->px.data()};
        int srcs[1] = {W * 4};
        sws_scale(sws, srcp, srcs, 0, H, fr2->data, fr2->linesize);
        fr2->pts = i;
        if (avcodec_send_frame(enc, fr2) < 0) { ok = false; break; }
        drain();
        {
            std::lock_guard<std::mutex> l(g_m);
            g_status[src] = (i + 1) / float(n) * 0.999f;
        }
    }
    if (ok) {
        avcodec_send_frame(enc, nullptr);
        drain();
        av_write_trailer(oc);
    }
    av_packet_free(&pkt);
    av_frame_free(&fr2);
    sws_freeContext(sws);
    avcodec_free_context(&enc);
    if (oc->pb) avio_closep(&oc->pb);
    avformat_free_context(oc);
    std::error_code ec;
    if (ok) fs::rename(fs::u8path(part), fs::u8path(dst), ec);
    else fs::remove(fs::u8path(part), ec);
    return ok && !ec;
#endif
}

void worker() {
    for (;;) {
        std::string path;
        {
            std::unique_lock<std::mutex> l(g_m);
            g_cv.wait(l, [] { return !g_queue.empty(); });
            path = g_queue.front();
            g_queue.pop_front();
        }
        g_busy = true;
        std::string dst = proxyFile(path);
        bool ok = encode(path, dst);
        {
            std::lock_guard<std::mutex> l(g_m);
            if (ok) { g_ready[path] = dst; g_status[path] = 2; }
            else g_status[path] = -2;  // failed: don't retry this session
        }
        if (ok) ++g_gen;
        g_busy = false;
    }
}
}  // namespace

void setCacheDir(const std::string& dir) {
    std::lock_guard<std::mutex> l(g_m);
    g_dir = dir;
}

void request(const std::string& path) {
    std::lock_guard<std::mutex> l(g_m);
    if (g_dir.empty() || g_status.count(path)) return;
    std::error_code ec;
    fs::create_directories(fs::u8path(g_dir), ec);
    std::string f = proxyFile(path);
    if (fs::exists(fs::u8path(f), ec)) { g_ready[path] = f; g_status[path] = 2; ++g_gen; return; }
#ifdef __EMSCRIPTEN__
    g_status[path] = -2;
    return;
#else
    g_status[path] = 0;
    g_queue.push_back(path);
    if (!g_started) { g_started = true; g_worker = std::thread(worker); g_worker.detach(); }
    g_cv.notify_one();
#endif
}

std::string readyPath(const std::string& path) {
    std::lock_guard<std::mutex> l(g_m);
    auto it = g_ready.find(path);
    return it == g_ready.end() ? "" : it->second;
}

float status(const std::string& path) {
    std::lock_guard<std::mutex> l(g_m);
    auto it = g_status.find(path);
    return it == g_status.end() ? -1.0f : it->second;
}

int generation() { return g_gen; }
bool worthIt(int w, int h) { return (long long)w * h > 1280LL * 720; }
bool busy() { return g_busy; }

long long diskUsage() {
    std::lock_guard<std::mutex> l(g_m);
    long long total = 0;
    std::error_code ec;
    if (g_dir.empty() || !fs::is_directory(fs::u8path(g_dir), ec)) return 0;
    for (auto& e : fs::directory_iterator(fs::u8path(g_dir), ec)) total += (long long)e.file_size(ec);
    return total;
}

long long clearAll() {
    long long freed = diskUsage();
    std::lock_guard<std::mutex> l(g_m);
    std::error_code ec;
    for (auto& e : fs::directory_iterator(fs::u8path(g_dir), ec)) {
        std::string n = e.path().filename().u8string();
        bool inUse = false;
        if (g_busy) for (auto& q : g_status) if (q.second >= 0 && q.second < 2 && fs::u8path(proxyFile(q.first)).filename().u8string() + ".part" == n) inUse = true;
        if (!inUse) fs::remove(e.path(), ec);
    }
    for (auto it = g_status.begin(); it != g_status.end();) {
        if (it->second == 2 || it->second == -2) it = g_status.erase(it);
        else ++it;
    }
    g_ready.clear();
    ++g_gen;
    return freed;
}

}  // namespace proxy
