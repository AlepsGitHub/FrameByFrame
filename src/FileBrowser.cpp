#include "FileBrowser.h"
#include "Formats.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>

#include "imgui.h"
#include "imgui_stdlib.h"

namespace fs = std::filesystem;

std::string homeDir() {
#ifdef _WIN32
    if (const wchar_t* p = _wgetenv(L"USERPROFILE")) return fs::path(p).u8string();
#endif
    if (const char* p = std::getenv("HOME")) return p;
    return fs::current_path().u8string();
}

bool FileBrowser::accepts(const std::string& ext) const {
    switch (mode_) {
        case Mode::Import: return isVideoExt(ext) || isImageExt(ext) || isAudioExt(ext);
        case Mode::OpenProject: return ext == ".fbf" || ext == ".rfp";
        case Mode::SaveProject: return ext == ".fbf";
        case Mode::ExportVideo: return ext == ".mp4" || ext == ".mov";
        case Mode::ModelFile: return ext == ".bin";
        case Mode::LutFile: return ext == ".cube";
        case Mode::FontFile: return ext == ".ttf" || ext == ".otf" || ext == ".ttc";
    }
    return false;
}

void FileBrowser::open(Mode m, const std::string& defaultName) {
    mode_ = m;
    results.clear();
    selected_.clear();
    fileName_ = defaultName;
    error_.clear();
    std::error_code ec;
    if (currentDir.empty() || !fs::is_directory(fs::u8path(currentDir), ec)) {
        fs::path v = fs::u8path(homeDir()) / "Videos";
        currentDir = fs::is_directory(v, ec) ? v.u8string() : homeDir();
    }
#ifdef _WIN32
    // Use the real Windows file window: thumbnails, Quick access, search, every view Explorer has
    nativeDone_ = openNative();
    return;
#endif
    requestOpen_ = true;
    refresh();
}

void FileBrowser::refresh() {
    entries_.clear();
    pathEdit_ = currentDir;
    std::error_code ec;
    for (fs::directory_iterator it(fs::u8path(currentDir), fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::string name = it->path().filename().u8string();
        if (name.empty() || name[0] == '.') continue;
        std::error_code e2;
        bool dir = it->is_directory(e2);
        if (!dir && !accepts(lowerExt(name))) continue;
        unsigned long long size = dir ? 0 : (unsigned long long)it->file_size(e2);
        entries_.push_back({name, dir, size});
    }
    std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) {
        if (a.dir != b.dir) return a.dir;
        std::string x = a.name, y = b.name;
        std::transform(x.begin(), x.end(), x.begin(), ::tolower);
        std::transform(y.begin(), y.end(), y.begin(), ::tolower);
        return x < y;
    });
}

bool FileBrowser::draw() {
    if (nativeDone_) { nativeDone_ = false; return !results.empty(); }
    const char* title = mode_ == Mode::Import ? "Import media" : mode_ == Mode::OpenProject ? "Open project"
                        : mode_ == Mode::SaveProject ? "Save project" : mode_ == Mode::ModelFile ? "Choose a caption model (.bin)" : mode_ == Mode::LutFile ? "Choose a colour LUT (.cube)" : mode_ == Mode::FontFile ? "Choose a font (.ttf / .otf)" : "Export video";
    if (requestOpen_) {
        ImGui::OpenPopup("##filebrowser");
        requestOpen_ = false;
        open_ = true;
    }
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(std::min(900.0f, vp->Size.x * 0.9f), std::min(600.0f, vp->Size.y * 0.85f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool confirmed = false;
    if (!ImGui::BeginPopupModal("##filebrowser", nullptr, ImGuiWindowFlags_NoTitleBar)) {
        open_ = false;
        return false;
    }
    ImGui::TextUnformatted(title);
    ImGui::Separator();

    if (ImGui::Button("Up")) {
        fs::path p = fs::u8path(currentDir);
        if (p.has_parent_path() && p.parent_path() != p) { currentDir = p.parent_path().u8string(); refresh(); }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##path", &pathEdit_, ImGuiInputTextFlags_EnterReturnsTrue)) {
        std::error_code ec;
        if (fs::is_directory(fs::u8path(pathEdit_), ec)) { currentDir = pathEdit_; refresh(); }
    }

    float footer = ImGui::GetFrameHeightWithSpacing() * 2 + 8;
    ImGui::BeginChild("##places", ImVec2(170, -footer), ImGuiChildFlags_Borders);
    auto place = [&](const char* label, const fs::path& p) {
        std::error_code ec;
        if (!fs::is_directory(p, ec)) return;
        if (ImGui::Selectable(label, currentDir == p.u8string())) { currentDir = p.u8string(); refresh(); }
    };
    fs::path home = fs::u8path(homeDir());
    place("Home", home);
    place("Desktop", home / "Desktop");
    place("Videos", home / "Videos");
    place("Movies", home / "Movies");
    place("Pictures", home / "Pictures");
    place("Music", home / "Music");
    place("Downloads", home / "Downloads");
    place("Documents", home / "Documents");
#ifdef _WIN32
    ImGui::Separator();
    for (char d = 'A'; d <= 'Z'; ++d) {
        std::string drive = std::string(1, d) + ":\\";
        std::error_code ec;
        if (fs::exists(fs::path(drive), ec)) place(drive.c_str(), fs::path(drive));
    }
#else
    place("/", fs::path("/"));
#endif
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("##files", ImVec2(0, -footer), ImGuiChildFlags_Borders);
    std::string navigateTo;
    for (auto& e : entries_) {
        ImGui::PushID(e.name.c_str());
        bool sel = selected_.count(e.name) > 0;
        std::string label = e.dir ? "[folder]  " + e.name : "    " + e.name;
        if (ImGui::Selectable(label.c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick)) {
            if (e.dir) {
                if (ImGui::IsMouseDoubleClicked(0)) navigateTo = e.name;
            } else if (mode_ == Mode::Import || pickOne()) {
                if (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift) { if (sel) selected_.erase(e.name); else selected_.insert(e.name); }
                else { selected_.clear(); selected_.insert(e.name); }
                if (ImGui::IsMouseDoubleClicked(0)) confirmed = true;
            } else {
                fileName_ = e.name;
                if (ImGui::IsMouseDoubleClicked(0)) confirmed = true;
            }
        }
        if (!e.dir) {
            ImGui::SameLine(ImGui::GetContentRegionAvail().x - 60);
            ImGui::TextDisabled("%.1f MB", e.size / 1048576.0);
        }
        ImGui::PopID();
    }
    if (entries_.empty()) ImGui::TextDisabled("No matching files here.");
    ImGui::EndChild();
    if (!navigateTo.empty()) { currentDir = (fs::u8path(currentDir) / fs::u8path(navigateTo)).u8string(); selected_.clear(); refresh(); }

    if (pickOne()) {
        ImGui::TextDisabled("%s", mode_ == Mode::ModelFile ? "Pick a ggml Whisper model, e.g. ggml-base.bin"
                                  : mode_ == Mode::LutFile ? "Pick a 3D LUT (.cube) from your colour packs"
                                                           : "Pick a TrueType / OpenType font file");
    } else if (mode_ == Mode::Import) {
        if (ImGui::Button("Select all files")) for (auto& e : entries_) if (!e.dir) selected_.insert(e.name);
        ImGui::SameLine();
        ImGui::TextDisabled("%d selected  (Ctrl+click for several)", (int)selected_.size());
    } else {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##fname", "File name", &fileName_);
    }
    if (!error_.empty()) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", error_.c_str()); }

    float bw = 110;
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - bw * 2 - ImGui::GetStyle().ItemSpacing.x - ImGui::GetStyle().WindowPadding.x);
    if (ImGui::Button("Cancel", ImVec2(bw, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::CloseCurrentPopup();
        open_ = false;
    }
    ImGui::SameLine();
    const char* okLabel = pickOne() ? "Use this file" : mode_ == Mode::Import ? "Import" : mode_ == Mode::OpenProject ? "Open" : mode_ == Mode::SaveProject ? "Save" : "Choose";
    if (ImGui::Button(okLabel, ImVec2(bw, 0))) confirmed = true;

    if (confirmed) {
        results.clear();
        if (mode_ == Mode::Import || pickOne()) {
            for (auto& s : selected_) results.push_back((fs::u8path(currentDir) / fs::u8path(s)).u8string());
        } else if (!fileName_.empty()) {
            std::string name = fileName_;
            std::string want = mode_ == Mode::ExportVideo ? ".mp4" : ".fbf";
            std::string ext = lowerExt(name);
            if (mode_ == Mode::ExportVideo ? !(ext == ".mp4" || ext == ".mov") : ext != ".fbf") name += want;
            results.push_back((fs::u8path(currentDir) / fs::u8path(name)).u8string());
        }
        if (results.empty()) {
            error_ = (mode_ == Mode::Import || pickOne()) ? "Select a file" : "Enter a file name";
            confirmed = false;
        } else {
            ImGui::CloseCurrentPopup();
            open_ = false;
        }
    }
    ImGui::EndPopup();
    return confirmed;
}

// ------------------------------------------------------------------ Windows system dialog
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl.h>

static const GUID kCLSID_FileOpenDialog = {0xDC1C5A9C, 0xE88A, 0x4DDE, {0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7}};
static const GUID kCLSID_FileSaveDialog = {0xC0B4E2F3, 0xBA21, 0x4773, {0x8D, 0xBA, 0x33, 0x5E, 0xC9, 0x46, 0xEB, 0x8B}};
static const GUID kIID_IFileOpenDialog = {0xD57C7288, 0xD4AD, 0x4768, {0xBE, 0x02, 0x9D, 0x96, 0x95, 0x32, 0xD9, 0x60}};
static const GUID kIID_IFileSaveDialog = {0x84BCCD23, 0x5FDE, 0x4CDB, {0xAE, 0xA4, 0xAF, 0x64, 0xB8, 0x3D, 0x78, 0xAB}};
static const GUID kIID_IShellItem = {0x43826D1E, 0xE718, 0x42EE, {0xBC, 0x55, 0xA1, 0xE2, 0x61, 0xC3, 0x7B, 0xFE}};

static std::wstring wide(const std::string& s) { return fs::u8path(s).wstring(); }
static std::string utf8(const wchar_t* w) { return fs::path(w).u8string(); }

bool FileBrowser::openNative() {
    results.clear();
    bool save = mode_ == Mode::SaveProject || mode_ == Mode::ExportVideo;
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileDialog* dlg = nullptr;
    HRESULT hr = save ? CoCreateInstance(kCLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, kIID_IFileSaveDialog, (void**)&dlg)
                      : CoCreateInstance(kCLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, kIID_IFileOpenDialog, (void**)&dlg);
    if (FAILED(hr) || !dlg) { if (SUCCEEDED(co)) CoUninitialize(); requestOpen_ = true; return false; }  // fall back to the built-in browser

    // filters
    std::vector<std::pair<std::wstring, std::wstring>> specs;
    auto join = [](const std::vector<std::string>& exts) {
        std::wstring w;
        for (auto& e : exts) { if (!w.empty()) w += L";"; w += L"*" + fs::u8path(e).wstring(); }
        return w;
    };
    const wchar_t* title = L"";
    switch (mode_) {
        case Mode::Import: {
            std::vector<std::string> all = videoExtensions();
            all.insert(all.end(), imageExtensions().begin(), imageExtensions().end());
            all.insert(all.end(), audioExtensions().begin(), audioExtensions().end());
            specs = {{L"All media", join(all)}, {L"Videos", join(videoExtensions())}, {L"Photos", join(imageExtensions())}, {L"Music & sound", join(audioExtensions())}};
            title = L"Import videos, photos and music";
            break;
        }
        case Mode::OpenProject: specs = {{L"FrameByFrame projects", L"*.fbf;*.rfp"}}; title = L"Open project"; break;
        case Mode::SaveProject: specs = {{L"FrameByFrame project", L"*.fbf"}}; title = L"Save project"; break;
        case Mode::ExportVideo: {
            std::wstring ext = fs::u8path(fileName_).extension().wstring();
            if (ext.empty()) ext = L".mp4";
            specs = {{L"Export file", L"*" + ext}};
            title = L"Export to";
            break;
        }
        case Mode::ModelFile: specs = {{L"Whisper model", L"*.bin"}}; title = L"Choose a caption model"; break;
        case Mode::LutFile: specs = {{L"3D LUT", L"*.cube"}}; title = L"Choose a colour LUT"; break;
        case Mode::FontFile: specs = {{L"Fonts", L"*.ttf;*.otf;*.ttc"}}; title = L"Choose a font"; break;
    }
    std::vector<COMDLG_FILTERSPEC> fs2;
    for (auto& sp : specs) fs2.push_back({sp.first.c_str(), sp.second.c_str()});
    dlg->SetFileTypes((UINT)fs2.size(), fs2.data());
    dlg->SetTitle(title);
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM;
    if (mode_ == Mode::Import) opts |= FOS_ALLOWMULTISELECT;
    if (save) opts |= FOS_OVERWRITEPROMPT;
    else opts |= FOS_FILEMUSTEXIST;
    dlg->SetOptions(opts);
    if (save) {
        std::wstring nm = wide(fileName_);
        dlg->SetFileName(nm.c_str());
        std::wstring ext = fs::u8path(fileName_).extension().wstring();
        if (ext.size() > 1) dlg->SetDefaultExtension(ext.c_str() + 1);
    }
    {  // start in the last folder
        IShellItem* folder = nullptr;
        std::wstring dir = wide(currentDir);
        typedef HRESULT(WINAPI * CreateItem)(PCWSTR, IBindCtx*, REFIID, void**);
        if (HMODULE sh = GetModuleHandleW(L"shell32.dll"))
            if (auto fn = (CreateItem)(void*)GetProcAddress(sh, "SHCreateItemFromParsingName"))
                if (SUCCEEDED(fn(dir.c_str(), nullptr, kIID_IShellItem, (void**)&folder)) && folder) { dlg->SetFolder(folder); folder->Release(); }
    }
    HWND owner = GetActiveWindow();
    if (SUCCEEDED(dlg->Show(owner))) {
        if (mode_ == Mode::Import) {
            IShellItemArray* arr = nullptr;
            if (SUCCEEDED(((IFileOpenDialog*)dlg)->GetResults(&arr)) && arr) {
                DWORD n = 0;
                arr->GetCount(&n);
                for (DWORD i = 0; i < n; ++i) {
                    IShellItem* it = nullptr;
                    if (SUCCEEDED(arr->GetItemAt(i, &it)) && it) {
                        PWSTR path = nullptr;
                        if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) { results.push_back(utf8(path)); CoTaskMemFree(path); }
                        it->Release();
                    }
                }
                arr->Release();
            }
        } else {
            IShellItem* it = nullptr;
            if (SUCCEEDED(dlg->GetResult(&it)) && it) {
                PWSTR path = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) { results.push_back(utf8(path)); CoTaskMemFree(path); }
                it->Release();
            }
        }
    }
    dlg->Release();
    if (SUCCEEDED(co)) CoUninitialize();
    if (!results.empty()) currentDir = fs::u8path(results[0]).parent_path().u8string();
    return true;
}
#else
bool FileBrowser::openNative() { return false; }
#endif
