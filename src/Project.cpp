#include "Project.h"
#include "FbfFile.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

const char* filterName(FilterPreset f) {
    static const char* n[] = {"None", "Vivid", "Mono", "Warm", "Cool", "Vintage", "Fade", "Noir"};
    int i = (int)f;
    return (i >= 0 && i < (int)FilterPreset::Count) ? n[i] : "?";
}
const char* transitionName(TransitionType t) {
    static const char* n[] = {"None", "Dissolve", "Fade to black", "Wipe left", "Wipe right", "Slide left", "Slide up", "Zoom in"};
    int i = (int)t;
    return (i >= 0 && i < (int)TransitionType::Count) ? n[i] : "?";
}
const char* voiceFxName(VoiceFx v) {
    static const char* n[] = {"None", "Chipmunk", "Deep", "Monster", "Robot", "Telephone", "Megaphone", "Echo"};
    int i = (int)v;
    return i >= 0 && i < (int)VoiceFx::Count ? n[i] : "None";
}

const char* textAnimName(TextAnim a) {
    static const char* n[] = {"None", "Typewriter", "Pop", "Slide up", "Bounce", "Word by word"};
    int i = (int)a;
    return (i >= 0 && i < (int)TextAnim::Count) ? n[i] : "?";
}

const char* blendName(BlendMode b) {
    static const char* n[] = {"Normal", "Multiply", "Screen", "Overlay", "Add", "Darken", "Lighten"};
    int i = (int)b;
    return (i >= 0 && i < (int)BlendMode::Count) ? n[i] : "?";
}
const char* maskName(MaskType m) {
    static const char* n[] = {"None", "Linear", "Mirror", "Circle", "Rectangle", "Pen"};
    int i = (int)m;
    return (i >= 0 && i < (int)MaskType::Count) ? n[i] : "?";
}
const char* effectName(VideoEffect e) {
    static const char* n[] = {"None", "Blur", "Vignette", "Film grain", "RGB split", "Shake", "Pulse", "VHS"};
    int i = (int)e;
    return (i >= 0 && i < (int)VideoEffect::Count) ? n[i] : "?";
}

const char* easeName(Ease e) {
    static const char* n[] = {"Linear", "Smooth", "Ease in", "Ease out", "Overshoot", "Bounce", "Elastic", "Hold"};
    int i = (int)e;
    return (i >= 0 && i < (int)Ease::Count) ? n[i] : "?";
}
float applyEase(Ease e, float k) {
    k = std::clamp(k, 0.0f, 1.0f);
    switch (e) {
        case Ease::Linear: return k;
        case Ease::Smooth: return k * k * (3 - 2 * k);
        case Ease::In: return k * k * k;
        case Ease::Out: { float u = 1 - k; return 1 - u * u * u; }
        case Ease::Back: { const float c1 = 1.70158f, c3 = c1 + 1; float u = k - 1; return 1 + c3 * u * u * u + c1 * u * u; }
        case Ease::Bounce: {
            const float n1 = 7.5625f, d1 = 2.75f;
            float x = k;
            if (x < 1 / d1) return n1 * x * x;
            if (x < 2 / d1) { x -= 1.5f / d1; return n1 * x * x + 0.75f; }
            if (x < 2.5f / d1) { x -= 2.25f / d1; return n1 * x * x + 0.9375f; }
            x -= 2.625f / d1; return n1 * x * x + 0.984375f;
        }
        case Ease::Elastic: {
            if (k <= 0 || k >= 1) return k;
            const float c4 = 2 * 3.14159265f / 3;
            return std::pow(2.0f, -10 * k) * std::sin((k * 10 - 0.75f) * c4) + 1;
        }
        case Ease::Hold: return k < 1 ? 0.0f : 1.0f;
        default: return k;
    }
}

XForm Clip::xformAt(double localT) const {
    if (keyframes.empty()) return base();
    if (localT <= keyframes.front().t) return keyframes.front().x;
    if (localT >= keyframes.back().t) return keyframes.back().x;
    for (size_t i = 0; i + 1 < keyframes.size(); ++i) {
        const Keyframe& a = keyframes[i];
        const Keyframe& b = keyframes[i + 1];
        if (localT >= a.t && localT <= b.t) {
            float k = (float)((localT - a.t) / std::max(1e-6, b.t - a.t));
            k = applyEase(a.ease, k);
            auto L = [k](float x, float y) { return x + (y - x) * k; };
            return {L(a.x.scale, b.x.scale), L(a.x.posX, b.x.posX), L(a.x.posY, b.x.posY), L(a.x.rotation, b.x.rotation),
                    L(a.x.opacity, b.x.opacity)};
        }
    }
    return base();
}

double Project::duration() const {
    double d = 0;
    for (auto& t : tracks)
        for (auto& c : t.clips) d = std::max(d, c.end());
    return d;
}
MediaItem* Project::findMedia(int id) {
    for (auto& m : media) if (m.id == id) return &m;
    return nullptr;
}
const MediaItem* Project::findMedia(int id) const {
    for (auto& m : media) if (m.id == id) return &m;
    return nullptr;
}
Track* Project::trackOfClip(int clipId) {
    for (auto& t : tracks)
        for (auto& c : t.clips) if (c.id == clipId) return &t;
    return nullptr;
}
Clip* Project::findClip(int clipId) {
    for (auto& t : tracks)
        for (auto& c : t.clips) if (c.id == clipId) return &c;
    return nullptr;
}
Track* Project::mainTrack() {
    for (auto& t : tracks) if (t.main) return &t;
    return nullptr;
}
void Project::packMainTrack() {
    Track* t = mainTrack();
    if (!t) return;
    std::stable_sort(t->clips.begin(), t->clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
    double pos = 0;
    for (auto& c : t->clips) { c.start = pos; pos = c.end(); }
}
void Project::resetDefault() {
    *this = Project();
    Track text; text.id = newId(); text.type = TrackType::Text; text.name = "Text";
    Track main; main.id = newId(); main.type = TrackType::Video; main.name = "Main"; main.main = true;
    Track audio; audio.id = newId(); audio.type = TrackType::Audio; audio.name = "Audio";
    tracks = {text, main, audio};
}

std::string formatTime(double t, bool withFrames, double fps) {
    if (t < 0) t = 0;
    int total = (int)t;
    int m = total / 60, s = total % 60;
    char buf[32];
    if (withFrames) {
        int f = (int)((t - total) * fps);
        std::snprintf(buf, sizeof buf, "%02d:%02d:%02d", m, s, f);
    } else {
        std::snprintf(buf, sizeof buf, "%02d:%02d", m, s);
    }
    return buf;
}

// ---------------------------------------------------------------- serialization
// Line based: "<kind> key=value key=value ..." with values percent-escaped.
static std::string esc(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c == '%' || c == ' ' || c == '=' || c == '\n' || c == '\r' || c == '\t') {
            char b[4]; std::snprintf(b, sizeof b, "%%%02X", c); o += b;
        } else o += (char)c;
    }
    return o.empty() ? "%00" : o;
}
static std::string unesc(const std::string& s) {
    if (s == "%00") return "";
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            int v = 0;
            if (std::sscanf(s.c_str() + i + 1, "%2x", &v) == 1) { o += (char)v; i += 2; continue; }
        }
        o += s[i];
    }
    return o;
}

struct KV {
    std::map<std::string, std::string> m;
    std::string s(const char* k, const std::string& d = "") const { auto i = m.find(k); return i == m.end() ? d : unesc(i->second); }
    double d(const char* k, double def = 0) const { auto i = m.find(k); return i == m.end() ? def : std::atof(i->second.c_str()); }
    int i(const char* k, int def = 0) const { auto it = m.find(k); return it == m.end() ? def : std::atoi(it->second.c_str()); }
    uint32_t u(const char* k, uint32_t def = 0) const { auto it = m.find(k); return it == m.end() ? def : (uint32_t)std::strtoul(it->second.c_str(), nullptr, 10); }
};

static std::string g_stickerDir;
void setStickerDir(const std::string& dir) { g_stickerDir = dir; }

std::string serializeProject(const Project& p, const std::string& projectFile) {
    std::ostringstream f;
    f.precision(10);
    f << "FRAMEBYFRAME 1\n";
    f << "project name=" << esc(p.name) << " w=" << p.width << " h=" << p.height << " fps=" << p.fps
      << " bg=" << p.bgColor << " next=" << p.nextId << " pid=" << esc(p.projectId) << " created=" << p.created << "\n";
    std::filesystem::path base = projectFile.empty() ? std::filesystem::path() : std::filesystem::u8path(projectFile).parent_path();
    for (double mk : p.markers) f << "marker t=" << mk << "\n";
    if (p.inPoint >= 0 || p.outPoint >= 0) f << "range in=" << p.inPoint << " out=" << p.outPoint << "\n";
    for (auto& m : p.media) {
        std::string mp = m.path;
        if (m.sticker) mp = "sticker:" + std::filesystem::u8path(m.path).filename().u8string();
        std::string rel;
        if (!m.sticker && !base.empty()) {  // relative path lets a project + media folder move together
            std::error_code ec;
            auto r = std::filesystem::relative(std::filesystem::u8path(m.path), base, ec);
            if (!ec) rel = r.u8string();
        }
        f << "media id=" << m.id << " path=" << esc(mp) << " rel=" << esc(rel) << " name=" << esc(m.name)
          << " size=" << m.fileSize << " fp=" << esc(m.fingerprint) << "\n";
    }
    for (auto& t : p.tracks) {
        f << "track id=" << t.id << " type=" << (int)t.type << " name=" << esc(t.name) << " main=" << t.main << " duck=" << t.duck
          << " muted=" << t.muted << " hidden=" << t.hidden << " locked=" << t.locked << " solo=" << t.solo << " gain=" << t.gain << "\n";
        for (auto& c : t.clips) {
            f << "clip id=" << c.id << " media=" << c.mediaId << " start=" << c.start << " in=" << c.in << " out=" << c.out
              << " speed=" << c.speed << " vol=" << c.volume << " mute=" << c.muted << " scale=" << c.scale
              << " x=" << c.posX << " y=" << c.posY << " rot=" << c.rotation << " op=" << c.opacity
              << " br=" << c.adj.brightness << " co=" << c.adj.contrast << " sa=" << c.adj.saturation
              << " te=" << c.adj.temperature << " filt=" << (int)c.filter << " fs=" << c.filterStrength
              << " fi=" << c.fadeIn << " fo=" << c.fadeOut << " tr=" << (int)c.transition << " trd=" << c.transitionDur
              << " text=" << esc(c.text) << " fsz=" << c.fontSize << " fw=" << c.fontWeight << " col=" << c.color
              << " stk=" << c.stroke << " stkc=" << c.strokeColor << " bgon=" << c.background << " bgc=" << c.bgColor
              << " ta=" << (int)c.textAnim << " sh=" << c.textShadow << " rev=" << c.reversed << " frz=" << c.freezeAt
              << " cl=" << c.cropL << " ct=" << c.cropT << " cr=" << c.cropR << " cb=" << c.cropB << " bl=" << (int)c.blend
              << " ck=" << c.chroma << " ckc=" << c.chromaColor << " cks=" << c.chromaStrength << " ckf=" << c.chromaSoft
              << " mk=" << (int)c.mask << " mx=" << c.maskX << " my=" << c.maskY << " mw=" << c.maskW << " mh=" << c.maskH
              << " mr=" << c.maskRot << " mf=" << c.maskFeather << " mi=" << c.maskInvert << " fx=" << (int)c.effect
              << " fxa=" << c.effectAmount << " cap=" << c.caption << " wfx=" << (int)c.wordFx << " hlc=" << c.highlightColor
              << " dn=" << c.denoise << " enh=" << c.enhance << " vfx=" << (int)c.voiceFx << " beats=" << c.showBeats
              << " rpn=" << esc(c.rampName) << " rp=";
            if (c.ramp.empty()) f << "%00";
            for (size_t k = 0; k < c.ramp.size(); ++k) f << (k ? ";" : "") << c.ramp[k].x << "," << c.ramp[k].s;
            f << " lut=" << esc(c.lutPath) << " luta=" << c.lutAmount << " font=" << esc(c.fontFile) << " bgr=" << c.bgRemove;
            for (int k = 0; k < 4; ++k) {
                f << " cv" << k << "=";
                if (c.curve[k].empty()) f << "%00";
                for (size_t q = 0; q < c.curve[k].size(); ++q) f << (q ? ";" : "") << c.curve[k][q].x << "," << c.curve[k][q].y;
            }
            {
                bool any = false;
                for (int k = 0; k < 8; ++k) any |= c.hslHue[k] != 0 || c.hslSat[k] != 0 || c.hslLum[k] != 0;
                f << " hsl=";
                if (!any) f << "%00";
                else for (int k = 0; k < 8; ++k) f << (k ? ";" : "") << c.hslHue[k] << "," << c.hslSat[k] << "," << c.hslLum[k];
            }
            f << " wt=";
            if (c.words.empty()) f << "%00";
            for (size_t k = 0; k < c.words.size(); ++k) f << (k ? ";" : "") << c.words[k].t0 << "," << c.words[k].t1;
            f << " kf=";
            if (c.keyframes.empty()) f << "%00";
            for (size_t k = 0; k < c.keyframes.size(); ++k) {
                const Keyframe& kf = c.keyframes[k];
                f << (k ? ";" : "") << kf.t << "," << kf.x.scale << "," << kf.x.posX << "," << kf.x.posY << "," << kf.x.rotation
                  << "," << kf.x.opacity << "," << (int)kf.ease;
            }
            f << " adjl=" << (c.adjustment ? 1 : 0);
            f << " stab=" << c.stabilize << " sslow=" << (c.smoothSlow ? 1 : 0) << " trk0=" << c.trackT0 << " trkr=" << c.trackRate
              << " trkw=" << c.trackBoxW << " trkh=" << c.trackBoxH << " fol=" << c.followId << " fola=" << c.followAnchor;
            f << " shp=" << (c.sharpUp ? 1 : 0) << " shpa=" << c.sharpAmount;
            f << " ers=";
            if (c.erase.empty()) f << "%00";
            for (size_t k = 0; k < c.erase.size(); ++k) f << (k ? ";" : "") << c.erase[k].x << "," << c.erase[k].y << "," << c.erase[k].w << "," << c.erase[k].h << "," << (c.erase[k].follow ? 1 : 0);
            if (c.nested) f << " nest=" << esc(serializeProject(*c.nested, projectFile));
            f << " trk=";
            if (c.trackPts.empty()) f << "%00";
            for (size_t k = 0; k < c.trackPts.size(); ++k) f << (k ? ";" : "") << c.trackPts[k].x << "," << c.trackPts[k].y;
            f << " venv=";
            if (c.volEnv.empty()) f << "%00";
            for (size_t k = 0; k < c.volEnv.size(); ++k) f << (k ? ";" : "") << c.volEnv[k].t << "," << c.volEnv[k].g;
            f << " mpts=";
            if (c.maskPts.empty()) f << "%00";
            for (size_t k = 0; k < c.maskPts.size(); ++k) f << (k ? ";" : "") << c.maskPts[k].x << "," << c.maskPts[k].y;
            f << "\n";
        }
    }
    return f.str();
}

bool saveProject(const Project& p, const std::string& path) {
    std::string ext = std::filesystem::u8path(path).extension().u8string();
    for (auto& ch : ext) ch = (char)std::tolower((unsigned char)ch);
    if (ext == ".fbf") {
        std::string err;
        return fbf::save(p, path, fbf::SaveOptions(), err);
    }
    std::ofstream f(std::filesystem::u8path(path), std::ios::binary);  // legacy text format (.rfp)
    if (!f) return false;
    f << serializeProject(p, path);
    return (bool)f;
}

bool loadProject(Project& p, const std::string& path, std::string& err) {
    if (fbf::isFbf(path)) {
        fbf::LoadInfo info;
        return fbf::load(p, path, info, err);
    }
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) { err = "Cannot open file"; return false; }
    std::string text((std::istreambuf_iterator<char>(f)), {});
    return parseProject(p, text, err, path);
}

bool parseProject(Project& p, const std::string& text, std::string& err, const std::string& projectFile) {
    std::istringstream f(text);
    std::string line;
    std::getline(f, line);
    if (line.rfind("FRAMEBYFRAME", 0) != 0 && line.rfind("REELFORGE", 0) != 0) { err = "Not a FrameByFrame project"; return false; }
    std::filesystem::path base = projectFile.empty() ? std::filesystem::path() : std::filesystem::u8path(projectFile).parent_path();
    Project np;
    Track* cur = nullptr;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ss(line);
        std::string kind, tok;
        ss >> kind;
        KV kv;
        while (ss >> tok) {
            auto eq = tok.find('=');
            if (eq != std::string::npos) kv.m[tok.substr(0, eq)] = tok.substr(eq + 1);
        }
        if (kind == "project") {
            np.name = kv.s("name", "Untitled project");
            np.width = kv.i("w", 1080); np.height = kv.i("h", 1920);
            np.fps = kv.d("fps", 30); np.bgColor = kv.u("bg", 0xFF000000); np.nextId = kv.i("next", 1);
            np.projectId = kv.s("pid"); np.created = (int64_t)kv.d("created", 0);
        } else if (kind == "marker") {
            np.markers.push_back(kv.d("t"));
        } else if (kind == "range") {
            np.inPoint = kv.d("in", -1); np.outPoint = kv.d("out", -1);
        } else if (kind == "media") {
            MediaItem m; m.id = kv.i("id"); m.path = kv.s("path");
            m.fileSize = (uint64_t)kv.d("size", 0); m.fingerprint = kv.s("fp"); m.name = kv.s("name");
            if (m.path.rfind("sticker:", 0) == 0) { m.sticker = true; m.path = g_stickerDir + "/" + m.path.substr(8); }
            else {
                // moved project + media folder? try the stored relative path, then the same name beside the project
                std::error_code ec;
                std::string rel = kv.s("rel");
                if (!std::filesystem::exists(std::filesystem::u8path(m.path), ec) && !base.empty()) {
                    if (!rel.empty() && std::filesystem::exists(base / std::filesystem::u8path(rel), ec))
                        m.path = (base / std::filesystem::u8path(rel)).lexically_normal().u8string();
                    else {
                        auto beside = base / std::filesystem::u8path(m.path).filename();
                        if (std::filesystem::exists(beside, ec)) m.path = beside.u8string();
                    }
                }
            }
            np.media.push_back(m);
        } else if (kind == "track") {
            Track t; t.id = kv.i("id"); t.type = (TrackType)kv.i("type"); t.name = kv.s("name");
            t.main = kv.i("main"); t.muted = kv.i("muted"); t.hidden = kv.i("hidden"); t.locked = kv.i("locked"); t.duck = kv.i("duck");
            t.solo = kv.i("solo"); t.gain = (float)kv.d("gain", 1);
            np.tracks.push_back(t);
            cur = &np.tracks.back();
        } else if (kind == "clip" && cur) {
            Clip c;
            c.id = kv.i("id"); c.mediaId = kv.i("media", -1); c.start = kv.d("start"); c.in = kv.d("in"); c.out = kv.d("out", 3);
            c.speed = kv.d("speed", 1); c.volume = (float)kv.d("vol", 1); c.muted = kv.i("mute");
            c.scale = (float)kv.d("scale", 1); c.posX = (float)kv.d("x"); c.posY = (float)kv.d("y");
            c.rotation = (float)kv.d("rot"); c.opacity = (float)kv.d("op", 1);
            c.adj.brightness = (float)kv.d("br"); c.adj.contrast = (float)kv.d("co");
            c.adj.saturation = (float)kv.d("sa"); c.adj.temperature = (float)kv.d("te");
            c.filter = (FilterPreset)kv.i("filt"); c.filterStrength = (float)kv.d("fs", 1);
            c.fadeIn = (float)kv.d("fi"); c.fadeOut = (float)kv.d("fo");
            c.transition = (TransitionType)kv.i("tr"); c.transitionDur = (float)kv.d("trd", 0.5);
            c.text = kv.s("text"); c.fontSize = (float)kv.d("fsz", 72); c.fontWeight = kv.i("fw", 1);
            c.color = kv.u("col", 0xFFFFFFFF); c.stroke = kv.i("stk", 1); c.strokeColor = kv.u("stkc", 0xFF000000);
            c.background = kv.i("bgon"); c.bgColor = kv.u("bgc", 0xB0000000); c.textAnim = (TextAnim)kv.i("ta");
            c.textShadow = kv.i("sh"); c.reversed = kv.i("rev"); c.freezeAt = kv.d("frz", -1);
            c.cropL = (float)kv.d("cl"); c.cropT = (float)kv.d("ct"); c.cropR = (float)kv.d("cr"); c.cropB = (float)kv.d("cb");
            c.blend = (BlendMode)kv.i("bl"); c.chroma = kv.i("ck"); c.chromaColor = kv.u("ckc", 0xFF00FF00);
            c.chromaStrength = (float)kv.d("cks", 0.35); c.chromaSoft = (float)kv.d("ckf", 0.12);
            c.mask = (MaskType)kv.i("mk"); c.maskX = (float)kv.d("mx"); c.maskY = (float)kv.d("my");
            c.maskW = (float)kv.d("mw", 0.5); c.maskH = (float)kv.d("mh", 0.5); c.maskRot = (float)kv.d("mr");
            c.maskFeather = (float)kv.d("mf", 0.05); c.maskInvert = kv.i("mi");
            c.effect = (VideoEffect)kv.i("fx"); c.effectAmount = (float)kv.d("fxa", 0.5);
            c.caption = kv.i("cap"); c.wordFx = (WordFx)std::clamp(kv.i("wfx"), 0, (int)WordFx::Count - 1);
            c.highlightColor = kv.u("hlc", 0xFF00E5FF);
            c.lutPath = kv.s("lut"); c.lutAmount = (float)kv.d("luta", 1); c.fontFile = kv.s("font"); c.bgRemove = kv.i("bgr");
            for (int k = 0; k < 4; ++k) {
                char key[8];
                std::snprintf(key, sizeof key, "cv%d", k);
                std::stringstream cs(kv.s(key));
                std::string item;
                while (std::getline(cs, item, ';')) {
                    CurvePt cp;
                    if (std::sscanf(item.c_str(), "%f,%f", &cp.x, &cp.y) == 2) c.curve[k].push_back(cp);
                }
            }
            {
                std::stringstream hs(kv.s("hsl"));
                std::string item;
                int k = 0;
                while (std::getline(hs, item, ';') && k < 8) {
                    std::sscanf(item.c_str(), "%f,%f,%f", &c.hslHue[k], &c.hslSat[k], &c.hslLum[k]);
                    ++k;
                }
            }
            c.denoise = kv.i("dn"); c.enhance = kv.i("enh"); c.showBeats = kv.i("beats");
            c.voiceFx = (VoiceFx)std::clamp(kv.i("vfx"), 0, (int)VoiceFx::Count - 1);
            c.rampName = kv.s("rpn");
            {
                std::stringstream rs(kv.s("rp"));
                std::string item;
                while (std::getline(rs, item, ';')) {
                    SpeedPoint sp;
                    if (std::sscanf(item.c_str(), "%f,%f", &sp.x, &sp.s) == 2) c.ramp.push_back(sp);
                }
            }
            {
                std::stringstream ws(kv.s("wt"));
                std::string item;
                while (std::getline(ws, item, ';')) {
                    WordTime w;
                    if (std::sscanf(item.c_str(), "%f,%f", &w.t0, &w.t1) == 2) c.words.push_back(w);
                }
            }
            {
                std::string kfs = kv.s("kf");
                std::stringstream ks(kfs);
                std::string item;
                while (std::getline(ks, item, ';')) {
                    Keyframe kf;
                    int ez = (int)Ease::Smooth;
                    if (std::sscanf(item.c_str(), "%lf,%f,%f,%f,%f,%f,%d", &kf.t, &kf.x.scale, &kf.x.posX, &kf.x.posY, &kf.x.rotation,
                                    &kf.x.opacity, &ez) >= 6) {
                        kf.ease = (Ease)std::clamp(ez, 0, (int)Ease::Count - 1);
                        c.keyframes.push_back(kf);
                    }
                }
            }
            c.adjustment = kv.i("adjl");
            {
                std::string nest = kv.s("nest");
                if (!nest.empty()) {
                    auto np2 = std::make_shared<Project>();
                    std::string e2;
                    if (parseProject(*np2, nest, e2, projectFile)) c.nested = np2;
                }
            }
            c.sharpUp = kv.i("shp"); c.sharpAmount = (float)kv.d("shpa", 0.5);
            {
                std::stringstream es(kv.s("ers"));
                std::string item;
                while (std::getline(es, item, ';')) {
                    Clip::EraseBox b;
                    int fo = 0;
                    if (std::sscanf(item.c_str(), "%f,%f,%f,%f,%d", &b.x, &b.y, &b.w, &b.h, &fo) >= 4) { b.follow = fo; c.erase.push_back(b); }
                }
            }
            c.stabilize = (float)kv.d("stab", 0); c.smoothSlow = kv.i("sslow"); c.trackT0 = kv.d("trk0", 0); c.trackRate = kv.d("trkr", 15);
            c.trackBoxW = (float)kv.d("trkw", 0.2); c.trackBoxH = (float)kv.d("trkh", 0.2); c.followId = kv.i("fol", -1); c.followAnchor = kv.d("fola", 0);
            {
                std::stringstream ts(kv.s("trk"));
                std::string item;
                while (std::getline(ts, item, ';')) {
                    CurvePt q;
                    if (std::sscanf(item.c_str(), "%f,%f", &q.x, &q.y) == 2) c.trackPts.push_back(q);
                }
            }
            {
                std::stringstream vs(kv.s("venv"));
                std::string item;
                while (std::getline(vs, item, ';')) {
                    VolPt v;
                    if (std::sscanf(item.c_str(), "%lf,%f", &v.t, &v.g) == 2) c.volEnv.push_back(v);
                }
            }
            {
                std::stringstream ms(kv.s("mpts"));
                std::string item;
                while (std::getline(ms, item, ';')) {
                    CurvePt q;
                    if (std::sscanf(item.c_str(), "%f,%f", &q.x, &q.y) == 2) c.maskPts.push_back(q);
                }
            }
            cur->clips.push_back(c);
        }
    }
    if (np.tracks.empty()) { err = "Project has no tracks"; return false; }
    p = std::move(np);
    return true;
}
