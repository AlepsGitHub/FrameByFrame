// FrameByFrame - FFmpeg media access: probing, video frame decoding, audio reading
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Project.h"

struct AVFormatContext;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;
struct SwrContext;

constexpr int kSampleRate = 48000;  // internal mix rate, stereo float interleaved

struct RGBAImage {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
};

// Fill a MediaItem (duration, size, thumbnail...) from a file. Returns false if unusable.
bool probeMedia(MediaItem& m, std::string& err);
// Decode the audio track into peak values (100/s). Blocking - run on a worker thread.
void computeWaveform(const std::string& path, double duration, std::shared_ptr<WavePeaks> out);

// Incremental waveform computation (used where threads are unavailable, e.g. the web build).
class AudioReader;
class WaveformBuilder {
public:
    WaveformBuilder();
    ~WaveformBuilder();
    bool begin(const std::string& path, double duration, std::shared_ptr<WavePeaks> out);
    bool step(double budgetMs);  // returns true when finished
private:
    std::unique_ptr<AudioReader> reader_;
    int i_ = 0, n_ = 0;
    std::vector<float> peaks_, buf_;
    std::shared_ptr<WavePeaks> out_;
    bool ok_ = false;
    void finish();
};

// Builds a MediaItem's filmstrip a few frames at a time.
class VideoDecoder;
class FilmstripBuilder {
public:
    FilmstripBuilder();
    ~FilmstripBuilder();
    bool begin(const MediaItem& m, std::shared_ptr<Filmstrip> out);
    bool step(double budgetMs);  // true when finished
private:
    std::unique_ptr<VideoDecoder> dec_;
    std::shared_ptr<Filmstrip> out_;
    std::vector<uint8_t> atlas_;
    int i_ = 0;
    bool ok_ = false;
};
void computeFilmstrip(MediaItem m, std::shared_ptr<Filmstrip> out);

class VideoDecoder {
public:
    ~VideoDecoder();
    bool open(const std::string& path, bool forceImage = false);
    bool hq = false;  // high-quality (Lanczos) scaling, used by "Sharp upscale"
    void close();
    // Returns the frame showing at source time t, scaled to (w,h). Never null after a successful open
    // unless the file has no decodable frames.
    const RGBAImage* frameAt(double t, int w, int h, bool reverse = false);
    int nativeW() const { return nativeW_; }
    int nativeH() const { return nativeH_; }

private:
    bool decodeNext(AVFrame* dst);  // returns false at EOF / error
    double ptsOf(AVFrame* f) const;
    void seek(double t, int attempt = 0);
    int pktSinceSeek_ = 0;
    std::string path_;
    bool convert(AVFrame* f, int w, int h, RGBAImage& out);
    bool decodeGrid(AVFrame* dst);
    const struct AVStreamGroup* grid_ = nullptr;
    const RGBAImage* reverseFrameAt(double t, int w, int h);
    struct CachedFrame { double pts; RGBAImage img; };
    std::vector<CachedFrame> rcache_;
    int rcW_ = 0, rcH_ = 0;
    double rcStart_ = 0, rcEnd_ = -1;

    AVFormatContext* fmt_ = nullptr;
    AVCodecContext* dec_ = nullptr;
    SwsContext* sws_ = nullptr;
    AVPacket* pkt_ = nullptr;
    AVFrame* cur_ = nullptr;
    AVFrame* pend_ = nullptr;
    bool haveCur_ = false, havePend_ = false, eof_ = false;
    double curPts_ = -1, pendPts_ = -1;
    int stream_ = -1;
    double tb_ = 0, startTime_ = 0;
    int nativeW_ = 0, nativeH_ = 0;
    bool isImage_ = false;
    int rotation_ = 0;
    std::vector<uint8_t> tmp_;

    RGBAImage out_;
    double outPts_ = -1e9;
    int outW_ = 0, outH_ = 0;
};

class AudioReader {
public:
    ~AudioReader();
    bool open(const std::string& path);
    void close();
    // Read `frames` stereo frames starting at source time t into out (interleaved). Missing data = silence.
    void read(double t, float* out, int frames);

private:
    bool decodeMore();
    void seek(double t, int attempt = 0);
    std::string path_;
    bool unknownPts_ = false;

    AVFormatContext* fmt_ = nullptr;
    AVCodecContext* dec_ = nullptr;
    SwrContext* swr_ = nullptr;
    AVPacket* pkt_ = nullptr;
    AVFrame* frame_ = nullptr;
    int stream_ = -1;
    double tb_ = 0, startTime_ = 0;
    bool eof_ = false;
    std::vector<float> buf_;  // interleaved stereo
    double bufStart_ = 0;     // source time of buf_[0]
    bool bufValid_ = false;
};

// Per-context cache of decoders (preview and export each own one).
class DecoderPool {
public:
    VideoDecoder* video(const MediaItem& m, int key);
    AudioReader* audio(const MediaItem& m, int key);
    void clear() { video_.clear(); audio_.clear(); }
    bool useProxies = false;  // preview only: open small proxy copies when they exist

private:
    std::map<int, std::unique_ptr<VideoDecoder>> video_;
    std::map<int, std::unique_ptr<AudioReader>> audio_;
};
