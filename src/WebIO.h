// FrameByFrame - browser integration (file picker, drag & drop, downloads). Web build only.
#pragma once
#include <string>
#include <vector>

namespace webio {
struct ReadyFile {
    std::string path;  // location in the in-memory file system
    int kind;          // 0 = media, 1 = project
};
enum Kind { Media = 0, ProjectFile = 1, ModelFile = 2 };

void install();                       // drag & drop, shortcut handling, audio unlock
void openPicker(int kind);            // shows the browser's file chooser
std::vector<ReadyFile> takeReady();   // files that finished loading since the last call
void download(const std::string& memfsPath, const std::string& name, const char* mime, bool removeAfter);
bool isLoading();
void openUrl(const std::string& url);  // opens a link in a new browser tab
}  // namespace webio
