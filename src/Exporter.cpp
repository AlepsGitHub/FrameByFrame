#include "Exporter.h"

#include "Pro.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

#include "AudioMixer.h"
#include "Render.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

const char* exportFormatName(ExportFormat f) {
    switch (f) {
        case ExportFormat::MP4_H264: return "MP4 video (H.264) - plays everywhere";
        case ExportFormat::MP4_HEVC: return "MP4 video (H.265) - half the size";
        case ExportFormat::GIF: return "GIF animation";
        case ExportFormat::AudioM4A: return "Audio only - M4A (AAC)";
        case ExportFormat::AudioMP3: return "Audio only - MP3";
        case ExportFormat::AudioWAV: return "Audio only - WAV (lossless)";
        default: return "";
    }
}
const char* exportFormatExt(ExportFormat f) {
    switch (f) {
        case ExportFormat::GIF: return ".gif";
        case ExportFormat::AudioM4A: return ".m4a";
        case ExportFormat::AudioMP3: return ".mp3";
        case ExportFormat::AudioWAV: return ".wav";
        default: return ".mp4";
    }
}

void exportDimensions(const Project& p, int shortSide, int& w, int& h) {
    double ar = p.width / (double)p.height;
    if (ar < 1) { w = shortSide; h = (int)std::lround(shortSide / ar); }
    else { h = shortSide; w = (int)std::lround(shortSide * ar); }
    w &= ~1;
    h &= ~1;
}

namespace {
struct Out {
    AVFormatContext* oc = nullptr;
    AVCodecContext* venc = nullptr;
    AVCodecContext* aenc = nullptr;
    AVStream* vst = nullptr;
    AVStream* ast = nullptr;
    AVFrame* vf = nullptr;
    AVFrame* af = nullptr;
    AVPacket* pkt = nullptr;
    SwsContext* sws = nullptr;
    bool opened = false;
    ~Out() {
        if (sws) sws_freeContext(sws);
        if (vf) av_frame_free(&vf);
        if (af) av_frame_free(&af);
        if (pkt) av_packet_free(&pkt);
        if (venc) avcodec_free_context(&venc);
        if (aenc) avcodec_free_context(&aenc);
        if (oc) {
            if (opened) avio_closep(&oc->pb);
            avformat_free_context(oc);
        }
    }
};

bool encode(Out& o, AVCodecContext* enc, AVStream* st, AVFrame* frame) {
    if (avcodec_send_frame(enc, frame) < 0) return false;
    for (;;) {
        int r = avcodec_receive_packet(enc, o.pkt);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
        if (r < 0) return false;
        av_packet_rescale_ts(o.pkt, enc->time_base, st->time_base);
        o.pkt->stream_index = st->index;
        if (av_interleaved_write_frame(o.oc, o.pkt) < 0) return false;
    }
}
std::vector<AVPixelFormat> pixFormats(const AVCodec* c) {
    std::vector<AVPixelFormat> v;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
    const void* cfg = nullptr;
    int n = 0;
    if (avcodec_get_supported_config(nullptr, c, AV_CODEC_CONFIG_PIX_FORMAT, 0, &cfg, &n) >= 0 && cfg)
        for (int i = 0; i < n; ++i) v.push_back(((const AVPixelFormat*)cfg)[i]);
#else
    if (c->pix_fmts) for (const AVPixelFormat* p = c->pix_fmts; *p != AV_PIX_FMT_NONE; ++p) v.push_back(*p);
#endif
    return v;
}
std::vector<AVSampleFormat> sampleFormats(const AVCodec* c) {
    std::vector<AVSampleFormat> v;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
    const void* cfg = nullptr;
    int n = 0;
    if (avcodec_get_supported_config(nullptr, c, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, &cfg, &n) >= 0 && cfg)
        for (int i = 0; i < n; ++i) v.push_back(((const AVSampleFormat*)cfg)[i]);
#else
    if (c->sample_fmts) for (const AVSampleFormat* p = c->sample_fmts; *p != AV_SAMPLE_FMT_NONE; ++p) v.push_back(*p);
#endif
    return v;
}

// 6x7x6 colour cube palette + ordered dithering for GIF
uint32_t gifPalette(int i) {
    if (i >= 252) return 0xFF000000u;
    int r = i / 42, g = (i / 6) % 7, b = i % 6;
    uint32_t R = r * 255 / 5, G = g * 255 / 6, B = b * 255 / 5;
    return 0xFF000000u | (R << 16) | (G << 8) | B;
}
}  // namespace

class ExportJob {
public:
    bool begin(const Project& p, const ExportSettings& s, std::string& err);
    bool step(int maxFrames, std::string& err);  // true when all frames are done (or failed)
    void finish();
    float progress() const { return totalFrames_ ? (float)i_ / totalFrames_ : 0; }

private:
    Project p_;
    ExportSettings s_;
    Out o_;
    Compositor comp_;
    AudioMixer mixer_;
    std::vector<uint8_t> rgba_;
    std::vector<float> mixBuf_;
    int W_ = 0, H_ = 0, fps_ = 30, aFrameSize_ = 1024;
    int64_t i_ = 0, totalFrames_ = 0, audioSamples_ = 0, totalAudio_ = 0;
    double t0_ = 0;  // start of the exported range
    bool finished_ = false;
};

bool ExportJob::begin(const Project& p, const ExportSettings& sIn, std::string& err) {
    ExportSettings s = sIn;
    if (!pro::unlocked()) {  // free: up to 1080p, H.264 on the processor
        s.shortSide = std::min(s.shortSide, 1080);
        if (s.format == ExportFormat::MP4_HEVC) s.format = ExportFormat::MP4_H264;
        s.hardware = false;
    }
    p_ = p;
    s_ = s;
    double duration = p_.duration();
    if (duration <= 0.01) { err = "Timeline is empty"; return false; }
    t0_ = std::clamp(s.rangeStart, 0.0, duration);
    if (s.rangeEnd > t0_ + 0.01) duration = std::min(duration, s.rangeEnd);
    duration -= t0_;
    if (duration <= 0.01) { err = "The In / Out range is empty"; return false; }
    exportDimensions(p_, s.shortSide, W_, H_);
    fps_ = std::max(1, s.fps);
    Out& o = o_;
    avformat_alloc_output_context2(&o.oc, nullptr, nullptr, s.path.c_str());
    if (!o.oc) avformat_alloc_output_context2(&o.oc, nullptr, "mp4", s.path.c_str());
    if (!o.oc) { err = "Could not create output container"; return false; }

    const ExportFormat fmt = s.format;
    const bool audioOnly = exportIsAudio(fmt), gif = fmt == ExportFormat::GIF;
    if (gif) fps_ = std::min(fps_, 20);
    if (!audioOnly) {
        // encoders to try, best first; a hardware encoder only opens when that graphics card is present
        std::vector<const char*> names;
        if (gif) names = {"gif"};
#ifdef FBF_PRO
        else if (fmt == ExportFormat::MP4_HEVC) {
            if (s.hardware) names = {"hevc_nvenc", "hevc_amf", "hevc_qsv", "hevc_mf"};
            names.push_back("libx265");
        } else {
            if (s.hardware) names = {"h264_nvenc", "h264_amf", "h264_qsv", "h264_mf"};
            names.push_back("libx264");
        }
#else
        else names = {"libx264"};
#endif
        const AVCodec* vc = nullptr;
        int oldLevel = av_log_get_level();
        av_log_set_level(AV_LOG_QUIET);  // hardware encoders that aren't there complain loudly
        for (const char* nm : names) {
            const AVCodec* cand = avcodec_find_encoder_by_name(nm);
            if (!cand) continue;
            AVCodecContext* ctx = avcodec_alloc_context3(cand);
            ctx->width = W_;
            ctx->height = H_;
            ctx->time_base = AVRational{1, fps_};
            ctx->framerate = AVRational{fps_, 1};
            auto pfs = pixFormats(cand);
            AVPixelFormat pf = gif ? AV_PIX_FMT_PAL8 : AV_PIX_FMT_YUV420P;
            if (!gif && !pfs.empty() && std::find(pfs.begin(), pfs.end(), AV_PIX_FMT_YUV420P) == pfs.end())
                pf = std::find(pfs.begin(), pfs.end(), AV_PIX_FMT_NV12) != pfs.end() ? AV_PIX_FMT_NV12 : pfs.front();
            ctx->pix_fmt = pf;
            if (!gif) {
                ctx->gop_size = fps_ * 2;
                ctx->max_b_frames = 2;
                ctx->colorspace = AVCOL_SPC_BT709;
                ctx->color_primaries = AVCOL_PRI_BT709;
                ctx->color_trc = AVCOL_TRC_BT709;
                ctx->color_range = AVCOL_RANGE_MPEG;
            }
            std::string n = nm;
            int64_t br = (int64_t)(W_ * (int64_t)H_ * fps_ * (fmt == ExportFormat::MP4_HEVC ? 0.09 : 0.15) * std::pow(0.88, s.crf - 20));
            if (n == "libx264" || n == "libx265") {
                av_opt_set(ctx->priv_data, "preset", s.preset ? s.preset : "veryfast", 0);
                av_opt_set_double(ctx->priv_data, "crf", s.crf + (n == "libx265" ? 4 : 0), 0);
                if (n == "libx265") av_opt_set(ctx->priv_data, "x265-params", "log-level=error", 0);
            } else if (n.find("nvenc") != std::string::npos) {
                av_opt_set(ctx->priv_data, "preset", "p5", 0);
                av_opt_set(ctx->priv_data, "rc", "vbr", 0);
                av_opt_set_int(ctx->priv_data, "cq", s.crf + 3, 0);
                ctx->bit_rate = 0;
            } else if (n.find("amf") != std::string::npos) {
                av_opt_set(ctx->priv_data, "quality", "quality", 0);
                av_opt_set(ctx->priv_data, "rc", "cqp", 0);
                av_opt_set_int(ctx->priv_data, "qp_i", s.crf + 2, 0);
                av_opt_set_int(ctx->priv_data, "qp_p", s.crf + 4, 0);
            } else if (n.find("qsv") != std::string::npos) {
                ctx->global_quality = s.crf + 3;
            } else if (n.find("_mf") != std::string::npos) {
                ctx->bit_rate = br;
                av_opt_set_int(ctx->priv_data, "hw_encoding", 1, 0);
            }
            if (o.oc->oformat->flags & AVFMT_GLOBALHEADER) ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
            if (avcodec_open2(ctx, cand, nullptr) >= 0) { o.venc = ctx; vc = cand; *s.encoderUsed = nm; break; }
            avcodec_free_context(&ctx);
        }
        av_log_set_level(oldLevel);
        if (!vc) { err = gif ? "GIF export isn't available in this build" : "No video encoder could be opened"; return false; }
        o.vst = avformat_new_stream(o.oc, nullptr);
        avcodec_parameters_from_context(o.vst->codecpar, o.venc);
        if (fmt == ExportFormat::MP4_HEVC) o.vst->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');  // plays on iPhone / Mac
        o.vst->time_base = o.venc->time_base;
    }

    const AVCodec* ac = nullptr;
    if (!gif) {
        if (fmt == ExportFormat::AudioMP3) ac = avcodec_find_encoder_by_name("libmp3lame");
        else if (fmt == ExportFormat::AudioWAV) ac = avcodec_find_encoder(AV_CODEC_ID_PCM_S16LE);
        else ac = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (!ac && fmt == ExportFormat::AudioMP3) { err = "MP3 isn't available in this build - choose M4A"; return false; }
    }
    if (ac) {
        o.ast = avformat_new_stream(o.oc, nullptr);
        o.aenc = avcodec_alloc_context3(ac);
        {
            auto sf = sampleFormats(ac);
            AVSampleFormat want = AV_SAMPLE_FMT_FLTP;
            if (!sf.empty() && std::find(sf.begin(), sf.end(), want) == sf.end()) want = sf.front();
            o.aenc->sample_fmt = want;
        }
        o.aenc->sample_rate = kSampleRate;
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        av_channel_layout_copy(&o.aenc->ch_layout, &stereo);
        o.aenc->bit_rate = fmt == ExportFormat::AudioMP3 ? 256000 : 192000;
        o.aenc->time_base = AVRational{1, kSampleRate};
        if (o.oc->oformat->flags & AVFMT_GLOBALHEADER) o.aenc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        if (avcodec_open2(o.aenc, ac, nullptr) < 0) { avcodec_free_context(&o.aenc); o.ast = nullptr; }
        else {
            avcodec_parameters_from_context(o.ast->codecpar, o.aenc);
            o.ast->time_base = o.aenc->time_base;
        }
    }
    if (!(o.oc->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&o.oc->pb, s.path.c_str(), AVIO_FLAG_WRITE) < 0) { err = "Cannot write to " + s.path; return false; }
        o.opened = true;
    }
    if (avformat_write_header(o.oc, nullptr) < 0) { err = "Could not write file header"; return false; }

    o.pkt = av_packet_alloc();
    if (o.venc) {
        o.vf = av_frame_alloc();
        o.vf->format = o.venc->pix_fmt;
        o.vf->width = W_;
        o.vf->height = H_;
        av_frame_get_buffer(o.vf, 0);
        if (!gif) o.sws = sws_getContext(W_, H_, AV_PIX_FMT_RGBA, W_, H_, o.venc->pix_fmt, SWS_BICUBIC, nullptr, nullptr, nullptr);
    }
    if (o.sws) {
        int* inv; int* tbl; int sr, dr, b, c, sat;
        if (sws_getColorspaceDetails(o.sws, &inv, &sr, &tbl, &dr, &b, &c, &sat) >= 0)
            sws_setColorspaceDetails(o.sws, inv, 1, sws_getCoefficients(SWS_CS_ITU709), 0, b, c, sat);
    }
    if (o.aenc) {
        aFrameSize_ = o.aenc->frame_size > 0 ? o.aenc->frame_size : 1024;
        o.af = av_frame_alloc();
        o.af->format = o.aenc->sample_fmt;
        o.af->nb_samples = aFrameSize_;
        o.af->sample_rate = kSampleRate;
        av_channel_layout_copy(&o.af->ch_layout, &o.aenc->ch_layout);
        av_frame_get_buffer(o.af, 0);
    }
    mixBuf_.resize((size_t)aFrameSize_ * 2);
    if (!o.venc && !o.aenc) { err = "Nothing to export"; return false; }
    totalFrames_ = (int64_t)std::ceil(duration * fps_);
    totalAudio_ = (int64_t)std::ceil(duration * kSampleRate);
    return true;
}

bool ExportJob::step(int maxFrames, std::string& err) {
    Out& o = o_;
    for (int n = 0; n < maxFrames && i_ < totalFrames_; ++n, ++i_) {
        double t = t0_ + i_ / (double)fps_;
        if (o.venc) {
            comp_.render(p_, t, W_, H_, rgba_);
            av_frame_make_writable(o.vf);
            if (o.venc->pix_fmt == AV_PIX_FMT_PAL8) {
                static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
                for (int y = 0; y < H_; ++y) {
                    uint8_t* row = o.vf->data[0] + (size_t)y * o.vf->linesize[0];
                    for (int x = 0; x < W_; ++x) {
                        const uint8_t* q = &rgba_[((size_t)y * W_ + x) * 4];
                        float d = (bayer[y & 3][x & 3] / 16.0f - 0.47f);
                        int r = std::clamp((int)std::lround(q[0] / 255.0f * 5 + d), 0, 5);
                        int g = std::clamp((int)std::lround(q[1] / 255.0f * 6 + d), 0, 6);
                        int b = std::clamp((int)std::lround(q[2] / 255.0f * 5 + d), 0, 5);
                        row[x] = (uint8_t)(r * 42 + g * 6 + b);
                    }
                }
                uint32_t* pal = (uint32_t*)o.vf->data[1];
                for (int k = 0; k < 256; ++k) pal[k] = gifPalette(k);
            } else {
                const uint8_t* src[1] = {rgba_.data()};
                int srcStride[1] = {W_ * 4};
                sws_scale(o.sws, src, srcStride, 0, H_, o.vf->data, o.vf->linesize);
            }
            o.vf->pts = i_;
            if (!encode(o, o.venc, o.vst, o.vf)) { err = "Video encoding failed"; return true; }
        }
        if (o.aenc) {
            int64_t target = std::min(totalAudio_, (int64_t)std::ceil((i_ + 1) * (double)kSampleRate / fps_));
            while (audioSamples_ < target) {
                mixer_.mix(p_, t0_ + audioSamples_ / (double)kSampleRate, aFrameSize_, mixBuf_.data());
                av_frame_make_writable(o.af);
                switch (o.aenc->sample_fmt) {
                    case AV_SAMPLE_FMT_FLTP: {
                        float* L = (float*)o.af->data[0];
                        float* R = (float*)o.af->data[1];
                        for (int k = 0; k < aFrameSize_; ++k) { L[k] = mixBuf_[k * 2]; R[k] = mixBuf_[k * 2 + 1]; }
                        break;
                    }
                    case AV_SAMPLE_FMT_S16P: {
                        int16_t* L = (int16_t*)o.af->data[0];
                        int16_t* R = (int16_t*)o.af->data[1];
                        for (int k = 0; k < aFrameSize_; ++k) { L[k] = (int16_t)(mixBuf_[k * 2] * 32767); R[k] = (int16_t)(mixBuf_[k * 2 + 1] * 32767); }
                        break;
                    }
                    case AV_SAMPLE_FMT_S16: {
                        int16_t* I = (int16_t*)o.af->data[0];
                        for (int k = 0; k < aFrameSize_ * 2; ++k) I[k] = (int16_t)(mixBuf_[k] * 32767);
                        break;
                    }
                    case AV_SAMPLE_FMT_FLT: {
                        float* I = (float*)o.af->data[0];
                        for (int k = 0; k < aFrameSize_ * 2; ++k) I[k] = mixBuf_[k];
                        break;
                    }
                    default: break;
                }
                o.af->pts = audioSamples_;
                if (!encode(o, o.aenc, o.ast, o.af)) { err = "Audio encoding failed"; return true; }
                audioSamples_ += aFrameSize_;
            }
        }
    }
    return i_ >= totalFrames_;
}

void ExportJob::finish() {
    if (finished_ || !o_.oc) return;
    finished_ = true;
    if (o_.venc) encode(o_, o_.venc, o_.vst, nullptr);
    if (o_.aenc) encode(o_, o_.aenc, o_.ast, nullptr);
    av_write_trailer(o_.oc);
    if (o_.opened) { avio_closep(&o_.oc->pb); o_.opened = false; }
}

bool Exporter::run(const Project& p, const ExportSettings& s, std::atomic<float>& progress, std::atomic<bool>& cancel,
                   std::string& err) {
    ExportJob job;
    if (!job.begin(p, s, err)) return false;
    while (!job.step(1, err)) {
        progress = job.progress();
        if (cancel) { err = "Export cancelled"; break; }
    }
    job.finish();
    progress = 1;
    return err.empty();
}

// ------------------------------------------------------------------ Exporter
Exporter::Exporter() = default;
Exporter::~Exporter() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
}

void Exporter::reset() {
    if (th_.joinable()) th_.join();
    job_.reset();
    running_ = finished_ = cancel_ = false;
    progress_ = 0;
    std::lock_guard<std::mutex> l(m_);
    error_.clear();
}

void Exporter::done(bool ok, const std::string& err) {
    {
        std::lock_guard<std::mutex> l(m_);
        error_ = ok ? "" : err;
    }
    finished_ = true;
    running_ = false;
}

void Exporter::start(const Project& p, const ExportSettings& s) {
    reset();
    settings_ = s;
    running_ = true;
#ifdef __EMSCRIPTEN__
    job_ = std::make_unique<ExportJob>();
    std::string err;
    if (!job_->begin(p, s, err)) { job_.reset(); done(false, err); }
#else
    Project copy = p;
    th_ = std::thread([this, copy, s]() {
        std::string err;
        bool ok = run(copy, s, progress_, cancel_, err);
        done(ok, err);
    });
#endif
}

void Exporter::pump(double budgetMs) {
    if (!job_ || !running_) return;
    auto t0 = std::chrono::steady_clock::now();
    std::string err;
    bool finishedAll = false;
    do {
        finishedAll = job_->step(1, err);
        progress_ = job_->progress();
        if (cancel_) { err = "Export cancelled"; finishedAll = true; }
    } while (!finishedAll && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() < budgetMs);
    if (finishedAll) {
        job_->finish();
        job_.reset();
        done(err.empty(), err);
    }
}
