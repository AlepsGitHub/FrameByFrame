// FrameByFrame - project library (autosaved projects, thumbnails, recent files) for the home screen
#pragma once
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

struct ProjectInfo {
    std::string path;      // .fbf file (or a legacy .rfp)
    std::string projectId;
    bool packaged = false;   // media embedded in the file
    bool legacy = false;     // old .rfp text project
    std::string name;
    int width = 0, height = 0;
    double duration = 0;
    int clips = 0;
    std::time_t modified = 0;
    bool inLibrary = false;  // lives in the FrameByFrame Projects folder (else: only in the recent list)
    std::vector<uint8_t> thumb;  // RGBA
    int thumbW = 0, thumbH = 0;
    unsigned int tex = 0;    // GL texture (UI)
};

std::string libraryDir();                       // FrameByFrame Projects folder
std::string uniqueProjectPath(const std::string& name);
std::vector<ProjectInfo> scanLibrary();          // library + recent files, newest first
void addRecent(const std::string& path);
void removeRecent(const std::string& path);
bool readProjectInfo(const std::string& path, ProjectInfo& out);

// Small preview image stored next to a project ("<project>.thumb").
bool writeThumb(const std::string& projectPath, const std::vector<uint8_t>& rgba, int w, int h);
bool readThumb(const std::string& projectPath, std::vector<uint8_t>& rgba, int& w, int& h);

struct VersionInfo {
    std::string path;
    std::time_t saved = 0;
    double duration = 0;
    int clips = 0;
};
// Version history: copies of earlier saves, kept in the library's hidden .versions folder.
void keepVersion(const std::string& projectPath, bool force = false);
std::vector<VersionInfo> listVersions(const std::string& projectPath);  // newest first
bool restoreVersion(const std::string& projectPath, const std::string& versionPath);
void migrateOldLibrary();
std::string appConfigFile(const std::string& name);  // file in the app's settings folder  // one-time conversion of ReelForge .rfp projects to .fbf

bool deleteProjectFiles(const std::string& path);
std::string duplicateProject(const std::string& path);  // returns new path or ""
std::string timeAgo(std::time_t t);

// Web builds keep the library in the browser's IndexedDB.
void librarySync();      // flush to persistent storage (no-op on desktop)
bool libraryReady();     // web: true once stored projects have been loaded
