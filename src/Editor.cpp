#include "Editor.h"
#include "Links.h"
#include "I18n.h"
#include "Proxy.h"

#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#include <emscripten.h>
#include "WebIO.h"
#else
#include <SDL_opengl.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <thread>
#include <ctime>
#include <cstring>
#include <cctype>
#include <fstream>
#include <functional>
#include "miniz.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_stdlib.h"
#include "Icons.h"
#include "Library.h"
#include "FbfFile.h"
#include "UiKit.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif
#include "AudioFx.h"
#include "Tts.h"

namespace fs = std::filesystem;

// ------------------------------------------------------------------ palette
namespace col {
const ImU32 accent = IM_COL32(36, 130, 238, 255);
const ImU32 accentDim = IM_COL32(36, 130, 238, 70);
const ImU32 panel = IM_COL32(23, 23, 29, 255);
const ImU32 panelDark = IM_COL32(13, 13, 17, 255);
const ImU32 lane = IM_COL32(29, 29, 36, 255);
const ImU32 laneMain = IM_COL32(33, 33, 42, 255);
const ImU32 video = IM_COL32(26, 57, 92, 255);
const ImU32 text = IM_COL32(30, 94, 168, 255);
const ImU32 audio = IM_COL32(30, 65, 104, 255);
const ImU32 white = IM_COL32(255, 255, 255, 255);
const ImU32 dim = IM_COL32(150, 150, 160, 255);
const ImU32 card = IM_COL32(34, 34, 43, 255);
const ImU32 cardHover = IM_COL32(44, 44, 56, 255);
}  // namespace col

static const ImVec4 kAccent(36 / 255.f, 130 / 255.f, 238 / 255.f, 1);  // the one FrameByFrame blue

struct TextPreset {
    const char* label;
    const char* sample;
    float size;
    int weight;
    uint32_t color;
    bool stroke;
    uint32_t strokeColor;
    bool bg;
    uint32_t bgColor;
    TextAnim anim;
    float posY;
};
// colours are ABGR (IM_COL32 order)
static const TextPreset kTextPresets[] = {
    {"Default", "Default text", 72, 1, IM_COL32(255, 255, 255, 255), true, IM_COL32(0, 0, 0, 255), false, 0, TextAnim::None, 0},
    {"Title", "BIG TITLE", 120, 3, IM_COL32(255, 214, 0, 255), true, IM_COL32(0, 0, 0, 255), false, 0, TextAnim::Pop, -0.35f},
    {"Subtitle", "Subtitle line", 54, 1, IM_COL32(255, 255, 255, 255), false, 0, true, IM_COL32(0, 0, 0, 170), TextAnim::None, 0.62f},
    {"Neon", "Neon glow", 88, 2, IM_COL32(0, 240, 255, 255), true, IM_COL32(255, 0, 170, 255), false, 0, TextAnim::None, 0},
    {"Boxed", "Boxed", 80, 2, IM_COL32(15, 15, 15, 255), false, 0, true, IM_COL32(255, 255, 255, 235), TextAnim::SlideUp, 0},
    {"Pop caption", "Pop caption", 78, 3, IM_COL32(255, 255, 255, 255), true, IM_COL32(0, 0, 0, 255), false, 0, TextAnim::Pop, 0.45f},
    {"Typewriter", "Typing...", 64, 0, IM_COL32(255, 255, 255, 255), true, IM_COL32(0, 0, 0, 200), false, 0, TextAnim::Typewriter, 0},
    {"Lower third", "Name Surname", 50, 2, IM_COL32(255, 255, 255, 255), false, 0, true, IM_COL32(220, 120, 20, 230), TextAnim::SlideUp, 0.72f},
    {"Bounce", "Boing!", 96, 3, IM_COL32(255, 90, 160, 255), true, IM_COL32(255, 255, 255, 255), false, 0, TextAnim::Bounce, 0},
    {"Word pop", "One word at a time", 70, 2, IM_COL32(255, 255, 255, 255), true, IM_COL32(0, 0, 0, 255), false, 0, TextAnim::WordByWord, 0.5f},
    {"Headline", "BREAKING", 92, 3, IM_COL32(255, 255, 255, 255), false, 0, true, IM_COL32(220, 30, 40, 240), TextAnim::Pop, -0.6f},
    {"Price tag", "N5,000", 100, 3, IM_COL32(20, 20, 20, 255), false, 0, true, IM_COL32(255, 220, 0, 245), TextAnim::Bounce, 0.35f},
    {"Quote", "\"Make it count\"", 64, 0, IM_COL32(255, 245, 220, 255), false, 0, false, 0, TextAnim::Typewriter, 0},
    {"Subscribe", "SUBSCRIBE", 72, 3, IM_COL32(255, 255, 255, 255), false, 0, true, IM_COL32(230, 20, 30, 255), TextAnim::Pop, 0.7f},
    {"Glow", "Glow up", 96, 3, IM_COL32(255, 240, 120, 255), true, IM_COL32(255, 120, 0, 255), false, 0, TextAnim::None, 0},
    {"Minimal", "minimal.", 60, 0, IM_COL32(255, 255, 255, 255), false, 0, false, 0, TextAnim::SlideUp, 0},
};
static const int kNumTextPresets = (int)(sizeof(kTextPresets) / sizeof(kTextPresets[0]));

struct RatioPreset { const char* label; int w, h; };
static const RatioPreset kRatios[] = {
    {"Original", 0, 0}, {"9:16", 1080, 1920}, {"16:9", 1920, 1080}, {"1:1", 1080, 1080}, {"4:5", 1080, 1350},
    {"3:4", 1080, 1440}, {"4:3", 1440, 1080}, {"21:9", 2520, 1080}, {"2:1", 2160, 1080},
};

static unsigned int makeTexture(const uint8_t* rgba, int w, int h, unsigned int existing = 0) {
    GLuint t = existing;
    if (!t) {
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    } else {
        glBindTexture(GL_TEXTURE_2D, t);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return t;
}
static void freeTexture(unsigned int& t) {
    if (t) { GLuint g = t; glDeleteTextures(1, &g); t = 0; }
}
static ImTextureID texId(unsigned int t) { return (ImTextureID)(intptr_t)t; }

// Timeline-local time at which a clip plays source time s (inverse of Clip::sourceTime), or -1 if never.
static double localOfSource(const Clip& c, double s) {
    if (c.isStill()) return -1;
    double lo = 0, hi = c.duration();
    double a = c.sourceTime(lo), b = c.sourceTime(hi);
    bool inc = b >= a;
    if (s < std::min(a, b) || s > std::max(a, b)) return -1;
    for (int i = 0; i < 40; ++i) {
        double mid = (lo + hi) / 2, v = c.sourceTime(mid);
        if ((v < s) == inc) lo = mid; else hi = mid;
    }
    return (lo + hi) / 2;
}

static void remapRamp(Clip& c, const Clip& orig);
static bool overlaps(const Clip& a, const Clip& b) { return a.start < b.end() - 1e-6 && b.start < a.end() - 1e-6; }


// ================================================================== lifecycle
// HH:MM:SS:FF like pro editors (frames counted at the project frame rate)
static std::string timecode(double t, double fps) {
    if (t < 0) t = 0;
    int f = std::max(1, (int)std::lround(fps));
    long long total = (long long)std::floor(t * f + 1e-6);
    int ff = (int)(total % f);
    long long secs = total / f;
    char b[32];
    std::snprintf(b, sizeof b, "%02lld:%02lld:%02lld:%02d", secs / 3600, (secs / 60) % 60, secs % 60, ff);
    return b;
}
// "1:02:03:04", "02:03:04", "2:3", "75" (seconds) or "+10" / "-5" (frames from now) -> seconds
static bool parseTimecode(const std::string& in, double fps, double now, double& out) {
    std::string s;
    for (char c : in) if (c != ' ') s += c;
    if (s.empty()) return false;
    if (s[0] == '+' || s[0] == '-') {
        char* e = nullptr;
        long v = std::strtol(s.c_str(), &e, 10);
        if (!e || *e) return false;
        out = now + v / fps;
        return true;
    }
    std::vector<long> parts;
    std::string cur;
    for (char c : s) {
        if (c == ':' || c == ';' || c == '.') { if (cur.empty()) return false; parts.push_back(std::atol(cur.c_str())); cur.clear(); }
        else if (c >= '0' && c <= '9') cur += c;
        else return false;
    }
    if (cur.empty()) return false;
    parts.push_back(std::atol(cur.c_str()));
    if (parts.size() == 1) { out = (double)parts[0]; return true; }  // plain seconds
    double h = 0, m = 0, sec = 0, fr = 0;
    if (parts.size() == 2) { m = parts[0]; sec = parts[1]; }
    else if (parts.size() == 3) { h = parts[0]; m = parts[1]; sec = parts[2]; }
    else { h = parts[0]; m = parts[1]; sec = parts[2]; fr = parts[3]; }
    out = h * 3600 + m * 60 + sec + fr / fps;
    return true;
}

bool Editor::timecodeField(const char* id, float fontSize) {
    // big clickable timecode: click to type a time (like Premiere's playhead position)
    ImFont* f = fonts_.bold ? fonts_.bold : ImGui::GetFont();
    std::string tc = timecode(playhead_, proj_.fps);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 sz = f->CalcTextSizeA(fontSize, FLT_MAX, 0, "00:00:00:00");
    ImGui::PushID(id);
    bool changed = false;
    if (tcEdit_) {
        ImGui::SetNextItemWidth(sz.x + 16);
        ImGui::SetKeyboardFocusHere();
        if (ImGui::InputText("##tc", tcBuf_, sizeof tcBuf_, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
            double t;
            if (parseTimecode(tcBuf_, proj_.fps, playhead_, t)) { seek(std::clamp(t, 0.0, std::max(0.0, proj_.duration()))); changed = true; }
            tcEdit_ = false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || (!ImGui::IsItemActive() && ImGui::IsMouseClicked(0) && !ImGui::IsItemHovered())) tcEdit_ = false;
    } else {
        bool click = ImGui::InvisibleButton("##tcb", ImVec2(sz.x + 4, sz.y + 2));
        bool hv = ImGui::IsItemHovered();
        ImGui::GetWindowDrawList()->AddText(f, fontSize, ImVec2(p.x + 2, p.y), hv ? IM_COL32(112, 177, 250, 255) : ui::kCyan, tc.c_str());
        if (hv) ui::Tip("Playhead position|Hours : minutes : seconds : frames. Click and type a time to jump there - e.g. 1:30 or 00:01:30:12, or +15 to move 15 frames.");
        if (click) { tcEdit_ = true; std::snprintf(tcBuf_, sizeof tcBuf_, "%s", tc.c_str()); }
    }
    ImGui::PopID();
    return changed;
}

bool Editor::init(const std::string& assetsDir, UIFonts fonts) {
    assetsDir_ = assetsDir;
    fonts_ = fonts;
    ui::SetTitleFont(fonts_.bold);
    proj_.resetDefault();
    SDL_AudioSpec want{}, have{};
    want.freq = kSampleRate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    audioDev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    exportSettings_.path = (fs::u8path(homeDir()) / "Videos" / "FrameByFrame export.mp4").u8string();
    pro::load();
    loadSettings();
    proxy::setCacheDir(appConfigFile("proxies"));
    i18n::load(assetsDir_ + "/lang", uiLang_);
    bgr::setModelDir(assetsDir_ + "/models");
    setStickerDir(assetsDir_ + "/stickers");
    libraryReady();  // web: starts loading stored projects
    modelPath_ = findCaptionModel();
#ifdef __EMSCRIPTEN__
    exportResIdx_ = 1;  // 720p: exporting in the browser is slower
#endif
    return true;
}

static bool isProjectFile(const std::string& p) {
    std::string e = lowerExt(p);
    return e == ".fbf" || e == ".rfp";
}

void Editor::shutdown() {
    if (!showHome_ && modified_) autosave(true);
    packCancel_ = true;
    if (packThread_.joinable()) packThread_.join();
    freeLibraryTextures();
    exporter_.cancel();
    if (audioDev_) SDL_CloseAudioDevice(audioDev_);
    captionJob_.cancel();
    for (auto& m : proj_.media) { freeTexture(m.tex); freeTexture(m.stripTex); }
    for (auto& t : filterTex_) freeTexture(t);
    for (auto& t : effectTex_) freeTexture(t);
    for (auto& st : stickers_) freeTexture(st.tex);
    freeTexture(previewTex_);
    freeTexture(logoTex_);
}

bool Editor::busy() const {
    if (playing_ || exporter_.running() || drag_ != Drag::None || needRender_) return true;
    if (captionJob_.running() || downloader_.running()) return true;
    for (auto& m : proj_.media)
        if (m.strip && !m.strip->ready) return true;
    if (ImGui::GetTime() < toastUntil_) return true;
    for (auto& m : proj_.media)
        if (m.wave && !m.wave->ready) return true;
    return leftTab_ == 4 || leftTab_ == 5;  // animated previews
}

void Editor::toast(const std::string& msg0) {
    std::string msg = i18n::trs(msg0);
    if (std::getenv("FBF_LOG_TOASTS")) std::printf("[toast] %s\n", msg.c_str());
    toast_ = msg;
    toastDur_ = std::clamp(1.8 + msg.size() * 0.035, 2.5, 6.0);
    toastUntil_ = ImGui::GetTime() + toastDur_;
}

// ================================================================== undo
Editor::Snapshot Editor::snap() const { return {proj_.tracks, proj_.width, proj_.height, proj_.nextId, proj_.bgColor, proj_.name}; }
void Editor::restore(const Snapshot& s) {
    proj_.tracks = s.tracks;
    proj_.width = s.w;
    proj_.height = s.h;
    proj_.nextId = std::max(proj_.nextId, s.nextId);
    proj_.bgColor = s.bg;
    proj_.name = s.name;
    if (!proj_.findClip(selClip_)) selClip_ = -1;
    dirty();
}
void Editor::pushUndo() {
    undo_.push_back(snap());
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
    modified_ = true;
}
void Editor::undo() {
    if (undo_.empty()) return;
    redo_.push_back(snap());
    restore(undo_.back());
    undo_.pop_back();
}
void Editor::redo() {
    if (redo_.empty()) return;
    undo_.push_back(snap());
    restore(redo_.back());
    redo_.pop_back();
}

Clip* Editor::selected() { return selClip_ >= 0 ? proj_.findClip(selClip_) : nullptr; }
Track* Editor::selectedTrack() { return selClip_ >= 0 ? proj_.trackOfClip(selClip_) : nullptr; }

// ================================================================== media
void Editor::startWaveform(MediaItem& m) {
    if (!m.wave) return;
#ifdef __EMSCRIPTEN__
    auto b = std::make_unique<WaveformBuilder>();
    b->begin(m.path, m.duration, m.wave);
    waveJobs_.push_back(std::move(b));
#else
    std::thread(computeWaveform, m.path, m.duration, m.wave).detach();
#endif
}

void Editor::openImportDialog() {
#ifdef __EMSCRIPTEN__
    webio::openPicker(webio::Media);
#else
    browser_.open(FileBrowser::Mode::Import);
#endif
}

void Editor::openProjectDialog() {
#ifdef __EMSCRIPTEN__
    webio::openPicker(webio::ProjectFile);
#else
    browser_.open(FileBrowser::Mode::OpenProject);
#endif
}

void Editor::ensureMediaTexture(MediaItem& m) {
    if (!m.tex && !m.thumb.empty()) m.tex = makeTexture(m.thumb.data(), m.thumbW, m.thumbH);
    if (!m.stripTex && m.strip && m.strip->ready && m.strip->count > 0 && !m.strip->atlas.empty())
        m.stripTex = makeTexture(m.strip->atlas.data(), m.strip->atlasW, m.strip->atlasH);
}

void Editor::importFiles(const std::vector<std::string>& paths) {
    for (auto& p : paths)
        if (isProjectFile(p)
#ifdef __EMSCRIPTEN__
            || lowerExt(p) == ".zip"
#endif
        ) { openProject(p); return; }
    if (showHome_) { newProject(); showHome_ = false; }
    bool timelineEmpty = proj_.duration() <= 0;
    std::vector<int> added;
    int fails = 0;
    for (auto& p : paths) {
        bool dup = false;
        std::string fname = fs::u8path(p).filename().u8string();
        uint64_t fsize = 0;
        std::string fprint;  // computed only if a missing item has the same size
        {
            std::error_code ec;
            fsize = (uint64_t)fs::file_size(fs::u8path(p), ec);
        }
        for (auto& m : proj_.media) {
            bool sameContent = false;
            if (m.missing && m.fileSize && m.fileSize == fsize && !m.fingerprint.empty()) {
                if (fprint.empty()) fprint = fbf::fingerprint(p);
                sameContent = fprint == m.fingerprint;
            }
            if (m.missing && (sameContent || fs::u8path(m.path).filename().u8string() == fname)) {  // re-link a missing file
                std::string err;
                m.path = p;
                if (probeMedia(m, err)) {
                    m.missing = false; freeTexture(m.tex); freeTexture(m.stripTex); startWaveform(m); startFilmstrip(m); dirty();
                    // the other missing files are often in the same folder
                    int more = relinkMissing(proj_, {fs::u8path(p).parent_path().u8string()}, 1);
                    toast(more ? "Re-linked " + fname + " and " + std::to_string(more) + " more" : "Re-linked " + fname);
                }
                dup = true;
            } else if (m.path == p && !m.missing) {
                dup = true;
            }
        }
        if (dup) continue;
        MediaItem m;
        m.id = proj_.newId();
        m.path = p;
        std::string err;
        if (!probeMedia(m, err)) { ++fails; toast(fs::u8path(p).filename().u8string() + ": " + err); continue; }
        startWaveform(m);
        startFilmstrip(m);
        added.push_back(m.id);
        proj_.media.push_back(std::move(m));
    }
    if (!added.empty()) {
        if (timelineEmpty)  // like starting a new project: drop everything straight onto the timeline
            for (int id : added) addMediaToTimeline(id);
        toast("Imported " + std::to_string(added.size()) + " item" + (added.size() > 1 ? "s" : ""));
    } else if (!fails && !paths.empty()) {
        toast("Already in your media");
    }
}

void Editor::onDropFile(const std::string& path) { importFiles({path}); }

void Editor::removeMedia(int mediaId) {
    for (auto& t : proj_.tracks)
        t.clips.erase(std::remove_if(t.clips.begin(), t.clips.end(), [&](const Clip& c) { return c.mediaId == mediaId; }), t.clips.end());
    for (auto it = proj_.media.begin(); it != proj_.media.end(); ++it)
        if (it->id == mediaId) { freeTexture(it->tex); freeTexture(it->stripTex); proj_.media.erase(it); break; }
    proj_.packMainTrack();
    undo_.clear();
    redo_.clear();
    if (!proj_.findClip(selClip_)) selClip_ = -1;
    dirty();
}

void Editor::setRatio(int w, int h) {
    if (w <= 0 || h <= 0) {  // "Original": use the first main-track clip
        Track* mt = proj_.mainTrack();
        const MediaItem* m = (mt && !mt->clips.empty()) ? proj_.findMedia(mt->clips.front().mediaId) : nullptr;
        if (!m || m->width <= 0) { toast("Add a video first"); return; }
        double ar = m->width / (double)m->height;
        if (ar < 1) { w = 1080; h = (int)std::lround(1080 / ar) & ~1; }
        else { h = 1080; w = (int)std::lround(1080 * ar) & ~1; }
    }
    if (w == proj_.width && h == proj_.height) return;
    pushUndo();
    proj_.width = w;
    proj_.height = h;
    dirty();
}

// An empty track that isn't Main or Audio has no fixed kind yet: the first thing put on it decides.
static bool isFlexTrack(const Track& t) { return !t.main && t.type != TrackType::Audio && t.clips.empty(); }
static void claimTrack(Project& p, Track& t, TrackType type) {
    if (t.type == type || t.main || type == TrackType::Audio) return;
    t.type = type;
    bool generic = t.name.rfind("Track", 0) == 0 || t.name.rfind("Overlay", 0) == 0 || t.name.rfind("Text", 0) == 0;
    if (!generic) return;
    int n = 1;
    for (auto& o : p.tracks) if (&o != &t && o.type == type && !o.main) ++n;
    t.name = std::string(type == TrackType::Text ? "Text " : "Overlay ") + std::to_string(n);
}

int Editor::insertTrack(TrackType type, int index) {
    Track t;
    t.id = proj_.newId();
    t.type = type;
    int n = 1;
    for (auto& o : proj_.tracks) if (o.type == type && !o.main) ++n;
    t.name = std::string(type == TrackType::Video ? "Overlay " : type == TrackType::Text ? "Text " : "Audio ") + std::to_string(n);
    int mainIdx = 0;
    for (size_t i = 0; i < proj_.tracks.size(); ++i) if (proj_.tracks[i].main) mainIdx = (int)i;
    // CapCut rules: video/text tracks sit above the main track, audio tracks below it
    if (type == TrackType::Audio) index = std::clamp(index, mainIdx + 1, (int)proj_.tracks.size());
    else index = std::clamp(index, 0, mainIdx);
    proj_.tracks.insert(proj_.tracks.begin() + index, t);
    return index;
}

void Editor::pruneEmptyTrack(int trackId) {
    for (size_t i = 0; i < proj_.tracks.size(); ++i)
        if (proj_.tracks[i].id == trackId && !proj_.tracks[i].main && proj_.tracks[i].clips.empty()) {
            proj_.tracks.erase(proj_.tracks.begin() + i);
            return;
        }
}

void Editor::addMediaToTimeline(int mediaId, int trackIdx, double at, bool withUndo) {
    MediaItem* m = proj_.findMedia(mediaId);
    if (!m) return;
    bool visual = m->hasVideo;
    if (proj_.duration() <= 0) fitPending_ = true;
    if (visual && proj_.duration() <= 0 && m->width > 0) {  // first clip decides the canvas, like "Original"
        double ar = m->width / (double)m->height;
        if (ar < 1) { proj_.width = 1080; proj_.height = (int)std::lround(1080 / ar) & ~1; }
        else { proj_.height = 1080; proj_.width = (int)std::lround(1080 * ar) & ~1; }
    }
    // pick track
    Track* t = nullptr;
    if (trackIdx >= 0 && trackIdx < (int)proj_.tracks.size()) {
        Track& cand = proj_.tracks[trackIdx];
        if (visual && isFlexTrack(cand) && !cand.locked) claimTrack(proj_, cand, TrackType::Video);
        if ((cand.type == TrackType::Video && visual) || (cand.type == TrackType::Audio && m->hasAudio)) t = &cand;
    }
    if (withUndo) pushUndo();
    if (!t) {
        if (visual) t = proj_.mainTrack();
        else {
            for (auto& tr : proj_.tracks) if (tr.type == TrackType::Audio) { t = &tr; break; }
            if (!t) { addTrack(TrackType::Audio); undo_.pop_back(); t = &proj_.tracks.back(); }
        }
    }
    if (!t) return;
    Clip c;
    c.id = proj_.newId();
    c.mediaId = mediaId;
    c.in = 0;
    c.out = m->isImage ? 3.0 : m->duration;
    if (t->type == TrackType::Audio && visual) c.volume = 1.0f;
    if (t->main) {
        double end = 0;
        for (auto& o : t->clips) end = std::max(end, o.end());
        if (at < 0 || at >= end) c.start = end + 1;
        else {
            c.start = end + 1;
            for (auto& o : t->clips)
                if (at >= o.start && at < o.end()) { c.start = at < (o.start + o.end()) / 2 ? o.start - 1e-4 : o.start + 1e-4; break; }
        }
        t->clips.push_back(c);
        proj_.packMainTrack();
    } else {
        c.start = at < 0 ? playhead_ : at;
        for (int guard = 0; guard < 1000; ++guard) {
            bool moved = false;
            for (auto& o : t->clips)
                if (overlaps(c, o)) { c.start = o.end(); moved = true; }
            if (!moved) break;
        }
        t->clips.push_back(c);
    }
    selClip_ = c.id;
    dirty();
}

void Editor::addTrack(TrackType type) {
    pushUndo();
    Track t;
    t.id = proj_.newId();
    t.type = type;
    int n = 1;
    for (auto& o : proj_.tracks) if (o.type == type && !o.main) ++n;
    t.name = std::string(type == TrackType::Video ? "Track " : type == TrackType::Text ? "Text " : "Audio ") + std::to_string(n);
    if (type == TrackType::Text) proj_.tracks.insert(proj_.tracks.begin(), t);
    else if (type == TrackType::Audio) proj_.tracks.push_back(t);
    else {
        size_t idx = 0;
        for (size_t i = 0; i < proj_.tracks.size(); ++i) if (proj_.tracks[i].main) idx = i;
        proj_.tracks.insert(proj_.tracks.begin() + idx, t);
    }
    dirty();
}

void Editor::addTextPreset(int idx) {
    const TextPreset& p = kTextPresets[std::clamp(idx, 0, kNumTextPresets - 1)];
    Clip c;
    c.id = proj_.newId();
    c.in = 0;
    c.out = 3;
    c.start = playhead_;
    c.text = p.sample;
    c.fontSize = p.size;
    c.fontWeight = p.weight;
    c.color = p.color;
    c.stroke = p.stroke;
    c.strokeColor = p.strokeColor;
    c.background = p.bg;
    c.bgColor = p.bgColor;
    c.textAnim = p.anim;
    c.posY = p.posY;
    pushUndo();
    Track* target = nullptr;
    for (auto& t : proj_.tracks)  // an empty track takes it first
        if (isFlexTrack(t) && !t.locked) { claimTrack(proj_, t, TrackType::Text); target = &t; break; }
    for (auto& t : proj_.tracks) {
        if (target) break;
        if (t.type != TrackType::Text || t.locked) continue;
        bool free = true;
        for (auto& o : t.clips) if (overlaps(c, o)) free = false;
        if (free) { target = &t; break; }
    }
    if (!target) {
        addTrack(TrackType::Text);
        undo_.pop_back();
        target = &proj_.tracks.front();
    }
    target->clips.push_back(c);
    selClip_ = c.id;
    inspectorTab_ = 0;
    dirty();
}

void Editor::resolveOverlaps(Track& t) {
    if (t.main) { proj_.packMainTrack(); return; }
    std::stable_sort(t.clips.begin(), t.clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
    for (size_t i = 1; i < t.clips.size(); ++i)
        if (t.clips[i].start < t.clips[i - 1].end()) t.clips[i].start = t.clips[i - 1].end();
}

bool Editor::trackHasOverlap(const Track& t) const {
    for (size_t i = 0; i < t.clips.size(); ++i)
        for (size_t j = i + 1; j < t.clips.size(); ++j)
            if (overlaps(t.clips[i], t.clips[j])) return true;
    return false;
}

void Editor::splitAtPlayhead() {
    auto inside = [&](const Clip& o) { return playhead_ > o.start + 0.03 && playhead_ < o.end() - 0.03; };
    int target = -1;
    if (Clip* c = selected(); c && inside(*c)) target = c->id;
    if (target < 0)
        if (Track* mt = proj_.mainTrack())
            for (auto& o : mt->clips) if (inside(o)) target = o.id;
    Track* tr = target >= 0 ? proj_.trackOfClip(target) : nullptr;
    if (!tr) { toast("Move the playhead over a clip to split"); return; }
    if (tr->locked) { toast("Track is locked"); return; }
    pushUndo();
    for (size_t i = 0; i < tr->clips.size(); ++i) {
        Clip& o = tr->clips[i];
        if (o.id != target) continue;
        Clip b = o;
        double local = playhead_ - o.start;
        double cut = o.sourceTime(local);
        if (o.isStill() || tr->type == TrackType::Text || (proj_.findMedia(o.mediaId) && proj_.findMedia(o.mediaId)->isImage)) {
            b.in = 0; b.out = (o.out - o.in) - local * o.speed; o.out = o.in + local * o.speed;
        } else if (o.reversed) { o.in = cut; b.out = cut; }
        else { o.out = cut; b.in = cut; }
        {
            Clip orig = o;
            orig.in = std::min(o.in, b.in);
            orig.out = std::max(o.out, b.out);
            if (!orig.ramp.empty()) { remapRamp(o, orig); remapRamp(b, orig); }
        }
        o.fadeOut = 0;
        b.id = proj_.newId();
        b.start = playhead_;
        b.fadeIn = 0;
        b.transition = TransitionType::None;
        b.keyframes.clear();
        std::vector<Keyframe> keep;
        for (auto& k : o.keyframes) { if (k.t <= local) keep.push_back(k); else b.keyframes.push_back({k.t - local, k.x}); }
        if (!o.keyframes.empty()) {  // both halves keep their look at the cut
            XForm atCut = o.xformAt(local);
            keep.push_back({local, atCut});
            b.keyframes.insert(b.keyframes.begin(), {0.0, atCut});
        }
        o.keyframes = keep;
        tr->clips.insert(tr->clips.begin() + i + 1, b);
        selClip_ = b.id;
        break;
    }
    dirty();
}

void Editor::deleteSelected() {
    if (!multiSel_.empty()) {  // several clips
        pushUndo();
        std::set<int> ids = multiSel_;
        if (selClip_ >= 0) ids.insert(selClip_);
        for (auto& t : proj_.tracks) {
            if (t.locked) continue;
            t.clips.erase(std::remove_if(t.clips.begin(), t.clips.end(), [&](const Clip& c) { return ids.count(c.id) > 0; }), t.clips.end());
        }
        proj_.packMainTrack();
        std::vector<int> empty;
        for (auto& t : proj_.tracks) if (!t.main && t.clips.empty()) empty.push_back(t.id);
        for (int id : empty) pruneEmptyTrack(id);
        toast("Deleted " + std::to_string(ids.size()) + " clips");
        multiSel_.clear();
        selClip_ = -1;
        dirty();
        return;
    }
    Track* tr = selectedTrack();
    if (!tr) return;
    if (tr->locked) { toast("Track is locked"); return; }
    pushUndo();
    tr->clips.erase(std::remove_if(tr->clips.begin(), tr->clips.end(), [&](const Clip& c) { return c.id == selClip_; }), tr->clips.end());
    if (tr->main) proj_.packMainTrack();
    else pruneEmptyTrack(tr->id);
    selClip_ = -1;
    dirty();
}

// Delete and close the gap (later clips on the same track slide left), like CapCut's ripple delete.
void Editor::rippleDelete() {
    std::set<int> ids = multiSel_;
    if (selClip_ >= 0) ids.insert(selClip_);
    if (ids.empty()) return;
    pushUndo();
    for (auto& t : proj_.tracks) {
        if (t.locked) continue;
        std::vector<std::pair<double, double>> gaps;
        for (auto& c : t.clips) if (ids.count(c.id)) gaps.push_back({c.start, c.duration()});
        if (gaps.empty()) continue;
        t.clips.erase(std::remove_if(t.clips.begin(), t.clips.end(), [&](const Clip& c) { return ids.count(c.id) > 0; }), t.clips.end());
        if (t.main) continue;
        for (auto& c : t.clips) {
            double shift = 0;
            for (auto& g : gaps) if (c.start >= g.first - 1e-6) shift += g.second;
            c.start = std::max(0.0, c.start - shift);
        }
    }
    proj_.packMainTrack();
    multiSel_.clear();
    selClip_ = -1;
    dirty();
}

// Cut out the quiet parts of a clip (pauses in speech), closing the gaps.
int Editor::removeSilences(int clipId) {
    Clip* cp = proj_.findClip(clipId);
    Track* tr = proj_.trackOfClip(clipId);
    if (!cp || !tr) return 0;
    const MediaItem* m = proj_.findMedia(cp->mediaId);
    if (!m || !m->hasAudio) { toast("This clip has no sound"); return 0; }
    if (!m->wave || !m->wave->ready) { toast("Still reading the audio - try again in a second"); return 0; }
    if (cp->reversed || !cp->ramp.empty() || cp->isStill()) { toast("Turn off reverse / speed curve first"); return 0; }
    const auto& pk = m->wave->peaks;  // 100 per second
    int a = std::max(0, (int)(cp->in * 100)), b = std::min((int)pk.size(), (int)(cp->out * 100));
    if (b - a < 100) return 0;
    std::vector<float> v(pk.begin() + a, pk.begin() + b);
    std::vector<float> sorted = v;
    std::sort(sorted.begin(), sorted.end());
    float floor = sorted[sorted.size() * 15 / 100], loud = sorted[sorted.size() * 95 / 100];
    float thr = std::max(floor * 2.5f, floor + (loud - floor) * 0.12f);
    // smooth a little so single syllables don't count as silence
    std::vector<bool> quiet(v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        float mx = 0;
        for (int k = -3; k <= 3; ++k) if ((long)i + k >= 0 && i + k < v.size()) mx = std::max(mx, v[i + k]);
        quiet[i] = mx < thr;
    }
    const double pad = 0.12, minGap = silenceMinGap_;
    std::vector<std::pair<double, double>> keep;  // source ranges
    double segStart = cp->in;
    size_t i = 0;
    int removed = 0;
    while (i < quiet.size()) {
        if (!quiet[i]) { ++i; continue; }
        size_t j = i;
        while (j < quiet.size() && quiet[j]) ++j;
        double q0 = cp->in + i / 100.0, q1 = cp->in + j / 100.0;
        bool atStart = i == 0, atEnd = j == quiet.size();
        if (q1 - q0 >= minGap) {
            double cutA = atStart ? q0 : q0 + pad, cutB = atEnd ? q1 : q1 - pad;
            if (cutB > cutA + 0.05) {
                if (cutA > segStart + 0.05) keep.push_back({segStart, cutA});
                segStart = cutB;
                ++removed;
            }
        }
        i = j;
    }
    if (cp->out > segStart + 0.05) keep.push_back({segStart, cp->out});
    if (!removed || keep.empty()) return 0;
    pushUndo();
    Clip orig = *cp;
    double oldDur = orig.duration(), t = orig.start;
    std::vector<Clip> parts;
    for (size_t k = 0; k < keep.size(); ++k) {
        Clip c = orig;
        c.id = k == 0 ? orig.id : proj_.newId();
        c.in = keep[k].first;
        c.out = keep[k].second;
        c.start = t;
        c.keyframes.clear();
        c.fadeIn = k == 0 ? orig.fadeIn : 0;
        c.fadeOut = k + 1 == keep.size() ? orig.fadeOut : 0;
        if (k) c.transition = TransitionType::None;
        t += c.duration();
        parts.push_back(c);
    }
    double shift = oldDur - (t - orig.start);
    auto& cl = tr->clips;
    cl.erase(std::remove_if(cl.begin(), cl.end(), [&](const Clip& c) { return c.id == orig.id; }), cl.end());
    if (!tr->main)
        for (auto& c : cl) if (c.start >= orig.start) c.start -= shift;
    cl.insert(cl.end(), parts.begin(), parts.end());
    std::sort(cl.begin(), cl.end(), [](const Clip& x, const Clip& y) { return x.start < y.start; });
    if (tr->main) proj_.packMainTrack();
    selClip_ = orig.id;
    dirty();
    char msg[96];
    std::snprintf(msg, sizeof msg, "Removed %d pause%s (%.1fs shorter)", removed, removed > 1 ? "s" : "", shift);
    toast(msg);
    return removed;
}

void Editor::toggleMarker() {
    pushUndo();
    double tol = 6.0 / pps_;
    for (size_t i = 0; i < proj_.markers.size(); ++i)
        if (std::fabs(proj_.markers[i] - playhead_) < tol) { proj_.markers.erase(proj_.markers.begin() + i); dirty(); return; }
    proj_.markers.push_back(playhead_);
    std::sort(proj_.markers.begin(), proj_.markers.end());
    dirty();
}

void Editor::duplicateSelected() {
    Track* tr = selectedTrack();
    Clip* c = selected();
    if (!tr || !c) return;
    pushUndo();
    Clip d = *c;
    d.id = proj_.newId();
    d.start = c->end();
    if (tr->main) {
        d.start = c->start + 1e-4;
        tr->clips.push_back(d);
        proj_.packMainTrack();
    } else {
        for (int guard = 0; guard < 1000; ++guard) {
            bool moved = false;
            for (auto& o : tr->clips)
                if (overlaps(d, o)) { d.start = o.end(); moved = true; }
            if (!moved) break;
        }
        tr->clips.push_back(d);
    }
    selClip_ = d.id;
    dirty();
}

void Editor::extractAudio(int clipId) {
    Clip* c = proj_.findClip(clipId);
    Track* src = proj_.trackOfClip(clipId);
    if (!c || !src || src->type != TrackType::Video) return;
    const MediaItem* m = proj_.findMedia(c->mediaId);
    if (!m || !m->hasAudio) { toast("This clip has no audio"); return; }
    pushUndo();
    Clip a = *c;
    a.id = proj_.newId();
    a.muted = false;
    a.transition = TransitionType::None;
    c = proj_.findClip(clipId);
    c->muted = true;
    Track* target = nullptr;
    for (auto& t : proj_.tracks) {
        if (t.type != TrackType::Audio) continue;
        bool free = true;
        for (auto& o : t.clips) if (overlaps(a, o)) free = false;
        if (free) { target = &t; break; }
    }
    if (!target) { addTrack(TrackType::Audio); undo_.pop_back(); target = &proj_.tracks.back(); }
    target->clips.push_back(a);
    selClip_ = a.id;
    toast("Audio extracted");
    dirty();
}

// ================================================================== project files
void Editor::newProject() {
    for (auto& m : proj_.media) { freeTexture(m.tex); freeTexture(m.stripTex); }
    stripJobs_.clear();
    waveJobs_.clear();
    stopAudio();
    playing_ = false;
    proj_.resetDefault();
    projectPath_.clear();
    undo_.clear();
    redo_.clear();
    selClip_ = -1;
    playhead_ = 0;
    scrollX_ = 0;
    previewComp_.pool().clear();
    previewMixer_.reset();
    filterThumbFor_ = -2;
    modified_ = false;
    needRender_ = true;
}

// Looks for missing media in the given folders: same size first (cheap), then the same content
// fingerprint (so renamed files are found too), or the same file name for old projects.
int Editor::relinkMissing(Project& p, const std::vector<std::string>& dirs, int depth) {
    struct Want { MediaItem* m; std::string name; };
    std::vector<Want> want;
    for (auto& m : p.media)
        if (!m.sticker) {
            std::error_code ec;
            if (!fs::exists(fs::u8path(m.path), ec)) want.push_back({&m, fs::u8path(m.path).filename().u8string()});
        }
    if (want.empty()) return 0;
    int found = 0, scanned = 0;
    std::function<void(const fs::path&, int)> walk = [&](const fs::path& dir, int d) {
        std::error_code ec;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (want.empty() || ++scanned > 20000) return;
            std::error_code e2;
            if (it->is_directory(e2)) {
                std::string n = it->path().filename().u8string();
                if (d > 0 && !n.empty() && n[0] != '.' && n != "node_modules" && n != "AppData") walk(it->path(), d - 1);
                continue;
            }
            if (!it->is_regular_file(e2)) continue;
            uint64_t sz = (uint64_t)it->file_size(e2);
            std::string fname = it->path().filename().u8string();
            std::string fp;
            for (size_t i = 0; i < want.size(); ++i) {
                MediaItem* m = want[i].m;
                bool match = false;
                if (m->fileSize && m->fileSize == sz && !m->fingerprint.empty()) {
                    if (fp.empty()) fp = fbf::fingerprint(it->path().u8string());
                    match = fp == m->fingerprint;
                } else if (m->fingerprint.empty() && fname == want[i].name) {
                    match = true;
                }
                if (match) {
                    m->path = it->path().u8string();
                    m->missing = false;
                    want.erase(want.begin() + i);
                    ++found;
                    break;
                }
            }
        }
    };
    for (auto& d : dirs) if (!d.empty()) walk(fs::u8path(d), depth);
    return found;
}

bool Editor::openProject(const std::string& pathIn) {
    std::string path = pathIn;
#ifdef __EMSCRIPTEN__
    if (lowerExt(path) == ".zip") {  // projects downloaded from the web version come zipped
        mz_zip_archive z{};
        std::string got;
        if (mz_zip_reader_init_file(&z, path.c_str(), 0)) {
            for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); ++i) {
                char nm[512];
                mz_zip_reader_get_filename(&z, i, nm, sizeof nm);
                std::string n = nm;
                if (isProjectFile(n)) {
                    std::error_code ec;
                    fs::create_directories("/projects", ec);
                    got = "/projects/" + fs::u8path(n).filename().u8string();
                    if (!mz_zip_reader_extract_to_file(&z, i, got.c_str(), 0)) got.clear();
                    break;
                }
            }
            mz_zip_reader_end(&z);
        }
        if (got.empty()) { toast("That zip doesn't contain a FrameByFrame project"); return false; }
        path = got;
    }
#endif
    Project p;
    std::string err;
    fbf::LoadInfo info;
    bool legacy = !fbf::isFbf(path);
    std::string extractTo = (fs::u8path(libraryDir()) / "Media").u8string();
    if (legacy ? !loadProject(p, path, err) : !fbf::load(p, path, info, err, extractTo)) {
        toast("Can't open: " + err);
        return false;
    }
    // try to find moved media automatically before reporting anything as missing
    {
        std::vector<std::string> dirs = {fs::u8path(path).parent_path().u8string(), extractTo};
#ifndef __EMSCRIPTEN__
        fs::path home;
#ifdef _WIN32
        if (const wchar_t* h = _wgetenv(L"USERPROFILE")) home = fs::path(h);
#else
        if (const char* h = std::getenv("HOME")) home = fs::u8path(h);
#endif
        if (!home.empty())
            for (const char* sub : {"Videos", "Pictures", "Music", "Downloads", "Desktop", "Documents", "Movies"})
                dirs.push_back((home / sub).u8string());
#endif
        relinkMissing(p, dirs, 2);
    }
    int missing = 0;
    for (auto& m : p.media) {
        std::string e;
        if (!probeMedia(m, e)) { ++missing; m.missing = true; m.name = fs::u8path(m.path).filename().u8string() + " (missing)"; continue; }
    }
    newProject();
    proj_ = std::move(p);
    for (auto& m : proj_.media) if (!m.missing) { startWaveform(m); startFilmstrip(m); }
    projectPath_ = path;
    modified_ = false;
    showHome_ = false;
    lastSavedAt_ = std::max(0.001, ImGui::GetTime());
    lastAutosave_ = ImGui::GetTime();
    bool fromOutside = fs::u8path(path).parent_path() != fs::u8path(libraryDir());
#ifdef __EMSCRIPTEN__
    fromOutside = false;
    if (fs::u8path(path).parent_path() != fs::u8path(libraryDir())) projectPath_ = uniqueProjectPath(proj_.name);  // keep it in the browser library
#endif
    if (info.meta.packaged) {
        // a package is something you share: edit a working copy in the library and leave the package untouched
        projectPath_ = uniqueProjectPath(proj_.name);
        fromOutside = false;
        modified_ = true;
        autosave(true);
    }
    if (legacy) {
        // old ReelForge project: upgrade it to a .fbf next to the original (the original is kept)
        fs::path np = fs::u8path(path);
        np.replace_extension(".fbf");
        std::error_code ec;
        projectPath_ = fs::exists(np, ec) ? uniqueProjectPath(proj_.name) : np.u8string();
        modified_ = true;
        autosave(true);
    }
    if (fromOutside) addRecent(projectPath_);
    std::string msg = "Opened " + proj_.name;
    if (legacy) msg = "Upgraded to the new .fbf format and opened";
    if (info.extractedMedia) msg = "Unpacked " + std::to_string(info.extractedMedia) + " media file" + (info.extractedMedia > 1 ? "s" : "") + " from the package";
    if (!info.signatureOk) msg = "Heads up: this project was changed outside FrameByFrame";
    if (!info.warnings.empty()) msg = info.warnings.front();
#ifdef __EMSCRIPTEN__
    if (missing) msg = "Opened - now import the project's media files to re-link them";
#else
    if (missing) msg = std::to_string(missing) + " media file(s) could not be found - import them again to re-link";
#endif
    for (auto& t : proj_.tracks)  // reload AI cut-outs (instant when cached)
        for (auto& c : t.clips) if (c.bgRemove) queueBgRemoval(c);
    toast(msg);
    return true;
}

void Editor::saveProject(bool saveAs) {
    if (!saveAs) {
        autosave(true);
        toast(projectPath_.empty() ? "Nothing to save yet" : "Saved to your projects");
        return;
    }
#ifdef __EMSCRIPTEN__
    {  // download a copy of the project file
        std::error_code ec;
        fs::create_directories("/projects", ec);
        std::string name = proj_.name.empty() ? "project" : proj_.name;
        for (char& ch : name) if (ch == '/' || ch == '\\') ch = '_';
        std::string path = "/projects/" + name + ".fbf";
        std::string err;
        if (writeProject(path, err)) {
            // browsers only allow common file types to be downloaded, so the .fbf travels inside a zip
            std::string zip = path + ".zip";
            std::error_code ec;
            fs::remove(zip, ec);
            std::ifstream in(path, std::ios::binary);
            std::string data((std::istreambuf_iterator<char>(in)), {});
            std::string inner = name + ".fbf";
            if (mz_zip_add_mem_to_archive_file_in_place(zip.c_str(), inner.c_str(), data.data(), data.size(), nullptr, 0, MZ_NO_COMPRESSION)) {
                webio::download(zip, name + ".fbf.zip", "application/zip", false);
                toast("Project downloaded - open the .zip in FrameByFrame to continue editing");
            } else toast("Could not prepare the download");
        } else toast("Could not save the project: " + err);
        return;
    }
#else
    packNext_ = false;
    browser_.open(FileBrowser::Mode::SaveProject, proj_.name + ".fbf");
#endif
}

// ================================================================== playback
void Editor::seek(double t) {
    playhead_ = std::clamp(t, 0.0, std::max(0.0, proj_.duration()));
    needRender_ = true;
    if (playing_) startAudio();
}

void Editor::startAudio() {
    playStart_ = audioPos_ = playhead_;
    samplesQueued_ = 0;
    playStartTicks_ = SDL_GetTicks64();
    if (audioDev_) {
        SDL_ClearQueuedAudio(audioDev_);
        SDL_PauseAudioDevice(audioDev_, 0);
    }
}
void Editor::stopAudio() {
    if (audioDev_) {
        SDL_PauseAudioDevice(audioDev_, 1);
        SDL_ClearQueuedAudio(audioDev_);
    }
}
void Editor::togglePlay() {
    if (!playing_) {
        if (proj_.duration() <= 0) return;
        if (playhead_ >= proj_.duration() - 0.05) playhead_ = 0;
        playing_ = true;
        startAudio();
    } else {
        playing_ = false;
        stopAudio();
    }
}
void Editor::pumpAudio() {
    if (!playing_) return;
    if (audioDev_) {
        long long queued = SDL_GetQueuedAudioSize(audioDev_) / 8;
        const int chunk = 1024;
        static std::vector<float> buf(chunk * 2);
        while (queued < kSampleRate * 0.15) {
            previewMixer_.mix(proj_, audioPos_, chunk, buf.data());
            if (recording_ && recMuteTimeline_) std::fill(buf.begin(), buf.end(), 0.0f);
            for (int k = 0; k < chunk; ++k) {  // levels for the meters
                meterRawL_ = std::max(meterRawL_, std::fabs(buf[k * 2]));
                meterRawR_ = std::max(meterRawR_, std::fabs(buf[k * 2 + 1]));
            }
            SDL_QueueAudio(audioDev_, buf.data(), chunk * 8);
            audioPos_ += chunk / (double)kSampleRate;
            samplesQueued_ += chunk;
            queued += chunk;
        }
        playhead_ = playStart_ + (samplesQueued_ - queued) / (double)kSampleRate;
    } else {
        playhead_ = playStart_ + (SDL_GetTicks64() - playStartTicks_) / 1000.0;
    }
    if (playhead_ >= proj_.duration()) {
        playhead_ = proj_.duration();
        playing_ = false;
        stopAudio();
    }
    needRender_ = true;
}

// ================================================================== frame
void Editor::frame() {
#ifdef __EMSCRIPTEN__
    {
        std::vector<std::string> media;
        for (auto& f : webio::takeReady()) {
            if (f.kind == webio::ProjectFile) openProject(f.path);
            else if (f.kind == webio::ModelFile) { modelPath_ = f.path; toast("Caption model loaded"); }
            else media.push_back(f.path);
        }
        if (!media.empty()) importFiles(media);
        exporter_.pump(28);
        auto t0 = SDL_GetTicks64();
        while (!waveJobs_.empty() && SDL_GetTicks64() - t0 < 8) {
            if (waveJobs_.front()->step(8)) waveJobs_.erase(waveJobs_.begin());
        }
        while (!stripJobs_.empty() && SDL_GetTicks64() - t0 < 16) {
            if (stripJobs_.front()->step(8)) stripJobs_.erase(stripJobs_.begin());
        }
        captionJob_.pump(40);
        EM_ASM({ Module.rfDirty = $0; }, modified_ ? 1 : 0);
    }
#endif
    pumpAudio();
    pumpRecording();
    pumpBgRemoval();
    pumpMotion();
    if (pendingPauses_ && selClip_ >= 0) {  // test hook
        Clip* pc = proj_.findClip(selClip_);
        const MediaItem* pm = pc ? proj_.findMedia(pc->mediaId) : nullptr;
        if (pm && pm->wave && pm->wave->ready) { pendingPauses_ = false; removeSilences(selClip_); }
    }
    handleShortcuts();
    if (capWasRunning_ && captionJob_.finished()) {
        capWasRunning_ = false;
        std::string err = captionJob_.error();
        std::printf("[captions] finished, error='%s'\n", err.c_str());
        capDetected_ = captionJob_.detected();
        if (err.empty()) applyCaptions(captionJob_.takeResults());
        else toast(err == "Cancelled" ? "Captions cancelled" : "Captions failed: " + err);
    }
    if (downloader_.finished()) {
        if (downloader_.ok()) { modelPath_ = downloader_.dest(); toast("Caption model ready"); }
        else toast("Download failed - check your internet connection, or choose a model file you already have");
        downloader_.reset();
    }
    for (auto& m : proj_.media) ensureMediaTexture(m);

    // autosave (CapCut-style: projects are always kept)
    if (!showHome_ && modified_ && drag_ == Drag::None && ImGui::GetTime() - lastAutosave_ > autosaveSecs_) autosave(false);

    ImGuiViewport* vp = ImGui::GetMainViewport();
    float W = vp->Size.x, H = vp->Size.y, X = vp->Pos.x, Y = vp->Pos.y;
    if (showHome_) {
        drawHome();
        if (browser_.draw()) {
            if (browser_.mode() == FileBrowser::Mode::Import) importFiles(browser_.results);
            else if (browser_.mode() == FileBrowser::Mode::OpenProject) openProject(browser_.results[0]);
        }
        drawToast(X, Y + 18, W);
        return;
    }
    // ---- layout: rounded panels on a dark canvas, every divider can be dragged
    const float topH = 54, gap = 6, m = 6;
    if (leftW_ <= 0) leftW_ = std::max(380.0f, std::floor(W * 0.26f));
    if (rightW_ <= 0) rightW_ = std::max(346.0f, std::floor(W * 0.23f));
    if (timelineH_ <= 0) timelineH_ = std::floor((H - topH) * 0.42f);
    leftW_ = std::clamp(leftW_, 300.0f, std::max(300.0f, W * 0.4f));
    rightW_ = std::clamp(rightW_, 280.0f, std::max(280.0f, W * 0.35f));
    timelineH_ = std::clamp(timelineH_, 190.0f, std::max(190.0f, H - topH - 260));
    float upperH = H - topH - timelineH_ - gap - m;
    float upperY = Y + topH, lowerY = upperY + upperH + gap;
    float playerX = X + m + leftW_ + gap, playerW = W - 2 * m - leftW_ - rightW_ - 2 * gap;

    if (previewMax_) {
        drawTopBar(X, Y, W, topH);
        drawPlayer(X + m, upperY, W - 2 * m, H - topH - m);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) previewMax_ = false;
        if (!ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Space, false)) togglePlay();
        drawExportDialog();
        return;
    }
    drawTopBar(X, Y, W, topH);
    if (workspace_ == 1) drawScopes(X + m, upperY, leftW_, upperH);
    else if (workspace_ == 2) drawMixer(X + m, upperY, leftW_, upperH);
    else drawLeftPanel(X + m, upperY, leftW_, upperH);
    drawPlayer(playerX, upperY, playerW, upperH);
    drawInspector(X + W - m - rightW_, upperY, rightW_, upperH);
    const float meterW = std::floor(58 * std::max(1.0f, ImGui::GetFontSize() / 15.0f));
    drawTimeline(X + m, lowerY, W - 2 * m - meterW - gap, timelineH_);
    drawMeters(X + W - m - meterW, lowerY, meterW, timelineH_);

    {  // splitters
        ImGuiIO& io = ImGui::GetIO();
        ImVec2 mp = io.MousePos;
        ImRect hSplit(ImVec2(X, upperY + upperH), ImVec2(X + W, lowerY));
        ImRect lSplit(ImVec2(playerX - gap, upperY), ImVec2(playerX, upperY + upperH));
        ImRect rSplit(ImVec2(playerX + playerW, upperY), ImVec2(playerX + playerW + gap, upperY + upperH));
        bool free = !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        int hover = 0;
        if (free) { if (hSplit.Contains(mp)) hover = 1; else if (lSplit.Contains(mp)) hover = 2; else if (rSplit.Contains(mp)) hover = 3; }
        if (splitDrag_ == 0 && hover && ImGui::IsMouseClicked(0)) splitDrag_ = hover;
        if (splitDrag_ && !io.MouseDown[0]) splitDrag_ = 0;
        int s2 = splitDrag_ ? splitDrag_ : hover;
        if (s2) ImGui::SetMouseCursor(s2 == 1 ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
        if (splitDrag_ == 1) timelineH_ -= io.MouseDelta.y;
        if (splitDrag_ == 2) leftW_ += io.MouseDelta.x;
        if (splitDrag_ == 3) rightW_ -= io.MouseDelta.x;
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        ImU32 hl = IM_COL32(36, 130, 238, 160);
        if (s2 == 1) bg->AddLine(ImVec2(X + W * 0.5f - 30, hSplit.GetCenter().y), ImVec2(X + W * 0.5f + 30, hSplit.GetCenter().y), hl, 3);
        if (s2 == 2) bg->AddLine(ImVec2(lSplit.GetCenter().x, upperY + upperH * 0.5f - 30), ImVec2(lSplit.GetCenter().x, upperY + upperH * 0.5f + 30), hl, 3);
        if (s2 == 3) bg->AddLine(ImVec2(rSplit.GetCenter().x, upperY + upperH * 0.5f - 30), ImVec2(rSplit.GetCenter().x, upperY + upperH * 0.5f + 30), hl, 3);
    }

    if (browser_.draw()) {
        switch (browser_.mode()) {
            case FileBrowser::Mode::Import: importFiles(browser_.results); break;
            case FileBrowser::Mode::OpenProject: openProject(browser_.results[0]); break;
            case FileBrowser::Mode::SaveProject: {
                std::string target = browser_.results[0];
                if (lowerExt(target) != ".fbf") target = fs::u8path(target).replace_extension(".fbf").u8string();
                if (packNext_) { packNext_ = false; startPackage(target); break; }
                projectPath_ = target;
                autosave(true);
                addRecent(projectPath_);
                toast("Saved to " + fs::u8path(projectPath_).filename().u8string());
                break;
            }
            case FileBrowser::Mode::ExportVideo:
                exportSettings_.path = browser_.results[0];
                exportOpen_ = true;
                break;
            case FileBrowser::Mode::ModelFile:
                modelPath_ = browser_.results[0];
                toast("Caption model selected");
                break;
            case FileBrowser::Mode::LutFile:
                if (Clip* lc = proj_.findClip(browserClip_)) { pushUndo(); lc->lutPath = browser_.results[0]; lc->lutAmount = 1; dirty(); toast("LUT applied"); }
                break;
            case FileBrowser::Mode::FontFile: {
                // keep a copy with the projects so the font is still there next time
                fs::path dir = fs::u8path(libraryDir()) / "Fonts";
                std::error_code ec;
                fs::create_directories(dir, ec);
                fs::path dst = dir / fs::u8path(browser_.results[0]).filename();
                fs::copy_file(fs::u8path(browser_.results[0]), dst, fs::copy_options::overwrite_existing, ec);
                std::string use = ec ? browser_.results[0] : dst.u8string();
                if (Clip* fc = proj_.findClip(browserClip_)) { pushUndo(); fc->fontFile = use; dirty(); }
                fontsScanned_ = false;
                toast("Font added");
                break;
            }
        }
    }
    drawExportDialog();
    drawPackageDialog();
    drawShortcuts();
    drawSettings();

    if (confirmNew_) { ImGui::OpenPopup("New project?"); confirmNew_ = false; }
    if (ImGui::BeginPopupModal("New project?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Unsaved changes will be lost. Start a new project?");
        if (ImGui::Button("New project", ImVec2(140, 0))) { newProject(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    drawToast(X, Y + topH + 8, W);
}

// Notification pill under the top bar: slides in, fades out.
void Editor::drawToast(float X, float y, float W) {
    double now = ImGui::GetTime();
    if (now >= toastUntil_ || toast_.empty()) return;
    double age = now - (toastUntil_ - toastDur_), left = toastUntil_ - now;
    float a = (float)std::min({1.0, age / 0.18, left / 0.35});
    float slide = (1 - (float)std::min(1.0, age / 0.22)) * -12;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    ImVec2 ts = ImGui::CalcTextSize(toast_.c_str());
    float wpx = ts.x + 54;
    ImVec2 p(X + W * 0.5f - wpx * 0.5f, y + slide);
    ImVec2 q(p.x + wpx, p.y + ts.y + 22);
    fg->AddRectFilled(ImVec2(p.x, p.y + 4), ImVec2(q.x, q.y + 6), IM_COL32(0, 0, 0, (int)(90 * a)), 20);
    fg->AddRectFilled(p, q, IM_COL32(32, 32, 42, (int)(245 * a)), 20);
    fg->AddRect(p, q, IM_COL32(255, 255, 255, (int)(26 * a)), 20);
    ImVec2 dc(p.x + 20, (p.y + q.y) * 0.5f);
    int v0 = fg->VtxBuffer.Size;
    fg->AddCircleFilled(dc, 5, IM_COL32_WHITE);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(fg, v0, fg->VtxBuffer.Size, ImVec2(dc.x - 5, dc.y), ImVec2(dc.x + 5, dc.y), IM_COL32(36, 130, 238, (int)(255 * a)), IM_COL32(36, 130, 238, (int)(255 * a)));
    fg->AddText(ImVec2(p.x + 36, p.y + 11), IM_COL32(255, 255, 255, (int)(255 * a)), toast_.c_str());
}

void Editor::handleShortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || browser_.isOpen() || exportOpen_) return;
    bool ctrl = io.KeyCtrl || io.KeySuper;
    double frameT = 1.0 / proj_.fps;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) togglePlay();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_B, false)) splitAtPlayhead();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) { if (io.KeyShift) redo(); else undo(); }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) redo();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) duplicateSelected();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_G, false)) { if (ImGui::GetIO().KeyShift) ungroupSelected(); else groupSelected(); }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) saveProject(io.KeyShift);
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) openProjectDialog();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_I, false)) openImportDialog();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_E, false)) exportOpen_ = true;
    if (!ctrl && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) {
        if (io.KeyShift) rippleDelete(); else deleteSelected();
    }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_M, false)) toggleMarker();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) {  // select all clips
        multiSel_.clear();
        selClip_ = -1;
        for (auto& t : proj_.tracks) for (auto& c : t.clips) { if (selClip_ < 0) selClip_ = c.id; else multiSel_.insert(c.id); }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) seek(playhead_ - (io.KeyShift ? 1.0 : frameT));
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) seek(playhead_ + (io.KeyShift ? 1.0 : frameT));
    if (ImGui::IsKeyPressed(ImGuiKey_Home)) seek(0);
    if (ImGui::IsKeyPressed(ImGuiKey_End)) seek(proj_.duration());
    if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) pps_ = std::min(600.0f, pps_ * 1.25f);
    if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) pps_ = std::max(2.0f, pps_ / 1.25f);
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { selClip_ = -1; multiSel_.clear(); }
    if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Slash, false)) shortcutsOpen_ = true;
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_K, false)) toggleKeyframe();
    // pro editor keys: tools and the In / Out range
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_V, false)) tool_ = 0;
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) tool_ = 1;
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_H, false)) tool_ = 2;
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_I, false)) { proj_.inPoint = playhead_; if (proj_.outPoint >= 0 && proj_.outPoint <= proj_.inPoint) proj_.outPoint = -1; dirty(); }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) { proj_.outPoint = playhead_; if (proj_.inPoint >= proj_.outPoint) proj_.inPoint = -1; dirty(); }
    if (ctrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_X, false)) { proj_.inPoint = proj_.outPoint = -1; dirty(); toast("In and Out cleared"); }
    if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_I, false) && proj_.inPoint >= 0) seek(proj_.inPoint);
    if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_O, false) && proj_.outPoint >= 0) seek(proj_.outPoint);
    if (ctrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_E, false)) exportFrame();
}

void Editor::drawShortcuts() {
    if (shortcutsOpen_ && !ImGui::IsPopupOpen("Keyboard shortcuts")) ImGui::OpenPopup("Keyboard shortcuts");
    ImGui::SetNextWindowSize(ImVec2(520, 0));
    if (!ImGui::BeginPopupModal("Keyboard shortcuts", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted("Keyboard shortcuts");
    if (fonts_.bold) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 4));
    struct K { const char* keys; const char* what; };
    static const K ks[] = {
        {"Space", "Play / pause"}, {"Ctrl + B", "Split at playhead"}, {"Delete", "Delete selected clip"},
        {"V / C / H", "Select / Razor / Hand tool"}, {"I / O", "Mark In / Mark Out"}, {"Shift + I / O", "Go to In / Out"},
        {"Ctrl + Shift + X", "Clear In and Out"}, {"Ctrl + Shift + E", "Export the current frame as a picture"},
        {"Ctrl + D", "Duplicate clip"}, {"Ctrl + G", "Group into a compound clip"}, {"Ctrl + Shift + G", "Ungroup"}, {"Shift + Delete", "Ripple delete (close the gap)"},
        {"Ctrl/Shift + click", "Select several clips (or drag a box)"}, {"Ctrl + A", "Select all clips"},
        {"M", "Add / remove marker"}, {"Ctrl + Z / Ctrl + Y", "Undo / redo"}, {"K", "Add / remove keyframe"},
        {"Left / Right", "Step one frame (Shift: one second)"}, {"Home / End", "Jump to start / end"},
        {"+ / -", "Zoom the timeline"}, {"Ctrl + S", "Save (Shift: save as)"}, {"Ctrl + O", "Open project"},
        {"Ctrl + I", "Import media"}, {"Ctrl + E", "Export video"}, {"Esc", "Deselect"}, {"?", "This list"},
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (auto& k : ks) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 ts = ImGui::CalcTextSize(k.keys);
        dl->AddRectFilled(ImVec2(p.x, p.y - 2), ImVec2(p.x + ts.x + 16, p.y + ts.y + 4), IM_COL32(255, 255, 255, 16), 6);
        dl->AddRect(ImVec2(p.x, p.y - 2), ImVec2(p.x + ts.x + 16, p.y + ts.y + 4), IM_COL32(255, 255, 255, 30), 6);
        dl->AddText(ImVec2(p.x + 8, p.y), col::white, k.keys);
        ImGui::SetCursorScreenPos(ImVec2(p.x + 190, p.y));
        ImGui::TextDisabled("%s", k.what);
    }
    ImGui::Dummy(ImVec2(0, 6));
    if (ui::GradientButton("Got it", ImVec2(-1, 34)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { shortcutsOpen_ = false; ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

static bool beginPanel(const char* id, float x, float y, float w, float h, ImU32 bg = col::panel, float rounding = 12) {
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, bg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, rounding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    bool r = ImGui::Begin(id, nullptr,
                          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                              ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    return r;
}

static bool accentButton(const char* label, ImVec2 size = ImVec2(0, 0)) {
    label = i18n::tr(label);
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.439f, 0.694f, 0.980f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.122f, 0.439f, 0.800f, 1));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
    bool r = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return r;
}

// ================================================================== top bar
void Editor::drawTopBar(float x, float y, float w, float h) {
    beginPanel("##topbar", x, y, w, h, col::panelDark, 0);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos();
    // logo + wordmark
    drawLogo(dl, wp.x + 16, wp.y + (h - 30) * 0.5f, 30);
    {
        ImFont* f = fonts_.bold ? fonts_.bold : ImGui::GetFont();
        float fs = ImGui::GetFontSize() * 1.12f, tx = wp.x + 54, ty = wp.y + (h - fs) * 0.5f;
        const char* parts[3] = {"Frame", "By", "Frame"};
        ImU32 cols[3] = {col::white, IM_COL32(92, 168, 255, 255), col::white};
        for (int i = 0; i < 3; ++i) { dl->AddText(f, fs, ImVec2(tx, ty), cols[i], parts[i]); tx += f->CalcTextSizeA(fs, FLT_MAX, 0, parts[i]).x; }
    }

    // compact icon toolbar
    auto tbtn = [&](const char* icon, const char* tip) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 7));
        bool r = ImGui::Button(icon);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ui::Tip(tip);
        ImGui::SameLine(0, 2);
        return r;
    };
    float by = (h - (ImGui::GetFontSize() + 14)) * 0.5f;
    ImGui::SetCursorPos(ImVec2(186, by));
    if (tbtn(ICON_HOME, "Home|Go back to the start screen with all your projects. Your work is saved first.")) { goHome(); ImGui::End(); return; }
    {
        ImVec2 c = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(c.x + 4, wp.y + 16), ImVec2(c.x + 4, wp.y + h - 16), IM_COL32(255, 255, 255, 25));
        ImGui::SetCursorScreenPos(ImVec2(c.x + 10, c.y));
    }
    if (tbtn(ICON_NEW, "New project|Start a fresh, empty project. The current one is saved.")) { autosave(true); startNewProject(proj_.width, proj_.height); }
    if (tbtn(ICON_OPEN, "Open (Ctrl+O)|Open a FrameByFrame project (.fbf) from anywhere on your PC.")) openProjectDialog();
    if (tbtn(ICON_SAVE, "Save (Ctrl+S)|Save the project now. FrameByFrame also saves automatically.")) saveProject(false);
    if (tbtn(ICON_IMPORT, "Import (Ctrl+I)|Add videos, photos and music from your PC to the media library.")) openImportDialog();
    if (tbtn(ICON_UNDO, "Undo (Ctrl+Z)|Take back your last change. You can undo many steps.")) undo();
    if (tbtn(ICON_REDO, "Redo (Ctrl+Y)|Bring back a change you just undid.")) redo();
    if (tbtn(ICON_SETTINGS, "Settings|Preview quality, autosave, export folder, graphics card and updates.")) settingsOpen_ = true;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 7));
    if (ImGui::Button("File " ICON_CHEVRON_DOWN)) ImGui::OpenPopup("filemenu");
    const float fileEndX = ImGui::GetItemRectMax().x;
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (ImGui::BeginPopup("filemenu")) {
        if (ImGui::MenuItem(ICON_SAVE "  Save", "Ctrl+S")) saveProject(false);
#ifdef __EMSCRIPTEN__
        if (ImGui::MenuItem(ICON_DOWNLOAD "  Download project (.fbf)")) saveProject(true);
#else
        if (ImGui::MenuItem(ICON_SAVE "  Save as...")) saveProject(true);
        if (ImGui::MenuItem(ICON_DOWNLOAD "  Package project (media inside)...")) {
            if (proj_.duration() <= 0) toast("Add something to the timeline first");
            else { packNext_ = true; browser_.open(FileBrowser::Mode::SaveProject, proj_.name + " (packaged).fbf"); }
        }
#endif
        ImGui::Separator();
        if (ImGui::MenuItem(ICON_IMPORT "  Import media...", "Ctrl+I")) openImportDialog();
        if (ImGui::MenuItem(ICON_CAPTIONS "  Export subtitles (.srt)")) exportSrt();
        ImGui::Separator();
        if (ImGui::MenuItem(ICON_SETTINGS "  Settings...")) settingsOpen_ = true;
        if (ImGui::MenuItem("Keyboard shortcuts", "?")) shortcutsOpen_ = true;
        ImGui::Separator();
        if (ImGui::MenuItem(ICON_DOWNLOAD "  Get the main FrameByFrame app")) openLink(kMainAppUrl, "Main app");
        if (ImGui::MenuItem(ICON_GLOBE "  See more of my work")) openLink(kMyWorkUrl, "My work");
        ImGui::EndPopup();
    }

    const float leftEnd = fileEndX - wp.x + 12;  // end of the File menu
    // right side: resolution chip (measured first so everything else fits around it)
    char res[48];
    std::snprintf(res, sizeof res, "%dx%d  %g fps", proj_.width, proj_.height, proj_.fps);
    const float rw = ImGui::CalcTextSize(res).x;
    const float chipX = w - 150 - rw - 26;
    // project name (editable) with its save-state dot, just left of the chip
    float nameRoom = std::clamp(chipX - leftEnd - 360, 0.0f, 230.0f);
    float nameX = chipX - nameRoom - 16;
    if (nameRoom >= 130) {
        ImGui::SetCursorPos(ImVec2(nameX, (h - ImGui::GetFrameHeight()) * 0.5f));
        float fieldW = nameRoom - 64;
        ImGui::SetNextItemWidth(fieldW);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(255, 255, 255, 14));
        if (fonts_.bold) ImGui::PushFont(fonts_.bold);
        std::string before = proj_.name;
        float tw = std::min(ImGui::CalcTextSize(proj_.name.c_str()).x, fieldW - 12);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(std::max(6.0f, (fieldW - tw) - 6), 6));
        if (ImGui::InputText("##pname", &proj_.name)) modified_ = true;
        ImGui::PopStyleVar();
        if (ImGui::IsItemActivated()) undo_.push_back(Snapshot{proj_.tracks, proj_.width, proj_.height, proj_.nextId, proj_.bgColor, before});
        if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ui::Tip("Project name|Click to rename. The file on disk is renamed with it.");
        if (fonts_.bold) ImGui::PopFont();
        ImGui::PopStyleColor(2);
        ImVec2 r = ImGui::GetItemRectMax();
        float cy = (ImGui::GetItemRectMin().y + r.y) * 0.5f;
        bool saved = !modified_ && lastSavedAt_ > 0;
        dl->AddCircleFilled(ImVec2(r.x + 8, cy), 3.5f, saved ? IM_COL32(80, 145, 220, 255) : IM_COL32(60, 151, 255, 255));
        dl->AddText(ImVec2(r.x + 16, cy - ImGui::GetFontSize() * 0.5f), col::dim, i18n::tr(saved ? "Saved" : modified_ ? "Editing" : ""));
    } else {  // no room for the name: just the save-state dot
        bool saved = !modified_ && lastSavedAt_ > 0;
        dl->AddCircleFilled(ImVec2(wp.x + chipX - 12, wp.y + h * 0.5f), 4.0f, saved ? IM_COL32(80, 145, 220, 255) : IM_COL32(60, 151, 255, 255));
        if (ImGui::IsMouseHoveringRect(ImVec2(wp.x + chipX - 20, wp.y), ImVec2(wp.x + chipX - 4, wp.y + h)))
            ui::Tip((proj_.name + "|" + i18n::tr(saved ? "Saved" : "Editing")).c_str());
        nameX = chipX - 24;
    }
    {  // resolution chip
        ImVec2 cp(wp.x + chipX, wp.y + (h - 26) * 0.5f);
        dl->AddRectFilled(cp, ImVec2(cp.x + rw + 18, cp.y + 26), IM_COL32(255, 255, 255, 10), 13);
        dl->AddText(ImVec2(cp.x + 9, cp.y + 13 - ImGui::GetFontSize() * 0.5f), col::dim, res);
    }
    // workspaces in the middle (Premiere-style): each one rearranges the panels for a job
    {
        static const char* names[] = {"Edit", "Color", "Audio", "Captions"};
        static const char* icons[] = {ICON_VIDEO, ICON_PALETTE, ICON_MIXER, ICON_CAPTIONS};
        static const char* tips[] = {"Edit workspace|Media, preview, clip settings and timeline - for cutting and arranging.",
                                     "Color workspace|Scopes on the left (waveform, RGB parade, vectorscope, histogram) and the colour tools on the right.",
                                     "Audio workspace|Audio mixer with faders, Mute and Solo per track, and the audio tools on the right.",
                                     "Captions workspace|Captions panel open and a taller timeline for timing subtitles."};
        float gap = 4, padX = 12;
        float wsW[4], total = 0;
        bool iconsOnly = false;
        for (int i = 0; i < 4; ++i) { wsW[i] = ImGui::CalcTextSize(i18n::tr(names[i])).x + ImGui::CalcTextSize(icons[i]).x + padX * 2 + 6; total += wsW[i] + gap; }
        float room = nameX - leftEnd - 16;
        if (total > room) {  // not enough space: icons only
            iconsOnly = true;
            total = 0;
            for (int i = 0; i < 4; ++i) { wsW[i] = ImGui::CalcTextSize(icons[i]).x + padX * 2; total += wsW[i] + gap; }
        }
        if (total <= room) {
            float sx = std::max(leftEnd + 8, std::min(w * 0.5f - total * 0.5f, nameX - total - 8));
            float th = 32, ty = (h - th) * 0.5f;
            dl->AddRectFilled(ImVec2(wp.x + sx - 4, wp.y + ty - 3), ImVec2(wp.x + sx + total, wp.y + ty + th + 3), IM_COL32(255, 255, 255, 8), 10);
            for (int i = 0; i < 4; ++i) {
                ImGui::SetCursorPos(ImVec2(sx, ty));
                ImGui::PushID(i + 900);
                bool clicked = ImGui::InvisibleButton("ws", ImVec2(wsW[i], th));
                bool hv = ImGui::IsItemHovered();
                ImGui::PopID();
                ImVec2 a(wp.x + sx, wp.y + ty), b(a.x + wsW[i], a.y + th);
                bool on = workspace_ == i;
                if (on) {
                    int vs = dl->VtxBuffer.Size;
                    dl->AddRectFilled(a, b, col::white, 8);
                    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, vs, dl->VtxBuffer.Size, a, b, IM_COL32(29, 104, 190, 255), IM_COL32(29, 104, 190, 255));
                } else if (hv) dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 16), 8);
                ImU32 tc = on ? col::white : hv ? col::white : col::dim;
                float cxp = a.x + padX, cyp = a.y + th * 0.5f;
                dl->AddText(ImVec2(cxp, cyp - ImGui::GetFontSize() * 0.5f), tc, icons[i]);
                if (!iconsOnly) dl->AddText(ImVec2(cxp + ImGui::CalcTextSize(icons[i]).x + 6, cyp - ImGui::GetFontSize() * 0.5f), tc, i18n::tr(names[i]));
                if (hv) ui::Tip(tips[i]);
                if (clicked) setWorkspace(i);
                sx += wsW[i] + gap;
            }
        }
    }
    ImGui::SetCursorPos(ImVec2(w - 138, (h - 34) * 0.5f));
    if (ui::GradientButton(ICON_EXPORT "  Export", ImVec2(124, 34))) {
        if (proj_.duration() <= 0) toast("Add something to the timeline first");
        else {
            if (exportSettings_.path.empty() || fs::u8path(exportSettings_.path).stem().u8string() == "FrameByFrame export") {
                fs::path dir = fs::u8path(homeDir()) / "Videos";
                std::error_code ec;
                if (!fs::is_directory(dir, ec)) dir = fs::u8path(homeDir());
                exportSettings_.path = (dir / fs::u8path(proj_.name + ".mp4")).u8string();
            }
            exportOpen_ = true;
        }
    }
    ImGui::End();
}

// ================================================================== left panel
void Editor::drawLeftPanel(float x, float y, float w, float h) {
    beginPanel("##left", x, y, w, h);
    struct Tab { const char* icon; const char* label; };
    static const Tab tabs[] = {{ICON_MEDIA, "Media"}, {ICON_AUDIO, "Audio"}, {ICON_TEXT, "Text"}, {ICON_STICKER, "Stickers"},
                               {ICON_EFFECTS, "Effects"}, {ICON_TRANSITION, "Transitions"}, {ICON_FILTER, "Filters"}, {ICON_CAPTIONS, "Captions"}};
    const int n = 8;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float avail = ImGui::GetContentRegionAvail().x, tabH = 50;
    ImFont* small = fonts_.tiny ? fonts_.tiny : ImGui::GetFont();
    ImFont* ic = fonts_.icons ? fonts_.icons : ImGui::GetFont();
    // every tab gets room for its own word; one shared text size for all labels
    float fsz = small->FontSize, sum = 0, lw[8];
    const char* tl[8];
    for (int i = 0; i < n; ++i) tl[i] = i18n::tr(tabs[i].label);
    for (int i = 0; i < n; ++i) { lw[i] = std::max(22.0f, small->CalcTextSizeA(fsz, FLT_MAX, 0, tl[i]).x); sum += lw[i]; }
    const float minPad = 6;
    if (sum + minPad * n > avail) {
        float k = std::max(0.7f, (avail - minPad * n) / sum);
        fsz *= k;
        sum = 0;
        for (int i = 0; i < n; ++i) { lw[i] *= k; sum += lw[i]; }
    }
    float extra = std::max(0.0f, avail - sum) / n;
    for (int i = 0; i < n; ++i) {
        float tabW = lw[i] + extra;
        if (i) ImGui::SameLine(0, 0);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("tab", ImVec2(tabW, tabH))) leftTab_ = i;
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        ImU32 tc = leftTab_ == i ? col::accent : (hov ? col::white : col::dim);
        if (leftTab_ == i) dl->AddRectFilled(ImVec2(p.x + 2, p.y + 2), ImVec2(p.x + tabW - 2, p.y + tabH - 2), IM_COL32(36, 130, 238, 28), 8);
        ImVec2 is = ic->CalcTextSizeA(ic->FontSize, FLT_MAX, 0, tabs[i].icon);
        dl->AddText(ic, ic->FontSize, ImVec2(p.x + (tabW - is.x) * 0.5f, p.y + 6), tc, tabs[i].icon);
        ImVec2 ts = small->CalcTextSizeA(fsz, FLT_MAX, 0, tl[i]);
        dl->AddText(small, fsz, ImVec2(p.x + (tabW - ts.x) * 0.5f, p.y + tabH - ts.y - 5), tc, tl[i]);
    }
    ImGui::Separator();
    ImGui::BeginChild("##leftcontent", ImVec2(0, 0), ImGuiChildFlags_None);
    switch (leftTab_) {
        case 0: drawMediaTab(); break;
        case 1: drawAudioTab(); break;
        case 2: drawTextTab(); break;
        case 3: drawStickerTab(); break;
        case 4: drawEffectsTab(); break;
        case 5: drawTransitionTab(); break;
        case 6: drawFilterTab(); break;
        case 7: drawCaptionsTab(); break;
    }
    ImGui::EndChild();
    ImGui::End();
}

static int gridColumns(float cardW) {
    float avail = ImGui::GetContentRegionAvail().x;
    return std::max(1, (int)((avail + 8) / (cardW + 8)));
}
// width that makes `cols` cards exactly fill the row
static float fillWidth(int cols) {
    float avail = ImGui::GetContentRegionAvail().x;
    return std::floor((avail - 8 * (cols - 1)) / cols);
}

void Editor::drawMediaTab() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float bw = ImGui::GetContentRegionAvail().x;
    if (ImGui::InvisibleButton("##import", ImVec2(bw, 64))) openImportDialog();
    bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(p, ImVec2(p.x + bw, p.y + 64), hov ? IM_COL32(36, 130, 238, 22) : col::card, 10);
    {  // dashed outline
        ImU32 dc = hov ? col::accent : IM_COL32(90, 90, 105, 255);
        for (float xx = p.x + 10; xx < p.x + bw - 10; xx += 12) {
            dl->AddLine(ImVec2(xx, p.y), ImVec2(std::min(xx + 6, p.x + bw - 10), p.y), dc, 1.2f);
            dl->AddLine(ImVec2(xx, p.y + 64), ImVec2(std::min(xx + 6, p.x + bw - 10), p.y + 64), dc, 1.2f);
        }
        for (float yy = p.y + 10; yy < p.y + 54; yy += 12) {
            dl->AddLine(ImVec2(p.x, yy), ImVec2(p.x, std::min(yy + 6, p.y + 54)), dc, 1.2f);
            dl->AddLine(ImVec2(p.x + bw, yy), ImVec2(p.x + bw, std::min(yy + 6, p.y + 54)), dc, 1.2f);
        }
    }
    const char* l1 = ICON_IMPORT "  Import media";
    l1 = i18n::tr(l1);
    const char* l2 = i18n::tr("Videos, photos and music - or drag files in here");
    {  // both lines shrink to stay inside the box
        ImFont* f = ImGui::GetFont();
        float fs1 = ImGui::GetFontSize(), fs2 = ImGui::GetFontSize() * 0.92f;
        float w1 = f->CalcTextSizeA(fs1, FLT_MAX, 0, l1).x, w2 = f->CalcTextSizeA(fs2, FLT_MAX, 0, l2).x;
        if (w1 > bw - 20) { fs1 *= (bw - 20) / w1; w1 = bw - 20; }
        if (w2 > bw - 20) { fs2 *= (bw - 20) / w2; w2 = bw - 20; }
        dl->AddText(f, fs1, ImVec2(p.x + (bw - w1) / 2, p.y + 12), col::white, l1);
        dl->AddText(f, fs2, ImVec2(p.x + (bw - w2) / 2, p.y + 36), col::dim, l2);
    }
    ImGui::Dummy(ImVec2(0, 6));

    if (std::none_of(proj_.media.begin(), proj_.media.end(), [](const MediaItem& m) { return !m.sticker; })) {
        ImGui::TextWrapped("Your imported media shows up here. Double-click an item (or drag it onto the timeline) to use it.");
        return;
    }
    // filter pills
    {
        int counts[4] = {0, 0, 0, 0};
        for (auto& m : proj_.media) {
            if (m.sticker) continue;
            counts[0]++;
            if (m.hasVideo && !m.isImage) counts[1]++;
            else if (m.isImage) counts[2]++;
            else counts[3]++;
        }
        const char* names[] = {"All", "Videos", "Photos", "Audio"};
        // one segmented row that always fits the panel (text shrinks instead of spilling out)
        static char lbls[4][48];
        const char* ptrs[4];
        for (int i = 0; i < 4; ++i) {
            std::snprintf(lbls[i], sizeof lbls[i], counts[i] ? "%s %d" : "%s", i18n::tr(names[i]), counts[i]);
            ptrs[i] = lbls[i];
        }
        float vbW = ImGui::GetFrameHeight() + 4;  // iconButton width
        ui::Segmented("##mediafilter", ptrs, 4, &mediaFilter_, ImGui::GetContentRegionAvail().x - vbW * 2 - 10);
        // grid / list view (like the icon and list views of Premiere's Project panel)
        ImGui::SameLine(0, 6);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2);
        if (iconButton(ICON_GRID, "Thumbnails|Show media as big pictures.", true, !mediaList_)) mediaList_ = false;
        ImGui::SameLine(0, 2);
        if (iconButton(ICON_LIST, "List|Show media as a list with length, size and frame rate - handy with lots of files.", true, mediaList_)) mediaList_ = true;
        ImGui::Dummy(ImVec2(0, 2));
    }
    std::set<int> used;
    for (auto& t : proj_.tracks)
        for (auto& c : t.clips) used.insert(c.mediaId);
    if (mediaList_) {
        int addL = -1, removeL = -1;
        static int sortCol = 0;
        static bool sortDesc = false;
        if (ImGui::BeginTable("##medialist", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Sortable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH,
                              ImVec2(0, ImGui::GetContentRegionAvail().y))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn(i18n::tr("Name"), ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn(i18n::tr("Length"), ImGuiTableColumnFlags_WidthStretch, 1.1f);
            ImGui::TableSetupColumn(i18n::tr("Size"), ImGuiTableColumnFlags_WidthStretch, 1.3f);
            ImGui::TableSetupColumn("fps", ImGuiTableColumnFlags_WidthStretch, 0.7f);
            ImGui::TableHeadersRow();
            if (ImGuiTableSortSpecs* ss = ImGui::TableGetSortSpecs())
                if (ss->SpecsCount > 0) { sortCol = ss->Specs[0].ColumnIndex; sortDesc = ss->Specs[0].SortDirection == ImGuiSortDirection_Descending; }
            std::vector<MediaItem*> rows;
            for (auto& m : proj_.media) {
                if (m.sticker) continue;
                int kind = (m.hasVideo && !m.isImage) ? 1 : m.isImage ? 2 : 3;
                if (mediaFilter_ && mediaFilter_ != kind) continue;
                rows.push_back(&m);
            }
            std::stable_sort(rows.begin(), rows.end(), [&](MediaItem* a, MediaItem* b) {
                bool lt;
                switch (sortCol) {
                    case 1: lt = a->duration < b->duration; break;
                    case 2: lt = (long long)a->width * a->height < (long long)b->width * b->height; break;
                    case 3: lt = a->fps < b->fps; break;
                    default: lt = a->name < b->name;
                }
                return sortDesc ? !lt && a != b : lt;
            });
            float rowH = 34;
            for (MediaItem* m : rows) {
                ImGui::PushID(m->id);
                ImGui::TableNextRow(0, rowH);
                ImGui::TableSetColumnIndex(0);
                ImVec2 rp = ImGui::GetCursorScreenPos();
                ImGui::Selectable("##row", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, rowH));
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) addL = m->id;
                if (ImGui::BeginDragDropSource()) {
                    ImGui::SetDragDropPayload("RF_MEDIA", &m->id, sizeof(int));
                    ImGui::Text("%s", m->name.c_str());
                    ImGui::EndDragDropSource();
                }
                if (ImGui::BeginPopupContextItem("ctxl")) {
                    if (ImGui::MenuItem("Add to timeline")) addL = m->id;
                    if (ImGui::MenuItem("Remove from project")) removeL = m->id;
                    ImGui::EndPopup();
                }
                if (ImGui::IsItemHovered()) ui::Tip((m->name + "|Double-click to add at the playhead, or drag onto the timeline.").c_str());
                ImDrawList* tl = ImGui::GetWindowDrawList();
                ImVec2 t0(rp.x, rp.y + 3), t1(rp.x + 48, rp.y + rowH - 3);
                if (m->tex) tl->AddImageRounded(texId(m->tex), t0, t1, ImVec2(0, 0), ImVec2(1, 1), col::white, 4);
                else {
                    tl->AddRectFilled(t0, t1, IM_COL32(24, 45, 70, 255), 4);
                    for (int b = 0; b < 6; ++b) { float bh = 4 + 10 * std::fabs(std::sin(b * 1.7f + m->id)); float bx = t0.x + 8 + b * 6; tl->AddRectFilled(ImVec2(bx, (t0.y + t1.y - bh) / 2), ImVec2(bx + 3, (t0.y + t1.y + bh) / 2), IM_COL32(103, 163, 230, 255), 1); }
                }
                if (used.count(m->id)) tl->AddCircleFilled(ImVec2(t1.x - 4, t0.y + 4), 3.5f, IM_COL32(80, 145, 220, 255));
                float colW = ImGui::GetContentRegionAvail().x;
                tl->PushClipRect(ImVec2(rp.x + 54, rp.y), ImVec2(rp.x + colW, rp.y + rowH), true);
                tl->AddText(ImVec2(rp.x + 56, rp.y + (rowH - ImGui::GetFontSize()) / 2), col::white, m->name.c_str());
                tl->PopClipRect();
                auto cell = [&](int ci, const std::string& txt) {
                    ImGui::TableSetColumnIndex(ci);
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (rowH - ImGui::GetFontSize()) / 2);
                    ImGui::TextDisabled("%s", txt.c_str());
                };
                cell(1, m->isImage ? std::string(i18n::tr("Photo")) : formatTime(m->duration, false));
                cell(2, m->width > 0 ? std::to_string(m->width) + "x" + std::to_string(m->height) : std::string("-"));
                char fb[16];
                if (m->fps > 0 && m->hasVideo && !m->isImage) std::snprintf(fb, sizeof fb, "%.4g", m->fps); else std::snprintf(fb, sizeof fb, "-");
                cell(3, fb);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (addL >= 0) addMediaToTimeline(addL, -1, playhead_);
        if (removeL >= 0) removeMedia(removeL);
        return;
    }
    float availW = ImGui::GetContentRegionAvail().x;
    int cols = std::max(2, (int)((availW + 8) / (118 + 8)));
    const float cw = std::floor((availW - 8 * (cols - 1)) / cols), thumbH = std::floor(cw * 0.6f);
    int removeId = -1, addId = -1;
    int shown = 0;
    for (size_t i = 0; i < proj_.media.size(); ++i) {
        MediaItem& m = proj_.media[i];
        if (m.sticker) continue;
        int kind = (m.hasVideo && !m.isImage) ? 1 : m.isImage ? 2 : 3;
        if (mediaFilter_ && mediaFilter_ != kind) continue;
        if (shown++ % cols) ImGui::SameLine(0, 8);
        ImGui::PushID(m.id);
        ImVec2 cp = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("card", ImVec2(cw, thumbH + 22));
        bool h = ImGui::IsItemHovered();
        if (h && ImGui::IsMouseDoubleClicked(0)) addId = m.id;
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload("RF_MEDIA", &m.id, sizeof(int));
            ImGui::Text("%s", m.name.c_str());
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginPopupContextItem("ctx")) {
            if (ImGui::MenuItem("Add to timeline")) addId = m.id;
            if (ImGui::MenuItem("Remove from project")) removeId = m.id;
            ImGui::EndPopup();
        }
        if (h) ImGui::SetTooltip("%s\n%s%s  %dx%d", m.name.c_str(), m.isImage ? "Photo" : formatTime(m.duration, false).c_str(),
                                 m.hasAudio ? "  (audio)" : "", m.width, m.height);
        dl->AddRectFilled(cp, ImVec2(cp.x + cw, cp.y + thumbH), IM_COL32(12, 12, 14, 255), 8);
        if (m.tex) {
            // cover the card (crop the thumbnail instead of letterboxing it)
            float ta = m.thumbW / (float)std::max(1, m.thumbH), ca = cw / thumbH;
            ImVec2 uv0(0, 0), uv1(1, 1);
            if (ta > ca) { float k = ca / ta; uv0.x = (1 - k) / 2; uv1.x = 1 - uv0.x; }
            else { float k = ta / ca; uv0.y = (1 - k) / 2; uv1.y = 1 - uv0.y; }
            dl->AddImageRounded(texId(m.tex), cp, ImVec2(cp.x + cw, cp.y + thumbH), uv0, uv1, col::white, 8);
        } else {
            // audio tile
            dl->AddRectFilled(cp, ImVec2(cp.x + cw, cp.y + thumbH), IM_COL32(24, 45, 70, 255), 6);
            for (int b = 0; b < 14; ++b) {
                float bh = 6 + 22 * std::fabs(std::sin(b * 1.7f + m.id));
                float bx = cp.x + 16 + b * 6.2f;
                dl->AddRectFilled(ImVec2(bx, cp.y + thumbH / 2 - bh / 2), ImVec2(bx + 3, cp.y + thumbH / 2 + bh / 2), IM_COL32(103, 163, 230, 255), 1);
            }
        }
        if (used.count(m.id)) {  // "Added" badge like CapCut
            ImVec2 b(cp.x + 6, cp.y + 6);
            dl->AddRectFilled(b, ImVec2(b.x + 44, b.y + 18), IM_COL32(0, 0, 0, 160), 9);
            dl->AddCircleFilled(ImVec2(b.x + 9, b.y + 9), 4, IM_COL32(80, 145, 220, 255));
            dl->AddText(fonts_.tiny ? fonts_.tiny : ImGui::GetFont(), fonts_.tiny ? fonts_.tiny->FontSize : ImGui::GetFontSize(), ImVec2(b.x + 16, b.y + 2), col::white, "Used");
        }
        if (!m.isImage) {
            std::string d = formatTime(m.duration, false);
            ImVec2 ds = ImGui::CalcTextSize(d.c_str());
            ImVec2 b(cp.x + cw - ds.x - 8, cp.y + thumbH - ds.y - 4);
            dl->AddRectFilled(ImVec2(b.x - 3, b.y - 1), ImVec2(b.x + ds.x + 3, b.y + ds.y + 1), IM_COL32(0, 0, 0, 170), 4);
            dl->AddText(b, col::white, d.c_str());
        }
        if (h) {
            ImVec2 c(cp.x + cw - 14, cp.y + 14);
            dl->AddCircleFilled(c, 10, col::accent);
            dl->AddLine(ImVec2(c.x - 5, c.y), ImVec2(c.x + 5, c.y), IM_COL32(10, 20, 25, 255), 2);
            dl->AddLine(ImVec2(c.x, c.y - 5), ImVec2(c.x, c.y + 5), IM_COL32(10, 20, 25, 255), 2);
            if (ImGui::IsMouseReleased(0) && std::hypot(ImGui::GetMousePos().x - c.x, ImGui::GetMousePos().y - c.y) < 11 &&
                !ImGui::IsMouseDragging(0, 4))
                addId = m.id;
            dl->AddRect(cp, ImVec2(cp.x + cw, cp.y + thumbH), col::accent, 8, 0, 2.0f);
        }
        dl->PushClipRect(ImVec2(cp.x, cp.y + thumbH), ImVec2(cp.x + cw, cp.y + thumbH + 22), true);
        dl->AddText(ImVec2(cp.x + 2, cp.y + thumbH + 3), col::dim, m.name.c_str());
        dl->PopClipRect();
        ImGui::PopID();
    }
    if (addId >= 0) addMediaToTimeline(addId, -1, playhead_);
    if (removeId >= 0) removeMedia(removeId);
}

// ------------------------------------------------------------------ voice-over
static std::string stampNow() {
    std::time_t t = std::time(nullptr);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char b[32];
    std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tmv);
    return b;
}

static fs::path recordingsDir() {
    fs::path d = fs::u8path(libraryDir()) / "Recordings";
    std::error_code ec;
    fs::create_directories(d, ec);
    return d;
}

int Editor::importOne(const std::string& path) {
    for (auto& m : proj_.media) if (m.path == path) return m.id;
    MediaItem m;
    m.id = proj_.newId();
    m.path = path;
    std::string err;
    if (!probeMedia(m, err)) { toast("Couldn't open " + fs::u8path(path).filename().u8string() + ": " + err); return -1; }
    startWaveform(m);
    int id = m.id;
    proj_.media.push_back(std::move(m));
    return id;
}

int Editor::addOnNewAudioTrack(int mediaId, double at, const char* name) {
    int idx = insertTrack(TrackType::Audio, (int)proj_.tracks.size());
    proj_.tracks[idx].name = name;
    addMediaToTimeline(mediaId, idx, at, false);
    Track& t = proj_.tracks[idx];
    if (!t.clips.empty()) { t.clips.back().start = at; return t.clips.back().id; }
    return -1;
}

void Editor::beginRecording() {
    SDL_AudioSpec want{}, have{};
    want.freq = 48000;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 1024;
    const char* name = (recMicIdx_ >= 0 && recMicIdx_ < (int)mics_.size()) ? mics_[recMicIdx_].c_str() : nullptr;
    recDev_ = SDL_OpenAudioDevice(name, 1, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!recDev_) {
        toast(std::string("No microphone found: ") + SDL_GetError());
        recCountdownEnd_ = -1;
        return;
    }
    recRate_ = have.freq;
    recBuf_.clear();
    recLevel_ = 0;
    recStartT_ = playhead_;
    pushUndo();
    SDL_PauseAudioDevice(recDev_, 0);
    recording_ = true;
    if (!playing_ && proj_.duration() > playhead_ + 0.05) togglePlay();
}

void Editor::pumpRecording() {
    if (recCountdownEnd_ > 0 && ImGui::GetTime() >= recCountdownEnd_) { recCountdownEnd_ = -1; beginRecording(); }
    if (!recording_ || !recDev_) return;
    float tmp[4096];
    Uint32 got;
    while ((got = SDL_DequeueAudio(recDev_, tmp, sizeof tmp)) > 0) {
        int n = (int)(got / sizeof(float));
        float peak = 0;
        for (int i = 0; i < n; ++i) peak = std::max(peak, std::fabs(tmp[i]));
        recLevel_ = std::max(peak, recLevel_ * 0.9f);
        recBuf_.insert(recBuf_.end(), tmp, tmp + n);
    }
    needRender_ = true;
}

void Editor::stopRecording(bool keep) {
    if (recCountdownEnd_ > 0) { recCountdownEnd_ = -1; return; }
    if (!recording_) return;
    pumpRecording();
    SDL_CloseAudioDevice(recDev_);
    recDev_ = 0;
    recording_ = false;
    if (playing_) togglePlay();
    if (!keep || recBuf_.size() < (size_t)recRate_ / 4) { if (!keep) toast("Recording discarded"); else toast("Recording was too short"); undo_.pop_back(); return; }
    std::vector<float> pcm;
    if (recRate_ != 48000) {  // resample to 48 kHz
        double k = recRate_ / 48000.0;
        size_t n = (size_t)(recBuf_.size() / k);
        pcm.resize(n);
        for (size_t i = 0; i < n; ++i) {
            double s = i * k;
            size_t a = (size_t)s;
            float f = (float)(s - a);
            pcm[i] = recBuf_[a] * (1 - f) + recBuf_[std::min(a + 1, recBuf_.size() - 1)] * f;
        }
    } else pcm.swap(recBuf_);
    std::string path = (recordingsDir() / ("voice-over-" + stampNow() + ".wav")).u8string();
    if (!afx::writeWav(path, pcm, 48000)) { toast("Couldn't save the recording"); return; }
    librarySync();
    int id = importOne(path);
    if (id < 0) return;
    int cid = addOnNewAudioTrack(id, recStartT_, "Voice-over");
    if (Clip* c = proj_.findClip(cid)) { c->enhance = pro::unlocked(); selClip_ = cid; }
    dirty();
    toast("Voice-over added (" + formatTime(pcm.size() / 48000.0, false) + ")" + (pro::unlocked() ? " - Enhance voice is on" : ""));
}

void Editor::drawVoiceOver() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    float hgt = recording_ || recCountdownEnd_ > 0 ? 104.0f : 96.0f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + hgt), IM_COL32(29, 45, 64, 255), 12);
    dl->AddRect(p, ImVec2(p.x + w, p.y + hgt), IM_COL32(36, 130, 238, 70), 12);
    ImGui::SetCursorScreenPos(ImVec2(p.x + 12, p.y + 10));
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted(ICON_AUDIO "  Voice-over");
    if (fonts_.bold) ImGui::PopFont();
    if (recording_) {
        ImGui::SetCursorScreenPos(ImVec2(p.x + 12, p.y + 36));
        float blink = (float)(0.5 + 0.5 * std::sin(ImGui::GetTime() * 6));
        ImVec2 c = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(c.x + 6, c.y + 8), 6, IM_COL32(255, 60, 80, (int)(120 + 135 * blink)));
        ImGui::SetCursorScreenPos(ImVec2(c.x + 18, c.y));
        ImGui::Text("Recording  %s", formatTime(recBuf_.size() / (double)recRate_, false).c_str());
        // level meter
        ImVec2 m0(p.x + 12, p.y + 60), m1(p.x + w - 12, p.y + 66);
        dl->AddRectFilled(m0, m1, IM_COL32(255, 255, 255, 20), 3);
        float lv = std::min(1.0f, recLevel_ * 1.4f);
        dl->AddRectFilled(m0, ImVec2(m0.x + (m1.x - m0.x) * lv, m1.y), lv > 0.9f ? IM_COL32(255, 80, 80, 255) : IM_COL32(80, 150, 230, 255), 3);
        ImGui::SetCursorScreenPos(ImVec2(p.x + 12, p.y + 72));
        if (ui::GradientButton(ICON_CHECK "  Stop & keep", ImVec2((w - 32) * 0.6f, 26))) stopRecording(true);
        ImGui::SameLine(0, 8);
        if (ImGui::Button("Discard", ImVec2((w - 32) * 0.4f, 26))) stopRecording(false);
    } else if (recCountdownEnd_ > 0) {
        int n = (int)std::ceil(recCountdownEnd_ - ImGui::GetTime());
        ImGui::SetCursorScreenPos(ImVec2(p.x + 12, p.y + 40));
        ImGui::Text("Starting in %d...", std::max(1, n));
        ImGui::SetCursorScreenPos(ImVec2(p.x + 12, p.y + 70));
        if (ImGui::Button("Cancel", ImVec2(w - 24, 26))) stopRecording(false);
        ImDrawList* fg = ImGui::GetForegroundDrawList();  // big countdown over the screen
        ImVec2 vs = ImGui::GetMainViewport()->Size;
        char b[8];
        std::snprintf(b, sizeof b, "%d", std::max(1, n));
        ImFont* f = fonts_.title ? fonts_.title : ImGui::GetFont();
        float fs = 140;
        ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, b);
        fg->AddCircleFilled(ImVec2(vs.x / 2, vs.y / 2), 110, IM_COL32(0, 0, 0, 150));
        fg->AddText(f, fs, ImVec2(vs.x / 2 - ts.x / 2, vs.y / 2 - ts.y / 2), IM_COL32_WHITE, b);
        needRender_ = true;
    } else {
        ImGui::SetCursorScreenPos(ImVec2(p.x + 12, p.y + 34));
        if (mics_.empty()) {
            int n = SDL_GetNumAudioDevices(1);
            for (int i = 0; i < n; ++i) if (const char* nm = SDL_GetAudioDeviceName(i, 1)) mics_.push_back(nm);
        }
        ImGui::SetNextItemWidth(w - 24 - 120);
        if (ImGui::BeginCombo("##mic", recMicIdx_ >= 0 && recMicIdx_ < (int)mics_.size() ? mics_[recMicIdx_].c_str() : "Default microphone")) {
            if (ImGui::Selectable("Default microphone", recMicIdx_ < 0)) recMicIdx_ = -1;
            for (int i = 0; i < (int)mics_.size(); ++i) if (ImGui::Selectable(mics_[i].c_str(), recMicIdx_ == i)) recMicIdx_ = i;
            ImGui::EndCombo();
        }
        if (ImGui::IsItemClicked()) mics_.clear();  // refresh the list when opened
        ImGui::SameLine(0, 8);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.9f, 0.22f, 0.32f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.32f, 0.42f, 1));
        if (ImGui::Button(ICON_PLAY " Record", ImVec2(112, 0))) recCountdownEnd_ = ImGui::GetTime() + 3.0;
        ImGui::PopStyleColor(2);
        ImGui::SetCursorScreenPos(ImVec2(p.x + 12, p.y + 62));
        ui::Checkbox("Mute the video while recording (no echo)", &recMuteTimeline_);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + hgt + 8));
}

// ------------------------------------------------------------------ text to speech
void Editor::textToSpeech(const Clip& c) {
    if (c.text.empty()) { toast("Type some text first"); return; }
    std::string path = (recordingsDir() / ("speech-" + stampNow() + ".wav")).u8string();
    std::string err;
    if (!tts::speakToWav(c.text, ttsVoice_, ttsRate_, path, err)) { toast(err); return; }
    pushUndo();
    int id = importOne(path);
    if (id < 0) return;
    addOnNewAudioTrack(id, c.start, "Speech");
    dirty();
    toast("Speech added under the text");
}

// ------------------------------------------------------------------ beats
void Editor::detectBeats(MediaItem& m) {
    if (!m.wave || !m.wave->ready || m.wave->peaks.empty()) { toast("Still reading the audio - try again in a second"); return; }
    float bpm = 0;
    m.beats = afx::detectBeats(m.wave->peaks, 100.0f, &bpm);
    m.bpm = m.beats.empty() ? -1.0f : bpm;
}

void Editor::previewSound(const std::string& path) {
    if (!audioDev_) return;
    if (playing_) togglePlay();
    SDL_ClearQueuedAudio(audioDev_);
    if (libPreview_ == path) { libPreview_.clear(); SDL_PauseAudioDevice(audioDev_, 1); return; }
    AudioReader rd;
    if (!rd.open(path)) return;
    const double maxLen = 12.0;
    MediaItem m; m.path = path; std::string err;
    double len = probeMedia(m, err) ? std::min(maxLen, m.duration) : maxLen;
    std::vector<float> buf((size_t)(len * kSampleRate) * 2);
    rd.read(0, buf.data(), (int)(buf.size() / 2));
    int fade = std::min((int)buf.size() / 2, kSampleRate / 4);  // soft end when cut short
    if (m.duration > maxLen) for (int i = 0; i < fade; ++i) { float g = i / (float)fade; size_t k = buf.size() / 2 - 1 - i; buf[k * 2] *= g; buf[k * 2 + 1] *= g; }
    SDL_QueueAudio(audioDev_, buf.data(), (Uint32)(buf.size() * sizeof(float)));
    SDL_PauseAudioDevice(audioDev_, 0);
    libPreview_ = path;
    libPreviewEnd_ = SDL_GetTicks64() + (uint64_t)(len * 1000);
}

void Editor::addLibrarySound(const std::string& path, bool music) {
    int id = importOne(path);
    if (id < 0) return;
    const MediaItem* m = proj_.findMedia(id);
    double at = music ? 0.0 : playhead_;
    double len = m ? m->duration : 3;
    double projectLen = 0;  // video length before the music goes in (audio-only tracks don't count)
    for (auto& t : proj_.tracks) if (t.type != TrackType::Audio) for (auto& c : t.clips) projectLen = std::max(projectLen, c.end());
    pushUndo();
    // a free spot on an existing audio track, otherwise a new track
    int idx = -1;
    for (size_t i = 0; i < proj_.tracks.size() && idx < 0; ++i) {
        Track& t = proj_.tracks[i];
        if (t.type != TrackType::Audio || t.locked) continue;
        bool free = true;
        for (auto& c : t.clips) if (c.start < at + len && c.end() > at) free = false;
        if (free) idx = (int)i;
    }
    if (idx < 0) { idx = insertTrack(TrackType::Audio, (int)proj_.tracks.size()); proj_.tracks[idx].name = music ? "Music" : "Sound effects"; }
    addMediaToTimeline(id, idx, at, false);
    Track& t = proj_.tracks[idx];
    for (auto& c : t.clips)
        if (c.mediaId == id && std::fabs(c.start - at) < 0.5) {
            c.start = at;
            if (music) {  // music fits the video: trim to the project, soft fade out
                double pd = projectLen;
                if (pd > 1 && pd < c.duration()) c.out = c.in + pd;
                c.fadeOut = 1.5f;
                c.volume = 0.6f;
                t.duck = pro::unlocked();  // lower the music under speech automatically (Pro)
            }
            selClip_ = c.id;
        }
    dirty();
    toast(music ? "Music added under your video (it gets quieter when someone talks)" : "Sound added at the playhead");
}

void Editor::drawSoundLibrary() {
    if (!libPreview_.empty() && SDL_GetTicks64() > libPreviewEnd_) libPreview_.clear();
    const char* tabs[] = {ICON_MUSIC " Music", ICON_WAVEFORM " Sound effects"};
    ui::Segmented("##libtab", tabs, 2, &libTab_);
    ImGui::Dummy(ImVec2(0, 2));
    static std::vector<std::string> files[2];
    static bool scanned = false;
    if (!scanned) {
        scanned = true;
        const char* dirs[2] = {"music", "sfx"};
        for (int k = 0; k < 2; ++k) {
            std::error_code ec;
            for (auto& e : fs::directory_iterator(fs::u8path(assetsDir_ + "/sounds/" + dirs[k]), ec))
                if (e.is_regular_file()) files[k].push_back(e.path().u8string());
            std::sort(files[k].begin(), files[k].end());
        }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float w = ImGui::GetContentRegionAvail().x;
    for (auto& f : files[libTab_]) {
        ImGui::PushID(f.c_str());
        std::string name = fs::u8path(f).stem().u8string();
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = 38;
        ImGui::InvisibleButton("row", ImVec2(w, h));
        bool hv = ImGui::IsItemHovered();
        bool clicked = ImGui::IsItemClicked();
        if (ImGui::BeginDragDropSource()) {  // drag onto the timeline
            int id = importOne(f);
            ImGui::SetDragDropPayload("RF_MEDIA", &id, sizeof(int));
            ImGui::Text("%s", name.c_str());
            ImGui::EndDragDropSource();
        }
        bool playingThis = libPreview_ == f;
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), playingThis ? IM_COL32(36, 130, 238, 30) : hv ? col::cardHover : col::card, 8);
        // play badge
        ImVec2 c(p.x + 20, p.y + h / 2);
        int v0 = dl->VtxBuffer.Size;
        dl->AddCircleFilled(c, 12, col::white);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, ImVec2(c.x - 12, c.y - 12), ImVec2(c.x + 12, c.y + 12), ui::kCyan, ui::kCyan);
        if (playingThis) { dl->AddRectFilled(ImVec2(c.x - 4, c.y - 4), ImVec2(c.x + 4, c.y + 4), col::white, 1); }
        else dl->AddTriangleFilled(ImVec2(c.x - 3, c.y - 5), ImVec2(c.x - 3, c.y + 5), ImVec2(c.x + 5, c.y), col::white);
        dl->AddText(ImVec2(p.x + 40, p.y + h / 2 - ImGui::GetFontSize() / 2), col::white, name.c_str());
        // add button
        ImVec2 a0(p.x + w - 58, p.y + 7), a1(p.x + w - 8, p.y + h - 7);
        bool overAdd = hv && ImGui::GetMousePos().x >= a0.x;
        dl->AddRectFilled(a0, a1, overAdd ? IM_COL32(36, 130, 238, 90) : IM_COL32(255, 255, 255, 18), 6);
        ImVec2 ts = ImGui::CalcTextSize("+ Add");
        dl->AddText(ImVec2((a0.x + a1.x - ts.x) / 2, (a0.y + a1.y - ts.y) / 2), col::white, "+ Add");
        if (clicked) {
            if (overAdd) addLibrarySound(f, libTab_ == 0);
            else previewSound(f);
        }
        if (hv) ui::Tip(overAdd ? (libTab_ == 0 ? "Add music|Puts this track under your whole video, a bit quieter, fading out at the end." : "Add sound|Places this sound at the playhead on a free audio track.")
                                : "Preview|Click to listen. Drag it onto the timeline to place it exactly.");
        ImGui::PopID();
    }
    ImGui::TextDisabled("Made for FrameByFrame - free to use in anything you publish.");
}

void Editor::drawAudioTab() {
    drawVoiceOver();
    if (accentButton("+  Import music / sound", ImVec2(-1, 40))) openImportDialog();
    ImGui::Dummy(ImVec2(0, 4));
    if (ImGui::CollapsingHeader(ICON_LIBRARY "  Sound library", ImGuiTreeNodeFlags_DefaultOpen)) drawSoundLibrary();
    ImGui::Dummy(ImVec2(0, 4));
    bool any = false;
    for (auto& m : proj_.media) {
        if (!m.hasAudio) continue;
        any = true;
        ImGui::PushID(m.id);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        ImGui::InvisibleButton("row", ImVec2(w, 46));
        bool h = ImGui::IsItemHovered();
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload("RF_MEDIA", &m.id, sizeof(int));
            ImGui::Text("%s", m.name.c_str());
            ImGui::EndDragDropSource();
        }
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + 46), h ? col::cardHover : col::card, 8);
        {  // picture: the video's thumbnail, or the song's own waveform
            ImVec2 t0(p.x + 6, p.y + 5), t1(p.x + 42, p.y + 41);
            if (m.hasVideo && m.tex && m.thumbW > 0) {
                float ta = m.thumbW / (float)m.thumbH;
                ImVec2 uv0(0, 0), uv1(1, 1);
                if (ta > 1) { float k = 1 / ta; uv0.x = (1 - k) / 2; uv1.x = 1 - uv0.x; } else { float k = ta; uv0.y = (1 - k) / 2; uv1.y = 1 - uv0.y; }
                dl->AddImageRounded(texId(m.tex), t0, t1, uv0, uv1, col::white, 6);
                dl->AddRectFilled(ImVec2(t1.x - 14, t1.y - 12), ImVec2(t1.x - 1, t1.y - 1), IM_COL32(0, 0, 0, 160), 4);
                dl->AddText(fonts_.tiny ? fonts_.tiny : ImGui::GetFont(), fonts_.tiny ? fonts_.tiny->FontSize : 11.0f, ImVec2(t1.x - 12, t1.y - 13), col::white, ICON_AUDIO);
            } else {
                int vb = dl->VtxBuffer.Size;
                dl->AddRectFilled(t0, t1, col::white, 6);
                ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, vb, dl->VtxBuffer.Size, t0, t1, IM_COL32(30, 81, 140, 255), IM_COL32(30, 81, 140, 255));
                const int bars = 9;
                for (int k = 0; k < bars; ++k) {
                    float v = 0.35f + 0.5f * (float)std::fabs(std::sin(k * 1.7 + m.id));
                    if (m.wave && m.wave->ready && !m.wave->peaks.empty()) {
                        size_t n = m.wave->peaks.size(), a = n * k / bars, b = std::max(a + 1, n * (k + 1) / bars);
                        float mx = 0;
                        for (size_t q = a; q < b; ++q) mx = std::max(mx, m.wave->peaks[q]);
                        v = std::clamp(mx * 1.2f, 0.12f, 1.0f);
                    }
                    float bx = t0.x + 5 + k * 3.0f, hh = (t1.y - t0.y - 10) * v;
                    dl->AddRectFilled(ImVec2(bx, (t0.y + t1.y) * 0.5f - hh * 0.5f), ImVec2(bx + 2, (t0.y + t1.y) * 0.5f + hh * 0.5f), IM_COL32(255, 255, 255, 230), 1);
                }
            }
        }
        dl->PushClipRect(p, ImVec2(p.x + w - 70, p.y + 46), true);
        dl->AddText(ImVec2(p.x + 50, p.y + 5), col::white, m.name.c_str());
        dl->AddText(ImVec2(p.x + 50, p.y + 24), col::dim, (formatTime(m.duration, false) + (m.hasVideo ? "  from video" : "")).c_str());
        dl->PopClipRect();
        ImGui::SetCursorScreenPos(ImVec2(p.x + w - 62, p.y + 10));
        if (ImGui::SmallButton("+ Add")) {
            int audioTrack = -1;
            for (size_t i = 0; i < proj_.tracks.size(); ++i) if (proj_.tracks[i].type == TrackType::Audio) { audioTrack = (int)i; break; }
            addMediaToTimeline(m.id, audioTrack, playhead_);
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 50));
        ImGui::PopID();
    }
    if (!any) ImGui::TextWrapped("Import an MP3, WAV, M4A or other audio file. It goes onto an audio track at the playhead.");
}

void Editor::drawTextTab() {
    ImGui::TextDisabled("Click a style to add it at the playhead");
    ImGui::Dummy(ImVec2(0, 2));
    float cw = 112;
    const float chh = 72;
    int cols = gridColumns(cw);
    cw = fillWidth(cols);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < kNumTextPresets; ++i) {
        const TextPreset& t = kTextPresets[i];
        if (i % cols) ImGui::SameLine(0, 8);
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("tp", ImVec2(cw, chh))) addTextPreset(i);
        bool h = ImGui::IsItemHovered();
        dl->AddRectFilled(p, ImVec2(p.x + cw, p.y + chh), h ? col::cardHover : IM_COL32(16, 16, 18, 255), 8);
        if (h) dl->AddRect(p, ImVec2(p.x + cw, p.y + chh), col::accent, 8, 0, 1.5f);
        ImFont* f = t.weight >= 2 && fonts_.big ? fonts_.big : (fonts_.bold ? fonts_.bold : ImGui::GetFont());
        float fs = f->FontSize;
        ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, t.sample);
        if (ts.x > cw - 16) { fs *= (cw - 16) / ts.x; ts = f->CalcTextSizeA(fs, FLT_MAX, 0, t.sample); }
        ImVec2 tp(p.x + (cw - ts.x) / 2, p.y + (chh - 18 - ts.y) / 2);
        if (t.bg) dl->AddRectFilled(ImVec2(tp.x - 5, tp.y - 2), ImVec2(tp.x + ts.x + 5, tp.y + ts.y + 2), t.bgColor, 3);
        if (t.stroke)
            for (int k = 0; k < 8; ++k)
                dl->AddText(f, fs, ImVec2(tp.x + std::cos(k * 0.785f) * 1.5f, tp.y + std::sin(k * 0.785f) * 1.5f), t.strokeColor, t.sample);
        dl->AddText(f, fs, tp, t.color, t.sample);
        ImVec2 ls = ImGui::CalcTextSize(t.label);
        dl->AddText(ImVec2(p.x + (cw - ls.x) / 2, p.y + chh - 20), col::dim, t.label);
        ImGui::PopID();
    }
}

void Editor::updateFilterThumbs() {
    Clip* c = selected();
    const MediaItem* m = c ? proj_.findMedia(c->mediaId) : nullptr;
    int key = (m && !m->thumb.empty()) ? m->id : -1;
    if (key == filterThumbFor_ && filterTex_[0]) return;
    filterThumbFor_ = key;
    RGBAImage base;
    if (key >= 0) {
        base.w = m->thumbW; base.h = m->thumbH; base.px = m->thumb;
    } else {  // a little sunset gradient as a neutral sample
        base.w = 120; base.h = 68; base.px.resize(base.w * base.h * 4);
        for (int y = 0; y < base.h; ++y)
            for (int x = 0; x < base.w; ++x) {
                uint8_t* p = &base.px[(y * base.w + x) * 4];
                float fy = y / (float)base.h, fx = x / (float)base.w;
                bool sun = std::hypot(fx - 0.65f, fy - 0.55f) < 0.16f;
                p[0] = (uint8_t)(sun ? 255 : 255 * (0.95f - 0.4f * fy));
                p[1] = (uint8_t)(sun ? 220 : 255 * (0.45f + 0.25f * fy * fx));
                p[2] = (uint8_t)(sun ? 120 : 255 * (0.3f + 0.5f * (1 - fy)));
                if (fy > 0.75f) { p[0] = 30; p[1] = (uint8_t)(60 + 60 * fx); p[2] = 70; }
                p[3] = 255;
            }
    }
    filterThumbW_ = base.w;
    filterThumbH_ = base.h;
    for (int i = 0; i < (int)FilterPreset::Count; ++i) {
        Clip tmp;
        tmp.filter = (FilterPreset)i;
        RGBAImage img = base;
        applyClipLook(tmp, img);
        filterTex_[i] = makeTexture(img.px.data(), img.w, img.h, filterTex_[i]);
    }
}

void Editor::drawFilterTab() {
    Clip* c = selected();
    Track* tr = selectedTrack();
    bool ok = c && tr && tr->type == TrackType::Video;
    updateFilterThumbs();
    {  // adjustment layer: one look for everything underneath
        if (ui::GradientButton(ICON_ADJLAYER "  Add adjustment layer", ImVec2(-1, 34))) addAdjustmentLayer();
        if (ImGui::IsItemHovered()) ui::Tip("Adjustment layer|Adds a layer on top of your timeline. Any filter, effect or colour change you put on it changes every clip underneath, for as long as the layer lasts.");
        ImGui::Spacing();
    }
    if (!ok) ImGui::TextWrapped("Select a video or photo clip on the timeline, then pick a filter.");
    else ImGui::TextDisabled("Applies to the selected clip");
    ImGui::Dummy(ImVec2(0, 2));
    float cw = 100;
    int cols = gridColumns(cw);
    cw = fillWidth(cols);
    float ch = cw * filterThumbH_ / (float)std::max(1, filterThumbW_);
    ch = std::min(ch, 140.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < (int)FilterPreset::Count; ++i) {
        if (i % cols) ImGui::SameLine(0, 8);
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("f", ImVec2(cw, ch + 22)) && ok) {
            pushUndo();
            c->filter = (FilterPreset)i;
            if (c->filterStrength <= 0) c->filterStrength = 1;
            dirty();
        }
        bool h = ImGui::IsItemHovered();
        dl->AddImageRounded(texId(filterTex_[i]), p, ImVec2(p.x + cw, p.y + ch), ImVec2(0, 0), ImVec2(1, 1), col::white, 6);
        bool active = ok && c->filter == (FilterPreset)i;
        if (active || h) dl->AddRect(p, ImVec2(p.x + cw, p.y + ch), active ? col::accent : col::white, 6, 0, active ? 2.5f : 1);
        const char* n = filterName((FilterPreset)i);
        ImVec2 ns = ImGui::CalcTextSize(n);
        dl->AddText(ImVec2(p.x + (cw - ns.x) / 2, p.y + ch + 3), active ? col::accent : col::dim, n);
        ImGui::PopID();
    }
    if (ok && c->filter != FilterPreset::None) {
        ImGui::Dummy(ImVec2(0, 6));
        float v = c->filterStrength * 100;
        ImGui::SetNextItemWidth(-1);
        if (ui::SliderFloat("##strength", &v, 0, 100, "Strength %.0f%%")) { c->filterStrength = v / 100; dirty(); }
        if (ImGui::IsItemActivated()) pushUndo();
    }
}

// A side of a transition preview: a real clip picture when we have one, otherwise a colour.
struct TransPic { ImTextureID tex = 0; ImVec2 uv0{0, 0}, uv1{1, 1}; ImU32 col = 0; };

static void drawTransitionIcon(ImDrawList* dl, ImVec2 p, float w, float h, TransitionType t, float k, const TransPic& A, const TransPic& B) {
    ImVec2 q(p.x + w, p.y + h);
    dl->PushClipRect(p, q, true);
    // draw picture P into the full-size rect (fa,fb) (which may be shifted/scaled), with alpha
    auto pic = [&](const TransPic& P, ImVec2 fa, ImVec2 fb, float alpha) {
        int al = (int)(std::clamp(alpha, 0.0f, 1.0f) * 255);
        if (P.tex) dl->AddImage(P.tex, fa, fb, P.uv0, P.uv1, IM_COL32(255, 255, 255, al));
        else dl->AddRectFilled(fa, fb, (P.col & 0x00FFFFFF) | ((ImU32)al << 24));
    };
    // part of picture P covering only the sub-rect (sa,sb) of the card
    auto part = [&](const TransPic& P, ImVec2 sa, ImVec2 sb) {
        dl->PushClipRect(sa, sb, true);
        pic(P, p, q, 1);
        dl->PopClipRect();
    };
    switch (t) {
        case TransitionType::None: pic(A, p, q, 1); break;
        case TransitionType::Dissolve: pic(A, p, q, 1); pic(B, p, q, k); break;
        case TransitionType::FadeBlack:
            dl->AddRectFilled(p, q, IM_COL32(0, 0, 0, 255));
            if (k < 0.5f) pic(A, p, q, 1 - 2 * k); else pic(B, p, q, 2 * k - 1);
            break;
        case TransitionType::WipeLeft: pic(A, p, q, 1); part(B, ImVec2(p.x + w * (1 - k), p.y), q); break;
        case TransitionType::WipeRight: pic(A, p, q, 1); part(B, p, ImVec2(p.x + w * k, q.y)); break;
        case TransitionType::SlideLeft:
            pic(A, ImVec2(p.x - w * k, p.y), ImVec2(q.x - w * k, q.y), 1);
            pic(B, ImVec2(p.x + w * (1 - k), p.y), ImVec2(q.x + w * (1 - k), q.y), 1);
            break;
        case TransitionType::SlideUp:
            pic(A, ImVec2(p.x, p.y - h * k), ImVec2(q.x, q.y - h * k), 1);
            pic(B, ImVec2(p.x, p.y + h * (1 - k)), ImVec2(q.x, q.y + h * (1 - k)), 1);
            break;
        case TransitionType::ZoomIn: {
            pic(A, p, q, 1);
            float sc = 0.3f + 0.7f * k;
            ImVec2 c(p.x + w / 2, p.y + h / 2);
            pic(B, ImVec2(c.x - w / 2 * sc, c.y - h / 2 * sc), ImVec2(c.x + w / 2 * sc, c.y + h / 2 * sc), k);
            break;
        }
        default: pic(A, p, q, 1); break;
    }
    dl->PopClipRect();
}

void Editor::drawTransitionTab() {
    Clip* c = selected();
    Track* tr = selectedTrack();
    bool ok = c && tr && tr->type == TrackType::Video;
    if (!ok) ImGui::TextWrapped("Select a clip that comes right after another clip. The transition plays as it starts.");
    else ImGui::TextDisabled("Transition into the selected clip");
    ImGui::Dummy(ImVec2(0, 2));
    float cw = 100;
    const float chh = 58;
    int cols = gridColumns(cw);
    cw = fillWidth(cols);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // previews use your own clips: the one before (A) and the selected one (B)
    TransPic A, B;
    A.col = IM_COL32(40, 87, 140, 255);
    B.col = IM_COL32(50, 134, 230, 255);
    auto picOf = [&](const MediaItem* m, TransPic& P) {
        if (!m || !m->tex || m->thumbW <= 0) return;
        P.tex = texId(m->tex);
        float ta = m->thumbW / (float)m->thumbH, ca = cw / chh;
        if (ta > ca) { float kk = ca / ta; P.uv0 = ImVec2((1 - kk) / 2, 0); P.uv1 = ImVec2(1 - (1 - kk) / 2, 1); }
        else { float kk = ta / ca; P.uv0 = ImVec2(0, (1 - kk) / 2); P.uv1 = ImVec2(1, 1 - (1 - kk) / 2); }
    };
    {
        const MediaItem *ma = nullptr, *mb = nullptr;
        if (ok) {
            mb = proj_.findMedia(c->mediaId);
            for (auto& o : tr->clips) if (o.id != c->id && std::fabs(o.end() - c->start) < 0.05) ma = proj_.findMedia(o.mediaId);
        }
        if (!ma || !mb)  // fall back to the first pictures in the project
            for (auto& m : proj_.media) {
                if (!m.hasVideo || m.sticker || !m.tex) continue;
                if (!mb) mb = &m;
                else if (!ma && &m != mb) ma = &m;
            }
        picOf(ma, A);
        picOf(mb, B);
    }
    float tt = (float)std::fmod(ImGui::GetTime(), 1.6);
    float k = std::clamp((tt - 0.2f) / 1.0f, 0.0f, 1.0f);
    k = k * k * (3 - 2 * k);
    for (int i = 0; i < (int)TransitionType::Count; ++i) {
        if (i % cols) ImGui::SameLine(0, 8);
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("t", ImVec2(cw, chh + 22)) && ok) {
            pushUndo();
            c->transition = (TransitionType)i;
            dirty();
            bool hasPrev = false;
            for (auto& o : tr->clips) if (o.id != c->id && std::fabs(o.end() - c->start) < 0.05) hasPrev = true;
            if (i && !hasPrev) toast("No clip right before this one, so the transition won't show");
        }
        bool h = ImGui::IsItemHovered();
        drawTransitionIcon(dl, p, cw, chh, (TransitionType)i, h ? k : (i ? 0.5f : 0.0f), A, B);
        bool active = ok && c->transition == (TransitionType)i;
        if (active || h) dl->AddRect(p, ImVec2(p.x + cw, p.y + chh), active ? col::accent : col::white, 6, 0, active ? 2.5f : 1);
        if (h) ui::Tip((std::string(transitionName((TransitionType)i)) + "|Click to use it where the selected clip starts. Hover shows it playing.").c_str());
        const char* n = transitionName((TransitionType)i);
        ImVec2 ns = ImGui::CalcTextSize(n);
        dl->AddText(ImVec2(p.x + (cw - ns.x) / 2, p.y + chh + 3), active ? col::accent : col::dim, n);
        ImGui::PopID();
    }
    if (ok) {
        ImGui::Dummy(ImVec2(0, 6));
        ImGui::SetNextItemWidth(-1);
        if (ui::SliderFloat("##trdur", &c->transitionDur, 0.1f, 2.0f, "Duration %.1fs")) dirty();
        if (ImGui::IsItemActivated()) pushUndo();
        if (ImGui::Button("Apply to all clips", ImVec2(-1, 0))) {
            pushUndo();
            for (auto& o : tr->clips) { o.transition = c->transition; o.transitionDur = c->transitionDur; }
            dirty();
            toast("Transition applied to all clips on this track");
        }
    }
}

// ================================================================== player
void Editor::updatePreviewTexture(int w, int h) {
    bool sizeChanged = w != previewW_ || h != previewH_;
    if (!needRender_ && !sizeChanged && lastRenderedT_ == playhead_) return;
    previewComp_.render(proj_, playhead_, w, h, previewPx_);
    if (sizeChanged && previewTex_) freeTexture(previewTex_);
    previewTex_ = makeTexture(previewPx_.data(), w, h, previewTex_);
    previewW_ = w;
    previewH_ = h;
    lastRenderedT_ = playhead_;
    needRender_ = false;
}

void Editor::drawPlayer(float x, float y, float w, float h) {
    beginPanel("##player", x, y, w, h, IM_COL32(17, 17, 22, 255));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float ctrlH = 58;
    ImVec2 area(w - 24, h - ctrlH - 20);
    double ar = proj_.width / (double)proj_.height;
    float dw = area.x, dh = (float)(area.x / ar);
    if (dh > area.y) { dh = area.y; dw = (float)(area.y * ar); }
    dw = std::floor(dw);
    dh = std::floor(dh);
    ImVec2 p0(x + (w - dw) / 2, y + 10 + (area.y - dh) / 2);
    ImVec2 p1(p0.x + dw, p0.y + dh);

    int div = previewQuality_ == 2 ? 4 : previewQuality_ == 1 ? 2 : 1;
    int rh = std::clamp((int)dh / div, 32, 1080), rw = std::max(16, (int)std::lround(rh * ar));
    updatePreviewTexture(rw & ~1, rh & ~1);
    dl->AddImage(texId(previewTex_), p0, p1);
    if (safeMargins_) {  // action-safe (90%) and title-safe (80%) guides, plus the centre
        auto guide = [&](float k, ImU32 c) {
            float mx = dw * (1 - k) * 0.5f, my = dh * (1 - k) * 0.5f;
            dl->AddRect(ImVec2(p0.x + mx, p0.y + my), ImVec2(p1.x - mx, p1.y - my), c, 0, 0, 1.0f);
        };
        guide(0.9f, IM_COL32(255, 255, 255, 120));
        guide(0.8f, IM_COL32(36, 130, 238, 140));
        ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        dl->AddLine(ImVec2(c.x - 10, c.y), ImVec2(c.x + 10, c.y), IM_COL32(255, 255, 255, 120));
        dl->AddLine(ImVec2(c.x, c.y - 10), ImVec2(c.x, c.y + 10), IM_COL32(255, 255, 255, 120));
    }

    // interaction with the selected visual clip
    ImGui::SetCursorScreenPos(p0);
    ImGui::InvisibleButton("##canvas", ImVec2(std::max(1.0f, dw), std::max(1.0f, dh)));
    bool hov = ImGui::IsItemHovered();
    float sx = dw / previewW_, sy = dh / previewH_;
    auto screenRect = [&](const Clip& c) {
        Rect r = previewComp_.clipRect(proj_, c, previewW_, previewH_, playhead_);
        return Rect{p0.x + r.x0 * sx, p0.y + r.y0 * sy, p0.x + r.x1 * sx, p0.y + r.y1 * sy};
    };
    auto visibleNow = [&](const Clip& c) {
        Track* t = proj_.trackOfClip(c.id);
        return t && t->type != TrackType::Audio && !t->hidden && playhead_ >= c.start && playhead_ < c.end();
    };
    ImVec2 mp = ImGui::GetMousePos();
    Clip* sel = selected();
    if (sel && !visibleNow(*sel)) sel = nullptr;

    // pen mask editing: points live in the clip's own picture space (-1..1)
    bool penEdit = sel && sel->mask == MaskType::Pen && inspTab_ == "Mask";
    if (penEdit) {
        XForm pxf = sel->xformAt(playhead_ - sel->start);
        Rect r = screenRect(*sel);
        if (sel->adjustment) r = Rect{p0.x, p0.y, p1.x, p1.y};
        float fw = (r.x1 - r.x0) / std::max(0.05f, 1 - sel->cropL - sel->cropR), fh = (r.y1 - r.y0) / std::max(0.05f, 1 - sel->cropT - sel->cropB);
        float fx0 = r.x0 - fw * sel->cropL, fy0 = r.y0 - fh * sel->cropT;
        ImVec2 cc(fx0 + fw / 2, fy0 + fh / 2);
        float rad = (sel->adjustment ? 0 : pxf.rotation) * 3.14159265f / 180.0f, cs = std::cos(rad), sn = std::sin(rad);
        auto toScreen = [&](const CurvePt& q) {
            float lx = q.x * fw / 2, ly = q.y * fh / 2;
            return ImVec2(cc.x + lx * cs - ly * sn, cc.y + lx * sn + ly * cs);
        };
        auto toPic = [&](ImVec2 sp) {
            float dx = sp.x - cc.x, dy = sp.y - cc.y;
            float lx = dx * cs + dy * sn, ly = -dx * sn + dy * cs;
            return CurvePt{std::clamp(lx / (fw / 2), -1.5f, 1.5f), std::clamp(ly / (fh / 2), -1.5f, 1.5f)};
        };
        auto& P = sel->maskPts;
        int hoverPt = -1, hoverEdge = -1;
        for (int i = 0; i < (int)P.size(); ++i) {
            ImVec2 q = toScreen(P[i]);
            if (std::hypot(mp.x - q.x, mp.y - q.y) < 8) hoverPt = i;
        }
        if (hoverPt < 0 && P.size() >= 2)
            for (int i = 0; i < (int)P.size(); ++i) {
                ImVec2 a = toScreen(P[i]), b = toScreen(P[(i + 1) % P.size()]);
                if (P.size() == 2 && i == 1) break;
                float ex = b.x - a.x, ey = b.y - a.y;
                float t = std::clamp(((mp.x - a.x) * ex + (mp.y - a.y) * ey) / (ex * ex + ey * ey + 1e-6f), 0.0f, 1.0f);
                if (std::hypot(mp.x - a.x - ex * t, mp.y - a.y - ey * t) < 5) hoverEdge = i;
            }
        if (hov && ImGui::IsMouseClicked(0)) {
            pushUndo();
            if (hoverPt >= 0) penDrag_ = hoverPt;
            else if (hoverEdge >= 0) { P.insert(P.begin() + hoverEdge + 1, toPic(mp)); penDrag_ = hoverEdge + 1; }
            else { P.push_back(toPic(mp)); penDrag_ = (int)P.size() - 1; }
            dirty();
        }
        if (hov && ImGui::IsMouseClicked(1) && hoverPt >= 0) { pushUndo(); P.erase(P.begin() + hoverPt); dirty(); }
        if (penDrag_ >= 0) {
            if (ImGui::IsMouseDown(0) && penDrag_ < (int)P.size()) { P[penDrag_] = toPic(mp); needRender_ = true; }
            else { penDrag_ = -1; modified_ = true; }
        }
        // draw outline + points
        for (int i = 0; i < (int)P.size(); ++i) {
            if (P.size() >= 2 && (i + 1 < (int)P.size() || P.size() >= 3)) {
                ImVec2 a = toScreen(P[i]), b = toScreen(P[(i + 1) % P.size()]);
                dl->AddLine(a, b, IM_COL32(0, 0, 0, 120), 3.5f);
                dl->AddLine(a, b, i == hoverEdge ? ui::kPurple : ui::kCyan, 1.8f);
            }
        }
        for (int i = 0; i < (int)P.size(); ++i) {
            ImVec2 q = toScreen(P[i]);
            dl->AddCircleFilled(q, i == hoverPt ? 7.0f : 5.5f, IM_COL32_WHITE);
            dl->AddCircle(q, i == hoverPt ? 7.0f : 5.5f, ui::kPurple, 0, 2.0f);
        }
        if (hov) {
            ImGui::SetMouseCursor(hoverPt >= 0 ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Hand);
            if (P.size() < 3) ui::Tip(hoverEdge >= 0 ? "Click to add a point here" : "Pen mask|Click to place points around the part you want to keep (at least 3).");
        }
    }
    // motion tracking: draw a box / show the tracked path
    bool trackEdit = false;
    if (sel && !penEdit) {
        const MediaItem* tm = proj_.findMedia(sel->mediaId);
        if (tm && tm->hasVideo && !tm->isImage) {
            XForm txf = sel->xformAt(playhead_ - sel->start);
            Rect r = screenRect(*sel);
            float fw = (r.x1 - r.x0) / std::max(0.05f, 1 - sel->cropL - sel->cropR), fh = (r.y1 - r.y0) / std::max(0.05f, 1 - sel->cropT - sel->cropB);
            ImVec2 cc(r.x0 - fw * sel->cropL + fw / 2, r.y0 - fh * sel->cropT + fh / 2);
            float rad = txf.rotation * 3.14159265f / 180.0f, cs = std::cos(rad), sn = std::sin(rad);
            auto toScreen = [&](float x, float y) { float lx = x * fw / 2, ly = y * fh / 2; return ImVec2(cc.x + lx * cs - ly * sn, cc.y + lx * sn + ly * cs); };
            auto toPic = [&](ImVec2 sp, float& x, float& y) {
                float dx = sp.x - cc.x, dy = sp.y - cc.y;
                x = (dx * cs + dy * sn) / (fw / 2);
                y = (-dx * sn + dy * cs) / (fh / 2);
            };
            if ((trackPick_ && !motionJob_.running()) || erasePick_) {
                trackEdit = true;
                if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (hov && ImGui::IsMouseClicked(0)) { trackBoxDrag_ = true; trackBoxX0_ = mp.x; trackBoxY0_ = mp.y; }
                if (trackBoxDrag_) {
                    ImVec2 a(std::min(trackBoxX0_, mp.x), std::min(trackBoxY0_, mp.y)), b(std::max(trackBoxX0_, mp.x), std::max(trackBoxY0_, mp.y));
                    dl->AddRectFilled(a, b, IM_COL32(36, 130, 238, 40), 4);
                    dl->AddRect(a, b, ui::kCyan, 4, 0, 2);
                    if (!ImGui::IsMouseDown(0)) {
                        trackBoxDrag_ = false;
                        if (b.x - a.x > 6 && b.y - a.y > 6) {
                            float x0, y0, x1, y1;
                            toPic(a, x0, y0);
                            toPic(b, x1, y1);
                            if (erasePick_) {
                                erasePick_ = false;
                                pushUndo();
                                Clip::EraseBox eb;
                                eb.x = (x0 + x1) / 2; eb.y = (y0 + y1) / 2; eb.w = std::fabs(x1 - x0) / 2; eb.h = std::fabs(y1 - y0) / 2;
                                sel->erase.push_back(eb);
                                dirty();
                            } else {
                                trackPick_ = false;
                                startTracking(*sel, (x0 + x1) / 2, (y0 + y1) / 2, std::fabs(x1 - x0) / 2, std::fabs(y1 - y0) / 2);
                            }
                        }
                    }
                } else if (hov) ui::Tip(erasePick_ ? "Drag a box over what you want to remove" : "Drag a box around the object to follow");
            }
            if (!sel->trackPts.empty() && inspTab_ == "Video") {  // the tracked path, and the box where the object is now
                double local = std::clamp(playhead_ - sel->start, 0.0, sel->duration());
                float ox, oy;
                ImVec2 prev;
                for (size_t i = 0; i < sel->trackPts.size(); i += 2) {
                    ImVec2 q = toScreen(sel->trackPts[i].x, sel->trackPts[i].y);
                    if (i) dl->AddLine(prev, q, IM_COL32(77, 160, 255, 150), 1.5f);
                    prev = q;
                }
                if (motion::trackPoint(*sel, sel->sourceTime(local), ox, oy)) {
                    ImVec2 q = toScreen(ox, oy);
                    float hw = sel->trackBoxW * fw / 2, hh = sel->trackBoxH * fh / 2;
                    dl->AddRect(ImVec2(q.x - hw, q.y - hh), ImVec2(q.x + hw, q.y + hh), ui::kCyan, 4, 0, 2);
                    dl->AddCircleFilled(q, 3, ui::kCyan);
                }
            }
        }
    }
    if (!penEdit && !trackEdit && hov && ImGui::IsMouseClicked(0)) {
        bool onHandle = false;
        if (sel) {
            Rect r = screenRect(*sel);
            ImVec2 corners[4] = {{r.x0, r.y0}, {r.x1, r.y0}, {r.x0, r.y1}, {r.x1, r.y1}};
            for (auto& cn : corners)
                if (std::hypot(mp.x - cn.x, mp.y - cn.y) < 10) onHandle = true;
            if (onHandle) drag_ = Drag::PlayerScale;
            else if (mp.x >= r.x0 && mp.x <= r.x1 && mp.y >= r.y0 && mp.y <= r.y1) drag_ = Drag::PlayerMove;
        }
        if (drag_ == Drag::None) {  // pick the top-most visible clip under the cursor
            for (auto& t : proj_.tracks) {
                if (t.type == TrackType::Audio || t.hidden) continue;
                for (auto& c : t.clips)
                    if (visibleNow(c)) {
                        Rect r = screenRect(c);
                        if (mp.x >= r.x0 && mp.x <= r.x1 && mp.y >= r.y0 && mp.y <= r.y1 && drag_ == Drag::None) {
                            selClip_ = c.id;
                            sel = proj_.findClip(c.id);
                            drag_ = Drag::PlayerMove;
                        }
                    }
                if (drag_ != Drag::None) break;
            }
        }
        if (drag_ != Drag::None && sel) {
            dragOrig_ = *sel;
            dragOrigX_ = sel->xformAt(playhead_ - sel->start);
            dragSnap_ = snap();
            dragChanged_ = false;
            dragMouseX_ = mp.x;
            dragMouseY_ = mp.y;
        }
    }
    bool guideX = false, guideY = false;
    if ((drag_ == Drag::PlayerMove || drag_ == Drag::PlayerScale) && sel) {
        Track* st = proj_.trackOfClip(sel->id);
        if (st && st->locked) drag_ = Drag::None;
        else if (ImGui::IsMouseDown(0)) {
            float dx = mp.x - dragMouseX_, dy = mp.y - dragMouseY_;
            if (std::fabs(dx) + std::fabs(dy) > 1) dragChanged_ = true;
            XForm xf = dragOrigX_;
            if (drag_ == Drag::PlayerMove) {
                xf.posX = dragOrigX_.posX + dx / dw * 2;
                xf.posY = dragOrigX_.posY + dy / dh * 2;
                if (std::fabs(xf.posX) < 0.025f) { xf.posX = 0; guideX = true; }
                if (std::fabs(xf.posY) < 0.025f) { xf.posY = 0; guideY = true; }
            } else {
                Rect r = screenRect(dragOrig_);
                ImVec2 c((r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2);
                float d0 = std::max(4.0f, std::hypot(dragMouseX_ - c.x, dragMouseY_ - c.y));
                float d1 = std::hypot(mp.x - c.x, mp.y - c.y);
                xf.scale = std::clamp(dragOrigX_.scale * d1 / d0, 0.05f, 10.0f);
            }
            applyXForm(*sel, xf);
            needRender_ = true;
        } else {
            if (dragChanged_) { undo_.push_back(dragSnap_); redo_.clear(); modified_ = true; }
            drag_ = Drag::None;
        }
    }
    if (hov && sel && ImGui::GetIO().MouseWheel != 0 && !ImGui::GetIO().KeyCtrl) {
        static double lastWheel = -10;
        if (ImGui::GetTime() - lastWheel > 0.6) pushUndo();
        lastWheel = ImGui::GetTime();
        XForm xf = sel->xformAt(playhead_ - sel->start);
        xf.scale = std::clamp(xf.scale * std::pow(1.06f, ImGui::GetIO().MouseWheel), 0.05f, 10.0f);
        applyXForm(*sel, xf);
    }
    if (guideX) dl->AddLine(ImVec2((p0.x + p1.x) / 2, p0.y), ImVec2((p0.x + p1.x) / 2, p1.y), IM_COL32(60, 151, 255, 200), 1);
    if (guideY) dl->AddLine(ImVec2(p0.x, (p0.y + p1.y) / 2), ImVec2(p1.x, (p0.y + p1.y) / 2), IM_COL32(60, 151, 255, 200), 1);
    if (sel) {
        Rect r = screenRect(*sel);
        dl->PushClipRect(ImVec2(p0.x - 8, p0.y - 8), ImVec2(p1.x + 8, p1.y + 8), true);
        dl->AddRect(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), col::white, 0, 0, 1.5f);
        ImVec2 corners[4] = {{r.x0, r.y0}, {r.x1, r.y0}, {r.x0, r.y1}, {r.x1, r.y1}};
        for (auto& cn : corners) {
            dl->AddCircleFilled(cn, 6, col::white);
            dl->AddCircle(cn, 6, col::accent, 0, 2);
        }
        dl->PopClipRect();
    }
    if (proj_.duration() <= 0) {
        const char* msg = "Import media to start creating";
        ImVec2 ms = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2((p0.x + p1.x - ms.x) / 2, (p0.y + p1.y - ms.y) / 2), col::dim, msg);
    }

    // controls
    float cy = y + h - ctrlH;
    {  // scrub bar
        double dur = std::max(0.001, proj_.duration());
        ImVec2 s0(x + 14, cy + 2), s1(x + w - 14, cy + 6);
        ImGui::SetCursorScreenPos(ImVec2(s0.x, s0.y - 5));
        ImGui::InvisibleButton("##scrub", ImVec2(s1.x - s0.x, 14));
        bool sh = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (ImGui::IsItemActive()) seek(std::clamp((ImGui::GetIO().MousePos.x - s0.x) / (s1.x - s0.x), 0.0f, 1.0f) * dur);
        float k = (float)std::clamp(playhead_ / dur, 0.0, 1.0);
        float ty = sh ? 1.5f : 0;
        dl->AddRectFilled(ImVec2(s0.x, s0.y - ty), ImVec2(s1.x, s1.y + ty), IM_COL32(255, 255, 255, 22), 3);
        if (k > 0) {
            int v0 = dl->VtxBuffer.Size;
            dl->AddRectFilled(ImVec2(s0.x, s0.y - ty), ImVec2(s0.x + (s1.x - s0.x) * k, s1.y + ty), ui::kCyan, 3);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, s0, ImVec2(s1.x, s0.y), ui::kCyan, ui::kCyan);
        }
        if (proj_.inPoint >= 0 || proj_.outPoint >= 0) {  // marked In / Out range
            double a = proj_.inPoint >= 0 ? proj_.inPoint : 0.0, b = proj_.outPoint >= 0 ? proj_.outPoint : dur;
            float ax = s0.x + (s1.x - s0.x) * (float)std::clamp(a / dur, 0.0, 1.0), bx = s0.x + (s1.x - s0.x) * (float)std::clamp(b / dur, 0.0, 1.0);
            dl->AddRectFilled(ImVec2(ax, s0.y - 4), ImVec2(bx, s0.y - 2), ui::kCyan);
            dl->AddLine(ImVec2(ax, s0.y - 6), ImVec2(ax, s1.y + 2), ui::kCyan, 2);
            dl->AddLine(ImVec2(bx, s0.y - 6), ImVec2(bx, s1.y + 2), ui::kCyan, 2);
        }
        if (sh) dl->AddCircleFilled(ImVec2(s0.x + (s1.x - s0.x) * k, (s0.y + s1.y) / 2), 6, col::white);
    }
    {  // playhead timecode (click to type) and the length, Premiere-style HH:MM:SS:FF
        const float tcS = std::max(1.0f, ImGui::GetFontSize() / 15.0f);
        float fsz = 18.0f * tcS;
        ImFont* bfnt = fonts_.bold ? fonts_.bold : ImGui::GetFont();
        float tcW = bfnt->CalcTextSizeA(fsz, FLT_MAX, 0, "00:00:00:00").x;
        float room = (x + w / 2 - 110 * tcS) - (x + 16);
        if (tcW > room) fsz *= std::max(0.6f, room / tcW);
        ImGui::SetCursorScreenPos(ImVec2(x + 16, cy + ctrlH / 2 + 3 - fsz / 2));
        timecodeField("pltc", fsz);
        std::string tot = timecode(proj_.duration(), proj_.fps);
        float after = ImGui::GetItemRectMax().x + 8;
        ImVec2 ts = ImGui::CalcTextSize(tot.c_str());
        if (after + ts.x < x + w / 2 - 100 * tcS) {
            dl->AddText(ImVec2(after, cy + ctrlH / 2 + 3 - ts.y / 2), col::dim, tot.c_str());
            if (ImGui::IsMouseHoveringRect(ImVec2(after, cy), ImVec2(after + ts.x, cy + ctrlH))) ui::Tip("Length|How long the whole project is.");
        }
    }

    ImVec2 pc(x + w / 2, cy + ctrlH / 2 + 3);
    auto smallBtn = [&](const char* id, ImVec2 c, bool next) {
        ImGui::SetCursorScreenPos(ImVec2(c.x - 14, c.y - 14));
        bool r = ImGui::InvisibleButton(id, ImVec2(28, 28));
        bool hv = ImGui::IsItemHovered();
        if (hv) dl->AddCircleFilled(c, 14, IM_COL32(255, 255, 255, 22));
        ImU32 ic = hv ? col::white : IM_COL32(200, 200, 210, 255);
        float d = next ? 1 : -1;
        dl->AddTriangleFilled(ImVec2(c.x - 4 * d, c.y - 6), ImVec2(c.x - 4 * d, c.y + 6), ImVec2(c.x + 4 * d, c.y), ic);
        dl->AddRectFilled(ImVec2(c.x + 4 * d - (next ? 0 : 2), c.y - 6), ImVec2(c.x + 4 * d + (next ? 2 : 0), c.y + 6), ic);
        if (hv) ui::Tip(next ? "Next frame (Right)|Move forward by exactly one frame. Hold Shift with the arrow key for one second." : "Previous frame (Left)|Move back by exactly one frame. Hold Shift with the arrow key for one second.");
        return r;
    };
    auto markBtn = [&](const char* id, ImVec2 c, bool isIn) {
        ImGui::SetCursorScreenPos(ImVec2(c.x - 14, c.y - 14));
        bool r = ImGui::InvisibleButton(id, ImVec2(28, 28));
        bool hv = ImGui::IsItemHovered();
        bool set = isIn ? proj_.inPoint >= 0 : proj_.outPoint >= 0;
        if (hv) dl->AddCircleFilled(c, 14, IM_COL32(255, 255, 255, 22));
        ImU32 ic = set ? ui::kCyan : hv ? col::white : IM_COL32(200, 200, 210, 255);
        float d = isIn ? 1.0f : -1.0f;
        float bx = c.x - 3 * d;
        dl->AddLine(ImVec2(bx, c.y - 7), ImVec2(bx, c.y + 7), ic, 2.0f);
        dl->AddLine(ImVec2(bx, c.y - 7), ImVec2(bx + 6 * d, c.y - 7), ic, 2.0f);
        dl->AddLine(ImVec2(bx, c.y + 7), ImVec2(bx + 6 * d, c.y + 7), ic, 2.0f);
        if (hv) ui::Tip(isIn ? "Mark In (I)|Start of the part you want. Export can then save only the part between In and Out. Shift+I jumps here, Ctrl+Shift+X clears."
                             : "Mark Out (O)|End of the part you want. Export can then save only the part between In and Out. Shift+O jumps here, Ctrl+Shift+X clears.");
        return r;
    };
    if (markBtn("##markin", ImVec2(pc.x - 84, pc.y), true)) { proj_.inPoint = playhead_; if (proj_.outPoint >= 0 && proj_.outPoint <= proj_.inPoint) proj_.outPoint = -1; dirty(); }
    if (markBtn("##markout", ImVec2(pc.x + 84, pc.y), false)) { proj_.outPoint = playhead_; if (proj_.inPoint >= proj_.outPoint) proj_.inPoint = -1; dirty(); }
    if (smallBtn("##prevf", ImVec2(pc.x - 46, pc.y), false)) seek(playhead_ - 1.0 / proj_.fps);
    if (smallBtn("##nextf", ImVec2(pc.x + 46, pc.y), true)) seek(playhead_ + 1.0 / proj_.fps);
    ImGui::SetCursorScreenPos(ImVec2(pc.x - 19, pc.y - 19));
    if (ImGui::InvisibleButton("##play", ImVec2(38, 38))) togglePlay();
    bool ph = ImGui::IsItemHovered();
    {
        int v0 = dl->VtxBuffer.Size;
        dl->AddCircleFilled(pc, ph ? 20.0f : 19.0f, col::white, 32);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, ImVec2(pc.x - 19, pc.y - 19), ImVec2(pc.x + 19, pc.y + 19), ui::kCyan, ui::kCyan);
    }
    if (playing_) {
        dl->AddRectFilled(ImVec2(pc.x - 6, pc.y - 7), ImVec2(pc.x - 2, pc.y + 7), col::white, 1);
        dl->AddRectFilled(ImVec2(pc.x + 2, pc.y - 7), ImVec2(pc.x + 6, pc.y + 7), col::white, 1);
    } else {
        dl->AddTriangleFilled(ImVec2(pc.x - 5, pc.y - 8), ImVec2(pc.x - 5, pc.y + 8), ImVec2(pc.x + 8, pc.y), col::white);
    }
    if (ph) ui::Tip("Play / pause (Space)|Play the project from the playhead.");

    // right-hand controls: measured from their real text, then shortened step by step until they
    // clear the play buttons (small windows, big text from Windows display scaling)
    const float S2 = ImGui::GetFontSize() / 15.0f;
    const float padB = ImGui::GetStyle().FramePadding.x * 2, fh2 = ImGui::GetFrameHeight();
    const char* curRatio = nullptr;
    for (auto& r : kRatios) if (r.w == proj_.width && r.h == proj_.height) curRatio = r.label;
    std::string ratioFull = curRatio ? std::string(i18n::tr("Ratio")) + " " + curRatio : std::string(i18n::tr("Ratio"));
    std::string ratioShort = curRatio ? std::string(curRatio) : std::string(i18n::tr("Ratio"));
    const char* ql[] = {"Full", "1/2", "1/4"};
    std::string qFull = std::string(ICON_PREVIEW " ") + ql[previewQuality_] + "##pq", qIcon = ICON_PREVIEW "##pq";
    const float fsW = ImGui::CalcTextSize(ICON_MAXIMIZE).x + padB;
    const float playRight = pc.x + 84 + 16 * S2 + 10;  // right edge of the Mark Out button + a gap
    bool shortR = false, iconQ = false, showQ = true, showTools = true;
    float ratioW = 0, qw = 0;
    const float toolW = ImGui::CalcTextSize(ICON_CAMERA).x + padB;  // Export frame / safe margins buttons
    for (int level = 0; level < 5; ++level) {
        shortR = level >= 2; iconQ = level >= 1; showQ = level < 3; showTools = level < 4;
        ratioW = ImGui::CalcTextSize((shortR ? ratioShort : ratioFull).c_str()).x + fh2 + padB + 4;
        qw = ImGui::CalcTextSize((iconQ ? qIcon : qFull).c_str(), nullptr, true).x + padB;
        float total = ratioW + 14 + fsW + 6 + (showQ ? qw + 6 : 0) + (showTools ? toolW * 2 + 10 : 0);
        if (x + w - total >= playRight) break;
    }
    const float fsX = x + w - ratioW - 14 - fsW - 6;
    if (showTools) {  // Export frame + safe margins, like the monitor buttons in Premiere
        float tx0 = fsX - (showQ ? qw + 6 : 0) - toolW * 2 - 10;
        ImGui::SetCursorScreenPos(ImVec2(tx0, cy + (ctrlH - fh2) / 2 + 3));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        if (ImGui::Button(ICON_CAMERA "##expframe")) exportFrame();
        if (ImGui::IsItemHovered()) ui::Tip("Export frame (Ctrl+Shift+E)|Save the picture under the playhead as a full-quality PNG. It's also added to your Media.");
        ImGui::SameLine(0, 4);
        if (safeMargins_) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.129f, 0.357f, 0.620f, 1));
        if (ImGui::Button(ICON_INOUT "##safe")) safeMargins_ = !safeMargins_;
        if (safeMargins_) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ui::Tip("Safe margins|Show guide boxes: keep titles inside the inner box so phones, TVs and app buttons never cover them.");
        ImGui::PopStyleColor();
    }
    // preview quality quick switch
    if (showQ) {
        std::string qlabel = iconQ ? qIcon : qFull;
        ImGui::SetCursorScreenPos(ImVec2(fsX - qw - 6, cy + (ctrlH - fh2) / 2 + 3));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1, 1, 1, 0.05f));
        if (ImGui::Button(qlabel.c_str())) { previewQuality_ = (previewQuality_ + 1) % 3; saveSettings(); needRender_ = true; }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ui::Tip("Preview quality|Click to switch Full / Half / Quarter. Lower is smoother on slower PCs; exports are always full quality.");
    }
    // full-screen preview toggle
    ImGui::SetCursorScreenPos(ImVec2(fsX, cy + (ctrlH - fh2) / 2 + 3));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    if (ImGui::Button(ICON_MAXIMIZE "##fs")) previewMax_ = !previewMax_;
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ui::Tip(previewMax_ ? "Exit full screen (Esc)|Go back to the editor." : "Full-screen preview|Watch your video big. Space plays, Esc exits.");
    ImGui::SetCursorScreenPos(ImVec2(x + w - ratioW - 14, cy + (ctrlH - fh2) / 2 + 3));
    ImGui::SetNextItemWidth(ratioW);
    char ratioLabel[48];
    std::snprintf(ratioLabel, sizeof ratioLabel, "%s", (shortR ? ratioShort : ratioFull).c_str());
    if (ImGui::BeginCombo("##ratio", ratioLabel, ImGuiComboFlags_HeightLarge)) {
        for (auto& r : kRatios)
            if (ImGui::Selectable(r.label, r.w == proj_.width && r.h == proj_.height)) setRatio(r.w, r.h);
        ImGui::Separator();
        ImGui::TextDisabled(ICON_MAGIC "  Auto reframe (follows the action)");
        if (ImGui::Selectable("   to 9:16  -  TikTok / Reels / Shorts")) autoReframe(1080, 1920);
        if (ImGui::Selectable("   to 1:1  -  square post")) autoReframe(1080, 1080);
        if (ImGui::Selectable("   to 4:5  -  portrait post")) autoReframe(1080, 1350);
        if (ImGui::Selectable("   to 16:9  -  YouTube")) autoReframe(1920, 1080);
        ImGui::EndCombo();
    }
    ImGui::End();
}

// ================================================================== speed curves
struct RampPreset { const char* name; std::vector<SpeedPoint> pts; };
static const std::vector<RampPreset>& rampPresets() {
    static const std::vector<RampPreset> p = {
        {"Montage", {{0, 1}, {0.2f, 3}, {0.4f, 0.5f}, {0.6f, 3}, {0.8f, 0.5f}, {1, 1.5f}}},
        {"Hero", {{0, 1}, {0.35f, 1}, {0.5f, 0.25f}, {0.65f, 1}, {1, 1}}},
        {"Bullet", {{0, 2.5f}, {0.4f, 2.5f}, {0.5f, 0.2f}, {0.6f, 2.5f}, {1, 2.5f}}},
        {"Jump cut", {{0, 1}, {0.42f, 1}, {0.5f, 5}, {0.58f, 1}, {1, 1}}},
        {"Flash in", {{0, 5}, {0.3f, 5}, {0.55f, 1}, {1, 1}}},
        {"Flash out", {{0, 1}, {0.45f, 1}, {0.7f, 5}, {1, 5}}},
        {"Slow-mo", {{0, 1}, {0.3f, 1}, {0.45f, 0.3f}, {0.75f, 0.3f}, {1, 1}}},
        {"Speed up", {{0, 0.6f}, {1, 4}}},
    };
    return p;
}

// Remaps a ramp after the clip's source range changed (split): keeps the speeds in place.
static void remapRamp(Clip& c, const Clip& orig) {
    if (orig.ramp.empty()) return;
    double L = orig.out - orig.in;
    double u0 = (std::min(c.in, c.out) - orig.in) / L, u1 = (std::max(c.in, c.out) - orig.in) / L;
    if (orig.reversed) { double a = 1 - u1, b = 1 - u0; u0 = a; u1 = b; }
    if (u1 - u0 < 1e-4) { c.ramp.clear(); return; }
    std::vector<SpeedPoint> r;
    r.push_back({0, orig.rampAt((float)u0)});
    for (auto& p : orig.ramp) if (p.x > u0 && p.x < u1) r.push_back({(float)((p.x - u0) / (u1 - u0)), p.s});
    r.push_back({1, orig.rampAt((float)u1)});
    c.ramp = r;
}

// Curve editor: x = position in the clip, y = speed (log scale 0.1x..10x). Drag points, double-click to add,
// right-click to remove. Returns true while editing.
static bool rampEditor(std::vector<SpeedPoint>& pts, float h, bool& began) {
    began = false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    ImGui::InvisibleButton("##curve", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    static int dragIdx = -1;
    auto yOf = [&](float s) { return p.y + h * 0.5f - std::log10(std::clamp(s, 0.1f, 10.0f)) * (h * 0.45f); };
    auto sOf = [&](float y) { return std::pow(10.0f, std::clamp((p.y + h * 0.5f - y) / (h * 0.45f), -1.0f, 1.0f)); };
    auto xOf = [&](float x) { return p.x + 8 + x * (w - 16); };
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(16, 16, 22, 255), 8);
    for (float s : {0.1f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f}) {
        float y = yOf(s);
        dl->AddLine(ImVec2(p.x, y), ImVec2(p.x + w, y), s == 1.0f ? IM_COL32(255, 255, 255, 50) : IM_COL32(255, 255, 255, 14));
        char b[8];
        std::snprintf(b, sizeof b, "%gx", s);
        dl->AddText(ImVec2(p.x + 4, y - 14), IM_COL32(255, 255, 255, 70), b);
    }
    // curve
    Clip tmp;
    tmp.ramp = pts;
    ImVec2 prev;
    for (int i = 0; i <= 80; ++i) {
        float u = i / 80.0f;
        ImVec2 q(xOf(u), yOf(tmp.rampAt(u)));
        if (i) dl->AddLine(prev, q, ui::kCyan, 2.5f);
        prev = q;
    }
    bool changed = false;
    ImVec2 mp = ImGui::GetIO().MousePos;
    int hot = -1;
    for (int i = 0; i < (int)pts.size(); ++i) {
        ImVec2 q(xOf(pts[i].x), yOf(pts[i].s));
        if (std::hypot(mp.x - q.x, mp.y - q.y) < 9) hot = i;
    }
    if (ImGui::IsItemActivated() && hot >= 0) { dragIdx = hot; began = true; }
    if (dragIdx >= 0 && ImGui::IsItemActive() && dragIdx < (int)pts.size()) {
        SpeedPoint& sp = pts[dragIdx];
        sp.s = sOf(mp.y);
        if (dragIdx > 0 && dragIdx + 1 < (int)pts.size()) {
            float lo = pts[dragIdx - 1].x + 0.02f, hi = pts[dragIdx + 1].x - 0.02f;
            sp.x = std::clamp((mp.x - p.x - 8) / (w - 16), lo, hi);
        }
        changed = true;
    }
    if (!ImGui::IsItemActive()) dragIdx = -1;
    if (hov && ImGui::IsMouseDoubleClicked(0) && hot < 0) {
        float x = std::clamp((mp.x - p.x - 8) / (w - 16), 0.02f, 0.98f);
        SpeedPoint np{x, sOf(mp.y)};
        pts.insert(std::upper_bound(pts.begin(), pts.end(), np, [](const SpeedPoint& a, const SpeedPoint& b) { return a.x < b.x; }), np);
        began = changed = true;
    }
    if (hov && ImGui::IsMouseClicked(1) && hot > 0 && hot + 1 < (int)pts.size()) { pts.erase(pts.begin() + hot); began = changed = true; }
    for (int i = 0; i < (int)pts.size(); ++i) {
        ImVec2 q(xOf(pts[i].x), yOf(pts[i].s));
        dl->AddCircleFilled(q, i == hot || i == dragIdx ? 7.0f : 5.5f, IM_COL32_WHITE);
        dl->AddCircle(q, 7.5f, IM_COL32(77, 160, 255, 200), 0, 1.5f);
    }
    if (hot >= 0) ImGui::SetTooltip("%.2fx", pts[hot].s);
    return changed;
}

// ================================================================== AI background removal
void Editor::queueBgRemoval(const Clip& c) {
    const MediaItem* m = proj_.findMedia(c.mediaId);
    if (!m || !m->hasVideo) return;
    if (auto mt = findMatte(m->path); mt && (mt->ready || bgJob_.running())) return;
    for (auto& q : bgQueue_) if (q.media == m->path) return;
    double t0 = 0, t1 = m->isImage ? 0 : m->duration;
    if (!m->isImage && m->duration > 120) { t0 = std::max(0.0, std::min(c.in, c.out) - 1); t1 = std::min(m->duration, std::max(c.in, c.out) + 1); }
    bgQueue_.push_back({m->path, t0, t1});
}

void Editor::pumpMotion() {
    if (transJob_.finished()) {
        std::string err = transJob_.error();
        std::vector<std::string> res = transJob_.results();
        int done = 0;
        bool undoPushed = false;
        for (size_t i = 0; i < transIds_.size() && i < res.size(); ++i) {
            if (res[i].empty()) continue;
            Clip* c = proj_.findClip(transIds_[i]);
            if (!c) continue;
            if (!undoPushed) { pushUndo(); undoPushed = true; }
            std::string orig = c->text;
            c->text = transKeep_ ? orig + "\n" + res[i] : res[i];
            c->words.clear();  // word timings belonged to the original words only
            ++done;
        }
        if (done) { dirty(); needRender_ = true; }
        if (!err.empty()) toast(err);
        else toast("Translated " + std::to_string(done) + " captions into " + tr::languages()[transLang_].name);
        transJob_.reset();
    }
    // tracking / stabilizing results
    if (motionJob_.finished()) {
        std::string err = motionJob_.error();
        if (!err.empty()) toast(err);
        else if (motionJob_.isHighlights()) buildHighlightReel(motionJobClip_, motionJob_.takeHighlights());
        else if (motionJob_.isTrack()) {
            if (Clip* c = proj_.findClip(motionJobClip_)) {
                motion::TrackResult r = motionJob_.takeTrack();
                if (!r.pts.empty()) {
                    pushUndo();
                    c->trackPts = std::move(r.pts);
                    c->trackT0 = r.t0;
                    c->trackRate = r.rate;
                    dirty();
                    toast("Tracking done - pick a text or sticker and choose \"Follow\" in its settings");
                }
            }
        } else toast("Stabilizing ready");
        motionJob_.reset();
        motionJobClip_ = -1;
        needRender_ = true;
    }
    if (motionJob_.running()) needRender_ = true;
    // stabilize: make sure every stabilized clip has its analysis (instant when cached)
    if (!motionJob_.running())
        for (auto& t : proj_.tracks)
            for (auto& c : t.clips)
                if (c.stabilize > 0.001f)
                    if (const MediaItem* m = proj_.findMedia(c.mediaId))
                        if (m->hasVideo && !m->isImage && !motion::findShake(m->path)) {
                            std::string err;
                            if (motionJob_.startStabilize(m->path, appConfigFile("motion-cache"), err)) motionJobClip_ = c.id;
                            goto stabStarted;
                        }
stabStarted:
    // proxies
    previewComp_.pool().useProxies = useProxies_;
    if (useProxies_)
        for (auto& m : proj_.media)
            if (m.hasVideo && !m.isImage && !m.sticker && proxy::worthIt(m.width, m.height)) proxy::request(m.path);
    if (proxy::generation() != proxyGen_) {
        proxyGen_ = proxy::generation();
        previewComp_.pool().clear();
        needRender_ = true;
    }
}

void Editor::buildHighlightReel(int clipId, const std::vector<std::pair<double, double>>& segs) {
    Track* tr = proj_.trackOfClip(clipId);
    Clip* c = proj_.findClip(clipId);
    if (!tr || !c || segs.empty()) { toast("No highlights found"); return; }
    pushUndo();
    Clip base = *c;
    std::vector<Clip> parts;
    double at = c->start;
    for (size_t i = 0; i < segs.size(); ++i) {
        Clip p = base;
        p.id = proj_.newId();
        p.in = segs[i].first;
        p.out = segs[i].second;
        p.speed = 1;
        p.ramp.clear();
        p.keyframes.clear();
        p.volEnv.clear();
        p.reversed = false;
        p.start = at;
        p.fadeIn = p.fadeOut = 0;
        p.transition = i ? TransitionType::Dissolve : TransitionType::None;
        p.transitionDur = 0.3f;
        at += p.duration();
        parts.push_back(p);
    }
    // replace the long clip with its best moments
    for (size_t i = 0; i < tr->clips.size(); ++i)
        if (tr->clips[i].id == clipId) {
            tr->clips.erase(tr->clips.begin() + i);
            tr->clips.insert(tr->clips.begin() + i, parts.begin(), parts.end());
            break;
        }
    if (tr->main) proj_.packMainTrack();
    else resolveOverlaps(*tr);
    selClip_ = parts.front().id;
    dirty();
    char msg[128];
    std::snprintf(msg, sizeof msg, "Highlight reel made: %d moments, %.0f seconds. Ctrl+Z brings back the full clip.", (int)parts.size(), at - base.start);
    toast(msg);
}

void Editor::startTracking(Clip& c, float cx, float cy, float bw, float bh) {
    const MediaItem* m = proj_.findMedia(c.mediaId);
    if (!m) return;
    double local = std::clamp(playhead_ - c.start, 0.0, c.duration());
    double t0 = c.sourceTime(local), t1 = c.reversed ? c.in : c.out;
    if (c.reversed) std::swap(t0, t1);
    std::string err;
    c.trackBoxW = bw; c.trackBoxH = bh;
    if (!motionJob_.startTrack(m->path, std::min(t0, t1), std::max(t0, t1), cx, cy, bw, bh, err)) { toast(err); return; }
    motionJobClip_ = c.id;
    toast("Tracking the object...");
}

void Editor::pumpBgRemoval() {
    if (bgJob_.finished()) {
        std::string err = bgJob_.error();
        if (err.empty()) toast("Background removed");
        else if (err != "Cancelled") toast(err);
        bgJob_.reset();
        needRender_ = true;
    }
    if (!bgJob_.running() && !bgQueue_.empty()) {
        BgTask t = bgQueue_.front();
        bgQueue_.erase(bgQueue_.begin());
        std::string err;
        fs::path cache = fs::u8path(appConfigFile("settings.ini")).parent_path() / "matte-cache";
        if (!bgJob_.start(t.media, t.t0, t.t1, cache.u8string(), err)) toast(err);
    }
    if (bgJob_.running()) needRender_ = true;
}

// ================================================================== colour tools
static bool curveEditor(std::vector<CurvePt>& pts, ImU32 color, float h, bool& began) {
    began = false;
    if (pts.empty()) pts = {{0, 0}, {1, 1}};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    ImGui::InvisibleButton("##colcurve", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    static int drag = -1;
    auto X = [&](float x) { return p.x + 6 + x * (w - 12); };
    auto Y = [&](float y) { return p.y + h - 6 - y * (h - 12); };
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(16, 16, 22, 255), 8);
    for (int i = 1; i < 4; ++i) {
        dl->AddLine(ImVec2(X(i / 4.0f), p.y), ImVec2(X(i / 4.0f), p.y + h), IM_COL32(255, 255, 255, 14));
        dl->AddLine(ImVec2(p.x, Y(i / 4.0f)), ImVec2(p.x + w, Y(i / 4.0f)), IM_COL32(255, 255, 255, 14));
    }
    dl->AddLine(ImVec2(X(0), Y(0)), ImVec2(X(1), Y(1)), IM_COL32(255, 255, 255, 30));
    // draw the same monotone curve the renderer uses (approximation: sorted points with smoothstep)
    std::vector<CurvePt> sp = pts;
    std::sort(sp.begin(), sp.end(), [](const CurvePt& a, const CurvePt& b) { return a.x < b.x; });
    ImVec2 prev;
    for (int i = 0; i <= 64; ++i) {
        float x = i / 64.0f, y = sp.front().y;
        for (size_t k = 1; k < sp.size(); ++k)
            if (x <= sp[k].x) {
                float t = (x - sp[k - 1].x) / std::max(1e-4f, sp[k].x - sp[k - 1].x);
                float tt = t * t * (3 - 2 * t);
                y = sp[k - 1].y + (sp[k].y - sp[k - 1].y) * (0.5f * t + 0.5f * tt);
                break;
            } else y = sp[k].y;
        ImVec2 q(X(x), Y(std::clamp(y, 0.0f, 1.0f)));
        if (i) dl->AddLine(prev, q, color, 2.5f);
        prev = q;
    }
    ImVec2 mp = ImGui::GetIO().MousePos;
    int hot = -1;
    for (int i = 0; i < (int)pts.size(); ++i)
        if (std::hypot(mp.x - X(pts[i].x), mp.y - Y(pts[i].y)) < 9) hot = i;
    bool changed = false;
    if (ImGui::IsItemActivated()) {
        if (hot >= 0) drag = hot;
        else {  // click on empty space adds a point
            CurvePt np{std::clamp((mp.x - p.x - 6) / (w - 12), 0.01f, 0.99f), std::clamp((p.y + h - 6 - mp.y) / (h - 12), 0.0f, 1.0f)};
            pts.push_back(np);
            drag = (int)pts.size() - 1;
            changed = true;
        }
        began = true;
    }
    if (drag >= 0 && ImGui::IsItemActive() && drag < (int)pts.size()) {
        CurvePt& c = pts[drag];
        bool endPt = c.x <= 0.0f || c.x >= 1.0f;
        if (!endPt) c.x = std::clamp((mp.x - p.x - 6) / (w - 12), 0.01f, 0.99f);
        c.y = std::clamp((p.y + h - 6 - mp.y) / (h - 12), 0.0f, 1.0f);
        changed = true;
    }
    if (!ImGui::IsItemActive()) drag = -1;
    if (hov && ImGui::IsMouseClicked(1) && hot >= 0 && pts[hot].x > 0 && pts[hot].x < 1) { pts.erase(pts.begin() + hot); began = changed = true; }
    for (int i = 0; i < (int)pts.size(); ++i) {
        ImVec2 q(X(pts[i].x), Y(pts[i].y));
        dl->AddCircleFilled(q, i == hot ? 6.5f : 5.0f, IM_COL32_WHITE);
        dl->AddCircle(q, 7, color, 0, 1.5f);
    }
    return changed;
}

struct BuiltinLut { const char* name; const char* file; };
static const BuiltinLut kLuts[] = {
    {"Teal & Orange", "Teal_and_Orange.cube"}, {"Film", "Film.cube"}, {"Moody", "Moody.cube"}, {"Golden hour", "Golden_hour.cube"},
    {"Cold blue", "Cold_blue.cube"}, {"Bleach", "Bleach_bypass.cube"}, {"Vintage", "Vintage.cube"}, {"B&W", "BandW_contrast.cube"},
};

void Editor::scanFonts() {
    fontsScanned_ = true;
    fonts_list_.clear();
    std::vector<fs::path> dirs = {fs::u8path(libraryDir()) / "Fonts"};
#ifdef _WIN32
    if (const wchar_t* wd = _wgetenv(L"WINDIR")) dirs.push_back(fs::path(wd) / "Fonts");
    if (const wchar_t* la = _wgetenv(L"LOCALAPPDATA")) dirs.push_back(fs::path(la) / "Microsoft" / "Windows" / "Fonts");
#elif !defined(__EMSCRIPTEN__)
    dirs.push_back("/usr/share/fonts");
    if (const char* h = std::getenv("HOME")) dirs.push_back(fs::path(h) / ".local/share/fonts");
#endif
    std::set<std::string> seen;
    for (auto& d : dirs) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(d, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (fonts_list_.size() > 1500) break;
            std::string e = lowerExt(it->path().u8string());
            if (e != ".ttf" && e != ".otf") continue;
            std::string stem = it->path().stem().u8string();
            std::string name;
            for (size_t i = 0; i < stem.size(); ++i) {  // "OpenSans-BoldItalic" -> "Open Sans Bold Italic"
                char ch = stem[i];
                if (ch == '-' || ch == '_') { name += ' '; continue; }
                if (i && std::isupper((unsigned char)ch) && std::islower((unsigned char)stem[i - 1])) name += ' ';
                name += ch;
            }
            if (seen.insert(name).second) fonts_list_.push_back({name, it->path().u8string()});
        }
    }
    std::sort(fonts_list_.begin(), fonts_list_.end());
}

// Smart reframe: change the canvas and keep the action in frame. Each video is sampled twice a
// second; motion, skin tones and detail are scored (with a pull to the centre) and the camera
// follows a smoothed path through those points as position keyframes.
void Editor::autoReframe(int w, int h) {
    if (proj_.duration() <= 0) { toast("Add a video first"); return; }
    pushUndo();
    proj_.width = w;
    proj_.height = h;
    int done = 0;
    for (auto& tr : proj_.tracks) {
        if (tr.type != TrackType::Video || tr.locked) continue;
        for (auto& c : tr.clips) {
            const MediaItem* m = proj_.findMedia(c.mediaId);
            if (!m || !m->hasVideo || m->width <= 0 || m->sticker) continue;
            if (!tr.main && c.scale < 0.95f) continue;  // picture-in-picture overlays stay as they are
            float fit = std::min(w / (float)m->width, h / (float)m->height);
            float cover = std::max(w / (float)m->width, h / (float)m->height);
            float scale = cover / fit;
            float dw = m->width * cover, dh = m->height * cover;
            float maxX = std::max(0.0f, (dw - w) / w), maxY = std::max(0.0f, (dh - h) / h);
            c.keyframes.clear();
            c.scale = scale;
            c.posX = c.posY = 0;
            if (m->isImage || c.isStill() || (maxX < 0.01f && maxY < 0.01f)) { ++done; continue; }
            VideoDecoder dec;
            if (!dec.open(m->path)) continue;
            const int sw = 96, sh = std::max(8, (int)(96.0f * m->height / m->width));
            std::vector<float> prevY, xs, ys, ts;
            double dur = c.duration();
            for (double lt = 0; lt <= dur + 1e-6; lt += 0.5) {
                const RGBAImage* f = dec.frameAt(c.sourceTime(std::min(lt, dur - 0.02)), sw, sh);
                if (!f) continue;
                std::vector<float> Y((size_t)sw * sh);
                double sx = 0, sy = 0, sum = 0;
                for (int yy = 0; yy < sh; ++yy)
                    for (int xx = 0; xx < sw; ++xx) {
                        const uint8_t* q = &f->px[((size_t)yy * sw + xx) * 4];
                        float r = q[0], g = q[1], b = q[2];
                        float yv = 0.299f * r + 0.587f * g + 0.114f * b;
                        Y[(size_t)yy * sw + xx] = yv;
                        float cb = 128 - 0.1687f * r - 0.3313f * g + 0.5f * b, cr = 128 + 0.5f * r - 0.4187f * g - 0.0813f * b;
                        float skin = (cr > 135 && cr < 175 && cb > 80 && cb < 128 && yv > 50) ? 1.0f : 0.0f;
                        float motion = prevY.empty() ? 0 : std::fabs(yv - prevY[(size_t)yy * sw + xx]);
                        float edge = xx + 1 < sw ? std::fabs(yv - (0.299f * q[4] + 0.587f * q[5] + 0.114f * q[6])) : 0;
                        float nx = xx / (float)sw * 2 - 1, ny = yy / (float)sh * 2 - 1;
                        float centre = std::exp(-(nx * nx + ny * ny) / 0.9f);
                        float sc = (motion * 1.5f + skin * 60 + edge * 0.4f) * (0.35f + centre);
                        sx += sc * nx; sy += sc * ny; sum += sc;
                    }
                prevY.swap(Y);
                xs.push_back(sum > 1e-3 ? (float)(sx / sum) : 0.0f);
                ys.push_back(sum > 1e-3 ? (float)(sy / sum) : 0.0f);
                ts.push_back((float)lt);
            }
            if (xs.empty()) continue;
            // smooth: median of 3, then forward/backward easing so the "camera" glides
            auto smoothPath = [](std::vector<float>& v) {
                std::vector<float> m = v;
                for (size_t i = 1; i + 1 < v.size(); ++i) { float a = v[i - 1], b = v[i], cc = v[i + 1]; m[i] = std::max(std::min(a, b), std::min(std::max(a, b), cc)); }
                for (size_t i = 1; i < m.size(); ++i) m[i] = m[i - 1] + (m[i] - m[i - 1]) * 0.35f;
                for (size_t i = m.size() - 1; i-- > 0;) m[i] = m[i + 1] + (m[i] - m[i + 1]) * 0.35f;
                v = m;
            };
            smoothPath(xs);
            smoothPath(ys);
            for (size_t k = 0; k < xs.size(); ++k) {
                XForm x;
                x.scale = scale;
                x.posX = std::clamp(-xs[k] * dw / w, -maxX, maxX);
                x.posY = std::clamp(-ys[k] * dh / h, -maxY, maxY);
                c.keyframes.push_back({ts[k], x});
            }
            ++done;
        }
    }
    dirty();
    toast(done ? "Reframed " + std::to_string(done) + " clip" + (done > 1 ? "s" : "") + " - the camera follows the action (edit the keyframes to adjust)"
               : "Nothing to reframe");
}

// ================================================================== inspector
void Editor::drawInspector(float x, float y, float w, float h) {
    beginPanel("##inspector", x, y, w, h);
    Clip* c = selected();
    Track* tr = selectedTrack();
    auto E = [&]() {
        if (ImGui::IsItemActivated()) pushUndo();
        if (ImGui::IsItemEdited()) dirty();
    };
    auto slider = [&](const char* label, float* v, float lo, float hi, float scale, const char* unit) -> bool {
        float t = *v * scale;
        ImGui::SetNextItemWidth(-1);
        char fmt[64];
        std::snprintf(fmt, sizeof fmt, "%s %%.0f%s", label, unit);
        bool ch = ui::SliderFloat((std::string("##") + label).c_str(), &t, lo, hi, fmt);
        if (ch) *v = t / scale;
        E();
        return ch;
    };
    auto pct = [&](const char* label, float* v, float lo, float hi) { return slider(label, v, lo, hi, 100.0f, "%%"); };
    auto section = [&](const char* title) { ui::Section(title); };

    if (!c || !tr) {
        if (fonts_.bold) ImGui::PushFont(fonts_.bold);
        ImGui::TextUnformatted("Project");
        if (fonts_.bold) ImGui::PopFont();
        ImGui::Separator();
        ImGui::Text("Canvas  %d x %d", proj_.width, proj_.height);
        ImGui::Text("Length  %s", formatTime(proj_.duration(), false).c_str());
        ImVec4 bg = ImGui::ColorConvertU32ToFloat4(proj_.bgColor);
        if (ImGui::ColorEdit3("Background", &bg.x, ImGuiColorEditFlags_NoInputs)) { proj_.bgColor = ImGui::ColorConvertFloat4ToU32(bg); dirty(); }
        if (ImGui::IsItemActivated()) pushUndo();
        ImGui::Dummy(ImVec2(0, 8));
        ImGui::TextDisabled("Shortcuts");
        const char* keys[][2] = {{"Space", "Play / pause"}, {"Ctrl+B", "Split"}, {"Delete", "Delete clip"},
                                 {"Ctrl+D", "Duplicate"}, {"Ctrl+Z / Ctrl+Y", "Undo / redo"}, {"Left / Right", "Step a frame"},
                                 {"Ctrl+wheel", "Zoom timeline"}, {"Ctrl+S", "Save project"}, {"Ctrl+E", "Export"}};
        for (auto& k : keys) { ImGui::TextColored(kAccent, "%s", k[0]); ImGui::SameLine(130); ImGui::TextUnformatted(k[1]); }
        ImGui::End();
        return;
    }

    const MediaItem* m = proj_.findMedia(c->mediaId);
    bool isText = tr->type == TrackType::Text, isVideo = tr->type == TrackType::Video;
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    std::string title = c->nested ? std::string(ICON_GROUP "  Compound clip") : c->adjustment ? std::string(ICON_SLIDERS "  Adjustment layer") : isText ? std::string(ICON_TEXT "  Text") : m ? (m->sticker ? std::string(ICON_STICKER "  Sticker") : m->name) : "Clip";
    ImGui::TextUnformatted(title.c_str());
    if (fonts_.bold) ImGui::PopFont();
    ImGui::TextDisabled("%s  -  %s  on %s", formatTime(c->start).c_str(), formatTime(c->duration()).c_str(), tr->name.c_str());
    if (tr->locked) ImGui::TextColored(ImVec4(0.298f, 0.627f, 1.000f, 1), "Track is locked");
    ImGui::BeginDisabled(tr->locked);
    auto afterTiming = [&]() {
        if (tr->main) proj_.packMainTrack();
        else resolveOverlaps(*tr);
    };

    // ---- transform with keyframes (shared by video, photo, sticker and text)
    auto transformUI = [&](bool withRotation) {
        double dur = c->duration();
        double local = std::clamp(playhead_ - c->start, 0.0, dur);
        bool inside = playhead_ >= c->start && playhead_ <= c->end();
        bool onKf = false;
        for (auto& k : c->keyframes) if (std::fabs(k.t - local) <= 0.5 / proj_.fps) onKf = true;
        ImGui::PushID("kf");
        if (iconButton(onKf ? ICON_KEYFRAME : ICON_KEYFRAME_ADD, onKf ? "Remove keyframe at playhead" : "Add keyframe at playhead", inside, onKf)) toggleKeyframe();
        ImGui::SameLine(0, 4);
        double prevT = -1, nextT = -1;
        for (auto& k : c->keyframes) {
            if (k.t < local - 1e-3) prevT = k.t;
            if (k.t > local + 1e-3 && nextT < 0) nextT = k.t;
        }
        if (iconButton(ICON_PREV, "Previous keyframe|Jump the playhead back to the previous keyframe of the selected clip.", prevT >= 0)) seek(c->start + prevT);
        ImGui::SameLine(0, 4);
        if (iconButton(ICON_NEXT, "Next keyframe|Jump the playhead to the next keyframe of the selected clip.", nextT >= 0)) seek(c->start + nextT);
        ImGui::SameLine();
        if (c->keyframes.empty()) ImGui::TextDisabled("Keyframes: none");
        else ImGui::TextDisabled("%d keyframe%s", (int)c->keyframes.size(), c->keyframes.size() > 1 ? "s" : "");
        ImGui::PopID();
        if (!c->keyframes.empty() && !onKf) ImGui::TextColored(ImVec4(0.427f, 0.671f, 0.949f, 1), "Changing a value adds a keyframe here");
        if (c->keyframes.size() >= 2) {  // motion curve of the segment under the playhead
            int seg = -1;
            for (int k = 0; k + 1 < (int)c->keyframes.size(); ++k)
                if (local >= c->keyframes[k].t - 0.5 / proj_.fps && local < c->keyframes[k + 1].t - 0.5 / proj_.fps) seg = k;
            if (seg < 0) seg = local < c->keyframes.front().t ? 0 : (int)c->keyframes.size() - 2;
            ImGui::Spacing();
            ImGui::TextDisabled("Motion curve: keyframe %d to %d", seg + 1, seg + 2);
            easePicker(*c, seg);
        }
        XForm xf = c->xformAt(local);
        bool ch = false;
        ch |= pct("Scale", &xf.scale, 5, 400);
        ch |= pct("Position X", &xf.posX, -100, 100);
        ch |= pct("Position Y", &xf.posY, -100, 100);
        if (withRotation) ch |= slider("Rotate", &xf.rotation, -180, 180, 1.0f, " deg");
        ch |= pct("Opacity", &xf.opacity, 0, 100);
        if (ch) applyXForm(*c, xf);
        // follow an object tracked in another clip
        std::vector<const Clip*> tracked;
        for (auto& tt : proj_.tracks) for (auto& oc : tt.clips) if (!oc.trackPts.empty() && oc.id != c->id) tracked.push_back(&oc);
        if (!tracked.empty() || c->followId >= 0) {
            ImGui::Spacing();
            ImGui::TextDisabled(ICON_TRACK "  Follow a tracked object");
            std::string cur = "Don't follow";
            for (auto* tc : tracked)
                if (tc->id == c->followId) {
                    const MediaItem* fm = proj_.findMedia(tc->mediaId);
                    cur = fm ? fm->name : "Tracked clip";
                }
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##follow", cur.c_str())) {
                if (ImGui::Selectable("Don't follow", c->followId < 0)) { pushUndo(); c->followId = -1; dirty(); }
                for (auto* tc : tracked) {
                    const MediaItem* fm = proj_.findMedia(tc->mediaId);
                    std::string nm = std::string(ICON_TRACK "  ") + (fm ? fm->name : "Tracked clip") + "##" + std::to_string(tc->id);
                    if (ImGui::Selectable(nm.c_str(), c->followId == tc->id)) {
                        pushUndo();
                        c->followId = tc->id;
                        c->followAnchor = playhead_;  // stays where it is now, then moves with the object
                        dirty();
                    }
                }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ui::Tip("Follow|This clip keeps its place relative to the tracked object - put a name tag on a player, a label on a car, a sticker on a face.");
        }
    };

    Clip styleBefore;
    bool captionSel = isText && c->caption;
    if (captionSel) {
        styleBefore = *c;
        ui::Checkbox("Apply style to all captions", &capApplyAll_);
        if (ImGui::IsItemHovered()) ui::Tip("Apply to all captions|Changes to font, colours, size, position and highlight are copied to every caption.");
    }
    std::vector<const char*> tabNames;
    if (isText) tabNames = {"Text", "Style", "Animate"};
    else if (c->adjustment) tabNames = {"Adjust", "Mask", "Animate"};
    else if (c->nested) tabNames = {"Video", "Mask", "Adjust", "Speed", "Animate"};
    else {
        if (isVideo) { tabNames.push_back("Video"); tabNames.push_back("Mask"); tabNames.push_back("Adjust"); }
        if ((!m || m->hasAudio) && !c->isStill()) tabNames.push_back("Audio");
        tabNames.push_back("Speed");
        if (isVideo) tabNames.push_back("Animate");
    }
    if (!forceTab_.empty()) inspTab_ = forceTab_;
    int tabSel = 0;
    for (int i = 0; i < (int)tabNames.size(); ++i) if (inspTab_ == tabNames[i]) tabSel = i;
    if (ui::Segmented("##insp", tabNames.data(), (int)tabNames.size(), &tabSel)) {}
    inspTab_ = tabNames[tabSel];
    ImGui::Dummy(ImVec2(0, 4));
    auto inspTab = [&](const char* name) { return inspTab_ == name; };
    bool tabsOpen = true;
    if (tabsOpen) {
        if (isText) {
            if (inspTab("Text")) {
                ImGui::InputTextMultiline("##txt", &c->text, ImVec2(-1, 70));
                E();
                slider("Size", &c->fontSize, 12, 300, 1.0f, " px");
                const char* weights[] = {"Regular", "Semibold", "Bold", "Extra bold"};
                ImGui::SetNextItemWidth(-1);
                if (c->fontFile.empty() && ImGui::Combo("##weight", &c->fontWeight, weights, 4)) { pushUndo(); dirty(); }
                {
                    if (!fontsScanned_) scanFonts();
                    std::string cur = c->fontFile.empty() ? std::string("Poppins (built-in)") : fs::u8path(c->fontFile).stem().u8string();
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::BeginCombo("##font", (std::string(ICON_TEXT "  ") + cur).c_str(), ImGuiComboFlags_HeightLarge)) {
                        ImGui::SetNextItemWidth(-1);
                        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                        ImGui::InputTextWithHint("##fs", ICON_SEARCH " Search fonts", fontSearch_, sizeof fontSearch_);
                        std::string q = fontSearch_;
                        for (auto& ch : q) ch = (char)std::tolower((unsigned char)ch);
                        if (ImGui::Selectable("Poppins (built-in)", c->fontFile.empty())) { pushUndo(); c->fontFile.clear(); dirty(); }
#ifndef __EMSCRIPTEN__
                        if (ImGui::Selectable(ICON_PLUS "  Add a font file...")) { browserClip_ = c->id; browser_.open(FileBrowser::Mode::FontFile); }
#endif
                        ImGui::Separator();
                        int shown = 0;
                        for (auto& f : fonts_list_) {
                            if (!q.empty()) {
                                std::string low = f.first;
                                for (auto& ch : low) ch = (char)std::tolower((unsigned char)ch);
                                if (low.find(q) == std::string::npos) continue;
                            }
                            if (++shown > 400) break;
                            if (ImGui::Selectable(f.first.c_str(), c->fontFile == f.second)) { pushUndo(); c->fontFile = f.second; dirty(); }
                        }
                        if (fonts_list_.empty()) ImGui::TextDisabled("No other fonts found");
                        ImGui::EndCombo();
                    }
                }
                float dur = (float)c->duration();
                ImGui::SetNextItemWidth(-1);
                if (ui::SliderFloat("##dur", &dur, 0.2f, 30.0f, "Duration %.1fs", ImGuiSliderFlags_Logarithmic)) {
                    c->in = 0;
                    c->out = dur;
                    afterTiming();
                }
                E();
                section("Position & keyframes");
                transformUI(false);
                section("Text to speech");
                proBadge();
                if (!pro::unlocked()) {
                    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.55f);
                    if (ImGui::Button(ICON_LOCK "  Read this text aloud", ImVec2(-1, 0))) proBlocked(pro::Feature::TextToSpeech);
                    ImGui::PopStyleVar();
                    proTip(pro::Feature::TextToSpeech);
                } else if (!ttsLoaded_ && (ttsVoices_ = tts::voices(), ttsLoaded_ = true, false)) {
                } else if (!tts::available()) ImGui::TextDisabled("Available in the Windows app.");
                else {
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::BeginCombo("##ttsv", ttsVoice_ >= 0 && ttsVoice_ < (int)ttsVoices_.size() ? ttsVoices_[ttsVoice_].c_str() : "Default voice")) {
                        if (ImGui::Selectable("Default voice", ttsVoice_ < 0)) ttsVoice_ = -1;
                        for (int i = 0; i < (int)ttsVoices_.size(); ++i) if (ImGui::Selectable(ttsVoices_[i].c_str(), ttsVoice_ == i)) ttsVoice_ = i;
                        ImGui::EndCombo();
                    }
                    ImGui::SetNextItemWidth(-1);
                    ui::SliderInt("##ttsr", &ttsRate_, -6, 6, "Speed %d");
                    if (ImGui::Button(ICON_AUDIO "  Read this text aloud", ImVec2(-1, 0))) textToSpeech(*c);
                }
                
            }
            if (inspTab("Style")) {
                ImVec4 fc = ImGui::ColorConvertU32ToFloat4(c->color);
                if (ImGui::ColorEdit4("Color", &fc.x, ImGuiColorEditFlags_AlphaBar)) c->color = ImGui::ColorConvertFloat4ToU32(fc);
                E();
                static const ImU32 swatches[] = {IM_COL32(255, 255, 255, 255), IM_COL32(0, 0, 0, 255), IM_COL32(255, 214, 0, 255),
                                                 IM_COL32(255, 70, 70, 255), IM_COL32(0, 240, 255, 255), IM_COL32(120, 255, 120, 255),
                                                 IM_COL32(255, 100, 220, 255), IM_COL32(255, 150, 40, 255)};
                for (int i = 0; i < 8; ++i) {
                    if (i) ImGui::SameLine(0, 4);
                    ImGui::PushID(i);
                    if (ImGui::ColorButton("##sw", ImGui::ColorConvertU32ToFloat4(swatches[i]), 0, ImVec2(24, 24))) { pushUndo(); c->color = swatches[i]; dirty(); }
                    ImGui::PopID();
                }
                if (ui::Checkbox("Outline", &c->stroke)) { c->stroke = !c->stroke; pushUndo(); c->stroke = !c->stroke; dirty(); }
                if (c->stroke) {
                    ImGui::SameLine();
                    ImVec4 sc = ImGui::ColorConvertU32ToFloat4(c->strokeColor);
                    if (ImGui::ColorEdit4("##stroke", &sc.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar)) c->strokeColor = ImGui::ColorConvertFloat4ToU32(sc);
                    E();
                }
                if (ui::Checkbox("Shadow", &c->textShadow)) { c->textShadow = !c->textShadow; pushUndo(); c->textShadow = !c->textShadow; dirty(); }
                if (ui::Checkbox("Background", &c->background)) { c->background = !c->background; pushUndo(); c->background = !c->background; dirty(); }
                if (c->background) {
                    ImGui::SameLine();
                    ImVec4 bc = ImGui::ColorConvertU32ToFloat4(c->bgColor);
                    if (ImGui::ColorEdit4("##bgc", &bc.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar)) c->bgColor = ImGui::ColorConvertFloat4ToU32(bc);
                    E();
                }
                section("Word highlight");
                {
                    const char* fx[] = {"Off", "Colour", "Box", "Pop", "Karaoke", "One word"};
                    for (int i = 0; i < (int)WordFx::Count; ++i) {
                        if (i % 3) ImGui::SameLine(0, 4);
                        bool on = (int)c->wordFx == i;
                        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.129f, 0.357f, 0.620f, 1));
                        if (ImGui::Button(fx[i], ImVec2((ImGui::GetContentRegionAvail().x - 8) / (3 - i % 3) , 0))) { pushUndo(); c->wordFx = (WordFx)i; dirty(); }
                        if (on) ImGui::PopStyleColor();
                    }
                    if (c->wordFx != WordFx::None && c->wordFx != WordFx::OneWord) {
                        ImVec4 hc = ImGui::ColorConvertU32ToFloat4(c->highlightColor);
                        if (ImGui::ColorEdit4("Highlight colour", &hc.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar)) c->highlightColor = ImGui::ColorConvertFloat4ToU32(hc);
                        E();
                    }
                    if (!c->caption && c->wordFx != WordFx::None) ImGui::TextDisabled("Words are timed evenly. Auto captions time them to the speech.");
                }
                
            }
            if (inspTab("Animate")) {
                ImGui::TextDisabled("In animation");
                for (int i = 0; i < (int)TextAnim::Count; ++i) {
                    if (i % 3) ImGui::SameLine();
                    bool on = (int)c->textAnim == i;
                    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.129f, 0.357f, 0.620f, 1));
                    if (ImGui::Button(textAnimName((TextAnim)i), ImVec2((ImGui::GetContentRegionAvail().x - 16) / 3 + (i % 3 ? 0 : 0), 0))) { pushUndo(); c->textAnim = (TextAnim)i; dirty(); }
                    if (on) ImGui::PopStyleColor();
                }
                ImGui::SetNextItemWidth(-1);
                ui::SliderFloat("##fi", &c->fadeIn, 0, 3, "Fade in %.1fs");
                E();
                ImGui::SetNextItemWidth(-1);
                ui::SliderFloat("##fo", &c->fadeOut, 0, 3, "Fade out %.1fs");
                E();
                
            }
        } else {
            bool still = m && (m->isImage || c->isStill());
            if (isVideo && inspTab("Video")) {
                if (m) {  // AI background removal, CapCut's "Remove background"
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    ImVec2 p0 = ImGui::GetCursorScreenPos();
                    float bw = ImGui::GetContentRegionAvail().x;
                    bool busy = bgJob_.running() && m && bgJob_.media() == m->path;
                    float bh = busy ? 74.0f : 56.0f;
                    dl->AddRectFilled(p0, ImVec2(p0.x + bw, p0.y + bh), IM_COL32(77, 160, 255, 30), 10);
                    dl->AddRect(p0, ImVec2(p0.x + bw, p0.y + bh), IM_COL32(77, 160, 255, 90), 10);
                    ImGui::SetCursorScreenPos(ImVec2(p0.x + 10, p0.y + 8));
                    ImGui::TextUnformatted(ICON_CUTOUT "  Remove background (AI)");
                    ImGui::SetCursorScreenPos(ImVec2(p0.x + 10, p0.y + 30));
                    bool on = c->bgRemove;
                    if (ui::Checkbox("Cut out the person / subject", &on)) {
                        pushUndo();
                        c->bgRemove = on;
                        if (on) {
                            std::string why;
                            if (!bgr::available(&why)) { toast(why); c->bgRemove = false; }
                            else queueBgRemoval(*c);
                        }
                        dirty();
                    }
                    if (busy) {
                        ImGui::SetCursorScreenPos(ImVec2(p0.x + 10, p0.y + 52));
                        char pl[48];
                        std::snprintf(pl, sizeof pl, "Analysing... %.0f%%", bgJob_.progress() * 100);
                        ImGui::ProgressBar(bgJob_.progress(), ImVec2(bw - 80, 14), pl);
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Stop")) { bgJob_.cancel(); c->bgRemove = false; }
                    }
                    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + bh + 6));
                    if (c->bgRemove) ImGui::TextDisabled("Tip: put a new background on the Main track and this clip on an overlay track above it.");
                }
                if (m && m->hasVideo && !m->isImage && !c->isStill()) {
                    // ---- stabilize
                    section(ICON_STABILIZE "  Stabilize");
                    bool busyStab = motionJob_.running() && !motionJob_.isTrack() && motionJob_.media() == m->path;
                    int level = c->stabilize <= 0.001f ? 0 : c->stabilize < 0.45f ? 1 : c->stabilize < 0.8f ? 2 : 3;
                    const char* lv[] = {"Off", "Light", "Steady", "Locked"};
                    const float lvv[] = {0, 0.3f, 0.6f, 1.0f};
                    if (ui::Segmented("##stab", lv, 4, &level)) {
                        pushUndo();
                        c->stabilize = lvv[level];
                        dirty();
                    }
                    if (ImGui::IsItemHovered()) ui::Tip("Stabilize|Smooths out shaky hand-held or drone footage. Stronger levels remove more shake but zoom in a little more to hide the edges.");
                    if (busyStab) {
                        char pl[48];
                        std::snprintf(pl, sizeof pl, "Analysing shake... %.0f%%", motionJob_.progress() * 100);
                        ImGui::ProgressBar(motionJob_.progress(), ImVec2(-1, 14), pl);
                    }
                    // ---- motion tracking
                    section(ICON_TRACK "  Motion tracking");
                    bool busyTrack = motionJob_.running() && motionJob_.isTrack() && motionJobClip_ == c->id;
                    if (busyTrack) {
                        char pl[48];
                        std::snprintf(pl, sizeof pl, "Tracking... %.0f%%", motionJob_.progress() * 100);
                        ImGui::ProgressBar(motionJob_.progress(), ImVec2(-80, 14), pl);
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Stop##trk")) motionJob_.cancel();
                    } else if (trackPick_) {
                        ImGui::PushTextWrapPos(0);
                        ImGui::TextColored(ImVec4(0.427f, 0.671f, 0.949f, 1), ICON_FOCUS "  Drag a box around the thing to follow on the video (a face, a car, a ball...). Tracking starts from the playhead.");
                        ImGui::PopTextWrapPos();
                        if (ImGui::SmallButton("Cancel##trk")) trackPick_ = false;
                    } else if (c->trackPts.empty()) {
                        if (ui::GradientButton(ICON_TRACK "  Track an object", ImVec2(-1, 32))) { trackPick_ = true; inspTab_ = "Video"; }
                        if (ImGui::IsItemHovered()) ui::Tip("Motion tracking|Follow something moving in this clip. Then text, stickers or other clips can stick to it.");
                    } else {
                        int followers = 0;
                        for (auto& tt : proj_.tracks) for (auto& oc : tt.clips) if (oc.followId == c->id) ++followers;
                        ImGui::TextColored(ImVec4(0.404f, 0.639f, 0.902f, 1), ICON_CHECK "  Object tracked");
                        ImGui::SameLine();
                        ImGui::TextDisabled(" %d follower%s", followers, followers == 1 ? "" : "s");
                        if (ImGui::Button("Track again")) trackPick_ = true;
                        ImGui::SameLine();
                        if (ImGui::Button("Remove tracking")) {
                            pushUndo();
                            c->trackPts.clear();
                            for (auto& tt : proj_.tracks) for (auto& oc : tt.clips) if (oc.followId == c->id) oc.followId = -1;
                            dirty();
                        }
                    }
                    // ---- auto highlights
                    section(ICON_HIGHLIGHT "  Auto highlights");
                    bool busyHl = motionJob_.running() && motionJob_.isHighlights() && motionJobClip_ == c->id;
                    if (busyHl) {
                        char pl[48];
                        std::snprintf(pl, sizeof pl, "Finding the best moments... %.0f%%", motionJob_.progress() * 100);
                        ImGui::ProgressBar(motionJob_.progress(), ImVec2(-1, 14), pl);
                    } else {
                        const char* hl[] = {"15 s", "30 s", "60 s"};
                        ui::Segmented("##hl", hl, 3, &hlTarget_);
                        double target = hlTarget_ == 0 ? 15 : hlTarget_ == 1 ? 30 : 60;
                        bool longEnough = c->out - c->in > target * 1.3;
                        bool waveReady = m->wave && m->wave->ready;
                        ImGui::BeginDisabled(!longEnough || motionJob_.running());
                        if (ui::GradientButton(ICON_HIGHLIGHT "  Make a highlight reel", ImVec2(-1, 32))) {
                            std::string err;
                            std::vector<float> pk = waveReady ? m->wave->peaks : std::vector<float>();
                            if (motionJob_.startHighlights(m->path, pk, c->in, c->out, target, err)) motionJobClip_ = c->id;
                            else toast(err);
                        }
                        ImGui::EndDisabled();
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                            ui::Tip(longEnough ? "Auto highlights|Finds the loudest, most exciting, most active moments of this clip and cuts it down to a short reel. You can undo it." : "Auto highlights|This clip is too short for a reel of that length - pick a shorter length.");
                    }
                }
                if (m && m->hasVideo) {
                    // ---- enhance
                    section(ICON_UPSCALE "  Enhance quality");
                    bool sh = c->sharpUp;
                    if (ui::Checkbox("Sharp upscale (for small or soft video)", &sh)) { pushUndo(); c->sharpUp = sh; dirty(); }
                    if (ImGui::IsItemHovered()) ui::Tip("Sharp upscale|Enlarges with a high-quality filter and restores crisp edges - helps old phone clips, screenshots and low-resolution footage look better in a 1080p or 4K export.");
                    if (c->sharpUp) { pct("Sharpness", &c->sharpAmount, 0, 100); }
                    // ---- object / watermark removal
                    section(ICON_ERASER "  Remove object / watermark");
                    if (erasePick_) {
                        ImGui::PushTextWrapPos(0);
                        ImGui::TextColored(ImVec4(0.427f, 0.671f, 0.949f, 1), "Drag a box over what you want gone - a logo, a watermark, a date stamp, a small object.");
                        ImGui::PopTextWrapPos();
                        if (ImGui::SmallButton("Cancel##ers")) erasePick_ = false;
                    } else {
                        if (ImGui::Button(ICON_PLUS " Draw a box to erase")) { erasePick_ = true; trackPick_ = false; }
                        if (!c->trackPts.empty()) {
                            ImGui::SameLine();
                            if (ImGui::Button("Erase the tracked object")) {
                                pushUndo();
                                Clip::EraseBox b;
                                b.w = c->trackBoxW * 1.15f; b.h = c->trackBoxH * 1.15f; b.follow = true;
                                c->erase.push_back(b);
                                dirty();
                            }
                            if (ImGui::IsItemHovered()) ui::Tip("Erase the tracked object|Removes the thing you tracked, following it as it moves. Works best on small objects over simple backgrounds.");
                        }
                    }
                    for (size_t k = 0; k < c->erase.size(); ++k) {
                        ImGui::PushID((int)k + 7000);
                        ImGui::TextDisabled("%s Area %d%s", ICON_ERASER, (int)k + 1, c->erase[k].follow ? "  (follows the tracked object)" : "");
                        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 50 + ImGui::GetCursorPosX() - ImGui::GetCursorPosX());
                        if (ImGui::SmallButton("Remove")) { pushUndo(); c->erase.erase(c->erase.begin() + k); dirty(); ImGui::PopID(); break; }
                        ImGui::PopID();
                    }
                }
                section("Transform & keyframes");
                transformUI(true);
                if (ImGui::Button(ICON_ROTATE " 90")) {
                    XForm xf = c->xformAt(playhead_ - c->start);
                    pushUndo();
                    xf.rotation = std::fmod(xf.rotation + 90 + 180, 360.0f) - 180;
                    applyXForm(*c, xf);
                }
                ImGui::SameLine();
                if (ImGui::Button(ICON_MAXIMIZE " Fill") && m && m->width > 0) {
                    float fitC = std::min(proj_.width / (float)m->width, proj_.height / (float)m->height);
                    float fillC = std::max(proj_.width / (float)m->width, proj_.height / (float)m->height);
                    XForm xf = c->xformAt(playhead_ - c->start);
                    pushUndo();
                    xf.scale = fillC / fitC; xf.posX = xf.posY = 0;
                    applyXForm(*c, xf);
                }
                ImGui::SameLine();
                if (ImGui::Button("Reset")) { pushUndo(); c->keyframes.clear(); c->setBase(XForm()); dirty(); }
                section("Blend");
                int bm = (int)c->blend;
                const char* bnames[(int)BlendMode::Count];
                for (int i = 0; i < (int)BlendMode::Count; ++i) bnames[i] = blendName((BlendMode)i);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::Combo("##blend", &bm, bnames, (int)BlendMode::Count)) { pushUndo(); c->blend = (BlendMode)bm; dirty(); }
                section(ICON_CROP "  Crop");
                pct("Left", &c->cropL, 0, 90);
                pct("Right", &c->cropR, 0, 90);
                pct("Top", &c->cropT, 0, 90);
                pct("Bottom", &c->cropB, 0, 90);
                if (ImGui::Button("Reset crop")) { pushUndo(); c->cropL = c->cropR = c->cropT = c->cropB = 0; dirty(); }
                
            }
            if (isVideo && inspTab("Mask")) {
                section(ICON_MASK "  Mask");
                {
                    float rowEnd = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
                    for (int i = 0; i < (int)MaskType::Count; ++i) {
                        float bw = ImGui::CalcTextSize(maskName((MaskType)i)).x + ImGui::GetStyle().FramePadding.x * 2;
                        if (i) {
                            ImGui::SameLine(0, 4);
                            if (ImGui::GetCursorScreenPos().x + bw > rowEnd) ImGui::NewLine();
                        }
                        bool on = (int)c->mask == i;
                        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.129f, 0.357f, 0.620f, 1));
                        if (ImGui::Button(maskName((MaskType)i))) { pushUndo(); c->mask = (MaskType)i; dirty(); }
                        if (on) ImGui::PopStyleColor();
                    }
                }
                if (c->mask == MaskType::Pen) {
                    ImGui::PushTextWrapPos(0);
                    ImGui::TextColored(ImVec4(0.427f, 0.671f, 0.949f, 1), ICON_PEN "  Click on the video to place points around what you want to keep. Drag a point to move it, click a line to add a point between, right-click a point to delete it.");
                    ImGui::PopTextWrapPos();
                    ImGui::TextDisabled("%d point%s", (int)c->maskPts.size(), c->maskPts.size() == 1 ? "" : "s");
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Clear points")) { pushUndo(); c->maskPts.clear(); dirty(); }
                    pct("Feather", &c->maskFeather, 0, 50);
                    if (ui::Checkbox("Invert", &c->maskInvert)) { c->maskInvert = !c->maskInvert; pushUndo(); c->maskInvert = !c->maskInvert; dirty(); }
                } else if (c->mask != MaskType::None) {
                    pct("Center X", &c->maskX, -100, 100);
                    pct("Center Y", &c->maskY, -100, 100);
                    if (c->mask == MaskType::Circle || c->mask == MaskType::Rectangle) pct("Width", &c->maskW, 1, 150);
                    if (c->mask != MaskType::Linear) pct("Height", &c->maskH, 1, 150);
                    slider("Rotate", &c->maskRot, -180, 180, 1.0f, " deg");
                    pct("Feather", &c->maskFeather, 0, 50);
                    if (ui::Checkbox("Invert", &c->maskInvert)) { c->maskInvert = !c->maskInvert; pushUndo(); c->maskInvert = !c->maskInvert; dirty(); }
                }
                section(ICON_CHROMA "  Chroma key (green screen)");
                if (ui::Checkbox("Remove a colour", &c->chroma)) { c->chroma = !c->chroma; pushUndo(); c->chroma = !c->chroma; dirty(); }
                if (c->chroma) {
                    ImVec4 kc = ImGui::ColorConvertU32ToFloat4(c->chromaColor);
                    if (ImGui::ColorEdit3("Key colour", &kc.x, ImGuiColorEditFlags_NoInputs)) c->chromaColor = ImGui::ColorConvertFloat4ToU32(kc);
                    E();
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Green")) { pushUndo(); c->chromaColor = IM_COL32(38, 139, 255, 255); dirty(); }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Blue")) { pushUndo(); c->chromaColor = IM_COL32(38, 139, 255, 255); dirty(); }
                    pct("Strength", &c->chromaStrength, 0, 100);
                    pct("Edge softness", &c->chromaSoft, 0, 100);
                }
                
            }
            if (isVideo && inspTab("Adjust")) {
                int f = (int)c->filter;
                const char* names[(int)FilterPreset::Count];
                for (int i = 0; i < (int)FilterPreset::Count; ++i) names[i] = filterName((FilterPreset)i);
                ImGui::TextDisabled("Filter");
                ImGui::SetNextItemWidth(-1);
                if (ImGui::Combo("##filter", &f, names, (int)FilterPreset::Count)) { pushUndo(); c->filter = (FilterPreset)f; dirty(); }
                if (c->filter != FilterPreset::None) pct("Filter strength", &c->filterStrength, 0, 100);
                section(ICON_ADJUST "  Adjust");
                pct("Brightness", &c->adj.brightness, -100, 100);
                pct("Contrast", &c->adj.contrast, -100, 100);
                pct("Saturation", &c->adj.saturation, -100, 100);
                pct("Temperature", &c->adj.temperature, -100, 100);
                section(ICON_EFFECTS "  Effect");
                int e = (int)c->effect;
                const char* enames[(int)VideoEffect::Count];
                for (int i = 0; i < (int)VideoEffect::Count; ++i) enames[i] = effectName((VideoEffect)i);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::Combo("##effect", &e, enames, (int)VideoEffect::Count)) { pushUndo(); c->effect = (VideoEffect)e; dirty(); }
                if (c->effect != VideoEffect::None) pct("Intensity", &c->effectAmount, 0, 100);
                section(ICON_PALETTE "  Colour LUT");
                {
                    std::string lutDir = assetsDir_ + "/luts/";
                    float bw = (ImGui::GetContentRegionAvail().x - 8) / 3;
                    int k = 0;
                    ImGui::PushID("luts");
                    if (ui::Pill("None", c->lutPath.empty(), ImVec2(bw, 28))) { pushUndo(); c->lutPath.clear(); dirty(); }
                    ++k;
                    for (auto& L : kLuts) {
                        if (k % 3) ImGui::SameLine(0, 4);
                        std::string path = lutDir + L.file;
                        if (ui::Pill(L.name, c->lutPath == path, ImVec2(bw, 28))) { pushUndo(); c->lutPath = path; if (c->lutAmount <= 0) c->lutAmount = 1; dirty(); }
                        ++k;
                    }
                    ImGui::PopID();
                    if (ImGui::Button(ICON_IMPORT "  Load your own .cube LUT...", ImVec2(-1, 0))) {
                        browserClip_ = c->id;
#ifdef __EMSCRIPTEN__
                        toast("Loading your own LUTs works in the Windows app");
#else
                        browser_.open(FileBrowser::Mode::LutFile);
#endif
                    }
                    if (!c->lutPath.empty()) {
                        bool builtin = c->lutPath.rfind(lutDir, 0) == 0;
                        if (!builtin) ImGui::TextDisabled("%s", fs::u8path(c->lutPath).filename().u8string().c_str());
                        pct("LUT strength", &c->lutAmount, 0, 100);
                    }
                }
                section(ICON_CURVE "  Curves");
                {
                    const char* chn[] = {"All", "Red", "Green", "Blue"};
                    ImU32 cc[] = {IM_COL32(240, 240, 245, 255), IM_COL32(255, 90, 90, 255), IM_COL32(90, 220, 120, 255), IM_COL32(90, 150, 255, 255)};
                    float bw = (ImGui::GetContentRegionAvail().x - 12) / 4;
                    for (int i = 0; i < 4; ++i) {
                        if (i) ImGui::SameLine(0, 4);
                        ImGui::PushID(i + 700);
                        if (ui::Pill(chn[i], curveCh_ == i, ImVec2(bw, 26))) curveCh_ = i;
                        ImGui::PopID();
                    }
                    std::vector<CurvePt> edit = c->curve[curveCh_];
                    bool began = false;
                    if (curveEditor(edit, cc[curveCh_], 170, began)) {
                        if (began) pushUndo();
                        c->curve[curveCh_] = edit;
                        dirty();
                    }
                    ImGui::TextDisabled("Click to add a point, drag it, right-click to remove");
                    if (ImGui::SmallButton("Reset curves")) { pushUndo(); for (auto& cv : c->curve) cv.clear(); dirty(); }
                }
                section(ICON_DROPLET "  HSL");
                {
                    static const ImU32 bandCol[8] = {IM_COL32(240, 60, 60, 255), IM_COL32(250, 150, 40, 255), IM_COL32(245, 220, 50, 255), IM_COL32(70, 200, 80, 255),
                                                     IM_COL32(60, 210, 220, 255), IM_COL32(60, 110, 240, 255), IM_COL32(150, 80, 230, 255), IM_COL32(230, 70, 190, 255)};
                    static const char* bandName[8] = {"Red", "Orange", "Yellow", "Green", "Aqua", "Blue", "Purple", "Magenta"};
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    float bw = (ImGui::GetContentRegionAvail().x) / 8;
                    for (int i = 0; i < 8; ++i) {
                        if (i) ImGui::SameLine(0, 0);
                        ImVec2 q = ImGui::GetCursorScreenPos();
                        ImGui::PushID(i + 800);
                        if (ImGui::InvisibleButton("band", ImVec2(bw, 30))) hslBand_ = i;
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", bandName[i]);
                        ImGui::PopID();
                        ImVec2 cc2(q.x + bw / 2, q.y + 15);
                        bool changedBand = c->hslHue[i] != 0 || c->hslSat[i] != 0 || c->hslLum[i] != 0;
                        dl->AddCircleFilled(cc2, hslBand_ == i ? 11.0f : 9.0f, bandCol[i]);
                        if (hslBand_ == i) dl->AddCircle(cc2, 14, IM_COL32_WHITE, 0, 2);
                        if (changedBand) dl->AddCircleFilled(ImVec2(cc2.x + 8, cc2.y - 8), 3, IM_COL32_WHITE);
                    }
                    ImGui::TextDisabled("%s", bandName[hslBand_]);
                    pct("Hue", &c->hslHue[hslBand_], -100, 100);
                    pct("Saturation##hsl", &c->hslSat[hslBand_], -100, 100);
                    pct("Lightness", &c->hslLum[hslBand_], -100, 100);
                }
                if (ImGui::Button("Reset look")) {
                    pushUndo(); c->adj = ColorAdjust(); c->filter = FilterPreset::None; c->effect = VideoEffect::None;
                    for (auto& cv : c->curve) cv.clear();
                    for (int i = 0; i < 8; ++i) c->hslHue[i] = c->hslSat[i] = c->hslLum[i] = 0;
                    c->lutPath.clear();
                    dirty();
                }
                
            }
            if ((!m || m->hasAudio) && !c->isStill() && inspTab("Audio")) {
                {
                    section(ICON_WAVEFORM "  Volume line");
                    ImGui::PushTextWrapPos(0);
                    ImGui::TextDisabled("Double-click the yellow line on the clip to add a point, then drag it. Right-click a point to remove it.");
                    ImGui::PopTextWrapPos();
                    double lt = std::clamp(playhead_ - c->start, 0.0, c->duration());
                    if (ImGui::Button(ICON_PLUS " Point at playhead")) {
                        pushUndo();
                        VolPt v{lt, c->volumeAt(lt)};
                        auto it = std::lower_bound(c->volEnv.begin(), c->volEnv.end(), v, [](const VolPt& a, const VolPt& b) { return a.t < b.t; });
                        c->volEnv.insert(it, v);
                        dirty();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Dip under voice")) {  // quick preset: dip to 30% around the playhead
                        pushUndo();
                        double d = c->duration(), a0 = std::max(0.0, lt - 0.3), b0 = std::min(d, lt + 3.3);
                        c->volEnv = {{0, 1}, {a0, 1}, {std::min(d, a0 + 0.3), 0.3f}, {std::max(a0 + 0.31, b0 - 0.3), 0.3f}, {b0, 1}, {d, 1}};
                        dirty();
                    }
                    if (ImGui::IsItemHovered()) ui::Tip("Dip under voice|Lowers this clip to 30% for about 3 seconds from the playhead, then brings it back - for music under a line of speech.");
                    ImGui::SameLine();
                    ImGui::BeginDisabled(c->volEnv.empty());
                    if (ImGui::Button("Clear")) { pushUndo(); c->volEnv.clear(); dirty(); }
                    ImGui::EndDisabled();
                }
                pct("Volume", &c->volume, 0, 200);
                if (ui::Checkbox("Mute clip", &c->muted)) { c->muted = !c->muted; pushUndo(); c->muted = !c->muted; dirty(); }
                if (isVideo && ImGui::Button("Extract audio to its own track")) extractAudio(c->id);
                ImGui::SetNextItemWidth(-1);
                ui::SliderFloat("##afi", &c->fadeIn, 0, std::max(0.1f, (float)c->duration() / 2), "Fade in %.1fs");
                E();
                ImGui::SetNextItemWidth(-1);
                ui::SliderFloat("##afo", &c->fadeOut, 0, std::max(0.1f, (float)c->duration() / 2), "Fade out %.1fs");
                E();
                section("Remove pauses");
                ImGui::SetNextItemWidth(-1);
                ui::SliderFloat("##mingap", &silenceMinGap_, 0.25f, 2.0f, "Pauses longer than %.2fs");
                if (ImGui::Button(ICON_SPLIT "  Remove pauses from this clip", ImVec2(-1, 0))) removeSilences(c->id);
                section("Clean up");
                if (proCheckbox("Reduce noise (AI)", &c->denoise, pro::Feature::ReduceNoise)) { c->denoise = !c->denoise; pushUndo(); c->denoise = !c->denoise; dirty(); }
                if (pro::unlocked() && ImGui::IsItemHovered()) ui::Tip("Reduce noise (AI)|Removes fan, generator, wind and street noise from speech.");
                if (proCheckbox("Enhance voice", &c->enhance, pro::Feature::EnhanceVoice)) { c->enhance = !c->enhance; pushUndo(); c->enhance = !c->enhance; dirty(); }
                if (pro::unlocked() && ImGui::IsItemHovered()) ui::Tip("Enhance voice|Clearer, fuller, more even voice: cuts rumble, adds presence and evens the volume.");
                section("Voice changer");
                for (int i = 0; i < (int)VoiceFx::Count; ++i) {
                    if (i % 4) ImGui::SameLine(0, 4);
                    ImGui::PushID(i + 300);
                    float bw = (ImGui::GetContentRegionAvail().x - (3 - i % 4) * 4) / (4 - i % 4);
                    if (ui::Pill(voiceFxName((VoiceFx)i), (int)c->voiceFx == i, ImVec2(bw, 28))) { pushUndo(); c->voiceFx = (VoiceFx)i; dirty(); }
                    ImGui::PopID();
                }
                if (m && !m->hasVideo) {
                    section("Beats");
                    if (m->bpm > 0) ImGui::TextDisabled("%.0f BPM  -  %d beats", m->bpm, (int)m->beats.size());
                    else if (m->bpm < 0) ImGui::TextDisabled("No steady beat found");
                    if (ui::Checkbox("Show beat markers (cuts snap to them)", &c->showBeats)) {
                        c->showBeats = !c->showBeats; pushUndo(); c->showBeats = !c->showBeats;
                        if (c->showBeats && m->beats.empty()) detectBeats(*proj_.findMedia(c->mediaId));
                        dirty();
                    }
                }
                if (tr->type == TrackType::Audio) {
                    section("Track");
                    if (proCheckbox("Auto-duck: lower this track when people talk", &tr->duck, pro::Feature::AutoDuck)) { tr->duck = !tr->duck; pushUndo(); tr->duck = !tr->duck; dirty(); }
                    if (pro::unlocked() && ImGui::IsItemHovered()) ui::Tip("Use it on music tracks: the music dips automatically under voices from the video, voice-overs and speech.");
                }
                
            }
            if (inspTab("Speed")) {
                if (still) {
                    float dur = (float)c->duration();
                    ImGui::SetNextItemWidth(-1);
                    if (ui::SliderFloat("##idur", &dur, 0.2f, 60.0f, "Duration %.1fs", ImGuiSliderFlags_Logarithmic)) {
                        c->out = c->in + dur * c->speed;
                        afterTiming();
                    }
                    E();
                } else {
                    {
                        bool sm = c->smoothSlow;
                        if (ui::Checkbox("Smooth slow-mo (creates in-between frames)", &sm)) { pushUndo(); c->smoothSlow = sm; dirty(); }
                        if (ImGui::IsItemHovered()) ui::Tip("Smooth slow-mo|When this clip is slowed down, FrameByFrame works out how things move and builds new frames in between, so slow motion looks fluid instead of choppy.");
                        ImGui::Spacing();
                    }
                    bool curve = !c->ramp.empty();
                    float hw = (ImGui::GetContentRegionAvail().x - 6) / 2;
                    if (ui::Pill("Normal", !curve, ImVec2(hw, 30)) && curve) { pushUndo(); c->ramp.clear(); c->rampName.clear(); afterTiming(); dirty(); }
                    ImGui::SameLine(0, 6);
                    if (ui::Pill("Curve", curve, ImVec2(hw, 30)) && !curve) {
                        pushUndo();
                        c->ramp = rampPresets()[1].pts;
                        c->rampName = rampPresets()[1].name;
                        afterTiming();
                        dirty();
                    }
                    curve = !c->ramp.empty();
                    if (curve) {
                        ImGui::TextDisabled("Presets");
                        const auto& ps = rampPresets();
                        for (int i = 0; i < (int)ps.size(); ++i) {
                            if (i % 4) ImGui::SameLine(0, 4);
                            ImGui::PushID(i + 500);
                            float bw = (ImGui::GetContentRegionAvail().x - (3 - i % 4) * 4) / (4 - i % 4);
                            if (ui::Pill(ps[i].name, c->rampName == ps[i].name, ImVec2(bw, 28))) {
                                pushUndo(); c->ramp = ps[i].pts; c->rampName = ps[i].name; afterTiming(); dirty();
                            }
                            ImGui::PopID();
                        }
                        ImGui::TextDisabled("Drag points  -  double-click to add  -  right-click to remove");
                        bool began = false;
                        std::vector<SpeedPoint> edit = c->ramp;
                        if (rampEditor(edit, 150, began)) {
                            if (began) pushUndo();
                            c->ramp = edit;
                            c->rampName = "Custom";
                            afterTiming();
                            dirty();
                        }
                    }
                    float sp = (float)c->speed;
                    ImGui::SetNextItemWidth(-1);
                    if (ui::SliderFloat("##speed", &sp, 0.1f, 10.0f, curve ? "Overall speed %.2fx" : "Speed %.2fx", ImGuiSliderFlags_Logarithmic)) {
                        c->speed = sp;
                        afterTiming();
                    }
                    E();
                    const float presets[] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 5.0f};
                    for (int i = 0; i < 6; ++i) {
                        if (i) ImGui::SameLine();
                        char b[16];
                        std::snprintf(b, sizeof b, "%gx", presets[i]);
                        if (ImGui::Button(b)) { pushUndo(); c->speed = presets[i]; afterTiming(); dirty(); }
                    }
                    ImGui::TextDisabled("Length: %s", formatTime(c->duration()).c_str());
                    ImGui::Dummy(ImVec2(0, 4));
                    if (ImGui::Button(c->reversed ? ICON_REVERSE "  Play forward" : ICON_REVERSE "  Reverse", ImVec2(-1, 0))) toggleReverse();
                    if (isVideo && ImGui::Button(ICON_FREEZE "  Freeze frame at playhead", ImVec2(-1, 0))) freezeFrame();
                }
                
            }
            if (isVideo && inspTab("Animate")) {
                ImGui::SetNextItemWidth(-1);
                ui::SliderFloat("##vfi", &c->fadeIn, 0, std::max(0.1f, (float)c->duration() / 2), "Fade in %.1fs");
                E();
                ImGui::SetNextItemWidth(-1);
                ui::SliderFloat("##vfo", &c->fadeOut, 0, std::max(0.1f, (float)c->duration() / 2), "Fade out %.1fs");
                E();
                section(ICON_TRANSITION "  Transition into this clip");
                int t = (int)c->transition;
                const char* names[(int)TransitionType::Count];
                for (int i = 0; i < (int)TransitionType::Count; ++i) names[i] = transitionName((TransitionType)i);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::Combo("##tr", &t, names, (int)TransitionType::Count)) { pushUndo(); c->transition = (TransitionType)t; dirty(); }
                ImGui::SetNextItemWidth(-1);
                ui::SliderFloat("##trd", &c->transitionDur, 0.1f, 2.0f, "Duration %.1fs");
                E();
                
            }
        }
    }
    forceTab_.clear();
    if (captionSel && capApplyAll_ && selected() == c) {
        auto sameStyle = [](const Clip& a, const Clip& b) {
            return a.fontSize == b.fontSize && a.fontWeight == b.fontWeight && a.color == b.color && a.stroke == b.stroke &&
                   a.strokeColor == b.strokeColor && a.background == b.background && a.bgColor == b.bgColor &&
                   a.textAnim == b.textAnim && a.textShadow == b.textShadow && a.wordFx == b.wordFx &&
                   a.highlightColor == b.highlightColor && a.posX == b.posX && a.posY == b.posY && a.scale == b.scale &&
                   a.rotation == b.rotation && a.opacity == b.opacity && a.fadeIn == b.fadeIn && a.fadeOut == b.fadeOut &&
                   a.fontFile == b.fontFile;
        };
        if (!sameStyle(styleBefore, *c))
            if (Track* ct = proj_.trackOfClip(c->id))
                for (auto& o : ct->clips)
                    if (o.id != c->id && o.caption) {
                        o.fontSize = c->fontSize; o.fontWeight = c->fontWeight; o.color = c->color; o.stroke = c->stroke;
                        o.strokeColor = c->strokeColor; o.background = c->background; o.bgColor = c->bgColor;
                        o.textAnim = c->textAnim; o.textShadow = c->textShadow; o.wordFx = c->wordFx;
                        o.highlightColor = c->highlightColor; o.posX = c->posX; o.posY = c->posY; o.scale = c->scale;
                        o.rotation = c->rotation; o.opacity = c->opacity; o.fadeIn = c->fadeIn; o.fadeOut = c->fadeOut;
                        o.fontFile = c->fontFile;
                    }
    }
    ImGui::EndDisabled();
    ImGui::End();
}

// ================================================================== timeline
void Editor::drawTimeline(float x, float y, float w, float h) {
    beginPanel("##timeline", x, y, w, h);
    ImGuiIO& io = ImGui::GetIO();

    // ---- toolbar
    ImGui::SetCursorPos(ImVec2(10, 6));
    {
        Clip* sc = selected();
        Track* st = selectedTrack();
        bool hasSel = sc != nullptr;
        bool vid = hasSel && st && st->type == TrackType::Video;
        // tools (like Premiere's Tools panel)
        if (iconButton(ICON_POINTER, "Selection tool (V)|Click to select clips, drag to move them, drag their edges to trim.", true, tool_ == 0)) tool_ = 0;
        ImGui::SameLine(0, 2);
        if (iconButton(ICON_RAZOR, "Razor tool (C)|Click anywhere on a clip to cut it right there. Press V to go back to selecting.", true, tool_ == 1)) tool_ = 1;
        ImGui::SameLine(0, 2);
        if (iconButton(ICON_HAND, "Hand tool (H)|Drag to move around the timeline without touching any clips.", true, tool_ == 2)) tool_ = 2;
        {  // thin divider
            ImGui::SameLine(0, 8);
            ImVec2 dp = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(dp.x, dp.y + 4), ImVec2(dp.x, dp.y + ImGui::GetFrameHeight() - 4), IM_COL32(255, 255, 255, 30));
            ImGui::Dummy(ImVec2(1, 1));
            ImGui::SameLine(0, 8);
        }
        if (iconButton(ICON_UNDO, "Undo (Ctrl+Z)|Take back your last change. You can undo many steps.", !undo_.empty())) undo();
        ImGui::SameLine(0, 4);
        if (iconButton(ICON_REDO, "Redo (Ctrl+Y)|Bring back a change you just undid.", !redo_.empty())) redo();
        ImGui::SameLine(0, 14);
        if (iconButton(ICON_SPLIT, "Split at playhead (Ctrl+B)|Cut the selected clip in two where the playhead is.")) splitAtPlayhead();
        ImGui::SameLine(0, 4);
        if (iconButton(ICON_DELETE, "Delete (Del)|Remove the selected clips. Other clips stay where they are.", hasSel)) deleteSelected();
        ImGui::SameLine();
        if (iconButton(ICON_LAYERS, "Ripple delete (Shift+Del)|Remove the selected clips and slide everything after them left, so no gap is left.", hasSel)) rippleDelete();
        ImGui::SameLine();
        if (iconButton(ICON_FLAG, "Marker (M)|Pin a marker on the ruler at the playhead. Clips snap to markers; right-click one to remove it.")) toggleMarker();
        ImGui::SameLine(0, 4);
        if (iconButton(ICON_DUPLICATE, "Duplicate (Ctrl+D)|Make a copy of the selected clip right after it.", hasSel)) duplicateSelected();
        ImGui::SameLine(0, 4);
        if (iconButton(ICON_FREEZE, "Freeze frame|Hold the current frame as a still picture for a few seconds.", vid)) freezeFrame();
        ImGui::SameLine(0, 4);
        if (iconButton(ICON_REVERSE, "Reverse|Play the selected clip backwards.", hasSel && st && st->type != TrackType::Text, hasSel && sc->reversed)) toggleReverse();
        ImGui::SameLine(0, 4);
        bool onKf = false;
        if (sc) for (auto& k : sc->keyframes) if (std::fabs(k.t - (playhead_ - sc->start)) <= 0.5 / proj_.fps) onKf = true;
        if (iconButton(onKf ? ICON_KEYFRAME : ICON_KEYFRAME_ADD, "Keyframe (K)|Save the clip's position, size, rotation and opacity at this moment. Change them later in the clip to animate between keyframes.", hasSel && st && st->type != TrackType::Audio, onKf)) toggleKeyframe();
        ImGui::SameLine(0, 4);
        if (iconButton(ICON_CROP, "Crop|Cut off the edges of the selected video or photo. The controls are in the Video tab on the right.", vid)) toast("Crop is in the Video tab on the right");
        ImGui::SameLine(0, 14);
        if (iconButton(ICON_TRACK, "Add track|Add a new row to the timeline for overlays, text, stickers or audio.")) ImGui::OpenPopup("addtrack");
        if (ImGui::BeginPopup("addtrack")) {
            if (ImGui::MenuItem(ICON_LAYERS "  Empty track", "takes the first thing you add")) addTrack(TrackType::Video);
            if (ImGui::MenuItem(ICON_AUDIO "  Audio track")) addTrack(TrackType::Audio);
            ImGui::EndPopup();
        }
        ImGui::SameLine(0, 4);
        if (iconButton(ICON_TEXT, "Add text|Put a new title on the timeline at the playhead.")) addTextPreset(0);
    }
    float rightX = w - 320;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 10, rightX));
    if (iconButton(ICON_MAGNET, "Snapping|When on, clips stick to other clips, the playhead, markers and music beats as you drag.", true, snapping_)) snapping_ = !snapping_;
    ImGui::SameLine(0, 4);
    if (iconButton(ICON_ZOOM_OUT, "Zoom out (-)|See more of the timeline at once.")) pps_ = std::max(2.0f, pps_ / 1.4f);
    ImGui::SameLine(0, 4);
    float zoom = std::log(pps_);
    if (ui::ZoomSlider("##zoom", &zoom, std::log(2.0f), std::log(600.0f), 130)) pps_ = std::exp(zoom);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) && !ImGui::IsItemActive()) ui::Tip("Timeline zoom|Drag, or scroll the mouse wheel over it. Ctrl + wheel on the timeline zooms too.");
    ImGui::SameLine(0, 4);
    if (iconButton(ICON_ZOOM_IN, "Zoom in (+)|See the timeline in more detail for precise edits.")) pps_ = std::min(600.0f, pps_ * 1.4f);
    ImGui::SameLine(0, 4);
    if (iconButton(ICON_FIT, "Fit|Zoom so the whole project fits in the timeline.")) { pps_ = std::clamp((w - 200) / (float)std::max(1.0, proj_.duration()), 2.0f, 600.0f); scrollX_ = 0; }

    // ---- canvas
    const float uiS = std::max(1.0f, ImGui::GetFontSize() / 15.0f);
    const float headerW = 212 * uiS, rulerH = 26 * uiS, pad = 12, gap = 6;
    ImVec2 o = ImGui::GetCursorScreenPos();
    o.y += 4;
    const float navH = 14 * uiS;  // zoom scrollbar at the bottom
    float cw = w, chh = y + h - o.y - navH - 6;
    float laneX0 = x + headerW;
    float laneW = cw - headerW;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    auto trackH = [&](const Track& t) { return uiS * (t.type == TrackType::Text ? 34.0f : t.type == TrackType::Audio ? 46.0f : (t.main ? 72.0f : 58.0f)); };
    const float topZone = 48;  // the spare empty lane above the tracks: drop anything here for a new track
    float contentH = rulerH + gap + topZone;
    for (auto& t : proj_.tracks) contentH += trackH(t) + gap;
    if (fitPending_ && proj_.duration() > 0) {
        pps_ = std::clamp((laneW - 120) / (float)std::max(1.0, proj_.duration()), 2.0f, 600.0f);
        scrollX_ = 0;
        fitPending_ = false;
    }
    scrollY_ = std::clamp(scrollY_, 0.0f, std::max(0.0f, contentH - chh + 20));
    float maxScrollX = std::max(0.0f, (float)(proj_.duration() + 20) * pps_ - laneW * 0.5f);
    scrollX_ = std::clamp(scrollX_, 0.0f, maxScrollX);

    auto tx = [&](double t) { return laneX0 + pad + (float)t * pps_ - scrollX_; };
    auto xt = [&](float px) { return (double)(px - laneX0 - pad + scrollX_) / pps_; };
    std::vector<float> trackY(proj_.tracks.size());
    {
        float yy = o.y + rulerH + gap + topZone - scrollY_;
        for (size_t i = 0; i < proj_.tracks.size(); ++i) { trackY[i] = yy; yy += trackH(proj_.tracks[i]) + gap; }
    }
    auto trackAt = [&](float my) {
        for (size_t i = 0; i < proj_.tracks.size(); ++i)
            if (my >= trackY[i] - gap / 2 && my < trackY[i] + trackH(proj_.tracks[i]) + gap / 2) return (int)i;
        return -1;
    };

    int mainIdx = 0;
    for (size_t i = 0; i < proj_.tracks.size(); ++i) if (proj_.tracks[i].main) mainIdx = (int)i;
    // Returns an existing compatible track index (>= 0), or -(insertIndex + 2) for "make a new track here".
    auto dropTarget = [&](float my, TrackType type, bool acceptsAudioTrack) -> int {
        int ti = trackAt(my);
        if (ti >= 0) {
            const Track& t = proj_.tracks[ti];
            bool ok = !t.locked && (t.type == type || (acceptsAudioTrack && t.type == TrackType::Audio) || (isFlexTrack(t) && type != TrackType::Audio));
            if (ok) return ti;
        }
        int slot;
        if (proj_.tracks.empty() || my < trackY[0] - gap / 2) slot = 0;
        else if (ti >= 0) slot = type == TrackType::Audio ? ti + 1 : ti;
        else slot = (int)proj_.tracks.size();
        if (type == TrackType::Audio) slot = std::max(slot, mainIdx + 1);
        else slot = std::min(slot, mainIdx);
        return -(slot + 2);
    };
    auto slotY = [&](int slot) {  // y of the insertion line for a new track at slot
        if (slot <= 0) return trackY.empty() ? o.y + rulerH + topZone : trackY[0] - gap / 2;
        if (slot >= (int)trackY.size()) return trackY.back() + trackH(proj_.tracks.back()) + gap / 2;
        return trackY[slot] - gap / 2;
    };
    // the "+" after the last main-track clip, and the big drop zone of an empty timeline
    Rect plusRect{}, emptyRect{};
    bool timelineEmpty = proj_.duration() <= 0;
    if (!proj_.tracks.empty()) {
        float my0 = trackY[mainIdx], mh = trackH(proj_.tracks[mainIdx]);
        if (timelineEmpty) emptyRect = {laneX0 + pad, my0, x + w - 16, my0 + mh};
        else {
            double endT = 0;
            for (auto& c : proj_.tracks[mainIdx].clips) endT = std::max(endT, c.end());
            float px = tx(endT) + 8;
            plusRect = {px, my0 + (mh - 34) / 2, px + 34, my0 + (mh + 34) / 2};
        }
    }
    auto inRect = [](const Rect& r, ImVec2 p) { return r.x1 > r.x0 && p.x >= r.x0 && p.x <= r.x1 && p.y >= r.y0 && p.y <= r.y1; };

    // input surface over ruler + lanes
    ImGui::SetCursorScreenPos(ImVec2(laneX0, o.y));
    ImGui::InvisibleButton("##lanes", ImVec2(std::max(1.0f, laneW), std::max(1.0f, chh)),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    bool hovered = ImGui::IsItemHovered();
    ImVec2 mp = io.MousePos;

    // drop media from the bin
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("RF_MEDIA", ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) {
            int id = *(const int*)pl->Data;
            const MediaItem* dm = proj_.findMedia(id);
            if (dm) {
                TrackType type = dm->hasVideo ? TrackType::Video : TrackType::Audio;
                int target = dropTarget(mp.y, type, dm->hasAudio);
                double at = std::max(0.0, xt(mp.x));
                if (target >= 0 && !timelineEmpty) addMediaToTimeline(id, target, at);
                else if (timelineEmpty) addMediaToTimeline(id, -1, at);
                else {
                    pushUndo();
                    int idx = insertTrack(type, -target - 2);
                    addMediaToTimeline(id, idx, at, false);
                    toast("New track created");
                }
            }
        }
        ImGui::EndDragDropTarget();
    }

    // wheel: Ctrl = zoom around the mouse, Shift = vertical, plain = horizontal
    if (hovered && io.MouseWheel != 0) {
        if (io.KeyCtrl) {
            double tm = xt(mp.x);
            pps_ = std::clamp(pps_ * std::pow(1.18f, io.MouseWheel), 2.0f, 600.0f);
            scrollX_ = (float)(tm * pps_ - (mp.x - laneX0 - pad));
        } else if (io.KeyShift) {
            scrollY_ -= io.MouseWheel * 40;
        } else {
            scrollX_ -= io.MouseWheel * 60;
        }
    }
    if (hovered && io.MouseWheelH != 0) scrollX_ -= io.MouseWheelH * 60;

    // hit test
    auto hitClip = [&](float mx, float my, int& outTrack, int& edge) -> int {
        for (size_t i = 0; i < proj_.tracks.size(); ++i) {
            float ty = trackY[i], th = trackH(proj_.tracks[i]);
            if (my < ty || my > ty + th) continue;
            for (auto& c : proj_.tracks[i].clips) {
                float x0 = tx(c.start), x1 = tx(c.end());
                if (mx >= x0 - 2 && mx <= x1 + 2) {
                    outTrack = (int)i;
                    float ew = std::min(8.0f, (x1 - x0) / 3);
                    edge = mx < x0 + ew ? -1 : (mx > x1 - ew ? 1 : 0);
                    return c.id;
                }
            }
        }
        return -1;
    };

    // snapping
    auto snapT = [&](double t, int excludeId, bool& did) {
        did = false;
        if (!snapping_) return t;
        double thr = 8.0 / pps_, best = t, bestD = thr;
        auto consider = [&](double c) { double d = std::fabs(c - t); if (d < bestD) { bestD = d; best = c; did = true; } };
        consider(0);
        consider(playhead_);
        for (auto& tr : proj_.tracks)
            for (auto& c : tr.clips) {
                if (c.id != excludeId) { consider(c.start); consider(c.end()); }
                if (c.showBeats)
                    if (const MediaItem* bm = proj_.findMedia(c.mediaId))
                        for (double bt : bm->beats) {
                            double l = localOfSource(c, bt);
                            if (l >= 0) consider(c.start + l);
                        }
            }
        for (double mk : proj_.markers) consider(mk);
        return best;
    };

    // volume line on the selected clip: double-click adds a point, drag moves, right-click removes
    bool volHandled = false;
    auto volGeom = [&](const Clip& vc, int ti, float& y0, float& y1) {
        float ty = trackY[ti], th = trackH(proj_.tracks[ti]);
        y0 = ty + 6; y1 = ty + th - 6;
    };
    auto volY = [&](float g, float y0, float y1) { return y1 - std::clamp(g, 0.0f, 2.0f) / 2.0f * (y1 - y0); };
    if (Clip* vc = selected()) {
        int vti = -1;
        for (size_t i = 0; i < proj_.tracks.size(); ++i)
            for (auto& cc : proj_.tracks[i].clips) if (cc.id == vc->id) vti = (int)i;
        const MediaItem* vm = proj_.findMedia(vc->mediaId);
        bool audible = vti >= 0 && vm && vm->hasAudio && !vc->isStill() && !proj_.tracks[vti].locked;
        if (audible) {
            float y0, y1;
            volGeom(*vc, vti, y0, y1);
            auto& E = vc->volEnv;
            int hp = -1;
            for (int i = 0; i < (int)E.size(); ++i) {
                ImVec2 q(tx(vc->start + E[i].t), volY(E[i].g, y0, y1));
                if (std::hypot(mp.x - q.x, mp.y - q.y) < 7) hp = i;
            }
            bool overClip = mp.x >= tx(vc->start) && mp.x <= tx(vc->end()) && mp.y >= y0 - 4 && mp.y <= y1 + 4;
            float lineY = volY(vc->volumeAt(xt(mp.x) - vc->start), y0, y1);
            bool nearLine = overClip && std::fabs(mp.y - lineY) < 5;
            if (hovered && drag_ == Drag::None && (hp >= 0 || nearLine)) {
                ImGui::SetMouseCursor(hp >= 0 ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Hand);
                ui::Tip(hp >= 0 ? "Volume point|Drag to change the volume here. Right-click to delete it." : "Volume line|Double-click to add a point, then drag it up or down to change the volume over time.");
            }
            if (hovered && drag_ == Drag::None && ImGui::IsMouseClicked(0) && hp >= 0) { pushUndo(); volDrag_ = hp; volHandled = true; }
            else if (hovered && drag_ == Drag::None && ImGui::IsMouseDoubleClicked(0) && nearLine) {
                pushUndo();
                double lt = std::clamp(xt(mp.x) - vc->start, 0.0, vc->duration());
                VolPt v{lt, vc->volumeAt(lt)};
                auto it = std::lower_bound(E.begin(), E.end(), v, [](const VolPt& a, const VolPt& b) { return a.t < b.t; });
                volDrag_ = (int)(it - E.begin());
                E.insert(it, v);
                dirty();
                volHandled = true;
            }
            if (hovered && ImGui::IsMouseClicked(1) && hp >= 0) { pushUndo(); E.erase(E.begin() + hp); dirty(); volHandled = true; }
            if (volDrag_ >= 0 && volDrag_ < (int)E.size()) {
                volHandled = true;
                if (ImGui::IsMouseDown(0)) {
                    double lo = volDrag_ > 0 ? E[volDrag_ - 1].t + 0.01 : 0.0, hi = volDrag_ + 1 < (int)E.size() ? E[volDrag_ + 1].t - 0.01 : vc->duration();
                    E[volDrag_].t = std::clamp(xt(mp.x) - vc->start, lo, std::max(lo, hi));
                    float g = (y1 - mp.y) / (y1 - y0) * 2.0f;
                    if (std::fabs(g - 1) < 0.04f) g = 1;  // snap to 100%
                    E[volDrag_].g = std::clamp(g, 0.0f, 2.0f);
                    char tip[64];
                    std::snprintf(tip, sizeof tip, "%d%%", (int)std::lround(E[volDrag_].g * 100));
                    ImGui::SetTooltip("%s", tip);
                    modified_ = true;
                } else { volDrag_ = -1; dirty(); }
            } else if (volDrag_ >= 0) volDrag_ = -1;
        }
    } else volDrag_ = -1;

    // tools: razor cuts where you click, hand pans the view
    bool toolHandled = false;
    if (tool_ == 2 && hovered && mp.y > o.y) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseDown(0)) { scrollX_ -= io.MouseDelta.x; scrollY_ -= io.MouseDelta.y; toolHandled = true; }
        if (ImGui::IsMouseClicked(0) || ImGui::IsMouseReleased(0)) toolHandled = true;
    }
    if (tool_ == 1 && hovered && mp.y > o.y + rulerH && mp.x > laneX0) {
        int rti = -1, redge = 0;
        int rid = hitClip(mp.x, mp.y, rti, redge);
        double rt = xt(mp.x);
        if (std::fabs(tx(playhead_) - mp.x) < 6) rt = playhead_;  // snap to the playhead
        rt = std::round(rt * proj_.fps) / proj_.fps;              // whole frames
        float rx = tx(rt);
        if (rid >= 0 && rti >= 0) {
            float ty = trackY[rti], th = trackH(proj_.tracks[rti]);
            dl->AddLine(ImVec2(rx, ty - 2), ImVec2(rx, ty + th + 2), IM_COL32(255, 80, 90, 255), 2.0f);
            ImGui::SetTooltip("Cut at %s", timecode(rt, proj_.fps).c_str());
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (ImGui::IsMouseClicked(0)) {
            toolHandled = true;
            if (rid >= 0 && !proj_.tracks[rti].locked) {
                selClip_ = rid;
                multiSel_.clear();
                playhead_ = rt;
                splitAtPlayhead();
            }
        }
    }

    static int ctxClip = -1;
    if (volHandled || toolHandled) {}
    else if (hovered && ImGui::IsMouseClicked(0) && drag_ == Drag::None && (inRect(plusRect, mp) || inRect(emptyRect, mp))) {
        openImportDialog();
    } else if (hovered && ImGui::IsMouseClicked(0) && drag_ == Drag::None) {
        int ti = -1, edge = 0;
        int id = (mp.y > o.y + rulerH) ? hitClip(mp.x, mp.y, ti, edge) : -1;
        bool addKey = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
        if (id >= 0 && addKey) {  // add / remove from the selection
            if (selClip_ >= 0 && selClip_ != id) multiSel_.insert(selClip_);
            if (multiSel_.count(id)) { multiSel_.erase(id); if (selClip_ == id) selClip_ = multiSel_.empty() ? -1 : *multiSel_.begin(); }
            else { multiSel_.insert(id); selClip_ = id; }
            multiSel_.erase(selClip_);
            id = -2;
        }
        if (id >= 0) {
            bool inGroup = multiSel_.count(id) || (selClip_ == id && !multiSel_.empty());
            if (!inGroup) multiSel_.clear();
            else if (selClip_ != id) { multiSel_.insert(selClip_); multiSel_.erase(id); }
            selClip_ = id;
            groupOrig_.clear();
            for (int gid : multiSel_) if (Clip* g = proj_.findClip(gid)) groupOrig_[gid] = g->start;
            Track& t = proj_.tracks[ti];
            if (!t.locked) {
                drag_ = edge < 0 ? Drag::TrimL : edge > 0 ? Drag::TrimR : Drag::Move;
                dragOrig_ = *proj_.findClip(id);
                dragSnap_ = snap();
                dragChanged_ = false;
                dragMouseX_ = mp.x;
                dragMouseY_ = mp.y;
                dragSrcTrack_ = ti;
                dragNewSlot_ = -1;
            }
        } else if (id == -1) {
            // marker flags on the ruler: click to jump
            bool onMarker = false;
            if (mp.y <= o.y + rulerH)
                for (double mk : proj_.markers)
                    if (std::fabs(tx(mk) - mp.x) < 6) { seek(mk); onMarker = true; break; }
            if (onMarker) {}
            else if (mp.y > o.y + rulerH) { drag_ = Drag::Box; boxX0_ = mp.x; boxY0_ = mp.y; }
            else drag_ = Drag::Scrub;
        }
    }
    if (hovered && ImGui::IsMouseClicked(1) && mp.y <= o.y + rulerH) {  // right-click a marker to remove it
        for (size_t i = 0; i < proj_.markers.size(); ++i)
            if (std::fabs(tx(proj_.markers[i]) - mp.x) < 6) { pushUndo(); proj_.markers.erase(proj_.markers.begin() + i); dirty(); break; }
    }
    if (hovered && ImGui::IsMouseClicked(1)) {
        int ti = -1, edge = 0;
        ctxClip = hitClip(mp.x, mp.y, ti, edge);
        if (ctxClip >= 0) { selClip_ = ctxClip; ImGui::OpenPopup("clipctx"); }
    }
    if (ImGui::BeginPopup("clipctx")) {
        Clip* c = proj_.findClip(ctxClip);
        Track* t = proj_.trackOfClip(ctxClip);
        if (c && t) {
            if (ImGui::MenuItem("Split", "Ctrl+B")) splitAtPlayhead();
            if (ImGui::MenuItem("Duplicate", "Ctrl+D")) duplicateSelected();
            if (ImGui::MenuItem("Group into compound clip", "Ctrl+G", false, !multiSel_.empty())) groupSelected();
            if (Clip* gc = selected()) if (gc->nested && ImGui::MenuItem("Ungroup compound clip", "Ctrl+Shift+G")) ungroupSelected();
            if (ImGui::MenuItem("Delete", "Del")) deleteSelected();
            if (ImGui::MenuItem("Ripple delete", "Shift+Del")) rippleDelete();
            if (const MediaItem* mm = proj_.findMedia(c->mediaId); mm && mm->hasAudio && t->type != TrackType::Text && ImGui::MenuItem("Remove pauses")) removeSilences(c->id);
            const MediaItem* m = proj_.findMedia(c->mediaId);
            if (t->type == TrackType::Video && m && m->hasAudio && ImGui::MenuItem("Extract audio")) extractAudio(c->id);
            if (t->type != TrackType::Text && m && m->hasAudio && ImGui::MenuItem(c->muted ? "Unmute" : "Mute")) {
                pushUndo(); c->muted = !c->muted; dirty();
            }
            if (t->type == TrackType::Video && ImGui::MenuItem("Freeze frame")) freezeFrame();
            if (t->type != TrackType::Text && m && !m->isImage && !c->isStill() && ImGui::MenuItem(c->reversed ? "Play forward" : "Reverse")) toggleReverse();
            if (t->type != TrackType::Audio && ImGui::MenuItem("Add / remove keyframe")) toggleKeyframe();
            if (t->type == TrackType::Video && ImGui::MenuItem("Reset transform")) {
                pushUndo(); c->keyframes.clear(); c->setBase(XForm()); dirty();
            }
        }
        ImGui::EndPopup();
    }

    // drag handling
    if (drag_ == Drag::Box) {
        float bx0 = std::min(boxX0_, mp.x), bx1 = std::max(boxX0_, mp.x), by0 = std::min(boxY0_, mp.y), by1 = std::max(boxY0_, mp.y);
        bool big = bx1 - bx0 > 4 || by1 - by0 > 4;
        if (big) {
            ImDrawList* fg = ImGui::GetWindowDrawList();
            fg->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx1, by1), IM_COL32(36, 130, 238, 30));
            fg->AddRect(ImVec2(bx0, by0), ImVec2(bx1, by1), IM_COL32(36, 130, 238, 200), 2);
        }
        if (!ImGui::IsMouseDown(0)) {
            drag_ = Drag::None;
            if (!big) { selClip_ = -1; multiSel_.clear(); seek(std::max(0.0, xt(mp.x))); }
            else {
                multiSel_.clear();
                selClip_ = -1;
                for (size_t i = 0; i < proj_.tracks.size(); ++i) {
                    float ty = trackY[i], th = trackH(proj_.tracks[i]);
                    if (ty + th < by0 || ty > by1) continue;
                    for (auto& c : proj_.tracks[i].clips)
                        if (tx(c.end()) >= bx0 && tx(c.start) <= bx1) { if (selClip_ < 0) selClip_ = c.id; else multiSel_.insert(c.id); }
                }
                if (!multiSel_.empty()) toast(std::to_string(multiSel_.size() + 1) + " clips selected - drag to move, Del to delete");
            }
        }
    } else if (drag_ == Drag::Scrub) {
        if (ImGui::IsMouseDown(0)) seek(std::max(0.0, xt(mp.x)));
        else drag_ = Drag::None;
    } else if (drag_ == Drag::Move || drag_ == Drag::TrimL || drag_ == Drag::TrimR) {
        Clip* c = proj_.findClip(dragOrig_.id);
        Track* curT = proj_.trackOfClip(dragOrig_.id);
        if (!c || !curT) drag_ = Drag::None;
        else if (ImGui::IsMouseDown(0)) {
            double dt = (mp.x - dragMouseX_) / pps_;
            if (std::fabs(mp.x - dragMouseX_) > 2 || std::fabs(mp.y - dragMouseY_) > 4) dragChanged_ = true;
            const MediaItem* m = proj_.findMedia(c->mediaId);
            bool elastic = curT->type == TrackType::Text || (m && m->isImage) || c->adjustment;
            if (c->nested) elastic = false;  // no source limits
            double limit = m ? m->sourceLimit() : (c->nested ? c->nested->duration() : 1e7);
            if (dragChanged_) {
                if (drag_ == Drag::Move) {
                    double ns = std::max(0.0, dragOrig_.start + dt), dur = dragOrig_.duration();
                    bool s1, s2;
                    double a = snapT(ns, c->id, s1), b = snapT(ns + dur, c->id, s2) - dur;
                    if (s1 && (!s2 || std::fabs(a - ns) <= std::fabs(b - ns))) ns = a;
                    else if (s2) ns = b;
                    c->start = std::max(0.0, ns);
                    if (!groupOrig_.empty()) {  // move the whole selection together
                        double delta = c->start - dragOrig_.start;
                        double minOrig = 1e9;
                        for (auto& g : groupOrig_) minOrig = std::min(minOrig, g.second);
                        delta = std::max(delta, -minOrig);
                        c->start = dragOrig_.start + delta;
                        for (auto& g : groupOrig_) if (Clip* gc = proj_.findClip(g.first)) gc->start = g.second + delta;
                        proj_.packMainTrack();
                    }
                    int ti = groupOrig_.empty() ? trackAt(mp.y) : -1;
                    int curIdx = (int)(curT - proj_.tracks.data());
                    int target = dropTarget(mp.y, curT->type, false);
                    dragNewSlot_ = (target < 0 && std::fabs(mp.y - dragMouseY_) > 12) ? -target - 2 : -1;
                    if (ti >= 0 && ti != curIdx && !proj_.tracks[ti].locked && isFlexTrack(proj_.tracks[ti]) && curT->type != TrackType::Audio && !curT->main)
                        claimTrack(proj_, proj_.tracks[ti], curT->type);
                    if (ti >= 0 && ti != curIdx && proj_.tracks[ti].type == curT->type && !proj_.tracks[ti].locked) {
                        Clip moved = *c;
                        curT->clips.erase(std::remove_if(curT->clips.begin(), curT->clips.end(), [&](const Clip& k) { return k.id == moved.id; }), curT->clips.end());
                        if (curT->main) proj_.packMainTrack();
                        proj_.tracks[ti].clips.push_back(moved);
                    }
                } else if (drag_ == Drag::TrimL) {
                    bool s;
                    double ns = snapT(dragOrig_.start + dt, c->id, s);
                    double minStart = elastic ? -1e9 : dragOrig_.start - dragOrig_.in / dragOrig_.speed;
                    ns = std::clamp(ns, std::max(0.0, minStart), dragOrig_.end() - 0.1);
                    double d = ns - dragOrig_.start;
                    c->start = ns;
                    if (elastic) { c->in = dragOrig_.in; c->out = dragOrig_.out - d * dragOrig_.speed; }
                    else c->in = dragOrig_.in + d * dragOrig_.speed;
                    if (curT->main) { c->start = dragOrig_.start; proj_.packMainTrack(); }
                } else {
                    bool s;
                    double ne = snapT(dragOrig_.end() + dt, c->id, s);
                    double maxEnd = elastic ? 1e9 : dragOrig_.start + (limit - dragOrig_.in) / dragOrig_.speed;
                    ne = std::clamp(ne, dragOrig_.start + 0.1, maxEnd);
                    c->out = dragOrig_.in + (ne - dragOrig_.start) * dragOrig_.speed;
                    if (curT->main) proj_.packMainTrack();
                }
                needRender_ = true;
            }
            // auto scroll at edges
            if (mp.x > x + w - 30) scrollX_ += 8;
            if (mp.x < laneX0 + 20) scrollX_ -= 8;
        } else {
            if (dragChanged_ && drag_ == Drag::Move && dragNewSlot_ >= 0) {  // dropped into empty space: new track
                Track* src = proj_.trackOfClip(dragOrig_.id);
                Clip* c = proj_.findClip(dragOrig_.id);
                if (src && c) {
                    Clip moved = *c;
                    int srcId = src->id;
                    TrackType type = src->type;
                    src->clips.erase(std::remove_if(src->clips.begin(), src->clips.end(), [&](const Clip& k) { return k.id == moved.id; }), src->clips.end());
                    int idx = insertTrack(type, dragNewSlot_);
                    proj_.tracks[idx].clips.push_back(moved);
                    proj_.packMainTrack();
                    pruneEmptyTrack(srcId);
                }
                dragNewSlot_ = -1;
            }
            if (dragChanged_) {
                bool bad = false;
                for (auto& t : proj_.tracks) {
                    if (t.main) continue;
                    if (trackHasOverlap(t)) bad = true;
                }
                if (bad) {
                    restore(dragSnap_);
                    toast("Clips can't overlap on a track - try another track");
                } else {
                    proj_.packMainTrack();
                    if (drag_ == Drag::Move && dragSrcTrack_ >= 0 && dragSrcTrack_ < (int)dragSnap_.tracks.size())
                        pruneEmptyTrack(dragSnap_.tracks[dragSrcTrack_].id);  // CapCut removes tracks left empty
                    undo_.push_back(dragSnap_);
                    redo_.clear();
                    modified_ = true;
                }
                needRender_ = true;
            }
            drag_ = Drag::None;
        }
    }

    // follow playhead while playing
    if (playing_) {
        float px = tx(playhead_);
        if (px > x + w - 40) scrollX_ += laneW * 0.7f;
        if (px < laneX0) scrollX_ = std::max(0.0f, (float)playhead_ * pps_ - 40);
    }

    // ---- draw lanes
    ImVec2 clipMin(laneX0, o.y + rulerH), clipMax(x + w, o.y + chh);
    dl->PushClipRect(clipMin, clipMax, true);
    {  // the spare lane: always there, takes whatever is dropped on it
        float fy0 = (trackY.empty() ? o.y + rulerH + gap + topZone : trackY[0]) - topZone + 2, fy1 = fy0 + topZone - gap - 4;
        bool dragging = ImGui::GetDragDropPayload() != nullptr || (drag_ == Drag::Move && dragNewSlot_ == 0);
        bool over = mp.y >= fy0 && mp.y <= fy1 && mp.x >= laneX0;
        ImU32 bc = dragging && over ? ui::kCyan : dragging ? IM_COL32(36, 130, 238, 120) : IM_COL32(255, 255, 255, 34);
        dl->AddRectFilled(ImVec2(laneX0 + 2, fy0), ImVec2(x + w - 4, fy1), dragging && over ? IM_COL32(36, 130, 238, 26) : IM_COL32(255, 255, 255, 5), 8);
        for (float xx = laneX0 + 10; xx < x + w - 12; xx += 12) {  // dashed outline
            dl->AddLine(ImVec2(xx, fy0), ImVec2(std::min(xx + 6, x + w - 12), fy0), bc, 1.2f);
            dl->AddLine(ImVec2(xx, fy1), ImVec2(std::min(xx + 6, x + w - 12), fy1), bc, 1.2f);
        }
        const char* hint = ICON_PLUS "   Drop videos, photos, text or stickers here for a new track";
        dl->AddText(ImVec2(laneX0 + 20, (fy0 + fy1) * 0.5f - ImGui::GetFontSize() * 0.5f), dragging ? ui::kCyan : IM_COL32(150, 150, 165, 255), hint);
    }
    for (size_t i = 0; i < proj_.tracks.size(); ++i) {
        Track& t = proj_.tracks[i];
        float ty = trackY[i], th = trackH(t);
        {  // lane: soft gradient card
            int vb = dl->VtxBuffer.Size;
            dl->AddRectFilled(ImVec2(laneX0, ty), ImVec2(x + w, ty + th), col::white, 8);
            ImU32 top = t.main ? IM_COL32(38, 38, 50, 255) : IM_COL32(32, 32, 41, 255), bot = t.main ? IM_COL32(30, 30, 40, 255) : IM_COL32(26, 26, 33, 255);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, vb, dl->VtxBuffer.Size, ImVec2(0, ty), ImVec2(0, ty + th), top, top);
            if (t.clips.empty()) {
                const char* e = isFlexTrack(t) ? "Empty track - drop a video, photo, text or sticker; it becomes that kind of track" : "Empty - drag clips here";
                dl->AddText(ImVec2(laneX0 + 20, ty + th * 0.5f - ImGui::GetFontSize() * 0.5f), IM_COL32(120, 120, 138, 255), e);
            }
        }
        for (auto& c : t.clips) {
            float x0 = tx(c.start), x1 = tx(c.end());
            if (x1 < laneX0 || x0 > x + w) continue;
            const MediaItem* m = proj_.findMedia(c.mediaId);
            ImU32 base = t.type == TrackType::Video ? col::video : t.type == TrackType::Text ? col::text : col::audio;
            ImVec2 a(x0, ty + 2), b(std::max(x0 + 2, x1 - 1), ty + th - 2);
            dl->AddRectFilled(ImVec2(a.x + 1, a.y + 3), ImVec2(b.x + 1, b.y + 3), IM_COL32(0, 0, 0, 70), 7);
            {  // gradient body
                ImU32 g0 = base, g1 = base;
                if (t.type == TrackType::Text) { g0 = c.caption ? IM_COL32(64, 127, 200, 255) : IM_COL32(40, 121, 214, 255); g1 = c.caption ? IM_COL32(80, 145, 220, 255) : IM_COL32(34, 108, 200, 255); }
                if (t.type == TrackType::Audio) { g0 = IM_COL32(24, 58, 96, 255); g1 = IM_COL32(30, 72, 120, 255); }
                int v0 = dl->VtxBuffer.Size;
                dl->AddRectFilled(a, b, col::white, 6);
                ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a, ImVec2(a.x, b.y), g1, g1);
            }
            dl->PushClipRect(a, b, true);
            if (t.type == TrackType::Video && m && m->tex) {
                bool audioStrip = m->hasAudio && !c.isStill();
                float tileH = th - (audioStrip ? 14 : 0);
                const Filmstrip* fsr = (m->stripTex && m->strip && m->strip->ready && m->strip->count > 0) ? m->strip.get() : nullptr;
                float aspect = fsr ? fsr->tileW / (float)fsr->tileH : m->thumbW / (float)m->thumbH;
                float tileW = std::max(8.0f, tileH * aspect);
                if (m->sticker) {  // the sticker itself, repeated along the clip
                    float sz = std::max(8.0f, tileH - 12);
                    for (float px = std::max(x0 + 6, x0 + 6 + std::floor((laneX0 - x0) / (sz + 10)) * (sz + 10)); px + sz < x1 - 4; px += sz + 10) {
                        if (px > x + w) break;
                        dl->AddImage(texId(m->tex), ImVec2(px, ty + 6), ImVec2(px + sz, ty + 6 + sz));
                    }
                } else {
                    float start = x0 + std::floor(std::max(0.0f, laneX0 - x0) / tileW) * tileW;
                    for (float px = start; px < x1; px += tileW) {
                        if (px > x + w) break;
                        if (fsr && !c.isStill()) {
                            double tl = (px + tileW * 0.5f - x0) / pps_;
                            double src = std::clamp(c.sourceTime(std::min(tl, c.duration())), 0.0, m->duration);
                            int idx = std::clamp((int)(src / fsr->interval), 0, fsr->count - 1);
                            float u0 = (idx % fsr->cols) * fsr->tileW / (float)fsr->atlasW, v0 = (idx / fsr->cols) * fsr->tileH / (float)fsr->atlasH;
                            float u1 = u0 + fsr->tileW / (float)fsr->atlasW, v1 = v0 + fsr->tileH / (float)fsr->atlasH;
                            dl->AddImage(texId(m->stripTex), ImVec2(px, ty), ImVec2(px + tileW, ty + tileH), ImVec2(u0, v0), ImVec2(u1, v1));
                        } else {
                            dl->AddImage(texId(m->tex), ImVec2(px, ty), ImVec2(px + tileW, ty + tileH));
                        }
                    }
                }
                if (c.isStill()) dl->AddRectFilled(a, b, IM_COL32(115, 180, 255, 40));
                if (t.hidden) dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, 140));
            }
            bool showWave = m && m->wave && m->wave->ready && !m->wave->peaks.empty() && t.type != TrackType::Text && !c.isStill();
            if (showWave) {
                float wy0 = t.type == TrackType::Audio ? ty + 4 : ty + th - 14, wy1 = ty + th - 2;
                if (t.type == TrackType::Video) dl->AddRectFilled(ImVec2(x0, wy0), ImVec2(x1, wy1), IM_COL32(26, 43, 64, 255));
                float mid = (wy0 + wy1) / 2, amp = (wy1 - wy0) / 2;
                auto& pk = m->wave->peaks;
                ImU32 wc = c.muted ? IM_COL32(120, 120, 120, 200) : IM_COL32(108, 170, 240, 220);
                float vx0 = std::max(x0, laneX0), vx1 = std::min(x1, x + w);
                for (float px = vx0; px < vx1; px += 2) {
                    double tl = xt(px) - c.start;
                    double src = c.sourceTime(tl);
                    int idx = (int)(src * 100);
                    if (idx < 0 || idx >= (int)pk.size()) continue;
                    float v = std::min(1.0f, pk[idx] * c.volume) * amp;
                    dl->AddLine(ImVec2(px, mid - v), ImVec2(px, mid + v), wc, 1.5f);
                }
            }
            if (c.nested) {  // compound clip: teal body with stacked mini-bars (one per inner track)
                int v0 = dl->VtxBuffer.Size;
                dl->AddRectFilled(a, b, col::white, 6);
                ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a, b, IM_COL32(21, 77, 140, 255), IM_COL32(21, 77, 140, 255));
                int nt = std::max(1, (int)c.nested->tracks.size());
                float lh = std::min(8.0f, (b.y - a.y - 22) / nt);
                double ndur = std::max(0.01, c.out - c.in);
                for (int k = 0; k < nt; ++k)
                    for (auto& ic : c.nested->tracks[k].clips) {
                        float u0 = (float)((ic.start - c.in) / ndur), u1 = (float)((ic.end() - c.in) / ndur);
                        float bx0 = a.x + (b.x - a.x) * std::clamp(u0, 0.0f, 1.0f), bx1 = a.x + (b.x - a.x) * std::clamp(u1, 0.0f, 1.0f);
                        float by0 = a.y + 20 + k * lh;
                        if (bx1 > bx0 + 1) dl->AddRectFilled(ImVec2(bx0 + 1, by0), ImVec2(bx1 - 1, by0 + lh - 2), IM_COL32(255, 255, 255, 70), 2);
                    }
            }
            if (c.adjustment) {  // adjustment layer: striped purple body
                int v0 = dl->VtxBuffer.Size;
                dl->AddRectFilled(a, b, col::white, 6);
                ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a, b, IM_COL32(60, 125, 200, 255), IM_COL32(60, 125, 200, 255));
                for (float sx = a.x - (b.y - a.y); sx < b.x; sx += 14)
                    dl->AddLine(ImVec2(sx, b.y), ImVec2(sx + (b.y - a.y), a.y), IM_COL32(255, 255, 255, 22), 5);
            }
            if (m && m->hasAudio && !c.isStill() && (c.id == selClip_ || !c.volEnv.empty())) {  // volume line
                float vy0 = ty + 6, vy1 = ty + th - 6;
                auto vy = [&](float g) { return vy1 - std::clamp(g, 0.0f, 2.0f) / 2.0f * (vy1 - vy0); };
                ImU32 lc = IM_COL32(90, 167, 255, 235);
                if (c.volEnv.empty()) dl->AddLine(ImVec2(x0, vy(1)), ImVec2(x1, vy(1)), IM_COL32(90, 167, 255, c.id == selClip_ ? 150 : 0), 1.5f);
                else {
                    ImVec2 prev(x0, vy(c.volEnv.front().g));
                    for (auto& vp : c.volEnv) {
                        ImVec2 q(tx(c.start + vp.t), vy(vp.g));
                        dl->AddLine(prev, q, lc, 2.0f);
                        prev = q;
                    }
                    dl->AddLine(prev, ImVec2(x1, prev.y), lc, 2.0f);
                    for (auto& vp : c.volEnv) {
                        ImVec2 q(tx(c.start + vp.t), vy(vp.g));
                        dl->AddCircleFilled(q, 4.5f, lc);
                        dl->AddCircle(q, 4.5f, IM_COL32(0, 0, 0, 160), 0, 1.5f);
                    }
                }
            }
            // label
            std::string label;
            if (c.adjustment) label = ICON_ADJLAYER " Adjustment";
            else if (c.nested) {
                int n = 0;
                for (auto& nt : c.nested->tracks) n += (int)nt.clips.size();
                label = std::string(ICON_GROUP " Compound  ") + std::to_string(n) + " clips";
            }
            else if (t.type == TrackType::Text) label = std::string(c.caption ? "" : ICON_TEXT " ") + c.text.substr(0, c.text.find('\n'));
            else label = m ? (m->sticker ? std::string("") : (c.isStill() ? std::string(ICON_FREEZE " Freeze") : m->name)) : "(missing media)";
            if (c.reversed) label = std::string(ICON_REVERSE " ") + label;
            ImVec2 ls = ImGui::CalcTextSize(label.c_str());
            float lx = std::max(x0 + 6, laneX0 + 4);
            if (t.type == TrackType::Video) dl->AddRectFilled(ImVec2(lx - 3, ty + 3), ImVec2(lx + std::min(ls.x, x1 - lx) + 4, ty + 4 + ls.y), IM_COL32(0, 0, 0, 120), 3);
            dl->AddText(ImVec2(lx, ty + (t.type == TrackType::Text ? (th - ls.y) / 2 : 3)), col::white, label.c_str());
            if (t.type != TrackType::Text) {
                std::string badge = formatTime(c.duration(), false);
                if (std::fabs(c.speed - 1) > 1e-3) { char s[24]; std::snprintf(s, sizeof s, "  %.2gx", c.speed); badge += s; }
                if (c.muted) badge += "  muted";
                ImVec2 bs = ImGui::CalcTextSize(badge.c_str());
                if (x1 - x0 > bs.x + ls.x + 30) {
                    float bx = x1 - bs.x - 8;
                    dl->AddRectFilled(ImVec2(bx - 3, ty + 3), ImVec2(bx + bs.x + 3, ty + 4 + bs.y), IM_COL32(0, 0, 0, 120), 3);
                    dl->AddText(ImVec2(bx, ty + 3), col::white, badge.c_str());
                }
            }
            // fades
            if (c.fadeIn > 0) dl->AddTriangleFilled(ImVec2(x0, ty + th), ImVec2(x0, ty), ImVec2(x0 + c.fadeIn * pps_, ty), IM_COL32(0, 0, 0, 80));
            if (c.fadeOut > 0) dl->AddTriangleFilled(ImVec2(x1, ty + th), ImVec2(x1, ty), ImVec2(x1 - c.fadeOut * pps_, ty), IM_COL32(0, 0, 0, 80));
            if (c.filter != FilterPreset::None || c.adj.brightness || c.adj.contrast || c.adj.saturation || c.adj.temperature) {
                dl->AddCircleFilled(ImVec2(x1 - 9, ty + th - (showWave && t.type == TrackType::Video ? 22 : 9)), 4, IM_COL32(60, 151, 255, 255));
            }
            dl->PopClipRect();
            // soften the corners of thumbnails so every clip reads as a rounded card
            dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), t.main ? col::laneMain : col::lane, 7, 0, 2.5f);
            if (c.caption && x1 - x0 > 26) {
                dl->AddRectFilled(ImVec2(b.x - 22, ty + 4), ImVec2(b.x - 4, ty + 16), IM_COL32(0, 0, 0, 110), 3);
                dl->AddText(fonts_.tiny ? fonts_.tiny : ImGui::GetFont(), fonts_.tiny ? fonts_.tiny->FontSize : 11.0f, ImVec2(b.x - 20, ty + 4), col::white, "CC");
            }
            // transition marker
            if (c.transition != TransitionType::None) {
                ImVec2 cpt(x0, ty + th / 2);
                dl->AddQuadFilled(ImVec2(cpt.x, cpt.y - 9), ImVec2(cpt.x + 9, cpt.y), ImVec2(cpt.x, cpt.y + 9), ImVec2(cpt.x - 9, cpt.y), col::white);
                dl->AddQuad(ImVec2(cpt.x, cpt.y - 9), ImVec2(cpt.x + 9, cpt.y), ImVec2(cpt.x, cpt.y + 9), ImVec2(cpt.x - 9, cpt.y), IM_COL32(0, 0, 0, 200));
            }
            if (c.showBeats && m) {  // beat markers
                if (m->beats.empty() && m->bpm == 0 && m->wave && m->wave->ready) detectBeats(*proj_.findMedia(c.mediaId));
                for (double bt : m->beats) {
                    double l = localOfSource(c, bt);
                    if (l < 0) continue;
                    float bx = x0 + (float)l * pps_;
                    if (bx < laneX0 || bx > x + w) continue;
                    dl->AddCircleFilled(ImVec2(bx, ty + th - 5), 3, IM_COL32(60, 151, 255, 255));
                }
            }
            for (auto& k : c.keyframes) {  // keyframe diamonds
                float kx = x0 + (float)k.t * pps_;
                if (kx < laneX0 || kx > x + w) continue;
                float ky = ty + th - 9, r = c.id == selClip_ ? 5.5f : 4.0f;
                dl->AddQuadFilled(ImVec2(kx, ky - r), ImVec2(kx + r, ky), ImVec2(kx, ky + r), ImVec2(kx - r, ky), IM_COL32(60, 151, 255, 255));
                dl->AddQuad(ImVec2(kx, ky - r), ImVec2(kx + r, ky), ImVec2(kx, ky + r), ImVec2(kx - r, ky), IM_COL32(0, 0, 0, 180));
            }
            if (multiSel_.count(c.id)) {
                dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), IM_COL32(36, 130, 238, 90), 7, 0, 4.0f);
                dl->AddRect(a, b, IM_COL32(36, 130, 238, 255), 6, 0, 2.0f);
            }
            if (c.id == selClip_) {
                dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), IM_COL32(36, 130, 238, 90), 7, 0, 4.0f);
                dl->AddRect(a, b, col::white, 6, 0, 2.0f);
                dl->AddRectFilled(ImVec2(x0, ty), ImVec2(x0 + 7, ty + th), col::white, 4, ImDrawFlags_RoundCornersLeft);
                dl->AddRectFilled(ImVec2(b.x - 7, ty), ImVec2(b.x, ty + th), col::white, 4, ImDrawFlags_RoundCornersRight);
                dl->AddLine(ImVec2(x0 + 3.5f, ty + th / 2 - 6), ImVec2(x0 + 3.5f, ty + th / 2 + 6), IM_COL32(40, 40, 40, 255), 1.5f);
                dl->AddLine(ImVec2(b.x - 3.5f, ty + th / 2 - 6), ImVec2(b.x - 3.5f, ty + th / 2 + 6), IM_COL32(40, 40, 40, 255), 1.5f);
            }
        }
        if (t.clips.empty() && t.main && timelineEmpty) {
            bool hz = inRect(emptyRect, mp);
            ImVec2 a(emptyRect.x0, emptyRect.y0 + 4), b(emptyRect.x1, emptyRect.y1 - 4);
            dl->AddRectFilled(a, b, hz ? IM_COL32(36, 130, 238, 30) : IM_COL32(255, 255, 255, 8), 8);
            for (float dx = a.x; dx < b.x; dx += 14) {  // dashed border
                dl->AddLine(ImVec2(dx, a.y), ImVec2(std::min(dx + 7, b.x), a.y), hz ? col::accent : IM_COL32(90, 90, 100, 255), 1.5f);
                dl->AddLine(ImVec2(dx, b.y), ImVec2(std::min(dx + 7, b.x), b.y), hz ? col::accent : IM_COL32(90, 90, 100, 255), 1.5f);
            }
            const char* msg = ICON_PLUS "  Drag videos and photos here, or click to import";
            ImVec2 ms = ImGui::CalcTextSize(msg);
            dl->AddText(ImVec2(a.x + 16, (a.y + b.y - ms.y) / 2), hz ? col::accent : col::dim, msg);
        }
    }
    // "+" after the main track's last clip (add more media, like CapCut)
    if (plusRect.x1 > plusRect.x0 && plusRect.x0 < x + w) {
        bool hp = hovered && inRect(plusRect, mp);
        dl->AddRectFilled(ImVec2(plusRect.x0, plusRect.y0), ImVec2(plusRect.x1, plusRect.y1), hp ? IM_COL32(255, 255, 255, 235) : IM_COL32(255, 255, 255, 40), 6);
        ImVec2 c((plusRect.x0 + plusRect.x1) / 2, (plusRect.y0 + plusRect.y1) / 2);
        ImU32 pc = hp ? IM_COL32(20, 20, 24, 255) : col::white;
        dl->AddLine(ImVec2(c.x - 7, c.y), ImVec2(c.x + 7, c.y), pc, 2.0f);
        dl->AddLine(ImVec2(c.x, c.y - 7), ImVec2(c.x, c.y + 7), pc, 2.0f);
        if (hp) ui::Tip("Add media|Import more videos and photos onto the end of the main track.");
    }
    // where a dragged item will land
    {
        const ImGuiPayload* pl = ImGui::GetDragDropPayload();
        int insertSlot = -1, overTrack = -1;
        bool overLanes = mp.x >= laneX0 && mp.x <= x + w && mp.y >= o.y && mp.y <= o.y + chh;
        if (pl && pl->IsDataType("RF_MEDIA") && overLanes && !timelineEmpty) {
            const MediaItem* dm = proj_.findMedia(*(const int*)pl->Data);
            if (dm) {
                int target = dropTarget(mp.y, dm->hasVideo ? TrackType::Video : TrackType::Audio, dm->hasAudio);
                if (target >= 0) overTrack = target; else insertSlot = -target - 2;
            }
        } else if (drag_ == Drag::Move && dragNewSlot_ >= 0) {
            insertSlot = dragNewSlot_;
        }
        if (overTrack >= 0) {
            float ty = trackY[overTrack];
            dl->AddRect(ImVec2(laneX0 + 1, ty), ImVec2(x + w - 2, ty + trackH(proj_.tracks[overTrack])), col::accent, 4, 0, 2.0f);
        }
        if (insertSlot >= 0) {
            float ly = slotY(insertSlot);
            dl->AddRectFilled(ImVec2(laneX0, ly - 2), ImVec2(x + w, ly + 2), col::accent);
            const char* lbl = ICON_PLUS " New track";
            ImVec2 ls = ImGui::CalcTextSize(lbl);
            dl->AddRectFilled(ImVec2(mp.x + 12, ly - ls.y - 8), ImVec2(mp.x + 24 + ls.x, ly - 2), IM_COL32(36, 130, 238, 230), 4);
            dl->AddText(ImVec2(mp.x + 18, ly - ls.y - 5), IM_COL32(10, 20, 25, 255), lbl);
        }
    }
    // cursor hint for trim edges
    if (hovered && drag_ == Drag::None) {
        int ti, edge = 0;
        if (hitClip(mp.x, mp.y, ti, edge) >= 0 && edge != 0) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (drag_ == Drag::TrimL || drag_ == Drag::TrimR) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    dl->PopClipRect();

    // ---- ruler
    dl->PushClipRect(ImVec2(laneX0, o.y), ImVec2(x + w, o.y + rulerH), true);
    dl->AddRectFilled(ImVec2(laneX0, o.y), ImVec2(x + w, o.y + rulerH), col::panel);
    const double steps[] = {0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600};
    double major = 600;
    for (double s : steps) if (s * pps_ >= 90) { major = s; break; }
    double minor = major / 5;
    // integer tick index so labels never drift (no more "00:01, 00:01")
    long long k0 = std::max(0LL, (long long)std::floor(xt(laneX0) / minor));
    for (long long k = k0;; ++k) {
        double t = k * minor;
        float px = tx(t);
        if (px >= x + w) break;
        bool isMajor = k % 5 == 0;
        dl->AddLine(ImVec2(px, o.y + rulerH - (isMajor ? 10 : 5)), ImVec2(px, o.y + rulerH), isMajor ? IM_COL32(130, 130, 145, 255) : IM_COL32(80, 80, 92, 255));
        if (isMajor) {
            double tl = std::round(t * 1000) / 1000 + 1e-6;
            std::string lab = major < 1 ? formatTime(tl, true, proj_.fps) : formatTime(tl, false);
            dl->AddText(ImVec2(px + 4, o.y + 3), col::dim, lab.c_str());
        }
    }
    dl->PopClipRect();

    // ---- In / Out range (I and O keys): shaded on the ruler and lightly over the tracks
    if (proj_.inPoint >= 0 || proj_.outPoint >= 0) {
        double a = proj_.inPoint >= 0 ? proj_.inPoint : 0.0, b = proj_.outPoint >= 0 ? proj_.outPoint : proj_.duration();
        float ax = std::max(laneX0, tx(a)), bx = std::min(x + w, tx(b));
        if (bx > ax) {
            dl->AddRectFilled(ImVec2(ax, o.y + rulerH - 7), ImVec2(bx, o.y + rulerH), IM_COL32(36, 130, 238, 150));
            dl->AddRectFilled(ImVec2(ax, o.y + rulerH), ImVec2(bx, o.y + chh), IM_COL32(36, 130, 238, 14));
        }
        auto bracket = [&](double t, bool isIn) {
            float px = tx(t);
            if (px < laneX0 - 2 || px > x + w + 2) return;
            float d = isIn ? 1.0f : -1.0f;
            dl->AddLine(ImVec2(px, o.y + 2), ImVec2(px, o.y + rulerH), ui::kCyan, 2.0f);
            dl->AddLine(ImVec2(px, o.y + 2), ImVec2(px + 6 * d, o.y + 2), ui::kCyan, 2.0f);
            dl->AddLine(ImVec2(px, o.y + rulerH - 1), ImVec2(px + 6 * d, o.y + rulerH - 1), ui::kCyan, 2.0f);
        };
        if (proj_.inPoint >= 0) bracket(proj_.inPoint, true);
        if (proj_.outPoint >= 0) bracket(proj_.outPoint, false);
    }

    // ---- markers
    for (double mk : proj_.markers) {
        float px = tx(mk);
        if (px < laneX0 || px > x + w) continue;
        dl->AddLine(ImVec2(px, o.y + rulerH), ImVec2(px, o.y + chh), IM_COL32(77, 160, 255, 70), 1);
        dl->AddRectFilled(ImVec2(px, o.y + 3), ImVec2(px + 9, o.y + 12), IM_COL32(77, 160, 255, 255), 2, ImDrawFlags_RoundCornersRight);
        dl->AddLine(ImVec2(px, o.y + 3), ImVec2(px, o.y + rulerH), IM_COL32(77, 160, 255, 255), 1.5f);
    }

    // ---- playhead
    {
        float px = tx(playhead_);
        if (px >= laneX0 && px <= x + w) {
            dl->AddLine(ImVec2(px + 1, o.y + 8), ImVec2(px + 1, o.y + chh), IM_COL32(0, 0, 0, 90), 3.0f);
            dl->AddLine(ImVec2(px, o.y + 8), ImVec2(px, o.y + chh), col::white, 1.5f);
            dl->AddRectFilled(ImVec2(px - 6, o.y + 1), ImVec2(px + 6, o.y + 14), col::white, 4);
            dl->AddTriangleFilled(ImVec2(px - 6, o.y + 12), ImVec2(px + 6, o.y + 12), ImVec2(px, o.y + 19), col::white);
        }
    }

    // ---- zoom scrollbar (drag the middle to scroll, drag an end to zoom - like Premiere's)
    {
        double total = std::max(proj_.duration() + 10.0, 10.0);
        double v0 = scrollX_ / pps_, v1 = v0 + (laneW - pad) / pps_;
        total = std::max(total, v1);
        float nx0 = laneX0 + pad, nx1 = x + w - 10, ny0 = o.y + chh + 4, ny1 = ny0 + navH;
        float scale = (nx1 - nx0) / (float)total;
        float t0x = nx0 + (float)v0 * scale, t1x = std::min(nx1, nx0 + (float)v1 * scale);
        dl->AddRectFilled(ImVec2(nx0, ny0), ImVec2(nx1, ny1), IM_COL32(255, 255, 255, 10), navH * 0.5f);
        // where the clips are, faintly
        double pd = proj_.duration();
        if (pd > 0) dl->AddRectFilled(ImVec2(nx0, ny0 + navH * 0.4f), ImVec2(nx0 + (float)pd * scale, ny1 - navH * 0.4f), IM_COL32(255, 255, 255, 18));
        ImGui::SetCursorScreenPos(ImVec2(nx0, ny0));
        ImGui::InvisibleButton("##nav", ImVec2(std::max(1.0f, nx1 - nx0), navH));
        bool nh = ImGui::IsItemHovered();
        float mx = io.MousePos.x;
        int edge = 0;
        if (std::fabs(mx - t0x) < 7) edge = -1;
        else if (std::fabs(mx - t1x) < 7) edge = 1;
        if (ImGui::IsItemActivated()) {
            navDrag_ = true;
            navEdge_ = edge;
            if (edge == 0 && (mx < t0x || mx > t1x)) scrollX_ = (float)(((mx - nx0) / scale - (v1 - v0) / 2) * pps_);  // jump there
        }
        if (navDrag_ && ImGui::IsMouseDown(0)) {
            if (navEdge_ == 0) scrollX_ += io.MouseDelta.x / scale * pps_;
            else {
                double tm = std::max(0.0, (double)((mx - nx0) / scale));
                double a0 = navEdge_ < 0 ? std::min(tm, v1 - 0.2) : v0, a1 = navEdge_ > 0 ? std::max(tm, v0 + 0.2) : v1;
                pps_ = std::clamp((float)((laneW - pad) / (a1 - a0)), 2.0f, 600.0f);
                scrollX_ = (float)(a0 * pps_);
            }
        } else navDrag_ = false;
        bool active = navDrag_ || nh;
        dl->AddRectFilled(ImVec2(t0x, ny0 + 1), ImVec2(std::max(t0x + 12, t1x), ny1 - 1), active ? IM_COL32(115, 180, 255, 150) : IM_COL32(255, 255, 255, 55), navH * 0.5f);
        dl->AddCircleFilled(ImVec2(t0x + navH * 0.5f, (ny0 + ny1) * 0.5f), navH * 0.28f, edge < 0 && nh ? ui::kCyan : IM_COL32(255, 255, 255, 140));
        dl->AddCircleFilled(ImVec2(std::max(t0x + 12, t1x) - navH * 0.5f, (ny0 + ny1) * 0.5f), navH * 0.28f, edge > 0 && nh ? ui::kCyan : IM_COL32(255, 255, 255, 140));
        if (nh && !navDrag_) {
            ImGui::SetMouseCursor(edge != 0 ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
            ui::Tip("Scroll and zoom|Drag the bar to move along the timeline. Drag one of its round ends to zoom in or out.");
        }
        // the playhead's spot on the bar
        float phx = nx0 + (float)playhead_ * scale;
        dl->AddLine(ImVec2(phx, ny0), ImVec2(phx, ny1), IM_COL32(255, 255, 255, 200), 1.5f);
    }

    // ---- track headers
    dl->AddRectFilled(ImVec2(x, o.y), ImVec2(laneX0 - 1, o.y + chh), col::panel);
    ImGui::PushClipRect(ImVec2(x, o.y + rulerH), ImVec2(laneX0 - 1, o.y + chh), true);
    int deleteTrack = -1;
    // track labels like a pro editor: video tracks count up from Main (V1), audio and text count down from the top
    std::vector<std::string> chip(proj_.tracks.size());
    {
        int v = 0, a = 0, tt = 0;
        for (int i = mainIdx; i >= 0; --i) if (proj_.tracks[i].type == TrackType::Video) chip[i] = "V" + std::to_string(++v);
        for (size_t i = 0; i < proj_.tracks.size(); ++i) {
            if (proj_.tracks[i].type == TrackType::Audio) chip[i] = "A" + std::to_string(++a);
            if (proj_.tracks[i].type == TrackType::Text) chip[i] = "T" + std::to_string(++tt);
        }
    }
    for (size_t i = 0; i < proj_.tracks.size(); ++i) {
        Track& t = proj_.tracks[i];
        float ty = trackY[i], th = trackH(t);
        if (ty + th < o.y + rulerH || ty > o.y + chh) continue;
        ImGui::PushID(t.id);
        bool flex = isFlexTrack(t);
        ImU32 tcol = flex ? IM_COL32(150, 150, 170, 255) : t.main ? IM_COL32(92, 168, 255, 255) : t.type == TrackType::Video ? IM_COL32(60, 130, 210, 255)
                   : t.type == TrackType::Text ? IM_COL32(60, 144, 240, 255) : IM_COL32(80, 141, 210, 255);
        {
            int vb = dl->VtxBuffer.Size;
            dl->AddRectFilled(ImVec2(x + 6, ty), ImVec2(laneX0 - 6, ty + th), col::white, 8);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, vb, dl->VtxBuffer.Size, ImVec2(x, 0), ImVec2(laneX0, 0), IM_COL32(36, 36, 46, 255), IM_COL32(36, 36, 46, 255));
        }
        dl->AddRectFilled(ImVec2(x + 6, ty + 6), ImVec2(x + 9, ty + th - 6), tcol, 2);
        std::string nm = t.main ? "Main" : flex ? "New track" : t.name;
        const char* tic = flex ? ICON_LAYERS : t.type == TrackType::Video ? ICON_VIDEO : t.type == TrackType::Text ? ICON_TEXT : ICON_AUDIO;
        {  // label chip (V1 / A1 / T1) with the track colour
            (void)tic;
            const std::string& lab = chip[i].empty() ? std::string("V") : chip[i];
            ImFont* bf = fonts_.bold ? fonts_.bold : ImGui::GetFont();
            float fsz = ImGui::GetFontSize() * 0.82f;
            ImVec2 ls = bf->CalcTextSizeA(fsz, FLT_MAX, 0, lab.c_str());
            ImVec2 b0(x + 14, ty + 5), b1(x + 14 + std::max(22.0f * uiS, ls.x + 8), ty + 5 + ImGui::GetFontSize() + 4);
            dl->AddRectFilled(b0, b1, (tcol & 0x00FFFFFF) | 0x40000000, 5);
            dl->AddRect(b0, b1, (tcol & 0x00FFFFFF) | 0x90000000, 5);
            dl->AddText(bf, fsz, ImVec2((b0.x + b1.x - ls.x) * 0.5f, (b0.y + b1.y - ls.y) * 0.5f), tcol, lab.c_str());
        }
        float by = th >= 40 ? ty + th - 24 : ty + 6;
        float bx = th >= 40 ? x + 14 : x + 76;
        if (th < 40) {  // short track: name and buttons share one row
            int nb = (t.type != TrackType::Audio) + (t.type != TrackType::Text) * 2 + 1;
            bx = laneX0 - 30 - nb * 25.0f;
        }
        const float nameX = x + 14 + 22 * uiS + 8;
        dl->PushClipRect(ImVec2(nameX, ty), ImVec2(th < 40 ? bx - 4 : laneX0 - 34, ty + th), true);
        dl->AddText(ImVec2(nameX, ty + 6), flex ? IM_COL32(170, 170, 185, 255) : col::white, nm.c_str());
        dl->PopClipRect();
        ImGui::SetCursorScreenPos(ImVec2(bx, by));
        auto toggle = [&](const char* on, const char* off, bool& v, const char* tip) {
            if (v) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.149f, 0.404f, 0.698f, 1));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 1));
            if (ImGui::SmallButton(v ? on : off)) { pushUndo(); v = !v; dirty(); }
            ImGui::PopStyleVar();
            if (v) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ui::Tip(tip);
            ImGui::SameLine(0, 3);
        };
        ImGui::PushID("eye");
        if (t.type != TrackType::Audio) toggle(ICON_EYE_OFF, ICON_EYE, t.hidden, "Hide track|Hide everything on this track in the preview and the export, without deleting it.");
        ImGui::PopID();
        ImGui::PushID("vol");
        if (t.type != TrackType::Text) toggle(ICON_MUTE, ICON_VOLUME, t.muted, "Mute track (M)|Silence all the sound on this track. Nothing is deleted.");
        ImGui::PopID();
        ImGui::PushID("solo");
        if (t.type != TrackType::Text) {  // Solo: hear only this track (and other solo'd ones)
            if (t.solo) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.129f, 0.467f, 0.851f, 1));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5, 1));
            if (ImGui::SmallButton("S")) { t.solo = !t.solo; dirty(); }
            ImGui::PopStyleVar();
            if (t.solo) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ui::Tip("Solo|Hear only this track. Solo more tracks to hear just those. Click again to hear everything.");
            ImGui::SameLine(0, 3);
        }
        ImGui::PopID();
        ImGui::PushID("lock");
        toggle(ICON_LOCK, ICON_UNLOCK, t.locked, "Lock track|Protect this track so its clips can't be moved, trimmed or deleted by accident.");
        ImGui::PopID();
        // header area: right-click (or the ... button) for the track menu
        ImGui::SetCursorScreenPos(ImVec2(x + 6, ty));
        ImGui::InvisibleButton("hdr", ImVec2(headerW - 40, std::min(th, by - ty)));
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("hdrctx");
        ImGui::SetCursorScreenPos(ImVec2(laneX0 - (th >= 40 ? 32 : 26), ty + 2));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 0));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        if (ImGui::SmallButton(ICON_MORE)) ImGui::OpenPopup("hdrctx");
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        if (ImGui::IsItemHovered()) ui::Tip("Track options|Rename, move up or down, duplicate or delete this track.");
        if (ImGui::BeginPopup("hdrctx")) {
            ImGui::TextDisabled("%s track", t.main ? "Main" : t.type == TrackType::Video ? "Overlay" : t.type == TrackType::Text ? "Text" : "Audio");
            if (!t.main) {
                ImGui::SetNextItemWidth(160);
                if (ImGui::InputText("##name", &t.name)) dirty();
            }
            ImGui::Separator();
            // video/text tracks live above Main, audio tracks below it
            auto canSwap = [&](int a, int b) {
                if (a < 0 || b < 0 || a >= (int)proj_.tracks.size() || b >= (int)proj_.tracks.size()) return false;
                const Track &A = proj_.tracks[a], &B = proj_.tracks[b];
                if (A.main || B.main) return false;
                return (A.type == TrackType::Audio) == (B.type == TrackType::Audio);
            };
            if (ImGui::MenuItem("Move up", nullptr, false, canSwap((int)i, (int)i - 1))) { pushUndo(); std::swap(proj_.tracks[i], proj_.tracks[i - 1]); dirty(); ImGui::EndPopup(); ImGui::PopID(); break; }
            if (ImGui::MenuItem("Move down", nullptr, false, canSwap((int)i, (int)i + 1))) { pushUndo(); std::swap(proj_.tracks[i], proj_.tracks[i + 1]); dirty(); ImGui::EndPopup(); ImGui::PopID(); break; }
            if (ImGui::MenuItem(t.type == TrackType::Audio ? "Duplicate track" : "Duplicate track", nullptr, false, !t.main)) {
                pushUndo();
                Track c = t;
                c.id = proj_.newId();
                c.name = t.name + " copy";
                for (auto& cl : c.clips) cl.id = proj_.newId();
                proj_.tracks.insert(proj_.tracks.begin() + i, c);
                dirty();
                ImGui::EndPopup(); ImGui::PopID(); break;
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_LAYERS "  Add empty track")) addTrack(TrackType::Video);
            if (ImGui::MenuItem(ICON_AUDIO "  Add audio track")) addTrack(TrackType::Audio);
            if (!t.main) {
                ImGui::Separator();
                if (ImGui::MenuItem(t.clips.empty() ? "Delete track" : "Delete track and its clips")) deleteTrack = (int)i;
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    ImGui::PopClipRect();
    if (deleteTrack >= 0) {
        pushUndo();
        if (proj_.trackOfClip(selClip_) == &proj_.tracks[deleteTrack]) selClip_ = -1;
        proj_.tracks.erase(proj_.tracks.begin() + deleteTrack);
        dirty();
    }
    // corner: the playhead timecode (click to type a time), like the top-left of Premiere's timeline
    dl->AddRectFilled(ImVec2(x, o.y), ImVec2(laneX0, o.y + rulerH), col::panel);
    {
        float fsz = std::min(rulerH - 4, 19.0f * uiS);
        ImGui::SetCursorScreenPos(ImVec2(x + 12, o.y + (rulerH - fsz) * 0.5f - 1));
        timecodeField("tltc", fsz);
    }
    // Add track: beside the spare lane (it scrolls with the tracks)
    float atY = o.y + rulerH + gap - scrollY_;
    ImGui::PushClipRect(ImVec2(x, o.y + rulerH), ImVec2(laneX0, o.y + chh), true);
    {
        // "Add track" row: a card lined up with the spare lane - the label opens the full menu,
        // the small buttons add an overlay, text or audio track in one click
        ImVec2 a0(x + 6, atY + 3), a1(laneX0 - 6, atY + topZone - gap - 3);
        float rh = a1.y - a0.y;
        float qb = std::min(rh - 10, 24.0f * uiS);                 // quick button size
        bool showQuick = (a1.x - a0.x) >= 84 * uiS + 3 * (qb + 4);
        float labelR = showQuick ? a1.x - 3 * (qb + 4) - 4 : a1.x;
        ImGui::SetCursorScreenPos(a0);
        bool clicked = ImGui::InvisibleButton("##addtrackbtn", ImVec2(std::max(1.0f, labelR - a0.x), rh));
        bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        if (hov) ui::Tip("Add track|Add a new row: an empty layer (becomes whatever you drop on it first), a text track, an audio track or an adjustment layer.");
        if (clicked || openAddTrack_) { ImGui::OpenPopup("addtrackmenu"); openAddTrack_ = false; }
        addTrackAnchorX_ = a0.x; addTrackAnchorY_ = a1.y + 4;
        // card: subtle fill + dashed blue edge, like the spare lane next to it
        dl->AddRectFilled(a0, a1, held ? IM_COL32(36, 130, 238, 46) : hov ? IM_COL32(36, 130, 238, 28) : IM_COL32(255, 255, 255, 6), 8);
        {
            ImU32 dc = hov ? IM_COL32(36, 130, 238, 200) : IM_COL32(36, 130, 238, 90);
            auto dash = [&](ImVec2 p, ImVec2 q) {
                float len = std::hypot(q.x - p.x, q.y - p.y);
                for (float t = 0; t < len; t += 9) {
                    float t2 = std::min(len, t + 5);
                    dl->AddLine(ImVec2(p.x + (q.x - p.x) * t / len, p.y + (q.y - p.y) * t / len), ImVec2(p.x + (q.x - p.x) * t2 / len, p.y + (q.y - p.y) * t2 / len), dc, 1.2f);
                }
            };
            dash(ImVec2(a0.x + 8, a0.y), ImVec2(a1.x - 8, a0.y));
            dash(ImVec2(a0.x + 8, a1.y), ImVec2(a1.x - 8, a1.y));
            dash(ImVec2(a0.x, a0.y + 8), ImVec2(a0.x, a1.y - 8));
            dash(ImVec2(a1.x, a0.y + 8), ImVec2(a1.x, a1.y - 8));
        }
        // blue + badge and the label
        float cy = (a0.y + a1.y) * 0.5f, rad = std::min(rh * 0.5f - 5, 11.0f * uiS), cx = a0.x + 10 + rad;
        dl->AddCircleFilled(ImVec2(cx, cy), rad, hov ? IM_COL32(60, 150, 250, 255) : ui::kCyan);
        dl->AddLine(ImVec2(cx - rad * 0.45f, cy), ImVec2(cx + rad * 0.45f, cy), IM_COL32_WHITE, 2.0f);
        dl->AddLine(ImVec2(cx, cy - rad * 0.45f), ImVec2(cx, cy + rad * 0.45f), IM_COL32_WHITE, 2.0f);
        const char* lbl = i18n::tr("Add track");
        ImFont* lf = fonts_.bold ? fonts_.bold : ImGui::GetFont();
        float fs = ImGui::GetFontSize();
        ImVec2 ts = lf->CalcTextSizeA(fs, FLT_MAX, 0, lbl);
        float room = labelR - (cx + rad + 8) - 4;
        if (ts.x > room && room > 10) { fs *= room / ts.x; ts = lf->CalcTextSizeA(fs, FLT_MAX, 0, lbl); }
        if (room > 10) dl->AddText(lf, fs, ImVec2(cx + rad + 8, cy - ts.y * 0.5f), IM_COL32_WHITE, lbl);
        // one-click quick adds
        if (showQuick) {
            struct Quick { const char* icon; TrackType type; const char* tip; };
            Quick qk[3] = {{ICON_LAYERS, TrackType::Video, "Add an overlay track|A new empty row above Main for pictures-in-picture, stickers or photos. It takes the type of the first thing you drop on it."},
                           {ICON_TEXT, TrackType::Text, "Add a text track|A new row for titles and captions."},
                           {ICON_AUDIO, TrackType::Audio, "Add an audio track|A new row under Main for music, voice-overs and sound effects."}};
            float bx = labelR + 4;
            for (int k = 0; k < 3; ++k) {
                ImVec2 q0(bx, cy - qb * 0.5f), q1(bx + qb, cy + qb * 0.5f);
                ImGui::SetCursorScreenPos(q0);
                ImGui::PushID(k + 4400);
                bool qc = ImGui::InvisibleButton("q", ImVec2(qb, qb));
                bool qh = ImGui::IsItemHovered();
                ImGui::PopID();
                dl->AddRectFilled(q0, q1, qh ? ui::kCyan : IM_COL32(255, 255, 255, 12), 6);
                ImVec2 is = ImGui::CalcTextSize(qk[k].icon);
                dl->AddText(ImVec2((q0.x + q1.x - is.x) * 0.5f, (q0.y + q1.y - is.y) * 0.5f), qh ? IM_COL32_WHITE : IM_COL32(190, 200, 215, 255), qk[k].icon);
                if (qh) ui::Tip(qk[k].tip);
                if (qc) {
                    addTrack(qk[k].type);
                    toast(qk[k].type == TrackType::Audio ? "Audio track added" : qk[k].type == TrackType::Text ? "Text track added" : "Overlay track added");
                }
                bx += qb + 4;
            }
        }
    }
    ImGui::PopClipRect();
    if (ImGui::IsPopupOpen("addtrackmenu")) ImGui::SetNextWindowPos(ImVec2(addTrackAnchorX_, addTrackAnchorY_), ImGuiCond_Appearing);
    if (ImGui::BeginPopup("addtrackmenu")) {
        ImGui::TextDisabled("Add a track");
        ImGui::Spacing();
        auto item = [&](const char* icon, const char* title, const char* sub, ImU32 accent) {
            ImGui::PushID(title);
            ImVec2 p = ImGui::GetCursorScreenPos();
            float w = 250, h = 44;
            bool hit = ImGui::InvisibleButton("it", ImVec2(w, h));
            bool hv = ImGui::IsItemHovered();
            ImDrawList* pd = ImGui::GetWindowDrawList();
            pd->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hv ? IM_COL32(255, 255, 255, 18) : IM_COL32(255, 255, 255, 6), 8);
            pd->AddRectFilled(ImVec2(p.x + 8, p.y + 8), ImVec2(p.x + 36, p.y + 36), (accent & 0x00FFFFFF) | 0x40000000, 7);
            ImFont* icf = fonts_.icons ? fonts_.icons : ImGui::GetFont();
            ImVec2 is = icf->CalcTextSizeA(icf->FontSize, FLT_MAX, 0, icon);
            pd->AddText(icf, icf->FontSize, ImVec2(p.x + 22 - is.x * 0.5f, p.y + 22 - is.y * 0.5f), accent, icon);
            pd->AddText(ImVec2(p.x + 46, p.y + 6), IM_COL32_WHITE, title);
            pd->AddText(ImVec2(p.x + 46, p.y + 23), col::dim, sub);
            ImGui::PopID();
            return hit;
        };
        if (item(ICON_LAYERS, "Empty track", "Video, photo, text or sticker", IM_COL32(115, 180, 255, 255))) { addTrack(TrackType::Video); ImGui::CloseCurrentPopup(); }
        if (item(ICON_TEXT, "Text track", "Titles and captions", IM_COL32(52, 126, 211, 255))) { addTrack(TrackType::Text); ImGui::CloseCurrentPopup(); }
        if (item(ICON_AUDIO, "Audio track", "Music, voice-over or sound effects", IM_COL32(52, 126, 211, 255))) { addTrack(TrackType::Audio); ImGui::CloseCurrentPopup(); }
        if (item(ICON_ADJLAYER, "Adjustment layer", "One look for every clip below", IM_COL32(108, 170, 240, 255))) { addAdjustmentLayer(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    ImGui::End();
}

// ================================================================== pro panels (Premiere-style)
void Editor::setWorkspace(int ws) {
    workspace_ = std::clamp(ws, 0, 3);
    float H = ImGui::GetIO().DisplaySize.y;
    switch (workspace_) {
        case 0: timelineH_ = std::floor((H - 54) * 0.42f); break;
        case 1: inspTab_ = "Adjust"; timelineH_ = std::floor((H - 54) * 0.34f); break;
        case 2: inspTab_ = "Audio"; timelineH_ = std::floor((H - 54) * 0.42f); break;
        case 3: leftTab_ = 7; timelineH_ = std::floor((H - 54) * 0.48f); break;
    }
    needRender_ = true;
}

void Editor::exportFrame() {
    if (proj_.duration() <= 0) { toast("Add something to the timeline first"); return; }
    int w = proj_.width, h = proj_.height;
    std::vector<uint8_t> px;
    Compositor comp;
    comp.render(proj_, playhead_, w, h, px);
    size_t len = 0;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(px.data(), w, h, 4, &len, 6, false);
    if (!png) { toast("Could not make the picture"); return; }
    std::string tc = timecode(playhead_, proj_.fps);
    for (auto& ch : tc) if (ch == ':') ch = '-';
    std::string fname = proj_.name + " " + tc + ".png";
    fs::path dir = fs::u8path(libraryDir()) / "Frames";
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::path out = dir / fs::u8path(fname);
    {
        std::ofstream f(out, std::ios::binary);
        f.write((const char*)png, (std::streamsize)len);
    }
    mz_free(png);
#ifdef __EMSCRIPTEN__
    webio::download(out.u8string(), fname, "image/png", false);
#endif
    importOne(out.u8string());  // also ready in Media, like Premiere's "Import into project"
    toast("Frame saved as a picture: " + fname);
}

void Editor::drawMeters(float x, float y, float w, float h) {
    beginPanel("##meters", x, y, w, h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // smooth fall-off (about 20 dB per second) and 1.5 s peak hold
    float dt = ImGui::GetIO().DeltaTime;
    double now = ImGui::GetTime();
    auto db = [](float a) { return a <= 1e-6f ? -90.0f : 20.0f * std::log10(a); };
    auto step = [&](float raw, float& lvl, float& pk, double& pkT, bool& clip) {
        float r = db(raw), l = lvl;
        l = std::max(r, l - 20.0f * dt);
        lvl = std::max(-90.0f, l);
        if (r >= pk || now - pkT > 1.5) { pk = r; pkT = now; }
        if (r >= -0.1f) clip = true;
    };
    step(meterRawL_, meterL_, peakL_, peakTimeL_, clipL_);
    step(meterRawR_, meterR_, peakR_, peakTimeR_, clipR_);
    meterRawL_ = meterRawR_ = 0;
    if (playing_) needRender_ = true;
    const float lo = -54, hi = 6;
    float top = y + 30, bot = y + h - 22;
    auto yOf = [&](float d) { return bot - (std::clamp(d, lo, hi) - lo) / (hi - lo) * (bot - top); };
    float bw = std::max(6.0f, (w - 34) / 2 - 2);
    float bx0 = x + 8, bx1 = bx0 + bw + 4;
    // clip lights (click to reset)
    for (int ch = 0; ch < 2; ++ch) {
        float bx = ch ? bx1 : bx0;
        bool c = ch ? clipR_ : clipL_;
        dl->AddRectFilled(ImVec2(bx, y + 12), ImVec2(bx + bw, y + 22), c ? IM_COL32(255, 60, 60, 255) : IM_COL32(255, 255, 255, 16), 3);
    }
    ImGui::SetCursorScreenPos(ImVec2(bx0, y + 10));
    if (ImGui::InvisibleButton("##clipreset", ImVec2(bw * 2 + 4, 14))) clipL_ = clipR_ = false;
    if (ImGui::IsItemHovered()) ui::Tip("Clipping lights|Turn red if the sound went over 0 dB (too loud - it will crackle). Click to reset.");
    for (int ch = 0; ch < 2; ++ch) {
        float bx = ch ? bx1 : bx0;
        float lvl = ch ? meterR_ : meterL_, pk = ch ? peakR_ : peakL_;
        dl->AddRectFilled(ImVec2(bx, top), ImVec2(bx + bw, bot), IM_COL32(255, 255, 255, 10), 3);
        // green -> yellow -> red bar
        float ly = yOf(lvl);
        if (lvl > lo) {
            float yY = yOf(-12), yR = yOf(-3);
            dl->AddRectFilled(ImVec2(bx, std::max(ly, yY)), ImVec2(bx + bw, bot), IM_COL32(60, 130, 210, 255), 2);
            if (ly < yY) dl->AddRectFilled(ImVec2(bx, std::max(ly, yR)), ImVec2(bx + bw, yY), IM_COL32(60, 139, 230, 255));
            if (ly < yR) dl->AddRectFilled(ImVec2(bx, ly), ImVec2(bx + bw, yR), IM_COL32(255, 70, 60, 255));
        }
        if (pk > lo) dl->AddLine(ImVec2(bx, yOf(pk)), ImVec2(bx + bw, yOf(pk)), IM_COL32(255, 255, 255, 220), 2);
    }
    // dB scale
    ImFont* f = fonts_.tiny ? fonts_.tiny : ImGui::GetFont();
    for (int d : {6, 0, -6, -12, -18, -24, -36, -48}) {
        float yy = yOf((float)d);
        dl->AddLine(ImVec2(bx1 + bw + 2, yy), ImVec2(bx1 + bw + 5, yy), IM_COL32(255, 255, 255, 60));
        char t[8];
        std::snprintf(t, sizeof t, "%d", d);
        dl->AddText(f, f->FontSize * 0.9f, ImVec2(bx1 + bw + 7, yy - f->FontSize * 0.45f), d == 0 ? col::white : col::dim, t);
    }
    dl->AddText(f, f->FontSize, ImVec2(bx0 + bw * 0.5f - 3, bot + 4), col::dim, "L");
    dl->AddText(f, f->FontSize, ImVec2(bx1 + bw * 0.5f - 3, bot + 4), col::dim, "R");
    ImGui::SetCursorScreenPos(ImVec2(x, top));
    ImGui::InvisibleButton("##meterbody", ImVec2(w, std::max(1.0f, bot - top)));
    if (ImGui::IsItemHovered()) ui::Tip("Audio meters|How loud your mix is while it plays. Keep speech peaking around -12 to -6 dB and never let it reach 0 (the top turns red).");
    ImGui::End();
}

void Editor::drawScopes(float x, float y, float w, float h) {
    beginPanel("##scopes", x, y, w, h);
    ImGui::SetCursorPos(ImVec2(12, 12));
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted(ICON_SCOPES "  Scopes");
    if (fonts_.bold) ImGui::PopFont();
    ImGui::SetCursorPosX(12);
    const char* modes[] = {"Waveform", "RGB parade", "Vectorscope", "Histogram"};
    ImGui::PushItemWidth(w - 24);
    ImGui::SetCursorPosX(12);
    ImGui::BeginGroup();
    ui::Segmented("##scopemode", modes, 4, &scopeMode_, w - 24);
    ImGui::EndGroup();
    ImGui::PopItemWidth();
    // build the scope picture from the preview frame (only when the frame or the mode changed)
    const int S = 256;
    if (!previewPx_.empty() && (scopeT_ != lastRenderedT_ || scopeKind_ != scopeMode_ || needRender_)) {
        static std::vector<float> acc;
        acc.assign((size_t)S * S * 3, 0.0f);
        int pw = previewW_, ph = previewH_;
        int step = std::max(1, (int)std::sqrt((double)pw * ph / 90000.0));
        float maxv = 0;
        for (int yy = 0; yy < ph; yy += step)
            for (int xx = 0; xx < pw; xx += step) {
                const uint8_t* q = &previewPx_[((size_t)yy * pw + xx) * 4];
                float r = q[0], g = q[1], b = q[2];
                float Y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                switch (scopeMode_) {
                    case 0: {  // waveform: x = picture column, y = brightness
                        int cx = xx * S / pw, cy = S - 1 - (int)(Y * (S - 1) / 255);
                        float* a = &acc[((size_t)cy * S + cx) * 3];
                        a[0] += 1; a[1] += 1; a[2] += 1;
                        break;
                    }
                    case 1: {  // parade: R | G | B side by side
                        int third = S / 3;
                        int cx = xx * third / pw;
                        float v[3] = {r, g, b};
                        for (int c = 0; c < 3; ++c) {
                            int cy = S - 1 - (int)(v[c] * (S - 1) / 255);
                            acc[((size_t)cy * S + c * third + cx) * 3 + c] += 1;
                        }
                        break;
                    }
                    case 2: {  // vectorscope: colour direction and strength
                        float cb = -0.1146f * r - 0.3854f * g + 0.5f * b, cr = 0.5f * r - 0.4542f * g - 0.0458f * b;
                        int cx = S / 2 + (int)(cb * (S / 2 - 2) / 128), cy = S / 2 - (int)(cr * (S / 2 - 2) / 128);
                        if (cx >= 0 && cy >= 0 && cx < S && cy < S) {
                            float* a = &acc[((size_t)cy * S + cx) * 3];
                            a[0] += r / 255; a[1] += g / 255; a[2] += b / 255;
                        }
                        break;
                    }
                    case 3: {  // histogram: counts per level for R, G, B
                        acc[(size_t)q[0] * 3 + 0] += 1; acc[(size_t)q[1] * 3 + 1] += 1; acc[(size_t)q[2] * 3 + 2] += 1;
                        break;
                    }
                }
            }
        static std::vector<uint8_t> img;
        img.assign((size_t)S * S * 4, 0);
        if (scopeMode_ == 3) {
            for (int i = 0; i < S; ++i) for (int c = 0; c < 3; ++c) maxv = std::max(maxv, acc[(size_t)i * 3 + c]);
            for (int lvl = 0; lvl < S; ++lvl)
                for (int c = 0; c < 3; ++c) {
                    int hgt = (int)(std::sqrt(acc[(size_t)lvl * 3 + c] / std::max(1.0f, maxv)) * (S - 2));
                    for (int yy = S - 1; yy >= S - 1 - hgt && yy >= 0; --yy) {
                        uint8_t* o = &img[((size_t)yy * S + lvl) * 4];
                        o[c] = std::min(255, o[c] + 170);
                        o[3] = 255;
                    }
                }
        } else {
            for (float v : acc) maxv = std::max(maxv, v);
            float k = maxv > 0 ? 1.0f / std::log1p(maxv) : 0;
            for (size_t i = 0; i < (size_t)S * S; ++i) {
                const float* a = &acc[i * 3];
                uint8_t* o = &img[i * 4];
                if (scopeMode_ == 0) {
                    float v = std::log1p(a[0]) * k;
                    o[0] = (uint8_t)(v * 120); o[1] = (uint8_t)(std::min(1.0f, v * 1.4f) * 255); o[2] = (uint8_t)(v * 160); o[3] = v > 0 ? 255 : 0;
                } else if (scopeMode_ == 1) {
                    for (int c = 0; c < 3; ++c) o[c] = (uint8_t)(std::min(1.0f, std::log1p(a[c]) * k * 1.5f) * 255);
                    o[3] = (a[0] + a[1] + a[2]) > 0 ? 255 : 0;
                } else {
                    float n = a[0] + a[1] + a[2];
                    float v = std::min(1.0f, std::log1p(n) * k * 1.3f);
                    o[0] = (uint8_t)(std::min(255.0f, 60 + v * 195)); o[1] = (uint8_t)(std::min(255.0f, 60 + v * 195)); o[2] = (uint8_t)(std::min(255.0f, 60 + v * 195));
                    if (n > 0) { float m = std::max({a[0], a[1], a[2], 1e-6f}); o[0] = (uint8_t)(o[0] * (0.5f + 0.5f * a[0] / m)); o[1] = (uint8_t)(o[1] * (0.5f + 0.5f * a[1] / m)); o[2] = (uint8_t)(o[2] * (0.5f + 0.5f * a[2] / m)); }
                    o[3] = n > 0 ? 255 : 0;
                }
            }
        }
        scopeTex_ = makeTexture(img.data(), S, S, scopeTex_);
        scopeT_ = lastRenderedT_;
        scopeKind_ = scopeMode_;
    }
    // draw it, with a graticule
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    p.y += 8;
    float side = std::min(w - 24, h - (p.y - y) - 70);
    float sw = scopeMode_ == 2 ? side : w - 24, sh = side;
    ImVec2 a(x + 12 + (w - 24 - sw) * 0.5f, p.y), b(a.x + sw, a.y + sh);
    dl->AddRectFilled(a, b, IM_COL32(8, 8, 12, 255), 6);
    ImFont* f = fonts_.tiny ? fonts_.tiny : ImGui::GetFont();
    if (scopeMode_ == 0 || scopeMode_ == 1) {
        for (int ire = 0; ire <= 100; ire += 25) {
            float yy = b.y - (b.y - a.y) * ire / 100.0f;
            dl->AddLine(ImVec2(a.x, yy), ImVec2(b.x, yy), IM_COL32(255, 255, 255, ire == 100 || ire == 0 ? 40 : 20));
            char t[8];
            std::snprintf(t, sizeof t, "%d", ire);
            dl->AddText(f, f->FontSize * 0.85f, ImVec2(a.x + 3, yy - (ire == 100 ? 0 : f->FontSize)), IM_COL32(255, 255, 255, 90), t);
        }
    } else if (scopeMode_ == 2) {
        ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        dl->AddCircle(c, sw * 0.5f - 2, IM_COL32(255, 255, 255, 40), 64);
        dl->AddCircle(c, sw * 0.375f, IM_COL32(255, 255, 255, 20), 64);
        dl->AddLine(ImVec2(a.x, c.y), ImVec2(b.x, c.y), IM_COL32(255, 255, 255, 20));
        dl->AddLine(ImVec2(c.x, a.y), ImVec2(c.x, b.y), IM_COL32(255, 255, 255, 20));
        // colour targets (75%) and the skin-tone line
        struct Tgt { const char* n; float r, g, b; ImU32 c; };
        Tgt tg[] = {{"R", 191, 0, 0, IM_COL32(255, 80, 80, 220)}, {"Yl", 191, 191, 0, IM_COL32(240, 230, 80, 220)}, {"G", 0, 191, 0, IM_COL32(80, 230, 100, 220)},
                    {"Cy", 0, 191, 191, IM_COL32(80, 230, 230, 220)}, {"B", 0, 0, 191, IM_COL32(100, 120, 255, 220)}, {"Mg", 191, 0, 191, IM_COL32(230, 90, 230, 220)}};
        for (auto& t : tg) {
            float cb = -0.1146f * t.r - 0.3854f * t.g + 0.5f * t.b, cr = 0.5f * t.r - 0.4542f * t.g - 0.0458f * t.b;
            ImVec2 q(c.x + cb * (sw * 0.5f - 2) / 128, c.y - cr * (sw * 0.5f - 2) / 128);
            dl->AddRect(ImVec2(q.x - 5, q.y - 5), ImVec2(q.x + 5, q.y + 5), t.c, 1);
            dl->AddText(f, f->FontSize * 0.85f, ImVec2(q.x + 7, q.y - 7), t.c, t.n);
        }
        float ang = 123.0f * 3.14159265f / 180.0f;  // skin tones sit on this line
        dl->AddLine(c, ImVec2(c.x + std::cos(ang) * sw * 0.48f, c.y - std::sin(ang) * sw * 0.48f), IM_COL32(255, 190, 150, 110), 1.2f);
    }
    if (scopeTex_) dl->AddImage((ImTextureID)(intptr_t)scopeTex_, a, b);
    dl->AddRect(a, b, IM_COL32(255, 255, 255, 30), 6);
    ImGui::SetCursorScreenPos(ImVec2(x + 12, b.y + 8));
    ImGui::PushTextWrapPos(x + w - 12);
    static const char* help[] = {
        "Waveform: brightness from left to right of the picture. Keep the brightest parts under 100 and the darkest above 0 so nothing is lost.",
        "RGB parade: red, green and blue side by side. If one is much higher in white or grey areas, the picture has a colour cast.",
        "Vectorscope: how colourful the picture is and in which direction. Skin tones should sit on the orange line.",
        "Histogram: how many pixels are at each brightness. Bunched at the left = too dark, at the right = too bright."};
    ImGui::TextDisabled("%s", i18n::tr(help[scopeMode_]));
    ImGui::PopTextWrapPos();
    ImGui::End();
}

void Editor::drawMixer(float x, float y, float w, float h) {
    beginPanel("##mixer", x, y, w, h);
    ImGui::SetCursorPos(ImVec2(12, 12));
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted(ICON_MIXER "  Audio mixer");
    if (fonts_.bold) ImGui::PopFont();
    ImGui::SetCursorPosX(12);
    ImGui::TextDisabled("%s", i18n::tr("Faders set each track's level. M mutes, S solos."));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // which tracks have sound
    std::vector<int> idx;
    int mainIdx = 0;
    for (size_t i = 0; i < proj_.tracks.size(); ++i) if (proj_.tracks[i].main) mainIdx = (int)i;
    for (size_t i = 0; i < proj_.tracks.size(); ++i) {
        const Track& t = proj_.tracks[i];
        if (t.type == TrackType::Text) continue;
        bool sound = t.type == TrackType::Audio;
        for (auto& c : t.clips) { const MediaItem* m = proj_.findMedia(c.mediaId); if (m && m->hasAudio) sound = true; }
        if (sound || t.main) idx.push_back((int)i);
    }
    float stripW = std::max(64.0f, std::min(86.0f, (w - 24 - 70) / std::max<size_t>(1, idx.size())));
    float top = ImGui::GetCursorScreenPos().y + 10, bot = y + h - 16;
    ImGui::BeginChild("##strips", ImVec2(w - 24 - 74, bot - top), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    float faderTop = 40, faderH = std::max(60.0f, (bot - top) - 130);
    int v = 0, a = 0;
    std::vector<std::string> labels(proj_.tracks.size());
    for (int i = mainIdx; i >= 0; --i) if (proj_.tracks[i].type == TrackType::Video) labels[i] = "V" + std::to_string(++v);
    for (size_t i = 0; i < proj_.tracks.size(); ++i) if (proj_.tracks[i].type == TrackType::Audio) labels[i] = "A" + std::to_string(++a);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    for (size_t k = 0; k < idx.size(); ++k) {
        Track& t = proj_.tracks[idx[k]];
        ImGui::PushID(t.id);
        ImVec2 sp(origin.x + k * stripW, origin.y);
        ImDrawList* cl = ImGui::GetWindowDrawList();
        cl->AddRectFilled(ImVec2(sp.x + 2, sp.y), ImVec2(sp.x + stripW - 4, sp.y + faderTop + faderH + 86), IM_COL32(255, 255, 255, 8), 8);
        // name
        std::string nm = labels[idx[k]] + "  " + (t.main ? std::string("Main") : t.name);
        cl->PushClipRect(ImVec2(sp.x + 4, sp.y), ImVec2(sp.x + stripW - 6, sp.y + 30), true);
        cl->AddText(ImVec2(sp.x + 8, sp.y + 8), col::white, nm.c_str());
        cl->PopClipRect();
        // fader (dB)
        float dbv = t.gain <= 0.0005f ? -60.0f : 20.0f * std::log10(t.gain);
        ImGui::SetCursorScreenPos(ImVec2(sp.x + stripW * 0.5f - 12, sp.y + faderTop));
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, ui::kCyan);
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ui::kPurple);
        if (ImGui::VSliderFloat("##fader", ImVec2(24, faderH), &dbv, -60.0f, 6.0f, "")) { t.gain = dbv <= -59.5f ? 0.0f : std::pow(10.0f, dbv / 20.0f); modified_ = true; }
        if (ImGui::IsItemActivated()) pushUndo();
        if (ImGui::IsItemDeactivatedAfterEdit()) dirty();
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { pushUndo(); t.gain = 1; dirty(); }
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ui::Tip("Track level|Drag up or down to make this whole track louder or quieter. Double-click to reset to 0 dB.");
        // 0 dB tick
        float y0 = sp.y + faderTop + faderH * (1 - (0 + 60) / 66.0f);
        cl->AddLine(ImVec2(sp.x + stripW * 0.5f - 20, y0), ImVec2(sp.x + stripW * 0.5f - 14, y0), IM_COL32(255, 255, 255, 120));
        char dbt[16];
        if (t.gain <= 0.0005f) std::snprintf(dbt, sizeof dbt, "-inf");
        else std::snprintf(dbt, sizeof dbt, "%+.1f dB", dbv);
        ImVec2 ds = ImGui::CalcTextSize(dbt);
        cl->AddText(ImVec2(sp.x + (stripW - ds.x) * 0.5f, sp.y + faderTop + faderH + 6), col::dim, dbt);
        // M / S
        ImGui::SetCursorScreenPos(ImVec2(sp.x + stripW * 0.5f - 27, sp.y + faderTop + faderH + 30));
        if (t.muted) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.149f, 0.404f, 0.698f, 1));
        if (ImGui::Button("M", ImVec2(24, 24))) { pushUndo(); t.muted = !t.muted; dirty(); }
        if (t.muted) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ui::Tip("Mute|Silence this track.");
        ImGui::SameLine(0, 6);
        if (t.solo) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.129f, 0.467f, 0.851f, 1));
        if (ImGui::Button("S", ImVec2(24, 24))) { t.solo = !t.solo; dirty(); }
        if (t.solo) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ui::Tip("Solo|Hear only this track (and other solo'd tracks).");
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(idx.size() * stripW, faderTop + faderH + 90));
    ImGui::EndChild();
    // master
    float mx = x + w - 84;
    dl->AddRectFilled(ImVec2(mx, top), ImVec2(x + w - 12, bot), IM_COL32(255, 255, 255, 8), 8);
    dl->AddText(ImVec2(mx + 10, top + 8), col::white, i18n::tr("Master"));
    auto dbf = [](float d) { return d; };
    (void)dbf;
    float mt = top + 36, mb = bot - 12;
    for (int ch = 0; ch < 2; ++ch) {
        float lvl = ch ? meterR_ : meterL_;
        float bx = mx + 14 + ch * 20;
        dl->AddRectFilled(ImVec2(bx, mt), ImVec2(bx + 14, mb), IM_COL32(255, 255, 255, 10), 3);
        float k = (std::clamp(lvl, -54.0f, 6.0f) + 54) / 60.0f;
        if (k > 0) dl->AddRectFilled(ImVec2(bx, mb - (mb - mt) * k), ImVec2(bx + 14, mb), lvl > -3 ? IM_COL32(255, 70, 60, 255) : lvl > -12 ? IM_COL32(60, 139, 230, 255) : IM_COL32(60, 130, 210, 255), 2);
    }
    ImGui::End();
}

// ================================================================== motion curves
bool Editor::easePicker(Clip& c, int kfIndex) {
    if (kfIndex < 0 || kfIndex >= (int)c.keyframes.size()) return false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float avail = ImGui::GetContentRegionAvail().x;
    const int perRow = 4, n = (int)Ease::Count;
    float gap = 6, cw = std::floor((avail - gap * (perRow - 1)) / perRow), ch = 52;
    bool changed = false;
    for (int i = 0; i < n; ++i) {
        if (i % perRow) ImGui::SameLine(0, gap);
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton("ease", ImVec2(cw, ch));
        bool hv = ImGui::IsItemHovered();
        bool on = (int)c.keyframes[kfIndex].ease == i;
        dl->AddRectFilled(p, ImVec2(p.x + cw, p.y + ch), on ? IM_COL32(36, 130, 238, 40) : hv ? IM_COL32(255, 255, 255, 18) : IM_COL32(255, 255, 255, 8), 7);
        if (on) dl->AddRect(p, ImVec2(p.x + cw, p.y + ch), ui::kCyan, 7, 0, 1.5f);
        // the curve itself
        float gx0 = p.x + 8, gx1 = p.x + cw - 8, gy0 = p.y + 7, gy1 = p.y + ch - 19;
        ImVec2 prev;
        for (int s = 0; s <= 24; ++s) {
            float k = s / 24.0f;
            float v = applyEase((Ease)i, k);
            ImVec2 q(gx0 + (gx1 - gx0) * k, gy1 - (gy1 - gy0) * std::clamp(v, -0.25f, 1.25f));
            if (s) dl->AddLine(prev, q, on ? ui::kCyan : IM_COL32(200, 204, 220, 255), 1.6f);
            prev = q;
        }
        // moving dot shows the feel of the curve
        if (hv) {
            float k = (float)std::fmod(ImGui::GetTime() * 0.8, 1.0);
            float v = applyEase((Ease)i, k);
            dl->AddCircleFilled(ImVec2(gx0 + (gx1 - gx0) * k, gy1 - (gy1 - gy0) * std::clamp(v, -0.25f, 1.25f)), 3.5f, ui::kPurple);
            needRender_ = true;
        }
        const char* nm = easeName((Ease)i);
        ImFont* f = fonts_.tiny ? fonts_.tiny : ImGui::GetFont();
        ImVec2 ts = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0, nm);
        float fs = f->FontSize;
        if (ts.x > cw - 4) { fs *= (cw - 4) / ts.x; ts.x = cw - 4; }
        dl->AddText(f, fs, ImVec2(p.x + (cw - ts.x) * 0.5f, p.y + ch - 16), on ? ui::kCyan : IM_COL32(170, 174, 188, 255), nm);
        if (hv) {
            static const char* tips[] = {"Linear|Constant speed from start to end - mechanical, steady motion.",
                                         "Smooth|Starts gently, speeds up, then slows into the next keyframe. Good default.",
                                         "Ease in|Starts slow and accelerates - like something falling.",
                                         "Ease out|Starts fast and glides to a stop - great for things sliding in.",
                                         "Overshoot|Goes a little past the target and settles back - playful pop.",
                                         "Bounce|Lands and bounces like a ball.",
                                         "Elastic|Springs past the target and wobbles into place.",
                                         "Hold|Stays still, then jumps to the next keyframe - for cuts and stop-motion."};
            ui::Tip(tips[i]);
        }
        if (clicked && !on) { pushUndo(); c.keyframes[kfIndex].ease = (Ease)i; dirty(); changed = true; }
        ImGui::PopID();
    }
    if (ImGui::SmallButton("Use this curve for every keyframe")) {
        pushUndo();
        for (auto& k : c.keyframes) k.ease = c.keyframes[kfIndex].ease;
        dirty();
        changed = true;
    }
    return changed;
}

// ================================================================== test hooks
void Editor::debugFeature(const std::string& what) {
    Clip* c = selected();
    if (what == "ease" && c) {
        Keyframe a; a.t = 0; a.x = c->base(); a.ease = Ease::Back;
        Keyframe b; b.t = 2; b.x = c->base(); b.x.scale = 1.4f;
        c->keyframes = {a, b};
        seek(c->start + 0.5);
        forceTab_ = "Video";
    } else if (what == "pen" && c) {
        c->mask = MaskType::Pen;
        c->maskPts = {{-0.6f, -0.7f}, {0.5f, -0.5f}, {0.7f, 0.6f}, {-0.2f, 0.8f}, {-0.7f, 0.1f}};
        c->maskFeather = 0.04f;
        forceTab_ = "Mask";
        needRender_ = true;
    } else if (what == "vol" && c) {
        c->volEnv = {{0, 1}, {2, 1}, {3, 0.25f}, {8, 0.25f}, {10, 1.6f}};
        forceTab_ = "Audio";
    } else if (what == "track" && c) {
        forceTab_ = "Video";
        startTracking(*c, (100.0f / 640) * 2 - 1, (170.0f / 360) * 2 - 1, 60.0f / 640, 60.0f / 360);
    } else if (what == "stab" && c) {
        c->stabilize = 0.6f;
        c->smoothSlow = true;
        forceTab_ = "Video";
    } else if (what == "group") {
        multiSel_.clear();
        for (auto& t : proj_.tracks) if (t.main) for (auto& cc : t.clips) multiSel_.insert(cc.id);
        if (!multiSel_.empty()) { selClip_ = *multiSel_.begin(); multiSel_.erase(selClip_); }
        groupSelected();
        forceTab_ = "Video";
    } else if (what.rfind("tpl", 0) == 0) {
        applyTemplate(std::atoi(what.c_str() + 3));
        seek(1.5);
    } else if (what == "lib") {
        setLeftTab(1);
    } else if (what.rfind("ws", 0) == 0) {
        setWorkspace(std::atoi(what.c_str() + 2));
    } else if (what == "inout") {
        proj_.inPoint = 2; proj_.outPoint = 9; seek(4.0);
    } else if (what == "list") {
        mediaList_ = true;
    } else if (what == "razor") {
        tool_ = 1;
    } else if (what == "safe") {
        safeMargins_ = true;
    } else if (what == "meters") {
        meterL_ = -9; meterR_ = -14; peakL_ = -4; peakR_ = -8; peakTimeL_ = peakTimeR_ = 1e9;
    } else if (what == "adj") {
        addAdjustmentLayer();
        if (Clip* a = selected()) { a->filter = FilterPreset::Noir; a->effect = VideoEffect::Vignette; a->effectAmount = 0.8f; }
        needRender_ = true;
    }
}

// ================================================================== compound clips
void Editor::groupSelected() {
    std::set<int> ids = multiSel_;
    if (selClip_ >= 0) ids.insert(selClip_);
    if (ids.size() < 2) { toast("Select two or more clips (Ctrl+click) to group them"); return; }
    double t0 = 1e18, t1 = -1e18;
    int topVideo = -1, mainIdx = -1;
    for (size_t i = 0; i < proj_.tracks.size(); ++i)
        for (auto& c : proj_.tracks[i].clips)
            if (ids.count(c.id)) {
                t0 = std::min(t0, c.start); t1 = std::max(t1, c.end());
                if (proj_.tracks[i].type == TrackType::Video && topVideo < 0) topVideo = (int)i;
                if (proj_.tracks[i].main) mainIdx = (int)i;
                if (proj_.tracks[i].locked) { toast("One of the clips is on a locked track"); return; }
            }
    pushUndo();
    auto np = std::make_shared<Project>();
    np->width = proj_.width; np->height = proj_.height; np->fps = proj_.fps;
    np->bgColor = proj_.bgColor;
    std::set<int> usedMedia;
    for (auto& t : proj_.tracks) {
        Track nt;
        nt.id = t.id; nt.type = t.type; nt.name = t.name; nt.main = false; nt.duck = t.duck;
        for (auto it = t.clips.begin(); it != t.clips.end();) {
            if (ids.count(it->id)) {
                Clip c = *it;
                c.start -= t0;
                c.followId = -1;
                if (c.mediaId >= 0) usedMedia.insert(c.mediaId);
                nt.clips.push_back(c);
                it = t.clips.erase(it);
            } else ++it;
        }
        if (!nt.clips.empty()) np->tracks.push_back(nt);
    }
    for (auto& m : proj_.media)
        if (usedMedia.count(m.id)) {
            MediaItem cm = m;
            cm.tex = 0; cm.stripTex = 0;  // textures belong to the main project
            np->media.push_back(cm);
        }
    Clip cc;
    cc.id = proj_.newId();
    cc.mediaId = -1;
    cc.nested = np;
    cc.in = 0;
    cc.out = t1 - t0;
    cc.start = t0;
    int target = mainIdx >= 0 ? mainIdx : topVideo;
    if (target < 0) {  // only text / audio selected: put it on a new layer
        Track nt; nt.id = proj_.newId(); nt.type = TrackType::Video; nt.name = "Compound";
        proj_.tracks.insert(proj_.tracks.begin(), nt);
        target = 0;
    }
    proj_.tracks[target].clips.push_back(cc);
    auto& tc = proj_.tracks[target].clips;
    std::sort(tc.begin(), tc.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
    if (proj_.tracks[target].main) proj_.packMainTrack();
    // drop tracks the grouping emptied (but never the fixed Main / first audio track)
    for (size_t i = 0; i < proj_.tracks.size();) {
        Track& t = proj_.tracks[i];
        bool wasUsed = false;
        for (auto& nt : np->tracks) if (nt.id == t.id) wasUsed = true;
        if (wasUsed && t.clips.empty() && !t.main && t.type != TrackType::Audio) proj_.tracks.erase(proj_.tracks.begin() + i);
        else ++i;
    }
    multiSel_.clear();
    selClip_ = cc.id;
    dirty();
    toast("Grouped " + std::to_string(ids.size()) + " clips into a compound clip (Ctrl+Shift+G to ungroup)");
}

void Editor::ungroupSelected() {
    Clip* c = selected();
    Track* ct = c ? proj_.trackOfClip(c->id) : nullptr;
    if (!c || !c->nested || !ct) { toast("Select a compound clip to ungroup"); return; }
    pushUndo();
    Clip cc = *c;
    double offset = cc.start - cc.in;
    for (auto it = ct->clips.begin(); it != ct->clips.end(); ++it) if (it->id == cc.id) { ct->clips.erase(it); break; }
    for (auto& m : cc.nested->media) {
        bool have = false;
        for (auto& pm : proj_.media) if (pm.id == m.id) have = true;
        if (!have) proj_.media.push_back(m);
    }
    for (auto& nt : cc.nested->tracks) {
        // back to its old track when it still exists, otherwise a new one of the same kind
        Track* dst = nullptr;
        for (auto& t : proj_.tracks) if (t.id == nt.id && t.type == nt.type) dst = &t;
        if (dst && dst->main) dst = nullptr;
        if (!dst) {
            Track t; t.id = proj_.newId(); t.type = nt.type; t.name = nt.name;
            if (nt.type == TrackType::Audio) proj_.tracks.push_back(t);
            else proj_.tracks.insert(proj_.tracks.begin(), t);
            for (auto& tt : proj_.tracks) if (tt.id == t.id) dst = &tt;
        }
        for (auto ncl : nt.clips) {
            ncl.start += offset;
            if (ncl.end() <= cc.start + 1e-3 || ncl.start >= cc.end() - 1e-3) continue;  // trimmed away
            ncl.id = proj_.newId();
            dst->clips.push_back(ncl);
        }
        std::sort(dst->clips.begin(), dst->clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
        resolveOverlaps(*dst);
    }
    if (ct->main) proj_.packMainTrack();
    selClip_ = -1;
    dirty();
    toast("Ungrouped");
}

// ================================================================== adjustment layer
void Editor::addAdjustmentLayer() {
    pushUndo();
    Clip c;
    c.id = proj_.newId();
    c.adjustment = true;
    c.mediaId = -1;
    c.in = 0;
    c.out = std::max(3.0, std::min(10.0, proj_.duration() - playhead_));
    c.start = playhead_;
    // its own track on top so it covers everything underneath
    Track nt;
    nt.id = proj_.newId();
    nt.type = TrackType::Video;
    int n = 1;
    for (auto& t : proj_.tracks) if (t.name.rfind("Adjustment", 0) == 0) ++n;
    nt.name = n > 1 ? "Adjustment " + std::to_string(n) : "Adjustment";
    nt.clips.push_back(c);
    proj_.tracks.insert(proj_.tracks.begin(), nt);
    selClip_ = c.id;
    inspTab_ = "Adjust";
    dirty();
    toast("Adjustment layer added - its filters and colour change everything below it");
}

// ================================================================== settings
static void revealInFolder(const std::string& path) {
#ifdef _WIN32
    std::wstring args = L"/select,\"" + fs::u8path(path).wstring() + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
#else
    std::string url = "file://" + fs::u8path(path).parent_path().u8string();
    std::string enc;
    for (char c : url) enc += c == ' ' ? std::string("%20") : std::string(1, c);
    SDL_OpenURL(enc.c_str());
#endif
}

void Editor::loadSettings() {
    std::ifstream f(fs::u8path(appConfigFile("settings.ini")));
    std::string line;
    while (std::getline(f, line)) {
        auto e = line.find('=');
        if (e == std::string::npos) continue;
        std::string k = line.substr(0, e), v = line.substr(e + 1);
        if (k == "previewQuality") previewQuality_ = std::clamp(std::atoi(v.c_str()), 0, 2);
        else if (k == "autosave") autosaveSecs_ = std::clamp(std::atoi(v.c_str()), 5, 600);
        else if (k == "exportDir") exportDir_ = v;
        else if (k == "hardware") exportSettings_.hardware = v == "1";
        else if (k == "format") exportSettings_.format = (ExportFormat)std::clamp(std::atoi(v.c_str()), 0, (int)ExportFormat::Count - 1);
        else if (k == "updateRepo") updateRepo_ = v;
        else if (k == "capAuto") capAuto_ = v == "1";
        else if (k == "capStyle") capStyle_ = std::atoi(v.c_str());
        else if (k == "proxies") useProxies_ = v == "1";
        else if (k == "lang") uiLang_ = v;
    }
    if (!exportDir_.empty())
        exportSettings_.path = (fs::u8path(exportDir_) / ("FrameByFrame export" + std::string(exportFormatExt(exportSettings_.format)))).u8string();
}

void Editor::saveSettings() {
    std::ofstream f(fs::u8path(appConfigFile("settings.ini")));
    f << "previewQuality=" << previewQuality_ << "\nautosave=" << autosaveSecs_ << "\nexportDir=" << exportDir_
      << "\nhardware=" << (exportSettings_.hardware ? 1 : 0) << "\nformat=" << (int)exportSettings_.format << "\nupdateRepo=" << updateRepo_
      << "\ncapAuto=" << (capAuto_ ? 1 : 0) << "\ncapStyle=" << capStyle_ << "\nproxies=" << (useProxies_ ? 1 : 0) << "\nlang=" << uiLang_ << "\n";
}

void Editor::checkForUpdates() {
    if (updateRepo_.find('/') == std::string::npos) { updateStatus_ = "Enter your GitHub releases page (owner/repo) first."; return; }
#ifdef __EMSCRIPTEN__
    updateStatus_ = "The web version is always the newest.";
#else
    if (updateDl_.running()) return;
    updateFile_ = appConfigFile("latest.json");
    updateDl_.reset();
    updateDl_.start("https://api.github.com/repos/" + updateRepo_ + "/releases/latest", updateFile_, 32);
    updateStatus_ = "Checking...";
#endif
}

static bool newerVersion(const std::string& a, const std::string& b) {  // is a newer than b?
    int x[3] = {0, 0, 0}, y[3] = {0, 0, 0};
    std::sscanf(a.c_str() + (a.size() && (a[0] == 'v' || a[0] == 'V')), "%d.%d.%d", &x[0], &x[1], &x[2]);
    std::sscanf(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; ++i) if (x[i] != y[i]) return x[i] > y[i];
    return false;
}

// ------------------------------------------------------------------ main app / website links
void Editor::openLink(const char* url, const char* what) {
    if (!url || !*url) { toast(std::string(what) + " - link coming soon"); return; }
#ifdef __EMSCRIPTEN__
    webio::openUrl(url);
#else
    SDL_OpenURL(url);
#endif
}

void Editor::drawMainAppPromo(float width) {
    const float S = std::max(1.0f, ImGui::GetFontSize() / 15.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float pad = 12 * S;
    const float startX = ImGui::GetCursorPosX();
    dl->ChannelsSplit(2);  // content on top, card drawn behind it once its height is known
    dl->ChannelsSetCurrent(1);
    ImGui::SetCursorScreenPos(ImVec2(p.x + pad, p.y + pad));
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - pad * 2);
    ImGui::TextWrapped("Get the main FrameByFrame app");
    ImGui::PopTextWrapPos();
    if (fonts_.bold) ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(p.x + pad, ImGui::GetCursorScreenPos().y + 2 * S));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - pad * 2);
    ImGui::TextColored(ImVec4(0.72f, 0.74f, 0.80f, 1), "%s",
                       "The main app is the best FrameByFrame: official installer, automatic updates, new features first and support from the developer.");
    ImGui::PopTextWrapPos();
    ImGui::SetCursorScreenPos(ImVec2(p.x + pad, ImGui::GetCursorScreenPos().y + 6 * S));
    if (ui::GradientButton(ICON_DOWNLOAD "  Get the main app", ImVec2(width - pad * 2, 0))) openLink(kMainAppUrl, "Main app");
    ImGui::SetCursorScreenPos(ImVec2(p.x + pad, ImGui::GetCursorScreenPos().y + 6 * S));
    if (ImGui::TextLink("See more of my work")) openLink(kMyWorkUrl, "My work");
    const float bottom = ImGui::GetItemRectMax().y + pad;
    dl->ChannelsSetCurrent(0);
    dl->AddRectFilled(p, ImVec2(p.x + width, bottom), col::card, 12);
    dl->AddRect(p, ImVec2(p.x + width, bottom), ui::kCyan, 12, 0, 1.5f);
    dl->ChannelsMerge();
    ImGui::SetCursorScreenPos(ImVec2(p.x, bottom + 6 * S));
    ImGui::SetCursorPosX(startX);
    ImGui::Dummy(ImVec2(width, 0));
}

// ------------------------------------------------------------------ Pro features
void Editor::proBadge() {
    if (pro::unlocked()) return;
    ImGui::SameLine(0, 6);
    const char* t = ICON_LOCK " PRO";
    ImVec2 ts = ImGui::CalcTextSize(t);
    float h = ImGui::GetFrameHeight();
    ImVec2 sz(ts.x + 12, std::min(h, ts.y + 6));
    ImVec2 p = ImGui::GetCursorScreenPos();
    p.y += (h - sz.y) * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ui::kCyan, sz.y * 0.5f);
    dl->AddText(ImVec2(p.x + 6, p.y + (sz.y - ts.y) * 0.5f), IM_COL32_WHITE, t);
    ImGui::Dummy(ImVec2(sz.x, h));
}

void Editor::proTip(pro::Feature f) {
    if (!pro::unlocked() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui::Tip(pro::lockedTip(f).c_str());
}

void Editor::proBlocked(pro::Feature f) {
    toast(std::string(pro::name(f)) + (pro::built() ? " is a Pro feature - unlock it in Settings" : " isn't in the free version"));
    if (pro::built()) { settingsOpen_ = true; proFocus_ = true; }
}

bool Editor::proCheckbox(const char* label, bool* v, pro::Feature f) {
    if (pro::unlocked()) return ui::Checkbox(label, v);
    bool off = false;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.55f);
    if (ui::Checkbox(label, &off)) proBlocked(f);
    ImGui::PopStyleVar();
    proTip(f);
    proBadge();
    proTip(f);
    return false;
}

void Editor::drawSettings() {
    // finished update check?
    if (updateDl_.finished()) {
        std::ifstream f(fs::u8path(updateFile_));
        std::string js((std::istreambuf_iterator<char>(f)), {});
        auto field = [&](const char* key) {
            auto p = js.find(std::string("\"") + key + "\"");
            if (p == std::string::npos) return std::string();
            p = js.find('"', js.find(':', p) + 1);
            auto q = js.find('"', p + 1);
            return p == std::string::npos || q == std::string::npos ? std::string() : js.substr(p + 1, q - p - 1);
        };
        std::string tag = field("tag_name"), url = field("html_url");
        installerUrl_.clear();
        for (size_t p = js.find("\"browser_download_url\""); p != std::string::npos; p = js.find("\"browser_download_url\"", p + 1)) {
            size_t a = js.find('"', js.find(':', p) + 1), b = js.find('"', a + 1);
            if (a == std::string::npos || b == std::string::npos) break;
            std::string u = js.substr(a + 1, b - a - 1);
            if (u.size() > 4 && u.substr(u.size() - 4) == ".exe" && u.find("Setup") != std::string::npos) installerUrl_ = u;
        }
        if (!updateDl_.ok() || tag.empty()) updateStatus_ = "Couldn't reach the update server.";
        else if (newerVersion(tag, fbf::kAppVersion)) { updateStatus_ = "New version " + tag + " is ready!"; updateUrl_ = url; toast("FrameByFrame " + tag + " is available - see Settings"); }
        else updateStatus_ = "You have the newest version (" + std::string(fbf::kAppVersion) + ").";
        updateDl_.reset();
    }
    if (settingsOpen_ && !ImGui::IsPopupOpen("Settings|Preview quality, autosave, export folder, graphics card and updates.")) ImGui::OpenPopup("Settings|Preview quality, autosave, export folder, graphics card and updates.");
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    if (!ImGui::BeginPopupModal("Settings|Preview quality, autosave, export folder, graphics card and updates.", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted(ICON_SETTINGS "  Settings");
    if (fonts_.bold) ImGui::PopFont();
    bool ch = false;
    ui::Section("Preview");
    {
        const char* q[] = {"Full", "Half (smoother)", "Quarter (fastest)"};
        float bw = (ImGui::GetContentRegionAvail().x - 8) / 3;
        for (int i = 0; i < 3; ++i) {
            if (i) ImGui::SameLine(0, 4);
            ImGui::PushID(i + 1000);
            if (ui::Pill(q[i], previewQuality_ == i, ImVec2(bw, 28))) { previewQuality_ = i; ch = true; needRender_ = true; }
            ImGui::PopID();
        }
        ImGui::TextDisabled("Lower preview quality keeps playback smooth on slower PCs. Exports are always full quality.");
#ifndef __EMSCRIPTEN__
        if (ui::Checkbox(ICON_PROXY "  Edit big videos with light copies (proxies)", &useProxies_)) { ch = true; needRender_ = true; }
        if (ImGui::IsItemHovered()) ui::Tip("Proxies|FrameByFrame makes a small 540p copy of every video bigger than 720p and uses it while you edit, so 4K footage plays smoothly. Exports always use your original files.");
        if (useProxies_) {
            int making = 0, ready = 0;
            for (auto& m : proj_.media) {
                if (!m.hasVideo || m.isImage || !proxy::worthIt(m.width, m.height)) continue;
                float st = proxy::status(m.path);
                if (st >= 2) ++ready; else if (st >= 0) ++making;
            }
            long long du = proxy::diskUsage();
            ImGui::TextDisabled("%d ready, %d being made  -  %.0f MB on disk", ready, making, du / 1048576.0);
            ImGui::SameLine();
            if (ImGui::SmallButton("Delete proxy files")) { long long f = proxy::clearAll(); toast("Freed " + std::to_string(f / 1048576) + " MB"); }
        }
#endif
    }
    ui::Section("Language");
    {
        static std::vector<i18n::Language> langs;
        if (langs.empty()) langs = i18n::available(assetsDir_ + "/lang");
        std::string curName = "English";
        for (auto& l : langs) if (l.code == uiLang_) curName = l.name;
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##uilang", (std::string(ICON_GLOBE "  ") + curName).c_str())) {
            for (auto& l : langs)
                if (ImGui::Selectable(l.name.c_str(), l.code == uiLang_)) { uiLang_ = l.code; i18n::load(assetsDir_ + "/lang", uiLang_); ch = true; }
            ImGui::EndCombo();
        }
        if (uiLang_ != "en") {
            ImGui::PushTextWrapPos(0);
            ImGui::TextDisabled("%s", i18n::tr("Translations are a first draft - you can improve them in the app's lang folder."));
            ImGui::PopTextWrapPos();
        }
    }
    ui::Section("Saving");
    ImGui::SetNextItemWidth(-1);
    if (ui::SliderInt("##autosave", &autosaveSecs_, 5, 120, "Autosave every %d seconds")) ch = true;
#ifndef __EMSCRIPTEN__
    ImGui::TextDisabled("Projects folder: %s", libraryDir().c_str());
    if (ImGui::SmallButton(ICON_FOLDER " Open projects folder")) revealInFolder((fs::u8path(libraryDir()) / ".").u8string());
    ui::Section("Export");
    ImGui::TextDisabled("Export folder");
    {
        std::string d = exportDir_.empty() ? fs::u8path(exportSettings_.path).parent_path().u8string() : exportDir_;
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##expdir", &d)) { exportDir_ = d; ch = true; }
    }
    if (proCheckbox(ICON_CPU "  Use my graphics card for exports (NVIDIA / AMD / Intel)", &exportSettings_.hardware, pro::Feature::HardwareEncode)) ch = true;
#endif
    ui::Section("FrameByFrame");
    if (proFocus_) { ImGui::SetScrollHereY(0.2f); proFocus_ = false; }
    ImGui::TextDisabled("%s", "Open-source edition - every feature is included.");
    drawMainAppPromo(std::min(ImGui::GetContentRegionAvail().x, 460.0f * std::max(1.0f, ImGui::GetFontSize() / 15.0f)));
    ui::Section("Updates");
    ImGui::TextDisabled("Version %s", fbf::kAppVersion);
#ifndef __EMSCRIPTEN__
    ImGui::SetNextItemWidth(260);
    if (ImGui::InputTextWithHint("##repo", "GitHub releases: owner/repo", &updateRepo_)) ch = true;
    ImGui::SameLine();
    if (ImGui::Button(ICON_REFRESH "  Check for updates")) checkForUpdates();
    if (!updateStatus_.empty()) ImGui::TextColored(updateUrl_.empty() ? ImVec4(0.6f, 0.6f, 0.66f, 1) : kAccent, "%s", updateStatus_.c_str());
#ifdef _WIN32
    if (installerDl_.finished()) {
        if (installerDl_.ok()) {
            autosave(true);
            std::wstring exe = fs::u8path(installerDl_.dest()).wstring();
            ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            SDL_Event q{};
            q.type = SDL_QUIT;
            SDL_PushEvent(&q);  // close so the installer can replace the program
        } else toast("The download didn't finish - try again or use the website link.");
        installerDl_.reset();
    }
    if (!installerUrl_.empty()) {
        if (installerDl_.running()) ImGui::TextColored(kAccent, ICON_DOWNLOAD "  Downloading the update...");
        else if (ui::GradientButton(ICON_ROCKET "  Download and install now", ImVec2(-1, 34)))
            installerDl_.start(installerUrl_, appConfigFile("updates/FrameByFrame-Setup.exe"));
        if (ImGui::IsItemHovered()) ui::Tip("Update|Downloads the new installer, saves your project, closes FrameByFrame and starts the installer. Your projects and settings are kept.");
    } else
#endif
    if (!updateUrl_.empty() && ImGui::Button(ICON_DOWNLOAD "  Download the update")) SDL_OpenURL(updateUrl_.c_str());
#endif
    ui::Section("Help");
    if (ImGui::Button("Keyboard shortcuts")) { shortcutsOpen_ = true; settingsOpen_ = false; ImGui::CloseCurrentPopup(); }
    ImGui::Dummy(ImVec2(0, 6));
    if (ch) saveSettings();
    if (ui::GradientButton("Done", ImVec2(-1, 34)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { saveSettings(); settingsOpen_ = false; ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

// ================================================================== export dialog
void Editor::drawExportDialog() {
    if (exportOpen_ && !ImGui::IsPopupOpen("Export")) ImGui::OpenPopup("Export");
    ImGui::SetNextWindowSize(ImVec2(560, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Export", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) return;
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted("Export");
    if (fonts_.bold) ImGui::PopFont();
    ImGui::Separator();

    const char* resLabels[] = {"480p", "720p", "1080p", "2K", "4K"};
    const int resVals[] = {480, 720, 1080, 1440, 2160};
    const char* fpsLabels[] = {"24", "25", "30", "50", "60"};
    const int fpsVals[] = {24, 25, 30, 50, 60};
    const char* qLabels[] = {"Smaller file", "Recommended", "Higher quality"};
    const int qVals[] = {26, 21, 17};
    auto setExt = [&]() {
        if (exportSettings_.path.empty()) return;
        exportSettings_.path = fs::u8path(exportSettings_.path).replace_extension(exportFormatExt(exportSettings_.format)).u8string();
    };

    if (exporter_.running()) {
        ImGui::Text("Exporting to %s", fs::u8path(exporter_.outputPath()).filename().u8string().c_str());
        char pl[32];
        std::snprintf(pl, sizeof pl, "%.0f%%", exporter_.progress() * 100);
        ImGui::ProgressBar(exporter_.progress(), ImVec2(520, 0), pl);
        if (!exportSettings_.encoderUsed->empty()) {
            const std::string& e = *exportSettings_.encoderUsed;
            bool hw = e.find("nvenc") != std::string::npos || e.find("amf") != std::string::npos || e.find("qsv") != std::string::npos || e.find("_mf") != std::string::npos;
            ImGui::TextDisabled("%s  (%s)", hw ? ICON_CPU " Using your graphics card" : "Using the processor", e.c_str());
        }
        if (ImGui::Button("Cancel", ImVec2(120, 0))) exporter_.cancel();
    } else if (exporter_.finished()) {
        std::string err = exporter_.error();
        if (err.empty()) {
            ImGui::TextColored(kAccent, ICON_CHECK "  Export complete");
            std::error_code ec;
            double mb = (double)fs::file_size(fs::u8path(exporter_.outputPath()), ec) / (1024.0 * 1024.0);
#ifdef __EMSCRIPTEN__
            if (!exportDownloaded_) {
                exportDownloaded_ = true;
                const char* mime = exportSettings_.format == ExportFormat::GIF ? "image/gif" : exportIsAudio(exportSettings_.format) ? "audio/mp4" : "video/mp4";
                webio::download(exporter_.outputPath(), fs::u8path(exporter_.outputPath()).filename().u8string(), mime, true);
            }
            ImGui::TextWrapped("%s (%.1f MB) has been downloaded.", fs::u8path(exporter_.outputPath()).filename().u8string().c_str(), mb);
#else
            ImGui::TextWrapped("%s", exporter_.outputPath().c_str());
            ImGui::TextDisabled("%.1f MB  -  encoder: %s", mb, exportSettings_.encoderUsed->c_str());
            if (ImGui::Button(ICON_FOLDER "  Show in folder")) revealInFolder(exporter_.outputPath());
            ImGui::SameLine();
#endif
        } else {
            ImGui::TextColored(ImVec4(1, 0.45f, 0.45f, 1), "%s", err.c_str());
        }
        if (ImGui::Button("Done", ImVec2(120, 0))) { exporter_.reset(); exportOpen_ = false; ImGui::CloseCurrentPopup(); }
    } else {
        // ---- presets
        struct Preset { const char* name; const char* sub; int res, fps, q, rw, rh; ExportFormat f; };
        static const Preset presets[] = {
            {"TikTok / Reels", "1080p 9:16", 2, 2, 1, 9, 16, ExportFormat::MP4_H264},
            {"YouTube", "1080p", 2, 2, 1, 16, 9, ExportFormat::MP4_H264},
            {"YouTube 4K", "2160p", 4, 2, 2, 16, 9, ExportFormat::MP4_H264},
            {"Instagram post", "1080p 4:5", 2, 2, 1, 4, 5, ExportFormat::MP4_H264},
            {"WhatsApp", "720p small", 1, 2, 0, 0, 0, ExportFormat::MP4_H264},
            {"GIF", "480p 15fps", 0, 0, 1, 0, 0, ExportFormat::GIF},
        };
        ImGui::TextDisabled("Quick presets");
        float bw = (520 - 10) / 3.0f;
        for (int i = 0; i < 6; ++i) {
            if (i % 3) ImGui::SameLine(0, 5);
            ImGui::PushID(i + 900);
            char lbl[64];
            std::snprintf(lbl, sizeof lbl, "%s\n%s", presets[i].name, presets[i].sub);
            bool on = exportPreset_ == i;
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            bool prLocked = resVals[presets[i].res] > pro::maxShortSide();
            bool prClicked = ImGui::InvisibleButton("pr", ImVec2(bw, 46));
            if (prClicked && prLocked) proBlocked(pro::Feature::Export4K);
            else if (prClicked) {
                exportPreset_ = i;
                exportResIdx_ = presets[i].res;
                exportFpsIdx_ = presets[i].fps;
                exportQualityIdx_ = presets[i].q;
                exportSettings_.format = presets[i].f;
                setExt();
            }
            bool hv = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p0, ImVec2(p0.x + bw, p0.y + 46), on ? IM_COL32(36, 130, 238, 34) : hv ? IM_COL32(255, 255, 255, 18) : IM_COL32(255, 255, 255, 8), 10);
            if (on) dl->AddRect(p0, ImVec2(p0.x + bw, p0.y + 46), ui::kCyan, 10, 0, 1.5f);
            dl->AddText(ImVec2(p0.x + 12, p0.y + 6), on ? ui::kCyan : IM_COL32_WHITE, presets[i].name);
            dl->AddText(ImVec2(p0.x + 12, p0.y + 25), IM_COL32(150, 150, 165, 255), presets[i].sub);
            if (prLocked) {
                const char* pt = ICON_LOCK " PRO";
                ImVec2 ts = ImGui::CalcTextSize(pt);
                ImVec2 a(p0.x + bw - ts.x - 18, p0.y + 7);
                dl->AddRectFilled(a, ImVec2(a.x + ts.x + 10, a.y + ts.y + 4), ui::kCyan, (ts.y + 4) * 0.5f);
                dl->AddText(ImVec2(a.x + 5, a.y + 2), IM_COL32_WHITE, pt);
                proTip(pro::Feature::Export4K);
            }
            ImGui::PopID();
        }
        if (exportPreset_ >= 0 && presets[exportPreset_].rw > 0) {
            const Preset& pr = presets[exportPreset_];
            if (proj_.width * pr.rh != proj_.height * pr.rw) {
                ImGui::TextColored(ImVec4(0.400f, 0.678f, 1.000f, 1), "Your canvas isn't %d:%d.", pr.rw, pr.rh);
                ImGui::SameLine();
                if (ImGui::SmallButton(ICON_MAGIC " Auto reframe it")) {
                    int tw = pr.rw > pr.rh ? 1920 : 1080, th = pr.rw > pr.rh ? 1080 : (int)std::lround(1080.0 * pr.rh / pr.rw) & ~1;
                    autoReframe(tw, th);
                }
            }
        }
        ImGui::Dummy(ImVec2(0, 4));
#ifdef __EMSCRIPTEN__
        ImGui::TextWrapped("Your file downloads to your browser's Downloads folder when it's done. Keep this tab open while exporting.");
        if (false) {
#else
        ImGui::TextDisabled("Save to");
        ImGui::TextWrapped("%s", exportSettings_.path.c_str());
        if (ImGui::Button("Change location...")) {
#endif
            exportOpen_ = false;
            ImGui::CloseCurrentPopup();
            browser_.currentDir = fs::u8path(exportSettings_.path).parent_path().u8string();
            browser_.open(FileBrowser::Mode::ExportVideo, fs::u8path(exportSettings_.path).filename().u8string());
        }
        ImGui::Dummy(ImVec2(0, 4));
        if (proj_.inPoint >= 0 || proj_.outPoint >= 0) {  // In / Out marked: whole project or just that part
            double ra = proj_.inPoint >= 0 ? proj_.inPoint : 0.0, rb = proj_.outPoint >= 0 ? proj_.outPoint : proj_.duration();
            std::string lab = std::string(i18n::tr("In to Out")) + "  (" + timecode(ra, proj_.fps) + " - " + timecode(rb, proj_.fps) + ")";
            const char* opts[] = {"Whole project", lab.c_str()};
            ui::Segmented("##exprange", opts, 2, &exportRange_, 330);
            ImGui::Dummy(ImVec2(0, 2));
        } else exportRange_ = 0;
        ImGui::SetNextItemWidth(330);
        if (!pro::unlocked()) {  // free: 1080p, H.264, processor encoding
            if (exportSettings_.format == ExportFormat::MP4_HEVC) { exportSettings_.format = ExportFormat::MP4_H264; setExt(); }
            exportResIdx_ = std::min(exportResIdx_, 2);
        }
        if (ImGui::BeginCombo("Format", exportFormatName(exportSettings_.format))) {
            for (int i = 0; i < (int)ExportFormat::Count; ++i) {
                bool locked = (ExportFormat)i == ExportFormat::MP4_HEVC && !pro::unlocked();
                std::string lbl = std::string(locked ? ICON_LOCK "  " : "") + exportFormatName((ExportFormat)i) + (locked ? "   PRO" : "");
                if (ImGui::Selectable(lbl.c_str(), (int)exportSettings_.format == i)) {
                    if (locked) proBlocked(pro::Feature::ExportHEVC);
                    else { exportSettings_.format = (ExportFormat)i; exportPreset_ = -1; setExt(); }
                }
                if (locked) proTip(pro::Feature::ExportHEVC);
            }
            ImGui::EndCombo();
        }
        bool audioOnly = exportIsAudio(exportSettings_.format);
        if (!audioOnly) {
            ImGui::SetNextItemWidth(200);
            if (ImGui::BeginCombo("Resolution", resLabels[exportResIdx_])) {
                for (int i = 0; i < 5; ++i) {
                    bool locked = resVals[i] > pro::maxShortSide();
                    std::string lbl = std::string(locked ? ICON_LOCK "  " : "") + resLabels[i] + (locked ? "   PRO" : "");
                    if (ImGui::Selectable(lbl.c_str(), exportResIdx_ == i)) {
                        if (locked) proBlocked(pro::Feature::Export4K);
                        else { exportResIdx_ = i; exportPreset_ = -1; }
                    }
                    if (locked) proTip(pro::Feature::Export4K);
                }
                ImGui::EndCombo();
            }
            if (!pro::unlocked()) { ImGui::SameLine(); ImGui::TextDisabled(ICON_LOCK " 4K: Pro"); proTip(pro::Feature::Export4K); }
            ImGui::SetNextItemWidth(200);
            if (ImGui::Combo("Frame rate", &exportFpsIdx_, fpsLabels, 5)) exportPreset_ = -1;
            ImGui::SetNextItemWidth(200);
            if (ImGui::Combo("Quality", &exportQualityIdx_, qLabels, 3)) exportPreset_ = -1;
#ifndef __EMSCRIPTEN__
            if (exportSettings_.format != ExportFormat::GIF) {
                proCheckbox(ICON_CPU "  Use my graphics card (much faster)", &exportSettings_.hardware, pro::Feature::HardwareEncode);
                if (pro::unlocked() && ImGui::IsItemHovered()) ui::Tip("Uses NVIDIA, AMD or Intel hardware encoding when your PC has it, and falls back to the processor automatically.");
            }
#endif
        }
        int ew, eh;
        exportDimensions(proj_, resVals[exportSettings_.format == ExportFormat::GIF ? std::min(exportResIdx_, 1) : exportResIdx_], ew, eh);
        double dur = proj_.duration();
        double mbps = audioOnly ? (exportSettings_.format == ExportFormat::AudioWAV ? 1.54 : 0.2)
                                : (exportSettings_.format == ExportFormat::GIF ? ew * eh * 15 * 0.5 / 1e6
                                                                               : ew * eh * fpsVals[exportFpsIdx_] * (exportSettings_.format == ExportFormat::MP4_HEVC ? 0.06 : 0.1) *
                                                                                         std::pow(0.88, qVals[exportQualityIdx_] - 20) / 1e6);
        if (audioOnly) ImGui::TextDisabled("%s  -  about %.0f MB", formatTime(dur, false).c_str(), std::max(0.1, mbps * dur / 8));
        else ImGui::TextDisabled("%d x %d  -  %s  -  about %.0f MB", ew, eh, formatTime(dur, false).c_str(), std::max(0.1, mbps * dur / 8));
        ImGui::Dummy(ImVec2(0, 6));
        bool bgBusy = bgJob_.running() || !bgQueue_.empty();
        if (bgBusy) ImGui::TextColored(ImVec4(0.400f, 0.678f, 1.000f, 1), "Wait for background removal to finish (%.0f%%)", bgJob_.progress() * 100);
        ImGui::BeginDisabled(bgBusy);
        bool goExport = ui::GradientButton(ICON_EXPORT "  Export", ImVec2(140, 0));
        ImGui::EndDisabled();
        if (goExport) {
            exportSettings_.shortSide = resVals[exportSettings_.format == ExportFormat::GIF ? std::min(exportResIdx_, 1) : exportResIdx_];
            exportSettings_.fps = exportSettings_.format == ExportFormat::GIF ? 15 : fpsVals[exportFpsIdx_];
            exportSettings_.crf = qVals[exportQualityIdx_];
            exportSettings_.encoderUsed = std::make_shared<std::string>();
            setExt();
            if (playing_) togglePlay();
#ifdef __EMSCRIPTEN__
            {
                std::error_code ec;
                fs::create_directories("/exports", ec);
                std::string name = proj_.name.empty() ? "video" : proj_.name;
                for (char& ch : name) if (ch == '/' || ch == '\\') ch = '_';
                exportSettings_.path = "/exports/" + name + exportFormatExt(exportSettings_.format);
                exportSettings_.preset = "superfast";
                exportSettings_.hardware = false;
                exportDownloaded_ = false;
            }
#endif
            saveSettings();
            exportSettings_.rangeStart = 0;
            exportSettings_.rangeEnd = -1;
            if (exportRange_ == 1) {
                exportSettings_.rangeStart = proj_.inPoint >= 0 ? proj_.inPoint : 0.0;
                exportSettings_.rangeEnd = proj_.outPoint >= 0 ? proj_.outPoint : -1;
            }
            exporter_.start(proj_, exportSettings_);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0))) { exportOpen_ = false; ImGui::CloseCurrentPopup(); }
    }
    ImGui::EndPopup();
}

void Editor::selectFirstClip() {
    Track* t = proj_.mainTrack();
    if (t && !t->clips.empty()) { selClip_ = t->clips.front().id; return; }
    for (auto& tr : proj_.tracks) if (!tr.clips.empty()) { selClip_ = tr.clips.front().id; return; }
}

// ================================================================== pro tools
bool Editor::iconButton(const char* icon, const char* tip, bool enabled, bool active) {
    ImGui::BeginDisabled(!enabled);
    if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.129f, 0.357f, 0.620f, 1));
    bool r = ImGui::Button(icon, ImVec2(ImGui::GetFrameHeight() + 4, 0));
    if (active) ImGui::PopStyleColor();
    ImGui::EndDisabled();
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) ui::Tip(tip);
    return r && enabled;
}

void Editor::startFilmstrip(MediaItem& m) {
    if (!m.hasVideo || m.isImage || m.sticker || m.missing) return;
    m.strip = std::make_shared<Filmstrip>();
#ifdef __EMSCRIPTEN__
    auto b = std::make_unique<FilmstripBuilder>();
    b->begin(m, m.strip);
    stripJobs_.push_back(std::move(b));
#else
    std::thread(computeFilmstrip, m, m.strip).detach();
#endif
}

void Editor::applyXForm(Clip& c, const XForm& x) {
    double local = playhead_ - c.start;
    if (c.keyframes.empty()) {
        c.setBase(x);
    } else {
        double tol = 0.5 / proj_.fps;
        bool found = false;
        for (auto& k : c.keyframes)
            if (std::fabs(k.t - local) <= tol) { k.x = x; found = true; break; }
        if (!found) {
            Keyframe k{std::clamp(local, 0.0, c.duration()), x};
            c.keyframes.insert(std::upper_bound(c.keyframes.begin(), c.keyframes.end(), k,
                                                [](const Keyframe& a, const Keyframe& b) { return a.t < b.t; }), k);
        }
    }
    needRender_ = true;
    modified_ = true;
}

void Editor::toggleKeyframe() {
    Clip* c = selected();
    Track* tr = selectedTrack();
    if (!c || !tr || tr->type == TrackType::Audio) { toast("Select a video, photo, sticker or text clip"); return; }
    double local = playhead_ - c->start;
    if (local < 0 || local > c->duration()) { toast("Move the playhead over the clip to add a keyframe"); return; }
    pushUndo();
    double tol = 0.5 / proj_.fps;
    for (size_t i = 0; i < c->keyframes.size(); ++i)
        if (std::fabs(c->keyframes[i].t - local) <= tol) {
            XForm keep = c->xformAt(local);
            c->keyframes.erase(c->keyframes.begin() + i);
            if (c->keyframes.empty()) c->setBase(keep);
            toast("Keyframe removed");
            dirty();
            return;
        }
    Keyframe k{local, c->xformAt(local)};
    c->keyframes.insert(std::upper_bound(c->keyframes.begin(), c->keyframes.end(), k,
                                         [](const Keyframe& a, const Keyframe& b) { return a.t < b.t; }), k);
    toast(c->keyframes.size() == 1 ? "Keyframe added - move the playhead and change position, scale or opacity"
                                   : "Keyframe added");
    dirty();
}

void Editor::freezeFrame() {
    Clip* c = selected();
    Track* tr = selectedTrack();
    const MediaItem* m = c ? proj_.findMedia(c->mediaId) : nullptr;
    if (!c || !tr || tr->type != TrackType::Video || !m || m->isImage || c->isStill()) { toast("Select a video clip to freeze a frame"); return; }
    if (tr->locked) { toast("Track is locked"); return; }
    double local = playhead_ - c->start;
    if (local < 0.03 || local > c->duration() - 0.03) { toast("Move the playhead inside the clip"); return; }
    pushUndo();
    const double freezeLen = 3.0;
    double src = c->sourceTime(local);
    for (size_t i = 0; i < tr->clips.size(); ++i) {
        if (tr->clips[i].id != c->id) continue;
        Clip a = tr->clips[i], b = tr->clips[i];
        double cut = a.sourceTime(local);
        if (a.reversed) { a.in = cut; b.out = cut; } else { a.out = cut; b.in = cut; }
        a.fadeOut = 0;
        b.id = proj_.newId();
        b.start = playhead_ + freezeLen;
        b.fadeIn = 0;
        b.transition = TransitionType::None;
        a.keyframes.clear(); b.keyframes.clear();
        for (auto& k : c->keyframes) {
            if (k.t <= local) a.keyframes.push_back(k);
            else b.keyframes.push_back({k.t - local, k.x});
        }
        Clip f = a;
        f.id = proj_.newId();
        f.start = playhead_;
        f.in = 0; f.out = freezeLen; f.speed = 1; f.reversed = false; f.freezeAt = src;
        f.keyframes.clear();
        f.setBase(c->xformAt(local));
        f.fadeIn = f.fadeOut = 0;
        f.transition = TransitionType::None;
        f.muted = true;
        // later clips on this track move right to make room
        for (auto& o : tr->clips) if (o.start > c->start + 1e-6) o.start += freezeLen;
        tr->clips[i] = a;
        tr->clips.insert(tr->clips.begin() + i + 1, f);
        tr->clips.insert(tr->clips.begin() + i + 2, b);
        selClip_ = f.id;
        break;
    }
    if (tr->main) proj_.packMainTrack();
    else resolveOverlaps(*tr);
    toast("Freeze frame added (3 s)");
    dirty();
}

void Editor::toggleReverse() {
    Clip* c = selected();
    Track* tr = selectedTrack();
    const MediaItem* m = c ? proj_.findMedia(c->mediaId) : nullptr;
    if (!c || !tr || tr->type == TrackType::Text || !m || m->isImage || c->isStill()) { toast("Select a video or audio clip to reverse"); return; }
    pushUndo();
    c->reversed = !c->reversed;
    toast(c->reversed ? "Clip reversed" : "Reverse removed");
    dirty();
}

// ------------------------------------------------------------------ brand logo
void Editor::drawLogo(ImDrawList* dl, float x, float y, float h) {
    ImVec2 p(x, y);
    if (!logoLoaded_) {
        logoLoaded_ = true;
        std::string path = assetsDir_ + "/logo.png";
        int w = 0, hh = 0;
        if (FILE* f = std::fopen(path.c_str(), "rb")) {  // size from the PNG header
            unsigned char b[24];
            if (std::fread(b, 1, 24, f) == 24) { w = b[16] << 24 | b[17] << 16 | b[18] << 8 | b[19]; hh = b[20] << 24 | b[21] << 16 | b[22] << 8 | b[23]; }
            std::fclose(f);
        }
        VideoDecoder d;
        if (w > 0 && hh > 0 && d.open(path))
            if (const RGBAImage* img = d.frameAt(0, w, hh)) { logoTex_ = makeTexture(img->px.data(), img->w, img->h); logoAspect_ = (float)img->w / img->h; }
    }
    if (logoTex_) {
        dl->AddImage((ImTextureID)(intptr_t)logoTex_, p, ImVec2(p.x + h * logoAspect_, p.y + h));
    } else {  // fallback mark
        dl->AddRectFilled(p, ImVec2(p.x + h, p.y + h), col::accent, h * 0.27f);
        dl->AddTriangleFilled(ImVec2(p.x + h * 0.38f, p.y + h * 0.27f), ImVec2(p.x + h * 0.38f, p.y + h * 0.73f), ImVec2(p.x + h * 0.73f, p.y + h * 0.5f), IM_COL32(10, 20, 25, 255));
    }
}

// ------------------------------------------------------------------ stickers
void Editor::loadStickers() {
    stickersLoaded_ = true;
    std::error_code ec;
    std::vector<std::string> files;
    for (fs::directory_iterator it(fs::u8path(assetsDir_ + "/stickers"), ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".png") files.push_back(it->path().filename().u8string());
    std::sort(files.begin(), files.end());
    for (auto& f : files) {
        VideoDecoder d;
        StickerItem s;
        s.file = f;
        if (d.open(assetsDir_ + "/stickers/" + f))
            if (const RGBAImage* img = d.frameAt(0, 96, 96)) s.tex = makeTexture(img->px.data(), img->w, img->h);
        if (s.tex) stickers_.push_back(s);
    }
}

void Editor::addSticker(const std::string& file) {
    std::string path = assetsDir_ + "/stickers/" + file;
    int mediaId = -1;
    for (auto& m : proj_.media) if (m.path == path) mediaId = m.id;
    if (mediaId < 0) {
        MediaItem m;
        m.id = proj_.newId();
        m.path = path;
        m.sticker = true;
        std::string err;
        if (!probeMedia(m, err)) { toast("Could not load sticker"); return; }
        mediaId = m.id;
        proj_.media.push_back(std::move(m));
    }
    Clip c;
    c.id = proj_.newId();
    c.mediaId = mediaId;
    c.in = 0;
    c.out = 3;
    c.start = playhead_;
    c.scale = 0.3f;
    c.posY = -0.2f;
    pushUndo();
    Track* target = nullptr;
    for (auto& t : proj_.tracks)
        if (isFlexTrack(t) && !t.locked) { claimTrack(proj_, t, TrackType::Video); target = &t; break; }
    for (auto& t : proj_.tracks) {
        if (target) break;
        if (t.type != TrackType::Video || t.main || t.locked) continue;
        bool free = true;
        for (auto& o : t.clips) if (overlaps(c, o)) free = false;
        if (free) { target = &t; break; }
    }
    if (!target) {
        addTrack(TrackType::Video);
        undo_.pop_back();
        for (auto& t : proj_.tracks) if (t.type == TrackType::Video && !t.main && t.clips.empty()) target = &t;
    }
    if (!target) return;
    target->clips.push_back(c);
    selClip_ = c.id;
    dirty();
}

void Editor::drawStickerTab() {
    if (!stickersLoaded_) loadStickers();
    ImGui::TextDisabled("Click a sticker to add it at the playhead");
    if (stickers_.empty()) { ImGui::TextWrapped("No stickers found in the assets folder."); return; }
    const float cell = 62;
    int cols = gridColumns(cell);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < stickers_.size(); ++i) {
        if (i % cols) ImGui::SameLine(0, 8);
        ImGui::PushID((int)i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("st", ImVec2(cell, cell))) addSticker(stickers_[i].file);
        bool h = ImGui::IsItemHovered();
        dl->AddRectFilled(p, ImVec2(p.x + cell, p.y + cell), h ? col::cardHover : col::card, 8);
        float pad = h ? 4 : 8;
        dl->AddImage(texId(stickers_[i].tex), ImVec2(p.x + pad, p.y + pad), ImVec2(p.x + cell - pad, p.y + cell - pad));
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::TextDisabled("Emoji: Noto Emoji (Apache 2.0)");
}

// ------------------------------------------------------------------ effects
void Editor::updateEffectThumbs() {
    Clip* c = selected();
    const MediaItem* m = c ? proj_.findMedia(c->mediaId) : nullptr;
    int key = (m && !m->thumb.empty()) ? m->id : -1;
    if (key == effectThumbFor_ && effectTex_[0]) return;
    effectThumbFor_ = key;
    RGBAImage base;
    if (key >= 0) { base.w = m->thumbW; base.h = m->thumbH; base.px = m->thumb; }
    else {
        base.w = 120; base.h = 68; base.px.resize(base.w * base.h * 4);
        for (int y = 0; y < base.h; ++y)
            for (int x = 0; x < base.w; ++x) {
                uint8_t* p = &base.px[(y * base.w + x) * 4];
                p[0] = (uint8_t)(60 + 180 * x / base.w); p[1] = (uint8_t)(90 + 120 * y / base.h); p[2] = 200; p[3] = 255;
                if (((x / 12) + (y / 12)) % 2 == 0) { p[0] = (uint8_t)(p[0] * 0.7f); p[1] = (uint8_t)(p[1] * 0.7f); }
            }
    }
    for (int i = 0; i < (int)VideoEffect::Count; ++i) {
        Clip tmp;
        tmp.effect = (VideoEffect)i;
        tmp.effectAmount = 0.8f;
        RGBAImage img = base;
        applyClipLook(tmp, img);
        effectTex_[i] = makeTexture(img.px.data(), img.w, img.h, effectTex_[i]);
    }
}

void Editor::drawEffectsTab() {
    Clip* c = selected();
    Track* tr = selectedTrack();
    bool ok = c && tr && tr->type == TrackType::Video;
    updateEffectThumbs();
    {  // adjustment layer: one look for everything underneath
        if (ui::GradientButton(ICON_ADJLAYER "  Add adjustment layer", ImVec2(-1, 34))) addAdjustmentLayer();
        if (ImGui::IsItemHovered()) ui::Tip("Adjustment layer|Adds a layer on top of your timeline. Any filter, effect or colour change you put on it changes every clip underneath, for as long as the layer lasts.");
        ImGui::Spacing();
    }
    if (!ok) ImGui::TextWrapped("Select a video, photo or sticker clip, then pick an effect.");
    else ImGui::TextDisabled("Applies to the selected clip");
    float cw = 100;
    int cols = gridColumns(cw);
    cw = fillWidth(cols);
    float chh = std::min(140.0f, cw * 68 / 120.0f);
    if (c) if (const MediaItem* m = proj_.findMedia(c->mediaId); m && m->thumbW > 0) chh = std::min(140.0f, cw * m->thumbH / (float)m->thumbW);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float t = (float)ImGui::GetTime();
    for (int i = 0; i < (int)VideoEffect::Count; ++i) {
        if (i % cols) ImGui::SameLine(0, 8);
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("fx", ImVec2(cw, chh + 22)) && ok) {
            pushUndo();
            c->effect = (VideoEffect)i;
            dirty();
        }
        bool h = ImGui::IsItemHovered();
        ImVec2 a = p, b(p.x + cw, p.y + chh);
        VideoEffect e = (VideoEffect)i;
        dl->PushClipRect(a, b, true);
        if (e == VideoEffect::Shake) { float jx = 4 * std::sin(t * 31), jy = 3 * std::cos(t * 27); a.x += jx - 4; a.y += jy - 4; b.x += jx + 4; b.y += jy + 4; }
        if (e == VideoEffect::Pulse) { float k = 6 * std::fabs(std::sin(t * 3.1416f)); a.x -= k; a.y -= k; b.x += k; b.y += k; }
        dl->AddImage(texId(effectTex_[i]), a, b);
        dl->PopClipRect();
        bool active = ok && c->effect == e;
        if (active || h) dl->AddRect(p, ImVec2(p.x + cw, p.y + chh), active ? col::accent : col::white, 6, 0, active ? 2.5f : 1);
        const char* n = effectName(e);
        ImVec2 ns = ImGui::CalcTextSize(n);
        dl->AddText(ImVec2(p.x + (cw - ns.x) / 2, p.y + chh + 3), active ? col::accent : col::dim, n);
        ImGui::PopID();
    }
    if (ok && c->effect != VideoEffect::None) {
        ImGui::Dummy(ImVec2(0, 6));
        float v = c->effectAmount * 100;
        ImGui::SetNextItemWidth(-1);
        if (ui::SliderFloat("##fxamt", &v, 0, 100, "Intensity %.0f%%")) { c->effectAmount = v / 100; dirty(); }
        if (ImGui::IsItemActivated()) pushUndo();
    }
}

// ------------------------------------------------------------------ captions
struct CaptionStyle {
    const char* label; float size; int weight; uint32_t color; bool stroke; bool bg; uint32_t bgColor;
    TextAnim anim; bool shadow; WordFx fx; uint32_t hl;
};
// CapCut-style caption templates
static const CaptionStyle kCaptionStyles[] = {
    {"Highlight", 64, 3, IM_COL32(255, 255, 255, 255), true, false, 0, TextAnim::None, true, WordFx::Color, IM_COL32(255, 222, 0, 255)},
    {"Box", 62, 3, IM_COL32(255, 255, 255, 255), false, false, 0, TextAnim::None, true, WordFx::Box, IM_COL32(124, 77, 255, 255)},
    {"Pop", 64, 3, IM_COL32(255, 255, 255, 255), true, false, 0, TextAnim::None, true, WordFx::Scale, IM_COL32(80, 255, 120, 255)},
    {"Karaoke", 62, 3, IM_COL32(255, 255, 255, 255), true, false, 0, TextAnim::None, true, WordFx::Karaoke, IM_COL32(34, 211, 238, 255)},
    {"One word", 84, 3, IM_COL32(255, 230, 0, 255), true, false, 0, TextAnim::None, true, WordFx::OneWord, IM_COL32(255, 230, 0, 255)},
    {"Classic", 58, 1, IM_COL32(255, 255, 255, 255), true, false, 0, TextAnim::None, false, WordFx::None, 0},
    {"Boxed", 52, 2, IM_COL32(255, 255, 255, 255), false, true, IM_COL32(0, 0, 0, 175), TextAnim::None, false, WordFx::None, 0},
    {"Bold yellow", 68, 3, IM_COL32(255, 220, 0, 255), true, false, 0, TextAnim::None, true, WordFx::None, 0},
};
static const int kNumCaptionStyles = (int)(sizeof(kCaptionStyles) / sizeof(kCaptionStyles[0]));

// little live preview of a template, drawn on its card
static void drawCaptionStylePreview(ImDrawList* dl, ImVec2 a, ImVec2 b, const CaptionStyle& st, double t, ImFont* font) {
    const char* words[] = {"Make", "it", "POP"};
    int active = (int)std::fmod(t * 2.2, 3.0);
    float fs = 17;
    float widths[3], total = 0, space = font->CalcTextSizeA(fs, FLT_MAX, 0, " ").x;
    for (int i = 0; i < 3; ++i) { widths[i] = font->CalcTextSizeA(fs, FLT_MAX, 0, words[i]).x; total += widths[i]; }
    total += space * 2;
    float cy = (a.y + b.y) / 2 - fs / 2 - 6;
    if (st.fx == WordFx::OneWord) {
        float big = 24, pop = 0.8f + 0.2f * (float)std::min(1.0, std::fmod(t * 2.2, 1.0) * 4);
        float w = font->CalcTextSizeA(big * pop, FLT_MAX, 0, words[active]).x;
        dl->AddText(font, big * pop, ImVec2((a.x + b.x) / 2 - w / 2 + 1.5f, cy - 3 + 1.5f), IM_COL32(0, 0, 0, 200), words[active]);
        dl->AddText(font, big * pop, ImVec2((a.x + b.x) / 2 - w / 2, cy - 3), st.color, words[active]);
        return;
    }
    if (st.bg) dl->AddRectFilled(ImVec2((a.x + b.x) / 2 - total / 2 - 6, cy - 3), ImVec2((a.x + b.x) / 2 + total / 2 + 6, cy + fs + 3), st.bgColor, 4);
    float x = (a.x + b.x) / 2 - total / 2;
    for (int i = 0; i < 3; ++i) {
        bool on = i == active;
        ImU32 c = st.color;
        float size = fs;
        if (st.fx == WordFx::Color && on) c = st.hl;
        if (st.fx == WordFx::Karaoke && i <= active) c = st.hl;
        if (st.fx == WordFx::Scale && on) { c = st.hl; size = fs * 1.2f; }
        if (st.fx == WordFx::Box && on) dl->AddRectFilled(ImVec2(x - 4, cy - 2), ImVec2(x + widths[i] + 4, cy + fs + 3), st.hl, 5);
        float yy = cy - (size - fs) / 2;
        float xx = x - (font->CalcTextSizeA(size, FLT_MAX, 0, words[i]).x - widths[i]) / 2;
        if (st.stroke || st.shadow) dl->AddText(font, size, ImVec2(xx + 1.5f, yy + 1.5f), IM_COL32(0, 0, 0, 220), words[i]);
        dl->AddText(font, size, ImVec2(xx, yy), c, words[i]);
        x += widths[i] + space;
    }
}

struct CaptionLang { const char* code; const char* name; };
// Language picker: the most used ones first, then every language the model knows.
static const std::vector<std::pair<std::string, std::string>>& captionLangList() {
    static std::vector<std::pair<std::string, std::string>> list;
    if (list.empty()) {
        const char* top[] = {"en", "yo", "ha", "fr", "ar", "pt", "es", "sw"};
        for (auto c : top) list.push_back({c, captionLanguageName(c)});
        list.push_back({"", ""});  // separator
        for (auto& l : captionLanguages()) {
            bool dup = false;
            for (auto c : top) if (l.first == c) dup = true;
            if (!dup) list.push_back(l);
        }
    }
    return list;
}

static bool languageCombo(const char* id, std::string& code, const char* preview) {
    bool changed = false;
    if (ImGui::BeginCombo(id, preview, ImGuiComboFlags_HeightLarge)) {
        for (auto& l : captionLangList()) {
            if (l.first.empty()) { ImGui::Separator(); continue; }
            if (ImGui::Selectable(l.second.c_str(), code == l.first)) { code = l.first; changed = true; }
        }
        ImGui::EndCombo();
    }
    return changed;
}

void Editor::startCaptions() {
    if (!pro::unlocked()) { proBlocked(pro::Feature::AutoCaptions); return; }
    if (proj_.duration() <= 0) { toast("Add a video or audio clip with speech first"); return; }
    if (playing_) togglePlay();
    capOpt_.language = capAuto_ ? "auto" : capLangCode_;
    capDetected_ = DetectedLanguage();
    std::string err;
    Project src = proj_;
    for (auto& t : src.tracks) {
        if (capSource_ == 1 && t.type == TrackType::Audio) t.muted = true;
        if (capSource_ == 2 && t.type == TrackType::Video) t.muted = true;
    }
    if (captionJob_.start(modelPath_, timelineAudio16k(src), capOpt_, err)) { capWasRunning_ = true; std::printf("[captions] started (%s)\n", capOpt_.language.c_str()); }
    else { toast(err); std::printf("[captions] could not start: %s\n", err.c_str()); }
}

static bool isFillerWord(std::string w) {
    std::string o;
    for (char ch : w) if (std::isalpha((unsigned char)ch)) o += (char)std::tolower((unsigned char)ch);
    static const char* fillers[] = {"um", "umm", "uh", "uhh", "uhm", "erm", "er", "hmm", "mm", "mmm", "ah", "ahh", "eh"};
    for (auto f : fillers) if (o == f) return true;
    return false;
}

void Editor::applyCaptions(const std::vector<CaptionSegment>& segsIn) {
    // optional clean-up: remove filler words (keeps the timing of every other word)
    std::vector<CaptionSegment> segs;
    int fillers = 0;
    for (auto s : segsIn) {
        if (capRemoveFillers_ && !s.words.empty()) {
            std::vector<CaptionWord> keep;
            for (auto& w : s.words) { if (isFillerWord(w.text)) ++fillers; else keep.push_back(w); }
            if (keep.empty()) continue;
            if (keep.size() != s.words.size()) {
                s.words = keep;
                s.text.clear();
                for (auto& w : keep) s.text += (s.text.empty() ? "" : " ") + w.text;
                s.t0 = keep.front().t0;
                s.t1 = std::max(s.t1 < keep.back().t1 ? keep.back().t1 : s.t1, keep.back().t1);
            }
        }
        segs.push_back(s);
    }
    if (segs.empty()) { toast("No speech was found in the timeline audio"); return; }
    pushUndo();
    Track* tr = nullptr;
    for (auto& t : proj_.tracks) if (t.type == TrackType::Text && t.name == "Captions") tr = &t;
    if (tr && capReplace_) tr->clips.clear();
    if (!tr) {
        Track t;
        t.id = proj_.newId();
        t.type = TrackType::Text;
        t.name = "Captions";
        proj_.tracks.insert(proj_.tracks.begin(), t);
        tr = &proj_.tracks.front();
    }
    const CaptionStyle& st = kCaptionStyles[std::clamp(capStyle_, 0, kNumCaptionStyles - 1)];
    double prevEnd = 0;
    for (auto& t : tr->clips) prevEnd = std::max(prevEnd, t.end());
    if (capReplace_) prevEnd = 0;
    int added = 0;
    for (size_t si = 0; si < segs.size(); ++si) {
        auto& s = segs[si];
        Clip c;
        c.id = proj_.newId();
        c.caption = true;
        c.text = s.text;
        c.start = std::max(s.t0, prevEnd);
        double end = std::max(s.t1, c.start + 0.3);
        // CapCut keeps a caption up until the next one if the gap is short
        if (si + 1 < segs.size() && segs[si + 1].t0 - end < 0.35) end = std::max(end, segs[si + 1].t0);
        c.in = 0;
        c.out = end - c.start;
        for (auto& w : s.words) c.words.push_back({(float)std::max(0.0, w.t0 - c.start), (float)std::max(0.0, w.t1 - c.start)});
        c.fontSize = st.size;
        c.fontWeight = st.weight;
        c.color = st.color;
        c.stroke = st.stroke;
        c.background = st.bg;
        c.bgColor = st.bgColor;
        c.textAnim = st.anim;
        c.textShadow = st.shadow;
        c.wordFx = st.fx;
        if (st.hl) c.highlightColor = st.hl;
        c.posY = capPosY_;
        bool clash = false;
        for (auto& o : tr->clips) if (overlaps(c, o)) clash = true;
        if (clash) continue;
        tr->clips.push_back(c);
        prevEnd = c.end();
        ++added;
    }
    std::sort(tr->clips.begin(), tr->clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
    std::string msg = "Added " + std::to_string(added) + " captions" + (capDetected_.name.empty() ? "" : " in " + capDetected_.name);
    if (fillers) msg += ", removed " + std::to_string(fillers) + " filler word" + (fillers > 1 ? "s" : "");
    toast(msg);
    capView_ = 1;  // show the list so they can be checked, like CapCut
    dirty();
}

void Editor::exportSrt() {
    std::vector<const Clip*> caps;
    for (auto& t : proj_.tracks)
        for (auto& c : t.clips) if (c.caption || (t.type == TrackType::Text && t.name == "Captions")) caps.push_back(&c);
    std::sort(caps.begin(), caps.end(), [](const Clip* a, const Clip* b) { return a->start < b->start; });
    if (caps.empty()) { toast("No captions to export yet"); return; }
    auto ts = [](double t) {
        int ms = (int)std::lround(t * 1000);
        char b[32];
        std::snprintf(b, sizeof b, "%02d:%02d:%02d,%03d", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
        return std::string(b);
    };
    std::string out;
    for (size_t i = 0; i < caps.size(); ++i)
        out += std::to_string(i + 1) + "\n" + ts(caps[i]->start) + " --> " + ts(caps[i]->end()) + "\n" + caps[i]->text + "\n\n";
    std::string name = proj_.name.empty() ? "captions" : proj_.name;
    for (auto& ch : name) if (std::strchr("\\/:*?\"<>|", ch)) ch = '_';
#ifdef __EMSCRIPTEN__
    std::string path = "/projects/" + name + ".srt";
    std::error_code ec;
    fs::create_directories("/projects", ec);
    std::ofstream(path, std::ios::binary) << out;
    webio::download(path, name + ".srt", "text/plain", false);
    toast("Subtitles (.srt) downloaded");
#else
    fs::path dir = projectPath_.empty() ? fs::u8path(libraryDir()) : fs::u8path(projectPath_).parent_path();
    fs::path path = dir / fs::u8path(name + ".srt");
    std::ofstream f(path, std::ios::binary);
    f << out;
    toast(f ? "Saved subtitles to " + path.filename().u8string() + " (next to your project)" : std::string("Couldn't save the .srt file"));
#endif
}

void Editor::drawCaptionList() {
    Track* tr = nullptr;
    for (auto& t : proj_.tracks) if (t.type == TrackType::Text && t.name == "Captions") tr = &t;
    if (!tr || tr->clips.empty()) {
        ImGui::TextDisabled("No captions yet. Generate them first.");
        if (ImGui::Button("Go to Auto captions")) capView_ = 0;
        return;
    }
    if (iconButton(ICON_DOWNLOAD, "Export subtitles|Save the captions as an .srt file to upload to YouTube, Facebook and other sites.")) exportSrt();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##capsearch", ICON_SEARCH "  Search captions", capSearch_, sizeof capSearch_);
    std::string q = capSearch_;
    for (auto& ch : q) ch = (char)std::tolower((unsigned char)ch);
    ui::Checkbox("Apply style to all captions", &capApplyAll_);
    if (ImGui::CollapsingHeader(ICON_TRANSLATE "  Translate captions")) {
#ifdef __EMSCRIPTEN__
        ImGui::TextDisabled("Translation works in the desktop app.");
#else
        const auto& L = tr::languages();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##tlang", (std::string("Into ") + L[transLang_].name).c_str())) {
            for (int i = 0; i < (int)L.size(); ++i)
                if (ImGui::Selectable(L[i].name, transLang_ == i)) transLang_ = i;
            ImGui::EndCombo();
        }
        ui::Checkbox("Keep the original line too (two-language captions)", &transKeep_);
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##temail", "Your email (optional - raises the free daily limit)", transEmail_, sizeof transEmail_);
        if (transJob_.running()) {
            char pl[48];
            std::snprintf(pl, sizeof pl, "Translating... %.0f%%", transJob_.progress() * 100);
            ImGui::ProgressBar(transJob_.progress(), ImVec2(-1, 14), pl);
        } else if (ui::GradientButton(ICON_TRANSLATE "  Translate all captions", ImVec2(-1, 32))) {
            std::vector<std::string> lines;
            transIds_.clear();
            for (auto& c : tr->clips) { std::string t = c.text; for (auto& ch : t) if (ch == '\n') ch = ' '; lines.push_back(t); transIds_.push_back(c.id); }
            std::string from = capDetected_.code.empty() ? capOpt_.language : capDetected_.code;
            if (capOpt_.translate) from = "en";
            transJob_.start(lines, from, L[transLang_].code, transEmail_, appConfigFile("tmp"));
        }
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("Uses the free MyMemory online translator: the caption text is sent over the internet. Check the result - machine translation makes mistakes.");
        ImGui::PopTextWrapPos();
#endif
    }
    ImGui::TextDisabled("Click a time to jump there. Edit text directly.");
    ImGui::Separator();
    int del = -1, merge = -1;
    ImGui::BeginChild("##caplist", ImVec2(0, 0), ImGuiChildFlags_None);
    for (size_t i = 0; i < tr->clips.size(); ++i) {
        Clip& c = tr->clips[i];
        if (!q.empty()) {
            std::string low = c.text;
            for (auto& ch : low) ch = (char)std::tolower((unsigned char)ch);
            if (low.find(q) == std::string::npos) continue;
        }
        ImGui::PushID(c.id);
        bool now = playhead_ >= c.start && playhead_ < c.end();
        bool sel = selClip_ == c.id;
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        if (now || sel)
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p0.x - 4, p0.y - 2), ImVec2(p0.x + w + 2, p0.y + 52),
                                                      sel ? IM_COL32(36, 130, 238, 40) : IM_COL32(255, 255, 255, 14), 6);
        std::string t = formatTime(c.start, true, proj_.fps);
        ImGui::PushStyleColor(ImGuiCol_Text, now ? kAccent : ImVec4(0.6f, 0.6f, 0.66f, 1));
        if (ImGui::SmallButton(t.c_str())) { seek(c.start + 0.01); selClip_ = c.id; }
        ImGui::PopStyleColor();
        ImGui::SameLine(w - 44);
        if (ImGui::SmallButton(ICON_MORE)) ImGui::OpenPopup("capitem");
        if (ImGui::BeginPopup("capitem")) {
            if (ImGui::MenuItem("Merge with next", nullptr, false, i + 1 < tr->clips.size())) merge = (int)i;
            if (ImGui::MenuItem("Delete")) del = (int)i;
            ImGui::EndPopup();
        }
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##t", &c.text)) dirty();
        if (ImGui::IsItemActivated()) { pushUndo(); selClip_ = c.id; seek(c.start + 0.01); }
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (merge >= 0) {
        pushUndo();
        Clip& a = tr->clips[merge];
        Clip& b = tr->clips[merge + 1];
        double off = b.start - a.start;
        for (auto w : b.words) { w.t0 += (float)off; w.t1 += (float)off; a.words.push_back(w); }
        a.text += " " + b.text;
        a.out = a.in + (b.end() - a.start);
        tr->clips.erase(tr->clips.begin() + merge + 1);
        dirty();
    }
    if (del >= 0) {
        pushUndo();
        if (selClip_ == tr->clips[del].id) selClip_ = -1;
        tr->clips.erase(tr->clips.begin() + del);
        dirty();
    }
}

void Editor::drawCaptionsTab() {
    int nCaps = 0;
    for (auto& t : proj_.tracks) if (t.type == TrackType::Text && t.name == "Captions") nCaps += (int)t.clips.size();
    {  // segmented switch: Auto captions | Edit captions
        float w = (ImGui::GetContentRegionAvail().x - 4) / 2;
        std::string editLbl = "Edit captions" + (nCaps ? " (" + std::to_string(nCaps) + ")" : std::string());
        for (int i = 0; i < 2; ++i) {
            if (i) ImGui::SameLine(0, 4);
            bool on = capView_ == i;
            ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(0.129f, 0.357f, 0.620f, 1) : ImVec4(0.17f, 0.17f, 0.2f, 1));
            if (ImGui::Button(i == 0 ? (pro::unlocked() ? ICON_WAND " Auto captions" : ICON_LOCK " Auto captions  PRO") : editLbl.c_str(), ImVec2(w, 30))) capView_ = i;
            if (i == 0) proTip(pro::Feature::AutoCaptions);
            ImGui::PopStyleColor();
        }
    }
    ImGui::Dummy(ImVec2(0, 4));
    if (capView_ == 1) { drawCaptionList(); return; }
    if (!pro::unlocked()) {  // auto captions are a Pro feature
        ImGui::TextWrapped("Turns the speech in your timeline into captions with word-by-word timing. Runs on this computer - nothing is uploaded.");
        ImGui::Dummy(ImVec2(0, 6));
        ImGui::TextColored(ImVec4(0.400f, 0.678f, 1.000f, 1), "%s", ICON_LOCK "  Auto captions are part of FrameByFrame Pro");
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", pro::built() ? "Unlock Pro in Settings to generate captions. You can still type captions yourself in Edit captions."
                                               : "This free version doesn't include them. You can still type captions yourself in Edit captions.");
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 6));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.55f);
        if (ImGui::Button(ICON_WAND "  Generate captions", ImVec2(-1, 34))) proBlocked(pro::Feature::AutoCaptions);
        ImGui::PopStyleVar();
        proTip(pro::Feature::AutoCaptions);
        if (pro::built() && ui::GradientButton(ICON_UNLOCK "  Unlock Pro", ImVec2(-1, 34))) { settingsOpen_ = true; proFocus_ = true; }
        return;
    }
    ImGui::TextWrapped("Turns the speech in your timeline into captions with word-by-word timing. Runs on this computer - nothing is uploaded.");
    ImGui::Dummy(ImVec2(0, 4));
    if (modelPath_.empty() && !downloader_.running()) modelPath_ = findCaptionModel();

    // ---- model
    if (modelPath_.empty()) {
        ImGui::TextColored(ImVec4(0.349f, 0.651f, 1.000f, 1), "Speech model needed (one-time setup)");
#ifdef __EMSCRIPTEN__
        ImGui::TextWrapped("1. Download a model file (Tiny is best in the browser):");
        if (ImGui::TextLink("ggml-tiny.bin (75 MB)")) webio::openUrl(captionModelUrl("ggml-tiny.bin"));
        ImGui::SameLine();
        if (ImGui::TextLink("ggml-base.bin (142 MB)")) webio::openUrl(captionModelUrl("ggml-base.bin"));
        ImGui::TextDisabled("If the link doesn't open, copy it:");
        static std::string url = captionModelUrl("ggml-tiny.bin");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##url", &url, ImGuiInputTextFlags_ReadOnly);
        ImGui::TextWrapped("2. Load it here. It is remembered in this browser.");
        if (accentButton(ICON_IMPORT "  Load model file", ImVec2(-1, 0))) webio::openPicker(webio::ModelFile);
#else
        if (downloader_.running()) {
            ImGui::TextWrapped("Downloading %s ...", fs::u8path(downloader_.dest()).filename().u8string().c_str());
            float k = (float)std::fmod(ImGui::GetTime(), 1.0);
            ImGui::ProgressBar(k, ImVec2(-1, 6), "");
        } else {
            for (auto& m : captionModels()) {
                std::string label = std::string(ICON_DOWNLOAD "  ") + m.label + " (" + m.size + ")";
                if (ImGui::Button(label.c_str(), ImVec2(-1, 0)))
                    downloader_.start(captionModelUrl(m.id), (fs::u8path(captionModelDir()) / m.id).u8string());
            }
            if (ImGui::Button(ICON_OPEN "  I already have a model file...", ImVec2(-1, 0))) browser_.open(FileBrowser::Mode::ModelFile);
        }
#endif
        return;
    }
    ImGui::TextColored(kAccent, ICON_CHECK);
    ImGui::SameLine();
    ImGui::TextDisabled("Model: %s", fs::u8path(modelPath_).filename().u8string().c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Change")) {
#ifdef __EMSCRIPTEN__
        webio::openPicker(webio::ModelFile);
#else
        browser_.open(FileBrowser::Mode::ModelFile);
#endif
    }
    ImGui::Dummy(ImVec2(0, 4));

    // ---- options
    ImGui::BeginDisabled(captionJob_.running());
    ImGui::TextDisabled("Spoken language");
    ui::Checkbox("Auto-detect language", &capAuto_);
    if (ImGui::IsItemHovered()) ui::Tip("FrameByFrame listens to the parts of your video with the most speech and works out the language by itself. Recommended.");
    if (capAuto_) {
        ImGui::Indent(22);
        ui::Checkbox("Speakers switch languages", &capOpt_.mixedLanguages);
        if (ImGui::IsItemHovered()) ui::Tip("Turn on if people mix languages (e.g. English and Yoruba). The language is detected again for every 30 seconds.");
        ImGui::Unindent(22);
    } else {
        ImGui::SetNextItemWidth(-1);
        languageCombo("##lang", capLangCode_, captionLanguageName(capLangCode_).c_str());
    }
    ImGui::TextDisabled("Recognize from");
    {
        const char* srcs[] = {"All audio", "Video clips only", "Audio tracks only"};
        ImGui::SetNextItemWidth(-1);
        ImGui::Combo("##capsrc", &capSource_, srcs, 3);
        if (ImGui::IsItemHovered()) ui::Tip("Pick 'Video clips only' when there is background music, or 'Audio tracks only' for a separate voice-over.");
    }
    ui::Checkbox("Remove filler words (um, uh)", &capRemoveFillers_);
    ui::Checkbox("Translate captions into English", &capOpt_.translate);
    ImGui::TextDisabled("Template");
    {
        float avail = ImGui::GetContentRegionAvail().x;
        float cwid = (avail - 6) / 2, chgt = 64;
        double t = ImGui::GetTime();
        for (int i = 0; i < kNumCaptionStyles; ++i) {
            if (i % 2) ImGui::SameLine(0, 6);
            ImGui::PushID(i);
            ImVec2 a0 = ImGui::GetCursorScreenPos();
            bool click = ImGui::InvisibleButton("tpl", ImVec2(cwid, chgt));
            bool hov = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 b0(a0.x + cwid, a0.y + chgt);
            dl->AddRectFilled(a0, b0, IM_COL32(32, 49, 70, 255));
            drawCaptionStylePreview(dl, a0, ImVec2(b0.x, b0.y - 12), kCaptionStyles[i], t, fonts_.bold ? fonts_.bold : ImGui::GetFont());
            dl->AddText(ImVec2(a0.x + 8, b0.y - 18), IM_COL32(200, 200, 210, 255), kCaptionStyles[i].label);
            ImU32 border = capStyle_ == i ? IM_COL32(36, 130, 238, 255) : hov ? IM_COL32(120, 120, 140, 255) : IM_COL32(60, 60, 72, 255);
            dl->AddRect(a0, b0, border, 8, 0, capStyle_ == i ? 2.0f : 1.0f);
            if (click) capStyle_ = i;
            ImGui::PopID();
        }
    }
    float pct = capPosY_ * 100;
    ImGui::SetNextItemWidth(-1);
    if (ui::SliderFloat("##cappos", &pct, -90, 90, "Height on screen %.0f%%")) capPosY_ = pct / 100;
    ImGui::SetNextItemWidth(-1);
    ui::SliderInt("##capmax", &capOpt_.maxChars, 12, 60, "Max %d characters per line");
    ui::Checkbox("Replace previous captions", &capReplace_);
    ImGui::EndDisabled();
    ImGui::Dummy(ImVec2(0, 6));

    if (captionJob_.running()) {
        DetectedLanguage d = captionJob_.detected();
        char pl[96];
        if (d.code.empty() && capAuto_ && !capOpt_.mixedLanguages) std::snprintf(pl, sizeof pl, "Detecting language...");
        else std::snprintf(pl, sizeof pl, "Listening (%s)... %.0f%%", d.name.empty() ? "auto" : d.name.c_str(), captionJob_.progress() * 100);
        ImGui::ProgressBar(captionJob_.progress(), ImVec2(-1, 0), pl);
        if (ImGui::Button("Cancel", ImVec2(-1, 0))) captionJob_.cancel();
    } else {
        if (accentButton(ICON_WAND "  Generate captions", ImVec2(-1, 40))) startCaptions();
        if (!capDetected_.code.empty()) {  // what was found last time, with a quick fix
            ImGui::Dummy(ImVec2(0, 4));
            ImGui::TextColored(kAccent, ICON_CHECK);
            ImGui::SameLine();
            if (capDetected_.confidence < 0.999f)
                ImGui::Text("Detected: %s (%.0f%% sure)", capDetected_.name.c_str(), capDetected_.confidence * 100);
            else
                ImGui::Text("Language: %s", capDetected_.name.c_str());
            if (!capDetected_.others.empty()) {
                std::string also;
                for (auto& o : capDetected_.others) also += (also.empty() ? "" : ", ") + o;
                ImGui::TextDisabled("Also heard: %s", also.c_str());
            }
            if (capDetected_.confidence < 0.6f) ImGui::TextColored(ImVec4(0.349f, 0.651f, 1.000f, 1), "Not very sure - check the captions.");
            ImGui::TextDisabled("Wrong language? Pick the right one to redo:");
            ImGui::SetNextItemWidth(-1);
            std::string pick = capDetected_.code;
            if (languageCombo("##fixlang", pick, "Choose language...") && pick != capDetected_.code) {
                capAuto_ = false;
                capLangCode_ = pick;
                capReplace_ = true;
                startCaptions();
            }
        }
    }
#ifdef __EMSCRIPTEN__
    ImGui::TextDisabled("In the browser this takes roughly as long as the video.");
#endif
}

// ================================================================== home screen & project library
void Editor::freeLibraryTextures() {
    for (auto& p : library_) freeTexture(p.tex);
}

void Editor::refreshLibrary() {
    freeLibraryTextures();
    library_ = scanLibrary();
    for (auto& p : library_)
        if (!p.thumb.empty()) p.tex = makeTexture(p.thumb.data(), p.thumbW, p.thumbH);
    libraryLoaded_ = true;
}

void Editor::makeProjectThumb(std::vector<uint8_t>& rgba, int& w, int& h) {
    double ar = proj_.width / (double)std::max(1, proj_.height);
    w = 320;
    h = (int)std::lround(320 / ar);
    if (h > 180) { h = 180; w = (int)std::lround(180 * ar); }
    w = std::max(16, w & ~1);
    h = std::max(16, h & ~1);
    double t = std::min(1.0, proj_.duration() * 0.25);
    thumbComp_.render(proj_, t, w, h, rgba);
}

void Editor::autosave(bool force) {
    lastAutosave_ = ImGui::GetTime();
    bool hasContent = false;
    for (auto& t : proj_.tracks) if (!t.clips.empty()) hasContent = true;
    if (projectPath_.empty()) {
        if (!hasContent) return;  // don't litter the library with empty projects
        projectPath_ = uniqueProjectPath(proj_.name);
    }
    if (!modified_ && !force) return;
    std::string err;
    if (!writeProject(projectPath_, err)) { toast("Autosave failed: " + err); return; }
    librarySync();
    modified_ = false;
    lastSavedAt_ = std::max(0.001, ImGui::GetTime());
}

bool Editor::writeProject(const std::string& path, std::string& err) {
    if (proj_.projectId.empty()) proj_.projectId = fbf::newProjectId();
    if (proj_.created == 0) proj_.created = (int64_t)std::time(nullptr);
    for (auto& m : proj_.media) {  // fingerprints let the project find its media again if files move
        if (m.sticker || m.missing || !m.fingerprint.empty()) continue;
        m.fingerprint = fbf::fingerprint(m.path, &m.fileSize);
    }
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    if (proj_.duration() > 0) makeProjectThumb(px, w, h);
    keepVersion(path);
    fbf::SaveOptions so;
    so.thumb = &px; so.thumbW = w; so.thumbH = h;
    return fbf::save(proj_, path, so, err);
}

void Editor::startPackage(const std::string& path) {
    if (packState_ == 1) { toast("Already packaging a project"); return; }
    if (packThread_.joinable()) packThread_.join();
    for (auto& m : proj_.media)
        if (!m.sticker && m.missing) { toast("Can't package: \"" + m.name + "\" is missing. Re-link it first."); return; }
    for (auto& m : proj_.media)
        if (!m.sticker && m.fingerprint.empty()) m.fingerprint = fbf::fingerprint(m.path, &m.fileSize);
    if (proj_.projectId.empty()) proj_.projectId = fbf::newProjectId();
    auto px = std::make_shared<std::vector<uint8_t>>();
    int w = 0, h = 0;
    makeProjectThumb(*px, w, h);
    auto copy = std::make_shared<Project>(proj_);
    packPath_ = path;
    packErr_.clear();
    packProgress_ = 0;
    packCancel_ = false;
    packState_ = 1;
    auto job = [this, copy, px, w, h, path]() {
        fbf::SaveOptions so;
        so.thumb = px.get(); so.thumbW = w; so.thumbH = h;
        so.package = true;
        so.progress = [this](float f) { packProgress_ = f; };
        so.cancel = &packCancel_;
        std::string err;
        bool ok = fbf::save(*copy, path, so, err);
        packErr_ = err;
        packState_ = ok ? 2 : 3;
    };
#ifdef __EMSCRIPTEN__
    job();
#else
    packThread_ = std::thread(job);
#endif
}

void Editor::drawPackageDialog() {
    int st = packState_;
    if (st == 1 && !ImGui::IsPopupOpen("Packaging project")) ImGui::OpenPopup("Packaging project");
    if (ImGui::BeginPopupModal("Packaging project", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::Text("Putting your project and all its media into one file...");
        ImGui::TextDisabled("%s", fs::u8path(packPath_).filename().u8string().c_str());
        ImGui::ProgressBar(packProgress_, ImVec2(380, 0));
        if (ImGui::Button("Cancel", ImVec2(120, 0))) packCancel_ = true;
        if (packState_ != 1) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (st == 2 || st == 3) {
        if (packThread_.joinable()) packThread_.join();
        if (st == 2) {
            addRecent(packPath_);
            std::error_code ec;
            double mb = (double)fs::file_size(fs::u8path(packPath_), ec) / (1024.0 * 1024.0);
            char b[128];
            std::snprintf(b, sizeof b, "Packaged (%.1f MB) - this one file opens on any PC with FrameByFrame", mb);
            toast(b);
        } else if (packErr_ != "Cancelled.") toast("Packaging failed: " + packErr_);
        else toast("Packaging cancelled");
        packState_ = 0;
    }
}

void Editor::drawVersionsDialog() {
    if (versionsIdx_ >= 0 && !ImGui::IsPopupOpen("Version history")) ImGui::OpenPopup("Version history");
    ImGui::SetNextWindowSize(ImVec2(460, 0));
    if (ImGui::BeginPopupModal("Version history", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        bool valid = versionsIdx_ >= 0 && versionsIdx_ < (int)library_.size();
        if (valid) ImGui::Text("Earlier saves of \"%s\"", library_[versionsIdx_].name.c_str());
        ImGui::TextDisabled("FrameByFrame keeps a copy every few minutes while you work.");
        ImGui::Separator();
        if (versions_.empty()) ImGui::TextDisabled("No earlier versions yet - keep editing and they'll show up here.");
        for (size_t i = 0; i < versions_.size(); ++i) {
            auto& v = versions_[i];
            ImGui::PushID((int)i);
            std::string label = timeAgo(v.saved);
            if (label.rfind("Edited ", 0) == 0) label = "Saved " + label.substr(7);
            ImGui::Text("%s", label.c_str());
            ImGui::SameLine(240);
            ImGui::TextDisabled("%d clips, %.0fs", v.clips, v.duration);
            ImGui::SameLine(360);
            if (ImGui::SmallButton("Restore") && valid) {
                if (restoreVersion(library_[versionsIdx_].path, v.path)) toast("Restored - your previous state was kept in the history too");
                else toast("Couldn't restore that version");
                versionsIdx_ = -1;
                libraryLoaded_ = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
        ImGui::Separator();
        if (ImGui::Button("Close", ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { versionsIdx_ = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}

void Editor::goHome() {
    if (playing_) togglePlay();
    autosave(true);
    newProject();
    showHome_ = true;
    refreshLibrary();
}

// ================================================================== templates
struct TemplateDef { const char* name; const char* sub; int w, h; ImU32 c0, c1; const char* bg; };
static const TemplateDef kTemplates[] = {
    {"Birthday wishes", "9:16  -  party, music", 1080, 1920, IM_COL32(255, 95, 160, 255), IM_COL32(110, 60, 230, 255), "birthday"},
    {"Product promo", "9:16  -  new drop", 1080, 1920, IM_COL32(12, 18, 40, 255), IM_COL32(10, 120, 140, 255), "promo"},
    {"Vlog intro", "16:9  -  title + whoosh", 1920, 1080, IM_COL32(255, 150, 60, 255), IM_COL32(200, 50, 120, 255), "vlog"},
    {"Quote card", "9:16  -  calm, typewriter", 1080, 1920, IM_COL32(238, 228, 210, 255), IM_COL32(170, 195, 170, 255), "quote"},
    {"Countdown 3-2-1", "16:9  -  numbers + sounds", 1920, 1080, IM_COL32(10, 20, 70, 255), IM_COL32(40, 10, 90, 255), "countdown"},
    {"Big sale", "9:16  -  shop / event", 1080, 1920, IM_COL32(230, 30, 60, 255), IM_COL32(255, 140, 30, 255), "sale"},
};
static const int kNumTemplates = (int)(sizeof(kTemplates) / sizeof(kTemplates[0]));

void Editor::applyTemplate(int ti) {
    const TemplateDef& T = kTemplates[std::clamp(ti, 0, kNumTemplates - 1)];
    autosave(true);
    startNewProject(T.w, T.h);
    proj_.name = T.name;
    // background picture on the Main track
    double dur = ti == 4 ? 5.0 : ti == 3 ? 7.0 : 6.0;
    int mainIdx = -1, audioIdx = -1;
    for (size_t i = 0; i < proj_.tracks.size(); ++i) { if (proj_.tracks[i].main) mainIdx = (int)i; }
    int bg = importOne(assetsDir_ + "/templates/" + T.bg + ".jpg");
    if (bg >= 0 && mainIdx >= 0) {
        addMediaToTimeline(bg, mainIdx, 0, false);
        if (!proj_.tracks[mainIdx].clips.empty()) {
            Clip& c = proj_.tracks[mainIdx].clips.back();
            c.out = c.in + dur;
            c.keyframes.clear();
            Keyframe a; a.t = 0; a.x = c.base(); a.x.scale = 1.0f; a.ease = Ease::Linear;
            Keyframe b; b.t = dur; b.x = c.base(); b.x.scale = 1.08f;  // slow push-in
            c.keyframes = {a, b};
        }
    }
    (void)audioIdx;
    // text helper: each text gets a free text track
    auto text = [&](const char* s, double at, double len, float size, int weight, uint32_t color, TextAnim anim, float posY, bool stroke = false,
                    bool bgBox = false, uint32_t bgCol = 0xC0000000) {
        Clip c;
        c.id = proj_.newId();
        c.text = s; c.start = at; c.in = 0; c.out = len;
        c.fontSize = size; c.fontWeight = weight; c.color = color; c.stroke = stroke; c.strokeColor = 0xFF000000;
        c.textAnim = anim; c.posY = posY; c.background = bgBox; c.bgColor = bgCol; c.textShadow = !stroke && !bgBox;
        c.fadeOut = 0.3f;
        Track* target = nullptr;
        for (auto& t : proj_.tracks) {
            if (t.type != TrackType::Text) continue;
            bool free = true;
            for (auto& o : t.clips) if (o.start < c.end() && o.end() > c.start) free = false;
            if (free) { target = &t; break; }
        }
        if (!target) { int idx = insertTrack(TrackType::Text, 0); target = &proj_.tracks[idx]; }
        target->clips.push_back(c);
    };
    auto sticker = [&](const char* file, double at, double len, float x, float y, float sc) {
        playhead_ = at;
        addSticker(file);
        if (Clip* c = selected()) { c->posX = x; c->posY = y; c->scale = sc; c->out = c->in + len; c->textAnim = TextAnim::None; c->fadeIn = 0.25f; }
    };
    auto sfxAt = [&](const char* name, double at) { playhead_ = at; addLibrarySound(assetsDir_ + "/sounds/sfx/" + name + ".m4a", false); };
    const uint32_t white = 0xFFFFFFFF;
    switch (ti) {
        case 0:
            text("Happy\nBirthday!", 0.3, 5.4, 150, 3, white, TextAnim::Pop, -0.1f, true);
            text("Add the name here", 1.6, 4.1, 64, 1, 0xFFE6F0FF, TextAnim::SlideUp, 0.25f);
            sticker("emoji_u1f381.png", 0.8, 5.0, -0.45f, 0.55f, 0.28f);
            sticker("emoji_u1f389.png", 1.1, 4.7, 0.45f, -0.55f, 0.28f);
            sfxAt("Pop", 0.3);
            break;
        case 1:
            text("NEW DROP", 0.2, 5.6, 130, 3, 0xFFEEDD22, TextAnim::SlideUp, -0.35f);
            text("Your product name", 1.0, 4.8, 72, 2, white, TextAnim::Pop, 0.05f, false, true, 0xC0201810);
            text("Shop now - link in bio", 2.2, 3.6, 52, 1, 0xFFFFE6A0, TextAnim::Typewriter, 0.45f);
            sfxAt("Whoosh", 0.15);
            break;
        case 2:
            text("MY VLOG", 0.6, 5.2, 170, 3, white, TextAnim::Pop, -0.08f, true);
            text("Episode 1", 1.4, 4.4, 64, 1, 0xFFE0F0FF, TextAnim::SlideUp, 0.22f);
            sfxAt("Riser", 0.0);
            sfxAt("Boom", 0.6);
            break;
        case 3:
            text("\"Every moment has a story.\"", 0.4, 6.4, 78, 2, 0xFF303A33, TextAnim::Typewriter, -0.05f);
            text("- FrameByFrame", 2.6, 4.2, 50, 1, 0xFF556055, TextAnim::SlideUp, 0.2f);
            break;
        case 4:
            for (int k = 0; k < 3; ++k) {
                char num[2] = {(char)('3' - k), 0};
                text(num, k * 1.0, 0.95, 320, 3, white, TextAnim::Pop, 0.0f, true);
                sfxAt("Ding", k * 1.0);
            }
            text("GO!", 3.0, 2.0, 300, 3, 0xFF22EEFF, TextAnim::Pop, 0.0f, true);
            sfxAt("Boom", 3.0);
            break;
        case 5:
            text("BIG SALE", 0.2, 5.6, 160, 3, white, TextAnim::Pop, -0.3f, true);
            text("50% OFF", 0.9, 4.9, 130, 3, 0xFF20E8FF, TextAnim::Bounce, 0.02f, true);
            text("This weekend only", 1.8, 4.0, 58, 1, white, TextAnim::SlideUp, 0.33f, false, true, 0xB0000000);
            sticker("emoji_u1f525.png", 1.2, 4.6, 0.42f, -0.55f, 0.3f);
            sfxAt("Coins", 0.9);
            break;
    }
    static const char* music[] = {"Upbeat pop", "Bright corporate", "Chill lo-fi", "Chill lo-fi", "Cinematic rise", "Afro groove"};
    addLibrarySound(assetsDir_ + "/sounds/music/" + music[ti] + ".m4a", true);
    undo_.clear();
    redo_.clear();
    playhead_ = 0;
    selClip_ = -1;
    dirty();
    needRender_ = true;
    toast("Template ready - change the words, and drop your own videos on the Main track");
}

void Editor::startNewProject(int w, int h) {
    newProject();
    if (w > 0 && h > 0) { proj_.width = w; proj_.height = h; }
    showHome_ = false;
    lastSavedAt_ = 0;
}

void Editor::drawHome() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float W = vp->Size.x, H = vp->Size.y, X = vp->Pos.x, Y = vp->Pos.y;
    if (!libraryLoaded_ && libraryReady()) refreshLibrary();
    // everything on this screen grows with the text size (Windows display scaling 125% / 150% ...)
    const float S = std::max(1.0f, ImGui::GetFontSize() / 15.0f);
    // draw text that never spills out of maxW: shrinks it, and as a last resort ends it with "..."
    auto fitText = [](ImDrawList* d, ImFont* f, float size, ImVec2 pos, ImU32 c, const char* text, float maxW, bool center = false) {
        float w = f->CalcTextSizeA(size, FLT_MAX, 0, text).x;
        if (w > maxW && w > 0) {
            float k = std::max(0.72f, maxW / w);
            size *= k;
            w *= k;
        }
        std::string t = text;
        if (w > maxW) {
            while (t.size() > 1 && f->CalcTextSizeA(size, FLT_MAX, 0, (t + "...").c_str()).x > maxW) {
                t.pop_back();
                while (!t.empty() && ((unsigned char)t.back() & 0xC0) == 0x80) t.pop_back();  // whole UTF-8 letters only
            }
            t += "...";
            w = f->CalcTextSizeA(size, FLT_MAX, 0, t.c_str()).x;
        }
        d->AddText(f, size, ImVec2(center ? pos.x - w / 2 : pos.x, pos.y), c, t.c_str());
    };

    // ---- sidebar
    const float sideW = std::min(W * 0.22f, 220 * S);
    beginPanel("##homeside", X, Y, sideW, H, col::panelDark);
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        p.y += 8;
        drawLogo(dl, p.x + 4, p.y - 2, 38 * S);
        if (fonts_.bold) ImGui::PushFont(fonts_.bold);
        {
            ImFont* f = ImGui::GetFont();
            float fs = ImGui::GetFontSize() * 1.15f, x = p.x + 52 * S;
            float wordW = 0;
            for (const char* part : {"Frame", "By", "Frame"}) wordW += f->CalcTextSizeA(fs, FLT_MAX, 0, part).x;
            float room = sideW - 52 * S - 20;
            if (wordW > room) fs *= room / wordW;
            const char* parts[3] = {"Frame", "By", "Frame"};
            ImU32 cols[3] = {col::white, IM_COL32(92, 168, 255, 255), col::white};
            for (int i = 0; i < 3; ++i) {
                dl->AddText(f, fs, ImVec2(x, p.y + 6), cols[i], parts[i]);
                x += f->CalcTextSizeA(fs, FLT_MAX, 0, parts[i]).x;
            }
        }
        if (fonts_.bold) ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 62 * S));
        auto navItem = [&](const char* icon, const char* label, bool active) {
            ImVec2 a = ImGui::GetCursorScreenPos();
            float wdt = ImGui::GetContentRegionAvail().x, nh = 40 * S;
            bool clicked = ImGui::InvisibleButton(label, ImVec2(wdt, nh));
            bool h = ImGui::IsItemHovered();
            if (active || h) dl->AddRectFilled(a, ImVec2(a.x + wdt, a.y + nh), active ? IM_COL32(36, 130, 238, 34) : IM_COL32(255, 255, 255, 12), 8);
            float ty = a.y + (nh - ImGui::GetFontSize()) / 2;
            dl->AddText(ImVec2(a.x + 14, ty), active ? col::accent : col::white, icon);
            fitText(dl, ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(a.x + 18 + 26 * S, ty), active ? col::accent : col::white, i18n::tr(label), wdt - 26 - 26 * S);
            if (h) ui::Tip(i18n::tr(label));
            return clicked;
        };
        navItem(ICON_HOME, "Home", true);
        if (navItem(ICON_OPEN, "Open project file...", false)) openProjectDialog();
        if (navItem(ICON_IMPORT, "Import media", false)) { startNewProject(0, 0); openImportDialog(); }
        {  // open-source edition: "get the main app" card above the projects folder
            const float cardW = sideW - 28 * S, cardH = 200 * S;  // cardH: room it needs, roughly
            const float y = H - 104 * S - cardH - 10 * S;
            if (y > ImGui::GetCursorPosY() + 12 * S) {
                ImGui::SetCursorPos(ImVec2(14 * S, y));
                drawMainAppPromo(cardW);
            }
        }
        ImGui::SetCursorPosY(H - 104 * S);
        ImGui::Separator();
#ifdef __EMSCRIPTEN__
        ImGui::TextWrapped("Projects are saved in this browser. Media files need re-importing when you reopen a project.");
#else
        ImGui::TextDisabled("%s", i18n::tr("Projects folder"));
        {  // the path on one line, shortened from the left when it's long
            ImVec2 pp = ImGui::GetCursorScreenPos();
            float aw = ImGui::GetContentRegionAvail().x;
            std::string path = libraryDir();
            ImFont* f = ImGui::GetFont();
            float fs = ImGui::GetFontSize() * 0.9f;
            bool cut = false;
            while (path.size() > 4 && f->CalcTextSizeA(fs, FLT_MAX, 0, ((cut ? "..." : "") + path).c_str()).x > aw) {
                path.erase(0, 1);
                while (!path.empty() && ((unsigned char)path[0] & 0xC0) == 0x80) path.erase(0, 1);
                cut = true;
            }
            dl->AddText(f, fs, pp, col::dim, ((cut ? "..." : "") + path).c_str());
            ImGui::Dummy(ImVec2(aw, fs + 4));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", libraryDir().c_str());
        }
        if (ImGui::SmallButton((std::string(ICON_FOLDER " ") + i18n::tr("Open folder")).c_str())) {
            std::string url = "file:///" + libraryDir();
            for (char& c : url) if (c == '\\') c = '/';
            std::string enc;
            for (char c : url) enc += c == ' ' ? std::string("%20") : std::string(1, c);
            SDL_OpenURL(enc.c_str());
        }
#endif
    }
    ImGui::End();

    // ---- main area
    beginPanel("##home", X + sideW, Y, W - sideW, H, IM_COL32(22, 22, 26, 255));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float padX = 40 * std::min(S, 1.2f);
    ImGui::SetCursorPos(ImVec2(padX, 34 * S));
    if (fonts_.title) ImGui::PushFont(fonts_.title);
    ImGui::TextUnformatted(i18n::tr(library_.empty() ? "Welcome to FrameByFrame" : "Welcome back"));
    if (fonts_.title) ImGui::PopFont();
    ImGui::SetCursorPosX(padX);
    ImGui::TextDisabled("%s", i18n::tr("Start something new, or pick up where you left off."));
    ImGui::Dummy(ImVec2(0, 14 * S));

    // ---- start cards
    struct Start { const char* label; const char* sub; int w, h; };
    static const Start starts[] = {
        {"9:16", "TikTok / Reels / Shorts", 1080, 1920},
        {"16:9", "YouTube / widescreen", 1920, 1080},
        {"1:1", "Square post", 1080, 1080},
        {"4:5", "Portrait post", 1080, 1350},
    };
    ImGui::SetCursorPosX(padX);
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        // five cards share the row: the big one is 1.6x a small one
        const float rowW = ImGui::GetWindowWidth() - padX * 2, gapC = 14 * S;
        const float cw = std::clamp((rowW - gapC * 4) / 5.6f, 70.0f * S, 190.0f * S);
        const float bigW = cw * 1.6f, ch = 150 * S;
        if (ImGui::InvisibleButton("##newbig", ImVec2(bigW, ch))) startNewProject(0, 0);
        bool h = ImGui::IsItemHovered();
        dl->AddRectFilled(p, ImVec2(p.x + bigW, p.y + ch), h ? IM_COL32(52, 142, 245, 255) : IM_COL32(36, 130, 238, 255), 12);
        if (h) dl->AddRect(p, ImVec2(p.x + bigW, p.y + ch), col::white, 12, 0, 2);
        dl->AddCircleFilled(ImVec2(p.x + 44 * S, p.y + 50 * S), 24 * S, IM_COL32(255, 255, 255, 60));
        dl->AddLine(ImVec2(p.x + 34 * S, p.y + 50 * S), ImVec2(p.x + 54 * S, p.y + 50 * S), col::white, 3 * S);
        dl->AddLine(ImVec2(p.x + 44 * S, p.y + 40 * S), ImVec2(p.x + 44 * S, p.y + 60 * S), col::white, 3 * S);
        ImFont* bf = fonts_.bold ? fonts_.bold : ImGui::GetFont();
        const float inner = bigW - 22 * S - 14 * S;  // text room inside the big card
        fitText(dl, bf, bf->FontSize * 1.25f, ImVec2(p.x + 22 * S, p.y + 86 * S), col::white, i18n::tr("New project"), inner);
        fitText(dl, ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + 22 * S, p.y + 116 * S), IM_COL32(230, 250, 255, 220), i18n::tr("Canvas matches your first clip"), inner);
        if (h) ui::Tip("New project|Starts an empty project. Its size follows the first video or photo you add.");
        for (int i = 0; i < 4; ++i) {
            ImGui::SameLine(0, gapC);
            ImVec2 q = ImGui::GetCursorScreenPos();
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("##start", ImVec2(cw, ch))) startNewProject(starts[i].w, starts[i].h);
            bool hh = ImGui::IsItemHovered();
            ImGui::PopID();
            dl->AddRectFilled(q, ImVec2(q.x + cw, q.y + ch), hh ? col::cardHover : col::card, 12);
            if (hh) dl->AddRect(q, ImVec2(q.x + cw, q.y + ch), col::accent, 12, 0, 1.5f);
            float ar = starts[i].w / (float)starts[i].h;
            float sh = 62 * S, sw = sh * ar;
            if (sw > 90 * S) { sw = 90 * S; sh = sw / ar; }
            ImVec2 c(q.x + cw / 2, q.y + 50 * S);
            dl->AddRect(ImVec2(c.x - sw / 2, c.y - sh / 2), ImVec2(c.x + sw / 2, c.y + sh / 2), hh ? col::accent : col::white, 6, 0, 2);
            fitText(dl, bf, bf->FontSize, ImVec2(q.x + cw / 2, q.y + 92 * S), col::white, starts[i].label, cw - 16, true);
            fitText(dl, ImGui::GetFont(), ImGui::GetFontSize() * 0.95f, ImVec2(q.x + cw / 2, q.y + 116 * S), col::dim, i18n::tr(starts[i].sub), cw - 16, true);
            if (hh) ui::Tip((std::string(starts[i].label) + "|" + i18n::tr(starts[i].sub)).c_str());
        }
    }
    ImGui::Dummy(ImVec2(0, 18 * S));
    // ---- templates
    ImGui::SetCursorPosX(padX);
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted(i18n::tr("Start from a template"));
    if (fonts_.bold) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::SetCursorPosX(padX);
    {
        float availW = ImGui::GetWindowWidth() - padX * 2;
        float gap = 12 * S, tw = std::min(190.0f * S, (availW - gap * (kNumTemplates - 1)) / kNumTemplates), th = 96 * S;
        ImFont* bf = fonts_.bold ? fonts_.bold : ImGui::GetFont();
        for (int i = 0; i < kNumTemplates; ++i) {
            if (i) ImGui::SameLine(0, gap);
            ImVec2 q = ImGui::GetCursorScreenPos();
            ImGui::PushID(i + 300);
            bool click = ImGui::InvisibleButton("##tpl", ImVec2(tw, th));
            bool hh = ImGui::IsItemHovered();
            ImGui::PopID();
            const TemplateDef& T = kTemplates[i];
            dl->AddRectFilledMultiColor(q, ImVec2(q.x + tw, q.y + th), T.c0, T.c1, T.c1, T.c0);
            float band = bf->FontSize + (fonts_.tiny ? fonts_.tiny->FontSize : 12) + 14;
            dl->AddRectFilled(ImVec2(q.x, q.y + th - band), ImVec2(q.x + tw, q.y + th), IM_COL32(0, 0, 0, 110));
            if (hh) dl->AddRect(q, ImVec2(q.x + tw, q.y + th), col::white, 4, 0, 2);
            const char* tname = i18n::tr(T.name);
            fitText(dl, bf, bf->FontSize, ImVec2(q.x + 8, q.y + th - band + 5), col::white, tname, tw - 16);
            ImFont* sf = fonts_.tiny ? fonts_.tiny : ImGui::GetFont();
            fitText(dl, sf, sf->FontSize, ImVec2(q.x + 8, q.y + th - sf->FontSize - 6), IM_COL32(235, 235, 245, 220), T.sub, tw - 16);
            if (hh) ui::Tip((std::string(T.name) + "|Opens a ready-made project with titles, animation, sound effects and music. Change the words and add your own videos.").c_str());
            if (click) applyTemplate(i);
        }
    }
    ImGui::Dummy(ImVec2(0, 18 * S));

    // ---- projects header
    ImGui::SetCursorPosX(40);
    if (fonts_.bold) ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted(i18n::tr("Your projects"));
    if (fonts_.bold) ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextDisabled("(%d)", (int)library_.size());
    float right = ImGui::GetWindowWidth() - padX;
    float searchW = 220 * S, sortW = 150 * S;
    float startX = std::max(ImGui::GetCursorPosX() + 16, right - searchW - sortW - 10);
    ImGui::SameLine(startX);
    ImGui::SetNextItemWidth(std::max(80.0f, right - startX - sortW - 10));
    ImGui::InputTextWithHint("##search", ICON_SEARCH "  Search projects", &homeSearch_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(sortW);
    const char* sorts[] = {"Last edited", "Name", "Longest first"};
    ImGui::Combo("##sort", &homeSort_, sorts, 3);
    ImGui::Dummy(ImVec2(0, 6));

    // ---- grid
    ImGui::SetCursorPosX(padX);
    ImGui::BeginChild("##grid", ImVec2(ImGui::GetContentRegionAvail().x - 30, 0), ImGuiChildFlags_None);
    std::vector<int> order;
    std::string q = homeSearch_;
    std::transform(q.begin(), q.end(), q.begin(), ::tolower);
    for (int i = 0; i < (int)library_.size(); ++i) {
        std::string n = library_[i].name;
        std::transform(n.begin(), n.end(), n.begin(), ::tolower);
        if (q.empty() || n.find(q) != std::string::npos) order.push_back(i);
    }
    if (homeSort_ == 1) std::sort(order.begin(), order.end(), [&](int a, int b) { return library_[a].name < library_[b].name; });
    if (homeSort_ == 2) std::sort(order.begin(), order.end(), [&](int a, int b) { return library_[a].duration > library_[b].duration; });

    ImDrawList* gl = ImGui::GetWindowDrawList();
    if (!libraryLoaded_) {
        ImGui::TextDisabled("Loading your projects...");
    } else if (library_.empty()) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float aw = ImGui::GetContentRegionAvail().x;
        gl->AddRectFilled(p, ImVec2(p.x + aw, p.y + 190), IM_COL32(255, 255, 255, 6), 14);
        ImFont* ic = fonts_.icons ? fonts_.icons : ImGui::GetFont();
        ImVec2 is = ic->CalcTextSizeA(ic->FontSize * 2, FLT_MAX, 0, ICON_FILM);
        gl->AddText(ic, ic->FontSize * 2, ImVec2(p.x + (aw - is.x) / 2, p.y + 30), col::dim, ICON_FILM);
        const char* t1 = "No projects yet";
        const char* t2 = "Pick a size above, or drag videos and photos anywhere onto this window to start.";
        ImVec2 s1 = ImGui::CalcTextSize(t1), s2 = ImGui::CalcTextSize(t2);
        fitText(gl, ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + aw / 2, p.y + 100 * S), col::white, t1, aw - 24, true);
        fitText(gl, ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + aw / 2, p.y + 126 * S), col::dim, t2, aw - 24, true);
        (void)s1; (void)s2;
        ImGui::Dummy(ImVec2(aw, 190));
    } else if (order.empty()) {
        ImGui::TextDisabled("No projects match \"%s\".", homeSearch_.c_str());
    } else {
        const float cw = 236 * S, th = 133 * S, chh = th + ImGui::GetFontSize() * 2.3f + 22;
        int cols = std::max(1, (int)((ImGui::GetContentRegionAvail().x + 18) / (cw + 18)));
        std::string openPath;
        for (size_t k = 0; k < order.size(); ++k) {
            ProjectInfo& pi = library_[order[k]];
            if (k % cols) ImGui::SameLine(0, 18);
            ImGui::PushID(order[k]);
            ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##card", ImVec2(cw, chh))) openPath = pi.path;
            bool h = ImGui::IsItemHovered();
            if (h) ImGui::SetTooltip("%s\n%s%s", pi.name.c_str(), pi.path.c_str(), pi.packaged ? "\nPackaged: media is inside the file" : "");
            if (ImGui::BeginPopupContextItem("##ctx")) {
                if (ImGui::MenuItem("Open")) openPath = pi.path;
                if (!pi.packaged && ImGui::MenuItem("Rename")) { renameIdx_ = order[k]; renameBuf_ = pi.name; }
                if (pi.inLibrary && ImGui::MenuItem("Duplicate")) {
                    if (!duplicateProject(pi.path).empty()) { toast("Duplicated"); libraryLoaded_ = false; }
                }
                if (!pi.legacy && ImGui::MenuItem(ICON_HISTORY " Version history...")) {
                    versionsIdx_ = order[k];
                    versions_ = listVersions(pi.path);
                }
#ifndef __EMSCRIPTEN__
                if (ImGui::MenuItem("Show in folder")) {
                    std::string url = "file:///" + fs::u8path(pi.path).parent_path().u8string();
                    for (char& c : url) if (c == '\\') c = '/';
                    std::string enc;
                    for (char c : url) enc += c == ' ' ? std::string("%20") : std::string(1, c);
                    SDL_OpenURL(enc.c_str());
                }
#endif
                ImGui::Separator();
                if (pi.inLibrary) { if (ImGui::MenuItem("Delete...")) deleteIdx_ = order[k]; }
                else if (ImGui::MenuItem("Remove from list")) { removeRecent(pi.path); libraryLoaded_ = false; }
                ImGui::EndPopup();
            }
            // card
            gl->AddRectFilled(p, ImVec2(p.x + cw, p.y + chh), h ? col::cardHover : IM_COL32(30, 30, 35, 255), 12);
            ImVec2 ta(p.x, p.y), tb(p.x + cw, p.y + th);
            gl->AddRectFilled(ta, tb, IM_COL32(8, 8, 10, 255), 12, ImDrawFlags_RoundCornersTop);
            if (pi.tex) {
                float s2 = std::min(cw / pi.thumbW, th / pi.thumbH);
                float iw = pi.thumbW * s2, ih = pi.thumbH * s2;
                ImVec2 ia(p.x + (cw - iw) / 2, p.y + (th - ih) / 2);
                gl->AddImage(texId(pi.tex), ia, ImVec2(ia.x + iw, ia.y + ih));
            } else {
                ImFont* ic = fonts_.icons ? fonts_.icons : ImGui::GetFont();
                ImVec2 is = ic->CalcTextSizeA(ic->FontSize, FLT_MAX, 0, ICON_FILM);
                gl->AddText(ic, ic->FontSize, ImVec2(p.x + (cw - is.x) / 2, p.y + (th - is.y) / 2), col::dim, ICON_FILM);
            }
            if (h) gl->AddRect(p, ImVec2(p.x + cw, p.y + chh), col::accent, 12, 0, 2);
            // badges
            std::string dur = formatTime(pi.duration, false);
            ImVec2 ds = ImGui::CalcTextSize(dur.c_str());
            ImVec2 db(p.x + cw - ds.x - 12, p.y + th - ds.y - 8);
            gl->AddRectFilled(ImVec2(db.x - 5, db.y - 2), ImVec2(db.x + ds.x + 5, db.y + ds.y + 2), IM_COL32(0, 0, 0, 170), 5);
            gl->AddText(db, col::white, dur.c_str());
            char ratio[24] = "";
            {
                double ar = pi.width / (double)std::max(1, pi.height);
                for (auto& r : kRatios)
                    if (r.w > 0 && std::fabs(ar - r.w / (double)r.h) < 0.02) std::snprintf(ratio, sizeof ratio, "%s", r.label);
                if (!ratio[0]) std::snprintf(ratio, sizeof ratio, "%dx%d", pi.width, pi.height);
            }
            ImVec2 rs = ImGui::CalcTextSize(ratio);
            gl->AddRectFilled(ImVec2(p.x + 8, p.y + 8), ImVec2(p.x + 18 + rs.x, p.y + 12 + rs.y), IM_COL32(0, 0, 0, 150), 5);
            gl->AddText(ImVec2(p.x + 13, p.y + 10), col::white, ratio);
            if (!pi.inLibrary) {
                const char* rl = ICON_HISTORY " Recent";
                ImVec2 rls = ImGui::CalcTextSize(rl);
                gl->AddRectFilled(ImVec2(p.x + cw - rls.x - 18, p.y + 8), ImVec2(p.x + cw - 8, p.y + 12 + rls.y), IM_COL32(0, 0, 0, 150), 5);
                gl->AddText(ImVec2(p.x + cw - rls.x - 13, p.y + 10), col::dim, rl);
            }
            // text
            ImFont* bf = fonts_.bold ? fonts_.bold : ImGui::GetFont();
            fitText(gl, bf, bf->FontSize * 0.9f, ImVec2(p.x + 12, p.y + th + 8), col::white, pi.name.c_str(), cw - 12 - 44 * S);
            std::string sub = timeAgo(pi.modified);
            fitText(gl, ImGui::GetFont(), ImGui::GetFontSize() * 0.92f, ImVec2(p.x + 12, p.y + th + 10 + bf->FontSize), col::dim, sub.c_str(), cw - 24);
            // "..." menu button
            ImVec2 mb(p.x + cw - 34 * S, p.y + th + 10);
            const float mbs = 26 * S;
            bool overMenu = h && ImGui::GetMousePos().x >= mb.x && ImGui::GetMousePos().y >= mb.y &&
                            ImGui::GetMousePos().x <= mb.x + mbs && ImGui::GetMousePos().y <= mb.y + mbs;
            if (h) gl->AddRectFilled(mb, ImVec2(mb.x + mbs, mb.y + mbs), overMenu ? IM_COL32(255, 255, 255, 50) : IM_COL32(255, 255, 255, 18), 6);
            gl->AddText(ImVec2(mb.x + 5, mb.y + 4), col::dim, ICON_MORE);
            if (overMenu && ImGui::IsMouseReleased(0)) { openPath.clear(); ImGui::OpenPopup("##ctx"); }
            ImGui::PopID();
        }
        if (!openPath.empty()) openProject(openPath);
    }
    ImGui::EndChild();
    ImGui::End();

    // ---- rename / delete dialogs
    if (renameIdx_ >= 0) { ImGui::OpenPopup("Rename project"); }
    if (ImGui::BeginPopupModal("Rename project", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::SetNextItemWidth(320);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        bool enter = ImGui::InputText("##rn", &renameBuf_, ImGuiInputTextFlags_EnterReturnsTrue);
        if (enter || ImGui::Button("Rename", ImVec2(120, 0))) {
            if (renameIdx_ >= 0 && renameIdx_ < (int)library_.size() && !renameBuf_.empty()) {
                Project p;
                std::string err;
                const std::string& rp = library_[renameIdx_].path;
                if (loadProject(p, rp, err)) {
                    p.name = renameBuf_;
                    fbf::SaveOptions so;
                    so.thumb = &library_[renameIdx_].thumb; so.thumbW = library_[renameIdx_].thumbW; so.thumbH = library_[renameIdx_].thumbH;
                    std::string target = rp;
                    if (lowerExt(rp) != ".fbf") target = fs::u8path(rp).replace_extension(".fbf").u8string();
                    keepVersion(target);
                    if (fbf::save(p, target, so, err) && target != rp) { std::error_code ec; fs::remove(fs::u8path(rp), ec); fs::remove(fs::u8path(rp + ".thumb"), ec); }
                    librarySync();
                }
            }
            renameIdx_ = -1;
            libraryLoaded_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { renameIdx_ = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    drawVersionsDialog();
    if (deleteIdx_ >= 0) { ImGui::OpenPopup("Delete project?"); }
    if (ImGui::BeginPopupModal("Delete project?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (deleteIdx_ >= 0 && deleteIdx_ < (int)library_.size())
            ImGui::Text("Delete \"%s\"?", library_[deleteIdx_].name.c_str());
        ImGui::TextDisabled("This removes the project. Your original video, photo and music files are not touched.");
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.2f, 0.2f, 1));
        if (ImGui::Button("Delete", ImVec2(120, 0))) {
            if (deleteIdx_ >= 0 && deleteIdx_ < (int)library_.size()) deleteProjectFiles(library_[deleteIdx_].path);
            deleteIdx_ = -1;
            libraryLoaded_ = false;
            toast("Project deleted");
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { deleteIdx_ = -1; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}
