// FrameByFrame - cross-platform in-app file browser (ImGui modal)
#pragma once
#include <set>
#include <string>
#include <vector>

#include "Formats.h"

class FileBrowser {
public:
    enum class Mode { Import, OpenProject, SaveProject, ExportVideo, ModelFile, LutFile, FontFile };
    void open(Mode m, const std::string& defaultName = "");
    bool pickOne() const { return mode_ == Mode::ModelFile || mode_ == Mode::LutFile || mode_ == Mode::FontFile; }
    // Call every frame. Returns true once when the user confirms; read `results`.
    bool draw();
    bool isOpen() const { return open_; }
    Mode mode() const { return mode_; }
    std::vector<std::string> results;
    std::string currentDir;

private:
    bool nativeDone_ = false;  // Windows: the system dialog already produced `results`
    bool openNative();
    void refresh();
    bool accepts(const std::string& ext) const;
    struct Entry { std::string name; bool dir; unsigned long long size; };
    Mode mode_ = Mode::Import;
    bool open_ = false, requestOpen_ = false;
    std::vector<Entry> entries_;
    std::set<std::string> selected_;
    std::string fileName_;
    std::string pathEdit_;
    std::string error_;
};

std::string homeDir();
