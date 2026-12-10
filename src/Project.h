// FrameByFrame - project / timeline data model
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <cstring>
#include <algorithm>
#include <cstdint>

enum class TrackType : int { Video = 0, Text = 1, Audio = 2 };

enum class FilterPreset : int { None = 0, Vivid, Mono, Warm, Cool, Vintage, Fade, Noir, Count };
const char* filterName(FilterPreset f);

enum class TransitionType : int { None = 0, Dissolve, FadeBlack, WipeLeft, WipeRight, SlideLeft, SlideUp, ZoomIn, Count };
const char* transitionName(TransitionType t);

enum class TextAnim : int { None = 0, Typewriter, Pop, SlideUp, Bounce, WordByWord, Count };
const char* textAnimName(TextAnim a);

// Word highlight for captions (CapCut-style templates)
enum class WordFx : int { None = 0, Color, Box, Scale, Karaoke, OneWord, Count };
struct WordTime { float t0 = 0, t1 = 0; };  // seconds from clip start

// Voice effects (CapCut "Voice changer")
enum class VoiceFx : int { None = 0, Chipmunk, Deep, Monster, Robot, Telephone, Megaphone, Echo, Count };
const char* voiceFxName(VoiceFx v);

// Speed ramp point: x = position in the source range (0..1), s = speed multiplier at that point
struct SpeedPoint { float x = 0, s = 1; };

enum class BlendMode : int { Normal = 0, Multiply, Screen, Overlay, Add, Darken, Lighten, Count };
const char* blendName(BlendMode b);

enum class MaskType : int { None = 0, Linear, Mirror, Circle, Rectangle, Pen, Count };
const char* maskName(MaskType m);

enum class VideoEffect : int { None = 0, Blur, Vignette, Grain, RGBSplit, Shake, Pulse, VHS, Count };
const char* effectName(VideoEffect e);

// Animatable transform. Keyframes store one of these at a time inside the clip.
struct XForm {
    float scale = 1.0f, posX = 0, posY = 0, rotation = 0, opacity = 1.0f;
};
// How a keyframe moves towards the next one
enum class Ease : int { Linear = 0, Smooth, In, Out, Back, Bounce, Elastic, Hold, Count };
const char* easeName(Ease e);
float applyEase(Ease e, float k);
struct Keyframe {
    double t = 0;  // seconds from the clip's start on the timeline
    XForm x;
    Ease ease = Ease::Smooth;  // curve used from this keyframe to the next
};
struct VolPt { double t = 0; float g = 1; };  // volume line point: local time, gain (0..2)

struct CurvePt { float x = 0, y = 0; };
struct Project;

struct ColorAdjust {
    float brightness = 0, contrast = 0, saturation = 0, temperature = 0;  // all -1..1
};

struct Clip {
    int id = 0;
    int mediaId = -1;       // video/audio clips
    double start = 0;       // timeline position (s)
    double in = 0, out = 3; // source range (s). For text clips: in=0, out=duration
    double speed = 1.0;

    // audio
    float volume = 1.0f;
    bool muted = false;

    // transform (video + text)
    float scale = 1.0f, posX = 0, posY = 0, rotation = 0, opacity = 1.0f;

    // look
    ColorAdjust adj;
    FilterPreset filter = FilterPreset::None;
    float filterStrength = 1.0f;
    // colour grading
    std::vector<CurvePt> curve[4];                 // master, red, green, blue (empty = straight line)
    float hslHue[8] = {0}, hslSat[8] = {0}, hslLum[8] = {0};  // red, orange, yellow, green, aqua, blue, purple, magenta (-1..1)
    std::string lutPath;                           // .cube file
    float lutAmount = 1.0f;
    std::string fontFile;                          // custom font (empty = Poppins)
    bool bgRemove = false;                         // AI background removal

    // animation
    float fadeIn = 0, fadeOut = 0;
    TransitionType transition = TransitionType::None;  // from previous clip on the same track
    float transitionDur = 0.5f;

    // text
    std::string text;
    float fontSize = 72;
    int fontWeight = 1;  // 0 regular, 1 semibold, 2 bold, 3 extra bold
    uint32_t color = 0xFFFFFFFF;    // ABGR (ImGui style)
    bool stroke = true;
    uint32_t strokeColor = 0xFF000000;
    bool background = false;
    uint32_t bgColor = 0xB0000000;
    TextAnim textAnim = TextAnim::None;

    bool textShadow = false;
    bool caption = false;                 // made by auto captions
    std::vector<WordTime> words;          // when each word is spoken (captions)
    WordFx wordFx = WordFx::None;
    uint32_t highlightColor = 0xFF00E5FF; // ABGR (yellow)

    // pro tools
    std::vector<Keyframe> keyframes;  // sorted by t; when non-empty they drive the transform
    bool reversed = false;
    double freezeAt = -1;             // >= 0: a still frame taken from this source time
    float cropL = 0, cropT = 0, cropR = 0, cropB = 0;  // fractions of the frame
    BlendMode blend = BlendMode::Normal;
    bool chroma = false;
    uint32_t chromaColor = 0xFF00FF00;  // ABGR, default green
    float chromaStrength = 0.35f, chromaSoft = 0.12f;
    MaskType mask = MaskType::None;
    float maskX = 0, maskY = 0, maskW = 0.5f, maskH = 0.5f, maskRot = 0, maskFeather = 0.05f;
    bool maskInvert = false;
    std::vector<CurvePt> maskPts;     // pen mask: points in -1..1 image space
    VideoEffect effect = VideoEffect::None;
    float effectAmount = 0.5f;

    bool adjustment = false;          // adjustment layer: its look applies to everything below
    std::shared_ptr<Project> nested;  // compound clip: a whole little timeline inside this clip (never edited in place)

    // motion
    float stabilize = 0;              // 0 = off, 0..1 strength
    bool smoothSlow = false;          // create in-between frames when slowed down
    std::vector<CurvePt> trackPts;    // tracked object path (picture space -1..1)
    double trackT0 = 0, trackRate = 15;  // source time of the first point, points per second
    float trackBoxW = 0.2f, trackBoxH = 0.2f;
    bool sharpUp = false;             // high-quality upscale + sharpening for small / soft footage
    float sharpAmount = 0.5f;
    struct EraseBox { float x = 0, y = 0, w = 0.1f, h = 0.1f; bool follow = false; };  // centre + half size, picture space
    std::vector<EraseBox> erase;      // remove objects / watermarks
    int followId = -1;                // this clip follows the object tracked in clip followId
    double followAnchor = 0;          // timeline time where the follow offset is zero

    // volume line (empty = flat at `volume`)
    std::vector<VolPt> volEnv;
    float volumeAt(double localT) const {
        if (volEnv.empty()) return 1;
        if (localT <= volEnv.front().t) return volEnv.front().g;
        for (size_t i = 1; i < volEnv.size(); ++i)
            if (localT <= volEnv[i].t) {
                double k = (localT - volEnv[i - 1].t) / std::max(1e-6, volEnv[i].t - volEnv[i - 1].t);
                return (float)(volEnv[i - 1].g + (volEnv[i].g - volEnv[i - 1].g) * k);
            }
        return volEnv.back().g;
    }

    // audio tools
    bool denoise = false;          // AI noise reduction (RNNoise)
    bool enhance = false;          // voice enhance (EQ + compressor)
    VoiceFx voiceFx = VoiceFx::None;
    bool showBeats = false;        // beat markers on the timeline (music)

    // speed ramp (empty = constant speed)
    std::vector<SpeedPoint> ramp;
    std::string rampName;          // preset name shown in the UI

    double duration() const {
        if (ramp.empty()) return (out - in) / (speed > 0 ? speed : 1.0);
        return rampTable().total;
    }
    double end() const { return start + duration(); }
    // speed multiplier at source position u (0..1) - 1 when there is no ramp
    float rampAt(float u) const {
        if (ramp.empty()) return 1;
        if (u <= ramp.front().x) return ramp.front().s;
        for (size_t i = 1; i < ramp.size(); ++i)
            if (u <= ramp[i].x) {
                float k = (u - ramp[i - 1].x) / std::max(1e-5f, ramp[i].x - ramp[i - 1].x);
                k = k * k * (3 - 2 * k);  // smooth between points
                return ramp[i - 1].s + (ramp[i].s - ramp[i - 1].s) * k;
            }
        return ramp.back().s;
    }
    // local time -> source position table for ramps (rebuilt when the ramp changes)
    struct RampTable { uint64_t key = 0; double total = 0; std::vector<double> t; };
    const RampTable& rampTable() const {
        uint64_t key = 1469598103934665603ull;
        auto mixk = [&](double v) { uint64_t b; std::memcpy(&b, &v, 8); key = (key ^ b) * 1099511628211ull; };
        mixk(in); mixk(out); mixk(speed);
        for (auto& p : ramp) { mixk(p.x); mixk(p.s); }
        if (rampCache_.key != key || rampCache_.t.empty()) {
            const int N = 512;
            rampCache_.t.assign(N + 1, 0);
            double len = out - in, sp = speed > 0 ? speed : 1.0, acc = 0;
            for (int k = 1; k <= N; ++k) {
                float um = (k - 0.5f) / N;
                acc += (len / N) / (sp * std::max(0.05f, rampAt(um)));
                rampCache_.t[k] = acc;
            }
            rampCache_.total = acc;
            rampCache_.key = key;
        }
        return rampCache_;
    }
    bool isStill() const { return freezeAt >= 0; }
    XForm base() const { return {scale, posX, posY, rotation, opacity}; }
    void setBase(const XForm& x) { scale = x.scale; posX = x.posX; posY = x.posY; rotation = x.rotation; opacity = x.opacity; }
    XForm xformAt(double localT) const;     // evaluates keyframes (or the base transform)
    // Source time shown at a local time (handles speed, reverse and freeze frames).
    double sourceTime(double localT) const {
        if (freezeAt >= 0) return freezeAt;
        if (!ramp.empty()) {
            const RampTable& rt = rampTable();
            const int N = (int)rt.t.size() - 1;
            double lt = std::clamp(localT, 0.0, rt.total);
            int lo = 0, hi = N;
            while (hi - lo > 1) { int mid = (lo + hi) / 2; if (rt.t[mid] <= lt) lo = mid; else hi = mid; }
            double seg = rt.t[hi] - rt.t[lo];
            double u = (lo + (seg > 0 ? (lt - rt.t[lo]) / seg : 0)) / N;
            return reversed ? out - u * (out - in) : in + u * (out - in);
        }
        return reversed ? out - localT * speed : in + localT * speed;
    }
    mutable RampTable rampCache_;
};

struct Track {
    int id = 0;
    TrackType type = TrackType::Video;
    std::string name;
    bool main = false;     // magnetic main track (no gaps)
    bool muted = false, hidden = false, locked = false;
    bool duck = false;     // audio track: automatically lower under voices (auto-ducking)
    bool solo = false;     // hear only the solo'd tracks
    float gain = 1;        // track fader in the audio mixer (0..2 = -inf..+6 dB)
    std::vector<Clip> clips;
};

struct WavePeaks {
    std::atomic<bool> ready{false};
    std::vector<float> peaks;  // 100 peaks per second
};

// Strip of small frames along a video, packed into one atlas image (for the timeline).
struct Filmstrip {
    std::atomic<bool> ready{false};
    int tileW = 0, tileH = 0, count = 0, cols = 16;
    double interval = 1.0;
    int atlasW = 0, atlasH = 0;
    std::vector<uint8_t> atlas;  // RGBA
};

struct MediaItem {
    int id = 0;
    std::string path, name;
    double duration = 0;
    int width = 0, height = 0;
    double fps = 30;
    bool hasVideo = false, hasAudio = false, isImage = false;
    bool missing = false;        // file not found when a project was opened
    bool sticker = false;        // built-in sticker (hidden from the media bin)
    uint64_t fileSize = 0;
    std::string fingerprint;     // content hash used to relink moved / renamed files
    std::vector<uint8_t> thumb;  // RGBA
    int thumbW = 0, thumbH = 0;
    unsigned int tex = 0;        // GL texture (UI only)
    std::shared_ptr<WavePeaks> wave;
    std::shared_ptr<Filmstrip> strip;
    std::vector<double> beats;    // detected beat times (source seconds)
    float bpm = 0;
    unsigned int stripTex = 0;    // GL texture of strip->atlas (UI only)
    double sourceLimit() const { return isImage ? 1e7 : duration; }
};

struct Project {
    std::vector<double> markers;   // timeline markers (seconds)
    double inPoint = -1, outPoint = -1;  // marked range (I / O), -1 = not set
    std::string name = "Untitled project";
    std::string projectId;       // stable id (32 hex chars), set on first save
    int64_t created = 0;
    int width = 1080, height = 1920;
    double fps = 30;
    uint32_t bgColor = 0xFF000000;
    std::vector<MediaItem> media;
    std::vector<Track> tracks;
    int nextId = 1;

    int newId() { return nextId++; }
    double duration() const;
    MediaItem* findMedia(int id);
    const MediaItem* findMedia(int id) const;
    Track* trackOfClip(int clipId);
    Clip* findClip(int clipId);
    const Clip* findClip(int clipId) const { return const_cast<Project*>(this)->findClip(clipId); }
    Track* mainTrack();
    void packMainTrack();
    void resetDefault();
};

// Built-in sticker files are saved as "sticker:<name>" so projects move between machines.
void setStickerDir(const std::string& dir);
bool saveProject(const Project& p, const std::string& path);  // .fbf (container) or legacy .rfp text
std::string serializeProject(const Project& p, const std::string& projectFile = "");
bool parseProject(Project& p, const std::string& text, std::string& err, const std::string& projectFile = "");
bool loadProject(Project& p, const std::string& path, std::string& err);

std::string formatTime(double t, bool withFrames = true, double fps = 30);
