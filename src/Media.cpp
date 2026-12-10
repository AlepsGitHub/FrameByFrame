#include "Media.h"
#include "Proxy.h"
#include "Formats.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace fs = std::filesystem;

static bool isImageFormat(AVFormatContext* fmt) {
    const char* n = fmt->iformat ? fmt->iformat->name : "";
    if (std::strcmp(n, "gif") == 0) return false;  // animated GIF behaves like video
    return std::strstr(n, "image2") != nullptr || std::strstr(n, "_pipe") != nullptr;
}

// HEIC/AVIF photos from phones are often a grid of tiles (FFmpeg 7+ exposes them as a stream group).
#if LIBAVFORMAT_VERSION_MAJOR >= 61
#define RF_HAVE_TILE_GRID 1
static const AVStreamGroup* findTileGrid(AVFormatContext* fmt) {
    for (unsigned i = 0; i < fmt->nb_stream_groups; ++i)
        if (fmt->stream_groups[i]->type == AV_STREAM_GROUP_PARAMS_TILE_GRID && fmt->stream_groups[i]->nb_streams > 0)
            return fmt->stream_groups[i];
    return nullptr;
}
#endif

static int streamRotation(AVStream* st) {
    const int32_t* matrix = nullptr;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(60, 29, 100)
    const AVPacketSideData* sd = av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data,
                                                         AV_PKT_DATA_DISPLAYMATRIX);
    if (sd) matrix = (const int32_t*)sd->data;
#else
    matrix = (const int32_t*)av_stream_get_side_data(st, AV_PKT_DATA_DISPLAYMATRIX, nullptr);
#endif
    if (!matrix) return 0;
    double theta = -av_display_rotation_get(matrix);
    if (std::isnan(theta)) return 0;
    theta -= 360 * std::floor(theta / 360 + 0.9 / 360);
    int r = (int)std::lround(theta / 90.0) * 90;
    r = ((r % 360) + 360) % 360;
    return r;
}

// ------------------------------------------------------------------ VideoDecoder
VideoDecoder::~VideoDecoder() { close(); }

void VideoDecoder::close() {
    if (sws_) sws_freeContext(sws_), sws_ = nullptr;
    if (dec_) avcodec_free_context(&dec_);
    if (fmt_) avformat_close_input(&fmt_);
    if (pkt_) av_packet_free(&pkt_);
    if (cur_) av_frame_free(&cur_);
    if (pend_) av_frame_free(&pend_);
    haveCur_ = havePend_ = false;
}

bool VideoDecoder::open(const std::string& path, bool forceImage) {
    close();
    path_ = path;
    if (avformat_open_input(&fmt_, path.c_str(), nullptr, nullptr) < 0) return false;
    if (avformat_find_stream_info(fmt_, nullptr) < 0) return false;
    const AVCodec* codec = nullptr;
    stream_ = av_find_best_stream(fmt_, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (stream_ < 0 || !codec) return false;
    AVStream* st = fmt_->streams[stream_];
    dec_ = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(dec_, st->codecpar);
#ifdef __EMSCRIPTEN__
    dec_->thread_count = 1;  // no worker threads in the browser build
#else
    dec_->thread_count = 0;
    dec_->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
#endif
    if (avcodec_open2(dec_, codec, nullptr) < 0) return false;
    pkt_ = av_packet_alloc();
    cur_ = av_frame_alloc();
    pend_ = av_frame_alloc();
    tb_ = av_q2d(st->time_base);
    startTime_ = st->start_time != AV_NOPTS_VALUE ? st->start_time * tb_ : 0;
    isImage_ = forceImage || isImageFormat(fmt_) || isImageExt(lowerExt(path));
#ifdef RF_HAVE_TILE_GRID
    if (isImage_) grid_ = findTileGrid(fmt_);
#endif
    rotation_ = streamRotation(st);
    bool swap = rotation_ == 90 || rotation_ == 270;
    nativeW_ = swap ? st->codecpar->height : st->codecpar->width;
    nativeH_ = swap ? st->codecpar->width : st->codecpar->height;
#ifdef RF_HAVE_TILE_GRID
    if (grid_) { nativeW_ = grid_->params.tile_grid->width; nativeH_ = grid_->params.tile_grid->height; }
#endif
    return true;
}

bool VideoDecoder::decodeGrid(AVFrame* dst) {
#ifdef RF_HAVE_TILE_GRID
    const AVStreamGroupTileGrid* g = grid_->params.tile_grid;
    int cw = g->coded_width, ch = g->coded_height;
    std::vector<uint8_t> canvas((size_t)cw * ch * 4, 0);
    std::vector<int> tileOf(fmt_->nb_streams, -1);  // stream index -> tile number
    for (unsigned k = 0; k < g->nb_tiles; ++k) {
        unsigned idx = g->offsets[k].idx;
        if (idx < grid_->nb_streams) tileOf[grid_->streams[idx]->index] = (int)k;
    }
    AVFrame* tile = av_frame_alloc();
    SwsContext* ts = nullptr;
    int done = 0;
    av_seek_frame(fmt_, -1, 0, AVSEEK_FLAG_BACKWARD);
    while (av_read_frame(fmt_, pkt_) >= 0) {
        int k = pkt_->stream_index < (int)tileOf.size() ? tileOf[pkt_->stream_index] : -1;
        if (k >= 0) {
            avcodec_flush_buffers(dec_);
            avcodec_send_packet(dec_, pkt_);
            avcodec_send_packet(dec_, nullptr);
            if (avcodec_receive_frame(dec_, tile) == 0) {
                ts = sws_getCachedContext(ts, tile->width, tile->height, (AVPixelFormat)tile->format, tile->width, tile->height,
                                          AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
                std::vector<uint8_t> rgba((size_t)tile->width * tile->height * 4);
                uint8_t* d[4] = {rgba.data(), nullptr, nullptr, nullptr};
                int l[4] = {tile->width * 4, 0, 0, 0};
                sws_scale(ts, tile->data, tile->linesize, 0, tile->height, d, l);
                int ox = g->offsets[k].horizontal, oy = g->offsets[k].vertical;
                for (int y = 0; y < tile->height && oy + y < ch; ++y) {
                    int n = std::min(tile->width, cw - ox);
                    if (n > 0) std::memcpy(&canvas[((size_t)(oy + y) * cw + ox) * 4], &rgba[(size_t)y * tile->width * 4], (size_t)n * 4);
                }
                ++done;
                av_frame_unref(tile);
            }
            avcodec_flush_buffers(dec_);
        }
        av_packet_unref(pkt_);
    }
    av_frame_free(&tile);
    if (ts) sws_freeContext(ts);
    if (!done) return false;
    // crop the visible area into an RGBA frame
    int w = g->width, h = g->height;
    av_frame_unref(dst);
    dst->format = AV_PIX_FMT_RGBA;
    dst->width = w;
    dst->height = h;
    if (av_frame_get_buffer(dst, 0) < 0) return false;
    for (int y = 0; y < h; ++y)
        std::memcpy(dst->data[0] + (size_t)y * dst->linesize[0],
                    &canvas[((size_t)(y + g->vertical_offset) * cw + g->horizontal_offset) * 4], (size_t)w * 4);
    return true;
#else
    (void)dst;
    return false;
#endif
}

double VideoDecoder::ptsOf(AVFrame* f) const {
    int64_t ts = f->best_effort_timestamp;
    if (ts == AV_NOPTS_VALUE) ts = f->pts;
    if (ts == AV_NOPTS_VALUE) return 0;
    return ts * tb_ - startTime_;
}

bool VideoDecoder::decodeNext(AVFrame* dst) {
    for (int guard = 0; guard < 100000; ++guard) {
        int r = avcodec_receive_frame(dec_, dst);
        if (r == 0) return true;
        if (r != AVERROR(EAGAIN)) return false;
        r = av_read_frame(fmt_, pkt_);
        if (r < 0) {
            avcodec_send_packet(dec_, nullptr);  // drain
            continue;
        }
        if (pkt_->stream_index == stream_) {
            avcodec_send_packet(dec_, pkt_);
            if (!haveCur_ && !havePend_ && ++pktSinceSeek_ > 600) { av_packet_unref(pkt_); return false; }  // seek landed badly
        }
        av_packet_unref(pkt_);
    }
    return false;
}

// Last resort when timestamp seeking can't find a usable keyframe: reopen the file at its start.
static void reopenAtStart(AVFormatContext*& fmt, const std::string& path) {
    AVFormatContext* f = nullptr;
    if (avformat_open_input(&f, path.c_str(), nullptr, nullptr) < 0) return;
    if (avformat_find_stream_info(f, nullptr) < 0) { avformat_close_input(&f); return; }
    avformat_close_input(&fmt);
    fmt = f;
}

void VideoDecoder::seek(double t, int attempt) {
    pktSinceSeek_ = 0;
    if (attempt >= 3 || t <= 0.05) {
        reopenAtStart(fmt_, path_);
    } else {
        double back = attempt == 0 ? 0.0 : attempt == 1 ? 2.0 : 6.0;
        int64_t ts = (int64_t)((std::max(0.0, t - back) + startTime_) / tb_);
        if (av_seek_frame(fmt_, stream_, ts, AVSEEK_FLAG_BACKWARD) < 0) reopenAtStart(fmt_, path_);
    }
    avcodec_flush_buffers(dec_);
    haveCur_ = havePend_ = eof_ = false;
}

bool VideoDecoder::convert(AVFrame* f, int w, int h, RGBAImage& out) {
    bool swap = rotation_ == 90 || rotation_ == 270;
    int sw = swap ? h : w, sh = swap ? w : h;  // scaled size before rotation
    sws_ = sws_getCachedContext(sws_, f->width, f->height, (AVPixelFormat)f->format, sw, sh, AV_PIX_FMT_RGBA,
                                hq ? (SWS_LANCZOS | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INT) : SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!sws_) return false;
    {
        int cs = f->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_DEFAULT;
        int srcRange = f->color_range == AVCOL_RANGE_JPEG ? 1 : 0;
        int* invTable; int* table; int sr, dr, b, c, s;
        if (sws_getColorspaceDetails(sws_, &invTable, &sr, &table, &dr, &b, &c, &s) >= 0)
            sws_setColorspaceDetails(sws_, sws_getCoefficients(cs), srcRange, table, 1, b, c, s);
    }
    std::vector<uint8_t>& dst = rotation_ ? tmp_ : out.px;
    dst.resize((size_t)sw * sh * 4);
    uint8_t* dstData[4] = {dst.data(), nullptr, nullptr, nullptr};
    int dstLines[4] = {sw * 4, 0, 0, 0};
    sws_scale(sws_, f->data, f->linesize, 0, f->height, dstData, dstLines);
    if (rotation_) {
        out.px.resize((size_t)w * h * 4);
        const uint32_t* s32 = (const uint32_t*)tmp_.data();
        uint32_t* d32 = (uint32_t*)out.px.data();
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                int sx, sy;
                if (rotation_ == 90) { sx = y; sy = sh - 1 - x; }
                else if (rotation_ == 180) { sx = sw - 1 - x; sy = sh - 1 - y; }
                else { sx = sw - 1 - y; sy = x; }
                d32[(size_t)y * w + x] = s32[(size_t)sy * sw + sx];
            }
    }
    out.w = w;
    out.h = h;
    return true;
}

// Reverse playback: decode a ~1 s window ending at t once, then serve frames backwards from it.
const RGBAImage* VideoDecoder::reverseFrameAt(double t, int w, int h) {
    auto pick = [&]() -> const RGBAImage* {
        const RGBAImage* best = &rcache_.front().img;
        for (auto& f : rcache_)
            if (f.pts <= t + 1e-4) best = &f.img;
        return best;
    };
    if (!rcache_.empty() && rcW_ == w && rcH_ == h && t >= rcStart_ - 1e-4 && t <= rcEnd_ + 1e-4) return pick();
    double ws = std::max(0.0, t - 1.0);
    seek(ws);
    rcache_.clear();
    AVFrame* f = pend_;
    RGBAImage last;
    double lastPts = -1;
    for (int guard = 0; guard < 2000; ++guard) {
        if (!decodeNext(f)) break;
        double pts = ptsOf(f);
        if (pts < ws - 1e-3) {  // keep the newest frame before the window as its first image
            convert(f, w, h, last);
            lastPts = pts;
            continue;
        }
        if (rcache_.empty() && lastPts >= 0) rcache_.push_back({lastPts, std::move(last)});
        rcache_.push_back({pts, RGBAImage()});
        convert(f, w, h, rcache_.back().img);
        if (pts > t + 1e-3) break;
    }
    if (rcache_.empty() && lastPts >= 0) rcache_.push_back({lastPts, std::move(last)});
    haveCur_ = havePend_ = false;  // forward decoding must re-seek
    if (rcache_.empty()) return nullptr;
    rcW_ = w;
    rcH_ = h;
    rcStart_ = ws;
    rcEnd_ = t;
    return pick();
}

const RGBAImage* VideoDecoder::frameAt(double t, int w, int h, bool reverse) {
    if (!dec_) return nullptr;
    w = std::max(2, w);
    h = std::max(2, h);
    if (reverse && !isImage_) return reverseFrameAt(t, w, h);
    if (isImage_) {
        if (!haveCur_) {
            bool ok = grid_ ? decodeGrid(cur_) : false;
            if (!ok && !decodeNext(cur_)) return nullptr;
            haveCur_ = true;
            curPts_ = 0;
        }
    } else {
        bool needSeek = !haveCur_ || t < curPts_ - 1e-4 || t > curPts_ + 2.0;
        for (int attempt = 0; attempt < 4; ++attempt) {
            if (needSeek) seek(t, attempt);
            for (int guard = 0; guard < 5000; ++guard) {
                if (havePend_) {
                    if (!haveCur_ || pendPts_ <= t + 1e-4) {
                        std::swap(cur_, pend_);
                        curPts_ = pendPts_;
                        haveCur_ = true;
                        havePend_ = false;
                        continue;
                    }
                    break;
                }
                if (eof_) break;
                if (!decodeNext(pend_)) { eof_ = true; break; }
                pendPts_ = ptsOf(pend_);
                havePend_ = true;
            }
            // good result: a frame at or just before t (or the file simply starts later)
            if (!needSeek || (haveCur_ && (curPts_ <= t + 0.25 || attempt == 3))) break;
            if (haveCur_ && curPts_ > t + 0.25 && t < 0.3 && attempt >= 1) break;
        }
        if (!haveCur_) return out_.px.empty() ? nullptr : &out_;
    }
    if (outPts_ == curPts_ && outW_ == w && outH_ == h && !out_.px.empty()) return &out_;
    if (!convert(cur_, w, h, out_)) return nullptr;
    outW_ = w;
    outH_ = h;
    outPts_ = curPts_;
    return &out_;
}

// ------------------------------------------------------------------ AudioReader
AudioReader::~AudioReader() { close(); }

void AudioReader::close() {
    if (swr_) swr_free(&swr_);
    if (dec_) avcodec_free_context(&dec_);
    if (fmt_) avformat_close_input(&fmt_);
    if (pkt_) av_packet_free(&pkt_);
    if (frame_) av_frame_free(&frame_);
    buf_.clear();
    bufValid_ = false;
}

bool AudioReader::open(const std::string& path) {
    close();
    path_ = path;
    if (avformat_open_input(&fmt_, path.c_str(), nullptr, nullptr) < 0) return false;
    if (avformat_find_stream_info(fmt_, nullptr) < 0) return false;
    const AVCodec* codec = nullptr;
    stream_ = av_find_best_stream(fmt_, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (stream_ < 0 || !codec) return false;
    AVStream* st = fmt_->streams[stream_];
    dec_ = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(dec_, st->codecpar);
    if (avcodec_open2(dec_, codec, nullptr) < 0) return false;
    if (dec_->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
        av_channel_layout_default(&dec_->ch_layout, std::max(1, dec_->ch_layout.nb_channels));
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&swr_, &stereo, AV_SAMPLE_FMT_FLT, kSampleRate, &dec_->ch_layout, dec_->sample_fmt,
                            dec_->sample_rate, 0, nullptr) < 0)
        return false;
    if (swr_init(swr_) < 0) return false;
    pkt_ = av_packet_alloc();
    frame_ = av_frame_alloc();
    tb_ = av_q2d(st->time_base);
    startTime_ = st->start_time != AV_NOPTS_VALUE ? st->start_time * tb_ : 0;
    return true;
}

void AudioReader::seek(double t, int attempt) {
    double back = attempt == 0 ? 0.3 : attempt == 1 ? 1.5 : 5.0;
    if (attempt >= 3 || t - back <= 0.05) {
        reopenAtStart(fmt_, path_);
    } else {
        int64_t ts = (int64_t)((t - back + startTime_) / tb_);
        if (av_seek_frame(fmt_, stream_, ts, AVSEEK_FLAG_BACKWARD) < 0) reopenAtStart(fmt_, path_);
    }
    avcodec_flush_buffers(dec_);
    swr_init(swr_);
    buf_.clear();
    bufValid_ = false;
    eof_ = false;
}

bool AudioReader::decodeMore() {
    for (int guard = 0; guard < 100000; ++guard) {
        int r = avcodec_receive_frame(dec_, frame_);
        if (r == 0) {
            int maxOut = swr_get_out_samples(swr_, frame_->nb_samples) + 32;
            size_t old = buf_.size();
            buf_.resize(old + (size_t)maxOut * 2);
            uint8_t* outp = (uint8_t*)(buf_.data() + old);
            int n = swr_convert(swr_, &outp, maxOut, (const uint8_t**)frame_->extended_data, frame_->nb_samples);
            buf_.resize(old + (size_t)std::max(0, n) * 2);
            if (!bufValid_) {
                int64_t ts = frame_->best_effort_timestamp;
                if (ts == AV_NOPTS_VALUE) ts = frame_->pts;
                unknownPts_ = ts == AV_NOPTS_VALUE;
                bufStart_ = ts == AV_NOPTS_VALUE ? 0 : ts * tb_ - startTime_;
                bufValid_ = true;
            }
            return true;
        }
        if (r == AVERROR_EOF) { eof_ = true; return false; }
        if (r != AVERROR(EAGAIN)) { eof_ = true; return false; }
        r = av_read_frame(fmt_, pkt_);
        if (r < 0) { avcodec_send_packet(dec_, nullptr); continue; }
        if (pkt_->stream_index == stream_) avcodec_send_packet(dec_, pkt_);
        av_packet_unref(pkt_);
    }
    eof_ = true;
    return false;
}

void AudioReader::read(double t, float* out, int frames) {
    std::memset(out, 0, sizeof(float) * frames * 2);
    if (!dec_) return;
    double bufEnd = bufStart_ + (buf_.size() / 2) / (double)kSampleRate;
    if (!bufValid_ || t < bufStart_ - 0.002 || t > bufEnd + 0.5) {
        // Seek, then prove the decoded audio really reaches t; otherwise step further back.
        for (int attempt = 0; attempt < 4; ++attempt) {
            seek(t, attempt);
            unknownPts_ = false;
            while (!eof_) {
                if (!decodeMore()) break;
                double end = bufStart_ + (buf_.size() / 2) / (double)kSampleRate;
                if (end >= t + 0.05) break;
                if (end < t - 1.0) {  // keep memory flat while decoding forward
                    size_t keep = (size_t)(0.5 * kSampleRate) * 2;
                    if (buf_.size() > keep) {
                        size_t drop = buf_.size() - keep;
                        drop -= drop % 2;
                        buf_.erase(buf_.begin(), buf_.begin() + drop);
                        bufStart_ += (drop / 2) / (double)kSampleRate;
                    }
                }
            }
            double end = bufStart_ + (buf_.size() / 2) / (double)kSampleRate;
            bool covers = bufValid_ && bufStart_ <= t + 0.01 && (end >= t || attempt == 3);
            if (covers && (!unknownPts_ || attempt == 3 || t < 0.05)) break;
        }
    }
    // drop consumed samples
    if (bufValid_) {
        long drop = (long)((t - bufStart_) * kSampleRate);
        drop = std::min<long>(drop, (long)(buf_.size() / 2));
        if (drop > 0) {
            buf_.erase(buf_.begin(), buf_.begin() + drop * 2);
            bufStart_ += drop / (double)kSampleRate;
        }
    }
    double need1 = t + frames / (double)kSampleRate;
    while (!eof_) {
        bufEnd = bufStart_ + (buf_.size() / 2) / (double)kSampleRate;
        if (bufValid_ && bufEnd >= need1) break;
        if (!decodeMore()) break;
    }
    if (!bufValid_) return;
    long offset = std::lround((t - bufStart_) * kSampleRate);
    long avail = (long)(buf_.size() / 2);
    for (int i = 0; i < frames; ++i) {
        long idx = offset + i;
        if (idx >= 0 && idx < avail) {
            out[i * 2] = buf_[idx * 2];
            out[i * 2 + 1] = buf_[idx * 2 + 1];
        }
    }
}

// ------------------------------------------------------------------ pool
VideoDecoder* DecoderPool::video(const MediaItem& m, int key) {
    auto it = video_.find(key);
    if (it != video_.end()) return it->second.get();
    auto d = std::make_unique<VideoDecoder>();
    std::string path = m.path;
    if (useProxies && !m.isImage) {
        std::string pp = proxy::readyPath(m.path);
        if (!pp.empty()) path = pp;
    }
    if (!m.hasVideo || !d->open(path, m.isImage)) {
        d = std::make_unique<VideoDecoder>();
        if (!m.hasVideo || path == m.path || !d->open(m.path, m.isImage)) d.reset();
    }
    VideoDecoder* p = d.get();
    video_[key] = std::move(d);
    return p;
}
AudioReader* DecoderPool::audio(const MediaItem& m, int key) {
    auto it = audio_.find(key);
    if (it != audio_.end()) return it->second.get();
    auto d = std::make_unique<AudioReader>();
    if (!m.hasAudio || !d->open(m.path)) d.reset();
    AudioReader* p = d.get();
    audio_[key] = std::move(d);
    return p;
}

// ------------------------------------------------------------------ probing
bool probeMedia(MediaItem& m, std::string& err) {
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, m.path.c_str(), nullptr, nullptr) < 0) { err = "Unsupported or unreadable file"; return false; }
    if (avformat_find_stream_info(fmt, nullptr) < 0) { avformat_close_input(&fmt); err = "Could not read stream info"; return false; }
    int vs = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    int as = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (vs >= 0 && (fmt->streams[vs]->disposition & AV_DISPOSITION_ATTACHED_PIC)) vs = -1;  // album art
    m.hasVideo = vs >= 0;
    m.hasAudio = as >= 0;
    m.isImage = m.hasVideo && (isImageFormat(fmt) || isImageExt(lowerExt(m.path)));
    m.duration = fmt->duration != AV_NOPTS_VALUE ? fmt->duration / (double)AV_TIME_BASE : 0;
    if (m.hasVideo) {
        AVStream* st = fmt->streams[vs];
        int rot = streamRotation(st);
        bool swap = rot == 90 || rot == 270;
        m.width = swap ? st->codecpar->height : st->codecpar->width;
        m.height = swap ? st->codecpar->width : st->codecpar->height;
#ifdef RF_HAVE_TILE_GRID
        if (const AVStreamGroup* g = findTileGrid(fmt); g && m.isImage) {
            m.width = g->params.tile_grid->width;
            m.height = g->params.tile_grid->height;
        }
#endif
        double fr = av_q2d(st->avg_frame_rate);
        m.fps = (fr > 1 && fr < 240) ? fr : 30;
        if (m.duration <= 0 && st->duration != AV_NOPTS_VALUE) m.duration = st->duration * av_q2d(st->time_base);
    }
    if (m.duration < 0.1 && !m.isImage && (m.hasVideo || m.hasAudio)) {  // raw streams, APNG, RealAudio...
        double last = 0;
        int frames = 0;
        int vs2 = m.hasVideo ? vs : as;
        AVPacket* pk = av_packet_alloc();
        for (int n = 0; n < 2000000 && av_read_frame(fmt, pk) >= 0; ++n) {
            AVStream* st = fmt->streams[pk->stream_index];
            double tb = av_q2d(st->time_base), st0 = st->start_time != AV_NOPTS_VALUE ? st->start_time * tb : 0;
            int64_t ts = pk->pts != AV_NOPTS_VALUE ? pk->pts : pk->dts;
            if (ts != AV_NOPTS_VALUE) last = std::max(last, (ts + std::max<int64_t>(0, pk->duration)) * tb - st0);
            if (pk->stream_index == vs2) ++frames;
            av_packet_unref(pk);
        }
        av_packet_free(&pk);
        m.duration = last > 0.1 ? last : (m.hasVideo ? frames / m.fps : 0);
        if (m.duration < 0.1 && as >= 0) {  // audio without timestamps: count decoded samples (exact)
            const AVCodec* ac = avcodec_find_decoder(fmt->streams[as]->codecpar->codec_id);
            AVCodecContext* adc = ac ? avcodec_alloc_context3(ac) : nullptr;
            if (adc && avcodec_parameters_to_context(adc, fmt->streams[as]->codecpar) >= 0 && avcodec_open2(adc, ac, nullptr) >= 0) {
                av_seek_frame(fmt, -1, 0, AVSEEK_FLAG_BYTE);
                AVPacket* p2 = av_packet_alloc();
                AVFrame* fr = av_frame_alloc();
                int64_t samples = 0;
                int rate = 0;
                auto drain = [&]() { while (avcodec_receive_frame(adc, fr) == 0) { samples += fr->nb_samples; rate = fr->sample_rate; } };
                for (int n = 0; n < 4000000 && av_read_frame(fmt, p2) >= 0; ++n) {
                    if (p2->stream_index == as && avcodec_send_packet(adc, p2) >= 0) drain();
                    av_packet_unref(p2);
                }
                avcodec_send_packet(adc, nullptr);
                drain();
                if (rate > 0 && samples > 0) m.duration = samples / (double)rate;
                av_frame_free(&fr);
                av_packet_free(&p2);
            }
            if (adc) avcodec_free_context(&adc);
        }
        if (m.duration < 0.1) {  // nothing else worked: estimate from size and bitrate
            int64_t br = fmt->bit_rate;
            if (br <= 0 && as >= 0) br = fmt->streams[as]->codecpar->bit_rate;
            int64_t size = fmt->pb ? avio_size(fmt->pb) : 0;
            if (br > 0 && size > 0) m.duration = size * 8.0 / br;
        }
    }
    avformat_close_input(&fmt);
    if (!m.hasVideo && !m.hasAudio) { err = "No audio or video stream"; return false; }
    if (m.isImage) m.duration = 5.0;
    if (m.duration <= 0.01) { err = "Could not determine duration"; return false; }
    m.name = fs::u8path(m.path).filename().u8string();

    if (m.hasVideo) {
        VideoDecoder d;
        if (d.open(m.path, m.isImage)) {
            int tw = 160, th = 90;
            double ar = m.width / (double)std::max(1, m.height);
            if (ar > tw / (double)th) th = std::max(2, (int)(tw / ar)); else tw = std::max(2, (int)(th * ar));
            if (const RGBAImage* img = d.frameAt(m.isImage ? 0 : std::min(1.0, m.duration * 0.1), tw, th)) {
                m.thumb = img->px;
                m.thumbW = img->w;
                m.thumbH = img->h;
            }
        }
    }
    if (m.hasAudio) m.wave = std::make_shared<WavePeaks>();
    return true;
}

WaveformBuilder::WaveformBuilder() = default;
WaveformBuilder::~WaveformBuilder() = default;

bool WaveformBuilder::begin(const std::string& path, double duration, std::shared_ptr<WavePeaks> out) {
    out_ = std::move(out);
    reader_ = std::make_unique<AudioReader>();
    ok_ = reader_->open(path);
    n_ = std::min((int)(duration * 100) + 1, 100 * 60 * 60 * 3);
    buf_.resize((kSampleRate / 100) * 2);
    peaks_.clear();
    peaks_.reserve(n_);
    i_ = 0;
    return ok_;
}

void WaveformBuilder::finish() {
    float mx = 0;
    for (float v : peaks_) mx = std::max(mx, v);
    if (mx > 0.001f) {  // normalise so quiet recordings still show a readable waveform
        float g = std::min(8.0f, 0.95f / mx);
        for (float& v : peaks_) v = std::min(1.0f, v * g);
    }
    out_->peaks = std::move(peaks_);
    out_->ready = true;
    reader_.reset();
}

bool WaveformBuilder::step(double budgetMs) {
    if (!out_ || out_->ready) return true;
    if (!ok_) { finish(); return true; }
    auto t0 = std::chrono::steady_clock::now();
    const int chunk = kSampleRate / 100;
    while (i_ < n_) {
        reader_->read(i_ / 100.0, buf_.data(), chunk);
        float p = 0;
        for (float v : buf_) p = std::max(p, std::fabs(v));
        peaks_.push_back(std::min(1.0f, p));
        ++i_;
        if ((i_ & 31) == 0 && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > budgetMs) return false;
    }
    finish();
    return true;
}

void computeWaveform(const std::string& path, double duration, std::shared_ptr<WavePeaks> out) {
    WaveformBuilder b;
    b.begin(path, duration, out);
    b.step(1e12);
}

// ------------------------------------------------------------------ filmstrip
FilmstripBuilder::FilmstripBuilder() = default;
FilmstripBuilder::~FilmstripBuilder() = default;

bool FilmstripBuilder::begin(const MediaItem& m, std::shared_ptr<Filmstrip> out) {
    out_ = std::move(out);
    dec_ = std::make_unique<VideoDecoder>();
    ok_ = m.hasVideo && !m.isImage && m.width > 0 && dec_->open(m.path);
    if (!ok_) return false;
    Filmstrip& f = *out_;
    f.tileH = 54;
    f.tileW = std::clamp((int)std::lround(54.0 * m.width / m.height), 24, 120) & ~1;
    f.interval = std::max(0.5, m.duration / 160.0);
    f.count = std::max(1, (int)std::ceil(m.duration / f.interval));
    f.cols = 16;
    f.atlasW = f.cols * f.tileW;
    f.atlasH = ((f.count + f.cols - 1) / f.cols) * f.tileH;
    atlas_.assign((size_t)f.atlasW * f.atlasH * 4, 0);
    i_ = 0;
    return true;
}

bool FilmstripBuilder::step(double budgetMs) {
    if (!out_ || out_->ready) return true;
    if (!ok_) { out_->count = 0; out_->ready = true; return true; }
    Filmstrip& f = *out_;
    auto t0 = std::chrono::steady_clock::now();
    while (i_ < f.count) {
        double t = std::min(i_ * f.interval + 0.05, std::max(0.0, f.interval * f.count - 0.1));
        if (const RGBAImage* img = dec_->frameAt(t, f.tileW, f.tileH)) {
            int ox = (i_ % f.cols) * f.tileW, oy = (i_ / f.cols) * f.tileH;
            for (int y = 0; y < f.tileH && y < img->h; ++y)
                std::memcpy(&atlas_[((size_t)(oy + y) * f.atlasW + ox) * 4], &img->px[(size_t)y * img->w * 4], (size_t)std::min(img->w, f.tileW) * 4);
        }
        ++i_;
        if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > budgetMs) return false;
    }
    f.atlas = std::move(atlas_);
    dec_.reset();
    f.ready = true;
    return true;
}

void computeFilmstrip(MediaItem m, std::shared_ptr<Filmstrip> out) {
    FilmstripBuilder b;
    b.begin(m, out);
    b.step(1e12);
}
