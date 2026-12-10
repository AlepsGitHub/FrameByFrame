#include "Library.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <set>

#include "FbfFile.h"
#include "Project.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

static fs::path homePath() {
#ifdef _WIN32
    if (const wchar_t* p = _wgetenv(L"USERPROFILE")) return fs::path(p);
#endif
    if (const char* p = std::getenv("HOME")) return fs::u8path(p);
    return fs::current_path();
}

std::string libraryDir() {
#ifdef __EMSCRIPTEN__
    return "/library";
#else
    fs::path docs = homePath() / "Documents";
    std::error_code ec;
    if (!fs::is_directory(docs, ec)) docs = homePath();
    fs::path d = docs / "FrameByFrame Projects";
    fs::create_directories(d, ec);
    return d.u8string();
#endif
}

static fs::path configDir() {
#ifdef __EMSCRIPTEN__
    return fs::path("/library");
#elif defined(_WIN32)
    if (const wchar_t* p = _wgetenv(L"LOCALAPPDATA")) return fs::path(p) / "FrameByFrame";
    return homePath() / "FrameByFrame";
#elif defined(__APPLE__)
    return homePath() / "Library" / "Application Support" / "FrameByFrame";
#else
    return homePath() / ".local" / "share" / "FrameByFrame";
#endif
}

fs::path versionsDir(const std::string& projectId);

std::string uniqueProjectPath(const std::string& name) {
    std::string base = name.empty() ? "Untitled project" : name;
    for (char& c : base)
        if (std::strchr("\\/:*?\"<>|", c)) c = '_';
    fs::path dir = fs::u8path(libraryDir());
    std::error_code ec;
    for (int i = 1; i < 10000; ++i) {
        std::string n = i == 1 ? base : base + " " + std::to_string(i);
        fs::path p = dir / fs::u8path(n + ".fbf");
        if (!fs::exists(p, ec)) return p.u8string();
    }
    return (dir / "project.fbf").u8string();
}

// ------------------------------------------------------------------ recent list
static std::vector<std::string> readRecent() {
    std::vector<std::string> v;
    std::ifstream f(configDir() / "recent.txt", std::ios::binary);
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) v.push_back(line);
    }
    return v;
}
static void writeRecent(const std::vector<std::string>& v) {
    std::error_code ec;
    fs::create_directories(configDir(), ec);
    std::ofstream f(configDir() / "recent.txt", std::ios::binary);
    for (size_t i = 0; i < v.size() && i < 50; ++i) f << v[i] << "\n";
}
void addRecent(const std::string& path) {
    auto v = readRecent();
    v.erase(std::remove(v.begin(), v.end(), path), v.end());
    v.insert(v.begin(), path);
    writeRecent(v);
    librarySync();
}
void removeRecent(const std::string& path) {
    auto v = readRecent();
    v.erase(std::remove(v.begin(), v.end(), path), v.end());
    writeRecent(v);
    librarySync();
}

// ------------------------------------------------------------------ thumbnails
bool writeThumb(const std::string& projectPath, const std::vector<uint8_t>& rgba, int w, int h) {
    std::ofstream f(fs::u8path(projectPath + ".thumb"), std::ios::binary);
    if (!f) return false;
    f.write("RFTH", 4);
    int32_t dims[2] = {w, h};
    f.write((const char*)dims, sizeof dims);
    f.write((const char*)rgba.data(), (std::streamsize)rgba.size());
    return (bool)f;
}
bool readThumb(const std::string& projectPath, std::vector<uint8_t>& rgba, int& w, int& h) {
    std::ifstream f(fs::u8path(projectPath + ".thumb"), std::ios::binary);
    char magic[4];
    int32_t dims[2];
    if (!f.read(magic, 4) || std::memcmp(magic, "RFTH", 4) != 0 || !f.read((char*)dims, sizeof dims)) return false;
    if (dims[0] <= 0 || dims[1] <= 0 || dims[0] > 2048 || dims[1] > 2048) return false;
    rgba.resize((size_t)dims[0] * dims[1] * 4);
    if (!f.read((char*)rgba.data(), (std::streamsize)rgba.size())) return false;
    w = dims[0];
    h = dims[1];
    return true;
}

// ------------------------------------------------------------------ scanning
static bool isProjectExt(const fs::path& p) {
    std::string e = p.extension().u8string();
    for (auto& c : e) c = (char)std::tolower((unsigned char)c);
    return e == ".fbf" || e == ".rfp";
}

bool readProjectInfo(const std::string& path, ProjectInfo& out) {
    out.path = path;
    std::error_code ec;
    if (fbf::isFbf(path)) {
        // fast path: only the small header sections are read, never the timeline or embedded media
        fbf::Meta m;
        if (!fbf::readInfo(path, m, out.thumb, out.thumbW, out.thumbH)) return false;
        out.name = m.name; out.width = m.width; out.height = m.height; out.duration = m.duration;
        out.clips = m.clips; out.packaged = m.packaged; out.projectId = m.projectId;
        out.modified = m.modified;
        if (out.modified <= 0) {
            auto ft = fs::last_write_time(fs::u8path(path), ec);
            if (!ec) out.modified = std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now()));
        }
        return true;
    }
    Project p;
    std::string err;
    if (!loadProject(p, path, err)) return false;
    out.legacy = true;
    out.name = p.name;
    out.width = p.width;
    out.height = p.height;
    out.duration = p.duration();
    out.clips = 0;
    for (auto& t : p.tracks) out.clips += (int)t.clips.size();
    auto ft = fs::last_write_time(fs::u8path(path), ec);
    if (!ec) {
        auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
        out.modified = std::chrono::system_clock::to_time_t(sctp);
    }
    readThumb(path, out.thumb, out.thumbW, out.thumbH);
    return true;
}

std::vector<ProjectInfo> scanLibrary() {
    migrateOldLibrary();
    std::vector<ProjectInfo> list;
    std::set<std::string> seen;
    std::error_code ec;
    fs::path dir = fs::u8path(libraryDir());
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!isProjectExt(it->path())) continue;
        ProjectInfo pi;
        if (readProjectInfo(it->path().u8string(), pi)) {
            pi.inLibrary = true;
            seen.insert(fs::weakly_canonical(it->path(), ec).u8string());
            list.push_back(std::move(pi));
        }
    }
    for (auto& r : readRecent()) {
        std::string key = fs::weakly_canonical(fs::u8path(r), ec).u8string();
        if (seen.count(key) || !fs::exists(fs::u8path(r), ec)) continue;
        ProjectInfo pi;
        if (readProjectInfo(r, pi)) { seen.insert(key); list.push_back(std::move(pi)); }
    }
    std::sort(list.begin(), list.end(), [](const ProjectInfo& a, const ProjectInfo& b) { return a.modified > b.modified; });
    return list;
}

bool deleteProjectFiles(const std::string& path) {
    std::error_code ec;
    ProjectInfo pi;
    if (fbf::isFbf(path) && readProjectInfo(path, pi) && !pi.projectId.empty()) fs::remove_all(versionsDir(pi.projectId), ec);
    bool ok = fs::remove(fs::u8path(path), ec);
    fs::remove(fs::u8path(path + ".thumb"), ec);
    removeRecent(path);
    librarySync();
    return ok;
}

std::string duplicateProject(const std::string& path) {
    Project p;
    std::string err;
    if (!loadProject(p, path, err)) return "";
    ProjectInfo pi;
    readProjectInfo(path, pi);
    p.name += " copy";
    p.projectId.clear();  // a copy is a new project with its own history
    p.created = 0;
    std::string np = uniqueProjectPath(p.name);
    fbf::SaveOptions so;
    so.thumb = &pi.thumb; so.thumbW = pi.thumbW; so.thumbH = pi.thumbH;
    if (!fbf::save(p, np, so, err)) return "";
    librarySync();
    return np;
}

std::string timeAgo(std::time_t t) {
    if (t <= 0) return "";
    double s = std::difftime(std::time(nullptr), t);
    char b[64];
    if (s < 60) return "Edited just now";
    if (s < 3600) { std::snprintf(b, sizeof b, "Edited %d min ago", (int)(s / 60)); return b; }
    if (s < 86400) { int h = (int)(s / 3600); std::snprintf(b, sizeof b, "Edited %d hour%s ago", h, h > 1 ? "s" : ""); return b; }
    if (s < 86400 * 7) { int d = (int)(s / 86400); std::snprintf(b, sizeof b, "Edited %d day%s ago", d, d > 1 ? "s" : ""); return b; }
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    std::strftime(b, sizeof b, "Edited %d %b %Y", &tmv);
    return b;
}

std::string appConfigFile(const std::string& name) {
    std::error_code ec;
    fs::create_directories(configDir(), ec);
    return (configDir() / name).u8string();
}

// ------------------------------------------------------------------ saving + version history
fs::path versionsDir(const std::string& projectId) {
    return fs::u8path(libraryDir()) / ".versions" / fs::u8path(projectId);
}

static std::string stamp(std::time_t t) {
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

// Copies the file that is about to be overwritten into the history folder (max one copy per
// 5 minutes, newest 10 kept). force = always keep a copy (used before a restore).
void keepVersion(const std::string& path, bool force) {
    std::error_code ec;
    if (!fs::exists(fs::u8path(path), ec) || !fbf::isFbf(path)) return;
    fbf::Meta m;
    std::vector<uint8_t> th;
    int tw, tht;
    if (!fbf::readInfo(path, m, th, tw, tht) || m.projectId.empty()) return;
    auto vs = listVersions(path);
    std::time_t now = std::time(nullptr);
    if (!force && !vs.empty() && std::difftime(now, vs.front().saved) < 300) return;
    fs::path dir = versionsDir(m.projectId);
    fs::create_directories(dir, ec);
#ifdef _WIN32
    SetFileAttributesW((fs::u8path(libraryDir()) / ".versions").wstring().c_str(), FILE_ATTRIBUTE_HIDDEN);
#endif
    fs::copy_file(fs::u8path(path), dir / (stamp(now) + ".fbf"), fs::copy_options::overwrite_existing, ec);
    vs = listVersions(path);
    for (size_t i = 10; i < vs.size(); ++i) fs::remove(fs::u8path(vs[i].path), ec);
}

std::vector<VersionInfo> listVersions(const std::string& projectPath) {
    std::vector<VersionInfo> v;
    fbf::Meta m;
    std::vector<uint8_t> th;
    int tw, tht;
    if (!fbf::readInfo(projectPath, m, th, tw, tht) || m.projectId.empty()) return v;
    std::error_code ec;
    for (fs::directory_iterator it(versionsDir(m.projectId), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != ".fbf") continue;
        VersionInfo vi;
        vi.path = it->path().u8string();
        fbf::Meta vm;
        std::vector<uint8_t> vt;
        int a, b;
        if (fbf::readInfo(vi.path, vm, vt, a, b)) { vi.saved = (std::time_t)vm.modified; vi.duration = vm.duration; vi.clips = vm.clips; }
        v.push_back(vi);
    }
    std::sort(v.begin(), v.end(), [](const VersionInfo& a, const VersionInfo& b) { return a.saved > b.saved; });
    return v;
}

bool restoreVersion(const std::string& projectPath, const std::string& versionPath) {
    keepVersion(projectPath, true);  // the current state can itself be restored later
    std::error_code ec;
    fs::path tmp = fs::u8path(projectPath + ".restoring");
    if (!fs::copy_file(fs::u8path(versionPath), tmp, fs::copy_options::overwrite_existing, ec)) return false;
    fs::rename(tmp, fs::u8path(projectPath), ec);
    if (ec) { fs::remove(fs::u8path(projectPath), ec); fs::rename(tmp, fs::u8path(projectPath), ec); }
    librarySync();
    return !ec;
}

// ------------------------------------------------------------------ moving from ReelForge
// Projects made before the rename are converted to .fbf once. The old files are left alone on
// desktop (nothing is ever deleted); on the web the browser library is converted in place.
void migrateOldLibrary() {
    static bool done = false;
    if (done) return;
    done = true;
    std::error_code ec;
    fs::path lib = fs::u8path(libraryDir());
    fs::path marker = configDir() / "migrated-v3";
    if (fs::exists(marker, ec)) return;
    std::vector<fs::path> sources;
#ifdef __EMSCRIPTEN__
    sources.push_back(lib);
#else
    fs::path docs = homePath() / "Documents";
    if (!fs::is_directory(docs, ec)) docs = homePath();
    sources.push_back(docs / "ReelForge Projects");
    sources.push_back(lib);
    // recent list + downloaded caption models
    fs::path oldCfg = configDir().parent_path() / "ReelForge";
    fs::create_directories(configDir(), ec);
    if (fs::exists(oldCfg / "models", ec) && !fs::exists(configDir() / "models", ec))
        fs::copy(oldCfg / "models", configDir() / "models", fs::copy_options::recursive, ec);
#endif
    for (auto& src : sources) {
        for (fs::directory_iterator it(src, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() != ".rfp") continue;
            std::string op = it->path().u8string();
            Project p;
            std::string err;
            if (!loadProject(p, op, err)) continue;
            fs::path np = lib / it->path().filename();
            np.replace_extension(".fbf");
            if (fs::exists(np, ec)) continue;
            std::vector<uint8_t> th;
            int tw = 0, tht = 0;
            readThumb(op, th, tw, tht);
            fbf::SaveOptions so;
            so.thumb = &th; so.thumbW = tw; so.thumbH = tht;
            {
                auto ft = fs::last_write_time(it->path(), ec);
                if (!ec) so.modifiedOverride = (int64_t)std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                    ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now()));
                if (p.created == 0) p.created = so.modifiedOverride;
            }
            if (!fbf::save(p, np.u8string(), so, err)) continue;
            auto ft = fs::last_write_time(it->path(), ec);
            if (!ec) fs::last_write_time(np, ft, ec);
#ifdef __EMSCRIPTEN__
            fs::remove(it->path(), ec);
            fs::remove(fs::u8path(op + ".thumb"), ec);
#endif
        }
        ec.clear();
    }
    fs::create_directories(configDir(), ec);
    std::ofstream(marker) << "1\n";
    librarySync();
}

// ------------------------------------------------------------------ browser persistence
#ifdef __EMSCRIPTEN__
static bool g_libReady = false;
extern "C" EMSCRIPTEN_KEEPALIVE void rf_library_ready() { g_libReady = true; }

// clang-format off
EM_JS(void, rf_js_mount_library, (), {
    try { FS.mkdir('/library'); } catch (e) {}
    try {
        FS.mount(IDBFS, {}, '/library');
        FS.syncfs(true, function(err) {
            if (err) console.warn('library load', err);
            Module._rf_library_ready();
        });
    } catch (e) {
        console.warn('Projects cannot be kept in this browser', e);
        Module.rfNoStorage = true;
        Module._rf_library_ready();
    }
});
EM_JS(void, rf_js_sync_library, (), {
    if (Module.rfNoStorage) return;
    if (Module._rfSyncing) { Module._rfSyncAgain = true; return; }
    Module._rfSyncing = true;
    try {
        FS.syncfs(false, function(err) {
            if (err) console.warn('library save', err);
            Module._rfSyncing = false;
            if (Module._rfSyncAgain) { Module._rfSyncAgain = false; Module.ccall('rf_sync_library', null, [], []); }
        });
    } catch (e) { Module._rfSyncing = false; }
});
// clang-format on
extern "C" EMSCRIPTEN_KEEPALIVE void rf_sync_library() { rf_js_sync_library(); }

struct LibraryMount {
    LibraryMount() { rf_js_mount_library(); }
};
static LibraryMount* g_mount = nullptr;
void librarySync() { rf_js_sync_library(); }
bool libraryReady() {
    if (!g_mount) g_mount = new LibraryMount();
    return g_libReady;
}
#else
void librarySync() {}
bool libraryReady() { return true; }
#endif
