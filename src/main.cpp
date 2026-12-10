// FrameByFrame - a CapCut-style video editor in C++ (SDL2 + OpenGL + Dear ImGui + FFmpeg)
#include <SDL.h>
#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#include <emscripten.h>
#include <emscripten/html5.h>
#include "WebIO.h"
#else
#include <SDL_opengl.h>
#endif

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "Editor.h"
#include "Exporter.h"
#include "BgRemove.h"
#include "Formats.h"
#include "Render.h"
#include "Icons.h"
#include "Captions.h"
#include "Pro.h"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"

extern "C" {
#include <libavutil/log.h>
}

namespace fs = std::filesystem;

static std::string findAssets() {
    std::vector<fs::path> candidates;
    if (char* base = SDL_GetBasePath()) {
        candidates.push_back(fs::u8path(base) / "assets");
        candidates.push_back(fs::u8path(base) / ".." / "assets");
        candidates.push_back(fs::u8path(base) / ".." / ".." / "assets");
        SDL_free(base);
    }
    candidates.push_back(fs::current_path() / "assets");
    std::error_code ec;
    for (auto& c : candidates)
        if (fs::exists(c / "fonts" / "Poppins-Regular.ttf", ec)) return fs::weakly_canonical(c, ec).u8string();
    return "assets";
}

static void applyTheme(float scale) {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 12;
    s.ChildRounding = 8;
    s.FrameRounding = 8;
    s.PopupRounding = 10;
    s.GrabRounding = 10;
    s.TabRounding = 8;
    s.ScrollbarRounding = 10;
    s.ScrollbarSize = 10;
    s.FramePadding = ImVec2(10, 6);
    s.ItemSpacing = ImVec2(8, 8);
    s.ItemInnerSpacing = ImVec2(7, 6);
    s.WindowPadding = ImVec2(14, 12);
    s.PopupBorderSize = 1;
    s.GrabMinSize = 12;
    s.FrameBorderSize = 0;
    s.WindowBorderSize = 0;
    s.TabBorderSize = 0;
    s.SeparatorTextBorderSize = 1;
    s.SelectableTextAlign = ImVec2(0, 0.5f);
    ImVec4* c = s.Colors;
    auto rgb = [](int r, int g, int b, float a = 1) { return ImVec4(r / 255.f, g / 255.f, b / 255.f, a); };
    ImVec4 accent = rgb(36, 130, 238);
    c[ImGuiCol_Text] = rgb(240, 240, 245);
    c[ImGuiCol_TextDisabled] = rgb(138, 138, 152);
    c[ImGuiCol_WindowBg] = rgb(23, 23, 29);
    c[ImGuiCol_ChildBg] = rgb(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = rgb(30, 30, 38, 0.98f);
    c[ImGuiCol_Border] = rgb(255, 255, 255, 0.08f);
    c[ImGuiCol_FrameBg] = rgb(36, 36, 45);
    c[ImGuiCol_FrameBgHovered] = rgb(44, 44, 55);
    c[ImGuiCol_FrameBgActive] = rgb(50, 50, 63);
    c[ImGuiCol_TitleBg] = rgb(16, 16, 20);
    c[ImGuiCol_TitleBgActive] = rgb(16, 16, 20);
    c[ImGuiCol_Button] = rgb(38, 38, 48);
    c[ImGuiCol_ButtonHovered] = rgb(50, 50, 63);
    c[ImGuiCol_ButtonActive] = rgb(60, 60, 76);
    c[ImGuiCol_Header] = rgb(40, 40, 50);
    c[ImGuiCol_HeaderHovered] = rgb(50, 50, 63);
    c[ImGuiCol_HeaderActive] = rgb(36, 130, 238, 0.30f);
    c[ImGuiCol_SliderGrab] = accent;
    c[ImGuiCol_SliderGrabActive] = rgb(110, 173, 245);
    c[ImGuiCol_CheckMark] = accent;
    c[ImGuiCol_Tab] = rgb(0, 0, 0, 0);
    c[ImGuiCol_TabHovered] = rgb(255, 255, 255, 0.07f);
    c[ImGuiCol_TabSelected] = rgb(36, 130, 238, 0.16f);
    c[ImGuiCol_TabSelectedOverline] = accent;
    c[ImGuiCol_TabDimmed] = rgb(0, 0, 0, 0);
    c[ImGuiCol_TabDimmedSelected] = rgb(36, 130, 238, 0.10f);
    c[ImGuiCol_Separator] = rgb(255, 255, 255, 0.07f);
    c[ImGuiCol_SeparatorHovered] = accent;
    c[ImGuiCol_ScrollbarBg] = rgb(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = rgb(255, 255, 255, 0.12f);
    c[ImGuiCol_ScrollbarGrabHovered] = rgb(255, 255, 255, 0.22f);
    c[ImGuiCol_ScrollbarGrabActive] = rgb(36, 130, 238, 0.6f);
    c[ImGuiCol_PlotHistogram] = accent;
    c[ImGuiCol_ModalWindowDimBg] = rgb(5, 5, 10, 0.65f);
    c[ImGuiCol_NavHighlight] = accent;
    c[ImGuiCol_TextSelectedBg] = rgb(36, 130, 238, 0.35f);
    c[ImGuiCol_ResizeGrip] = rgb(0, 0, 0, 0);
    s.ScaleAllSizes(scale);
}

static int runHeadlessExport(int argc, char** argv) {
    // FrameByFrame --export project.rfp out.mp4 [shortSide] [fps]
    if (argc < 4) { std::fprintf(stderr, "usage: FrameByFrame --export project.rfp out.mp4 [shortSide] [fps]\n"); return 2; }
    loadTextFonts(findAssets() + "/fonts");
    Project p;
    std::string err;
    if (!loadProject(p, argv[2], err)) { std::fprintf(stderr, "load failed: %s\n", err.c_str()); return 1; }
    for (auto& m : p.media) {
        std::string e;
        if (!probeMedia(m, e)) std::fprintf(stderr, "warning: %s: %s\n", m.path.c_str(), e.c_str());
    }
    // AI cut-outs have to be analysed before they can be exported
    bgr::setModelDir(findAssets() + "/models");
    for (auto& t : p.tracks)
        for (auto& c : t.clips) {
            if (!c.bgRemove) continue;
            const MediaItem* m = p.findMedia(c.mediaId);
            if (!m || findMatte(m->path)) continue;
            bgr::Job job;
            std::string e;
            if (!job.start(m->path, 0, m->isImage ? 0 : m->duration, "", e)) { std::fprintf(stderr, "background removal: %s\n", e.c_str()); continue; }
            while (!job.finished()) SDL_Delay(20);
            std::printf("background removal: %s\n", job.error().empty() ? "done" : job.error().c_str());
        }
    ExportSettings s;
    s.path = argv[3];
    if (argc > 4) s.shortSide = std::atoi(argv[4]);
    if (argc > 5) s.fps = std::atoi(argv[5]);
    {
        std::string e = lowerExt(s.path);
        if (e == ".gif") s.format = ExportFormat::GIF;
        else if (e == ".m4a") s.format = ExportFormat::AudioM4A;
        else if (e == ".mp3") s.format = ExportFormat::AudioMP3;
        else if (e == ".wav") s.format = ExportFormat::AudioWAV;
        else if (std::getenv("FBF_HEVC")) s.format = ExportFormat::MP4_HEVC;
    }
    std::atomic<float> prog{0};
    std::atomic<bool> cancel{false};
    Uint64 t0 = SDL_GetTicks64();
    bool ok = Exporter::run(p, s, prog, cancel, err);
    std::printf("%s in %.1fs (encoder: %s)\n", ok ? "exported" : err.c_str(), (SDL_GetTicks64() - t0) / 1000.0, s.encoderUsed->c_str());
    return ok ? 0 : 1;
}

struct AppState {
    SDL_Window* window = nullptr;
    Editor* editor = nullptr;
    std::string shotPath, savePath;
    int frameNo = 0;
    bool quit = false;
};

static void runFrame(AppState& app) {
    Editor& editor = *app.editor;
    ImGuiIO& io = ImGui::GetIO();
#ifdef __EMSCRIPTEN__
    {  // follow the browser window size
        double cw, ch;
        emscripten_get_element_css_size("#canvas", &cw, &ch);
        int w, h;
        SDL_GetWindowSize(app.window, &w, &h);
        if ((int)cw > 0 && ((int)cw != w || (int)ch != h)) SDL_SetWindowSize(app.window, (int)cw, (int)ch);
    }
#endif
    SDL_Event e;
#ifdef __EMSCRIPTEN__
    bool got = SDL_PollEvent(&e);
#else
    bool got = editor.busy() || app.frameNo < 5 ? SDL_PollEvent(&e) : SDL_WaitEventTimeout(&e, 100);
#endif
    while (got) {
        ImGui_ImplSDL2_ProcessEvent(&e);
        if (e.type == SDL_QUIT) app.quit = true;
        if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE && e.window.windowID == SDL_GetWindowID(app.window)) app.quit = true;
        if (e.type == SDL_DROPFILE) {
            editor.onDropFile(e.drop.file);
            SDL_free(e.drop.file);
        }
        got = SDL_PollEvent(&e);
    }
    if (SDL_GetWindowFlags(app.window) & SDL_WINDOW_MINIMIZED) { SDL_Delay(50); return; }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    editor.frame();
    ImGui::Render();
    glViewport(0, 0, (int)(io.DisplaySize.x * io.DisplayFramebufferScale.x), (int)(io.DisplaySize.y * io.DisplayFramebufferScale.y));
    glClearColor(0.051f, 0.051f, 0.067f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    ++app.frameNo;
    if (!app.shotPath.empty() && app.frameNo == (std::getenv("FBF_SHOT_FRAME") ? std::atoi(std::getenv("FBF_SHOT_FRAME")) : 40)) {
        int fw, fh;
        SDL_GL_GetDrawableSize(app.window, &fw, &fh);
        std::vector<uint8_t> px((size_t)fw * fh * 4);
        glReadPixels(0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        if (FILE* f = std::fopen(app.shotPath.c_str(), "wb")) {
            for (int y = fh - 1; y >= 0; --y) std::fwrite(&px[(size_t)y * fw * 4], 1, (size_t)fw * 4, f);
            std::fclose(f);
            std::printf("shot %dx%d\n", fw, fh);
        }
        if (!app.savePath.empty()) saveProject(editor.project(), app.savePath);
        app.quit = true;
    }
    SDL_GL_SwapWindow(app.window);
}

static int runHeadlessCaptions(int argc, char** argv) {
    // FrameByFrame --captions project.rfp model.bin [lang]
    Project p;
    std::string err;
    if (argc < 4 || !loadProject(p, argv[2], err)) { std::fprintf(stderr, "usage: --captions project.rfp model.bin [lang]\n"); return 2; }
    for (auto& m : p.media) { std::string e; probeMedia(m, e); }
    std::vector<float> pcm = timelineAudio16k(p);
    std::printf("audio: %.1fs at 16 kHz\n", pcm.size() / 16000.0);
    CaptionJob job;
    CaptionOptions o;
    if (argc > 4) o.language = argv[4];
    if (argc > 5 && std::strcmp(argv[5], "mixed") == 0) o.mixedLanguages = true;
    if (!job.start(argv[3], pcm, o, err)) { std::printf("start failed: %s\n", err.c_str()); return 1; }
    while (!job.finished()) SDL_Delay(50);
    auto segs = job.takeResults();
    std::printf("finished: error='%s' segments=%d\n", job.error().c_str(), (int)segs.size());
    DetectedLanguage d = job.detected();
    std::printf("language: %s (%s) confidence=%.2f\n", d.name.c_str(), d.code.c_str(), d.confidence);
    for (size_t i = 0; i < segs.size() && i < 8; ++i) std::printf("  %.2f-%.2f %s\n", segs[i].t0, segs[i].t1, segs[i].text.c_str());
    return 0;
}

// Opens one file the way the editor does; returns "OK"/"FAIL" + details.
static std::string probeOne(const std::string& path) {
    MediaItem m;
    m.path = path;
    std::string err;
    std::string name = fs::u8path(m.path).filename().u8string();
    char line[256];
    if (!probeMedia(m, err)) { std::snprintf(line, sizeof line, "FAIL  %-22s %s", name.c_str(), err.c_str()); return line; }
    std::string what;
    bool good = true;
    if (m.hasVideo) {
        VideoDecoder d;
        const RGBAImage* img = d.open(m.path, m.isImage) ? d.frameAt(m.isImage ? 0 : std::min(0.5, m.duration / 2), 160, 120) : nullptr;
        what += img ? (m.isImage ? "photo " : "video ") : "video:NO-FRAME ";
        good &= img != nullptr;
        char dim[32]; std::snprintf(dim, sizeof dim, "%dx%d ", m.width, m.height); what += dim;
    }
    if (m.hasAudio) {
        AudioReader r;
        std::vector<float> buf(4800 * 2);
        bool aok = r.open(m.path);
        float peak = 0;
        if (aok) { r.read(std::min(0.5, m.duration / 2), buf.data(), 4800); for (float v : buf) peak = std::max(peak, std::fabs(v)); }
        what += aok && peak > 0.001f ? "audio " : "audio:SILENT ";
        good &= aok && peak > 0.001f;
    }
    std::snprintf(line, sizeof line, "%s  %-22s %s %.1fs", good ? "OK  " : "FAIL", name.c_str(), what.c_str(), m.duration);
    return line;
}

static int runProbe(int argc, char** argv) {
    // FrameByFrame --probe file...   (opens each file the way the editor does and reports what works)
    int ok = 0, total = 0;
    for (int i = 2; i < argc; ++i) {
        ++total;
        std::string r = probeOne(argv[i]);
        if (r.rfind("OK", 0) == 0) ++ok;
        std::printf("%s\n", r.c_str());
    }
    std::printf("%d / %d files opened\n", ok, total);
    return ok == total ? 0 : 1;
}

#ifdef __EMSCRIPTEN__
extern "C" EMSCRIPTEN_KEEPALIVE void rf_probe(const char* path) { std::printf("[probe] %s\n", probeOne(path).c_str()); }
#endif

static int appMain(int argc, char** argv) {
    pro::load();
    av_log_set_level(AV_LOG_ERROR);
    if (argc > 1 && std::strcmp(argv[1], "--probe") == 0) return runProbe(argc, argv);
    if (argc > 1 && std::strcmp(argv[1], "--captions") == 0) return runHeadlessCaptions(argc, argv);
    if (argc > 1 && std::strcmp(argv[1], "--export") == 0) return runHeadlessExport(argc, argv);

    // Test/automation flags: --import <files...>  --select  --seek <t>  --text <preset>  --shot <out.rgba>  --save <proj.rfp>
    std::vector<std::string> imports;
    std::string shotPath, savePath, openPath;
    double seekT = -1;
    bool selectFirst = false;
    std::vector<int> textPresets;
    int leftTab = -1;
    std::string uiOpen;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--import") { while (i + 1 < argc && argv[i + 1][0] != '-') imports.push_back(argv[++i]); }
        else if (a == "--shot" && i + 1 < argc) shotPath = argv[++i];
        else if (a == "--save" && i + 1 < argc) savePath = argv[++i];
        else if (a == "--seek" && i + 1 < argc) seekT = std::atof(argv[++i]);
        else if (a == "--text" && i + 1 < argc) textPresets.push_back(std::atoi(argv[++i]));
        else if (a == "--tab" && i + 1 < argc) leftTab = std::atoi(argv[++i]);
        else if (a == "--ui" && i + 1 < argc) uiOpen = argv[++i];
        else if (a == "--select") selectFirst = true;
        else if (a == "--select-id") ++i;
        else if (a == "--play") {}
        else if (a == "--open" && i + 1 < argc) openPath = argv[++i];
        else if (a[0] != '-') imports.push_back(a);  // "Open with" a file
    }

#ifdef _WIN32
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FrameByFrame", SDL_GetError(), nullptr);
        return 1;
    }
#if defined(__EMSCRIPTEN__)
    const char* glsl = "#version 300 es";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#elif defined(__APPLE__)
    const char* glsl = "#version 150";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#else
    const char* glsl = "#version 130";
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_SetHint(SDL_HINT_IME_SHOW_UI, "1");
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);

    int winW = std::getenv("FBF_WIN_W") ? std::atoi(std::getenv("FBF_WIN_W")) : 1440, winH = std::getenv("FBF_WIN_H") ? std::atoi(std::getenv("FBF_WIN_H")) : 900;
    SDL_DisplayMode dm;
#ifdef __EMSCRIPTEN__
    {
        double cw, ch;
        emscripten_get_element_css_size("#canvas", &cw, &ch);
        winW = std::max(320, (int)cw);
        winH = std::max(240, (int)ch);
    }
#endif
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0 && shotPath.empty()) {
        winW = std::min(winW, dm.w - 40);
        winH = std::min(winH, dm.h - 80);
    }
#ifdef __EMSCRIPTEN__
    SDL_WindowFlags flags = (SDL_WindowFlags)(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
#else
    SDL_WindowFlags flags = (SDL_WindowFlags)(SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                              (shotPath.empty() ? SDL_WINDOW_MAXIMIZED : 0));
#endif
    SDL_Window* window = SDL_CreateWindow("FrameByFrame Video Editor", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, winW, winH, flags);
    if (!window) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FrameByFrame", SDL_GetError(), nullptr); return 1; }
#ifndef __EMSCRIPTEN__
    SDL_SetWindowMinimumSize(window, 1100, 680);
#endif
    SDL_GLContext gl = SDL_GL_CreateContext(window);
#if !defined(__APPLE__) && !defined(__EMSCRIPTEN__)
    if (!gl) {  // older drivers: fall back to OpenGL 2.1
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
        glsl = "#version 120";
        gl = SDL_GL_CreateContext(window);
    }
#endif
    if (!gl) {
        std::string msg = std::string("Could not start OpenGL. Please update your graphics driver.\n\n") + SDL_GetError();
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FrameByFrame", msg.c_str(), window);
        return 1;
    }
    SDL_GL_MakeCurrent(window, gl);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    float dpi = 1.0f;
    {
        float ddpi = 96;
        if (SDL_GetDisplayDPI(0, &ddpi, nullptr, nullptr) == 0 && ddpi > 110) dpi = std::min(2.0f, ddpi / 96.0f);
#if defined(__APPLE__) || defined(__EMSCRIPTEN__)
        dpi = 1.0f;  // HiDPI handled through the framebuffer scale
#endif
        if (const char* e = std::getenv("FBF_DPI")) dpi = std::clamp((float)std::atof(e), 0.75f, 2.5f);  // testing display scaling
    }
    applyTheme(dpi);
    float fontOversample = 1.0f;
#ifdef __EMSCRIPTEN__
    fontOversample = std::max(1.0f, (float)emscripten_get_device_pixel_ratio());
    io.FontGlobalScale = 1.0f / fontOversample;  // crisp text on high-DPI screens
#endif

    std::string assets = findAssets();
    std::string fontDir = assets + "/fonts";
    loadTextFonts(fontDir);
    UIFonts fonts;
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    static const ImWchar iconRange[] = {(ImWchar)kIconRange[0], (ImWchar)kIconRange[1], 0};
    std::string iconFile = fontDir + "/lucide-icons.ttf";
    // letters Poppins doesn't have (Yoruba e/o with dots, s with dot, Hausa hooked b/d/k, tone marks) from a DejaVu subset
    static const ImWchar extraRange[] = {0x0100, 0x02AF, 0x0300, 0x036F, 0x1E00, 0x1EFF, 0};
    auto addExtra = [&](float size, bool bold) {
        std::string ef = fontDir + (bold ? "/DejaVuSans-Extra-Bold.ttf" : "/DejaVuSans-Extra.ttf");
        if (FILE* t = std::fopen(ef.c_str(), "rb")) std::fclose(t);
        else return;  // optional: without it only the extra letters are missing
        ImFontConfig ec;
        ec.MergeMode = true;
        ec.OversampleH = 2;
        io.Fonts->AddFontFromFileTTF((fontDir + (bold ? "/DejaVuSans-Extra-Bold.ttf" : "/DejaVuSans-Extra.ttf")).c_str(), size * dpi * fontOversample * 0.92f, &ec, extraRange);
    };
    auto exists = [](const std::string& f) { if (FILE* t = std::fopen(f.c_str(), "rb")) { std::fclose(t); return true; } return false; };
    auto addWithIcons = [&](const char* file, float size) -> ImFont* {
        if (!exists(fontDir + "/" + file)) return nullptr;  // never crash over a missing font
        ImFont* f = io.Fonts->AddFontFromFileTTF((fontDir + "/" + file).c_str(), size * dpi * fontOversample, &cfg);
        if (!f) return nullptr;
        addExtra(size, std::string(file).find("Regular") == std::string::npos);
        ImFontConfig ic;
        ic.MergeMode = true;
        ic.PixelSnapH = true;
        ic.GlyphOffset = ImVec2(0, 2.0f * dpi * fontOversample);
        ic.GlyphMinAdvanceX = size * dpi * fontOversample;
        if (exists(iconFile)) io.Fonts->AddFontFromFileTTF(iconFile.c_str(), size * dpi * fontOversample, &ic, iconRange);
        return f;
    };
    fonts.regular = addWithIcons("Poppins-Regular.ttf", 15.0f);
    if (!fonts.regular) fonts.regular = io.Fonts->AddFontDefault();
    fonts.bold = addWithIcons("Poppins-SemiBold.ttf", 17.0f);
    fonts.big = exists(fontDir + "/Poppins-ExtraBold.ttf") ? io.Fonts->AddFontFromFileTTF((fontDir + "/Poppins-ExtraBold.ttf").c_str(), 19.0f * dpi * fontOversample, &cfg) : nullptr;
    if (fonts.big) addExtra(19.0f, true);
    fonts.tiny = addWithIcons("Poppins-Regular.ttf", 12.0f);
    fonts.title = exists(fontDir + "/Poppins-Bold.ttf") ? io.Fonts->AddFontFromFileTTF((fontDir + "/Poppins-Bold.ttf").c_str(), 30.0f * dpi * fontOversample, &cfg) : nullptr;
    if (fonts.title) addExtra(30.0f, true);
    {
        ImFontConfig ic;
        ic.PixelSnapH = true;
        fonts.icons = exists(iconFile) ? io.Fonts->AddFontFromFileTTF(iconFile.c_str(), 21.0f * dpi * fontOversample, &ic, iconRange) : nullptr;
    }

    ImGui_ImplSDL2_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init(glsl);

    Editor& editor = *new Editor();  // lives for the whole session (the web main loop outlives this function)
    editor.init(assets, fonts);
    if (!openPath.empty()) editor.openProject(openPath);
    if (!imports.empty()) editor.importFiles(imports);
    for (int tp : textPresets) editor.addTextPreset(tp);
    if (seekT >= 0) editor.setPlayhead(seekT);
    if (selectFirst) editor.selectFirstClip();
    if (leftTab >= 0) editor.setLeftTab(leftTab);
    if (!uiOpen.empty()) editor.debugOpen(uiOpen);
    int selectId = -1;
    for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--select-id" && i + 1 < argc) selectId = std::atoi(argv[i + 1]);
    if (selectId >= 0) editor.selectClip(selectId);
    for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--play") editor.play();

    static AppState app;
    app.window = window;
    app.editor = &editor;
    app.shotPath = shotPath;
    app.savePath = savePath;
#ifdef __EMSCRIPTEN__
    webio::install();
    EM_ASM({ if (Module.rfReady) Module.rfReady(); });
    emscripten_set_main_loop_arg([](void* a) { runFrame(*(AppState*)a); }, &app, 0, 0);
    return 0;
#else
    while (!app.quit) runFrame(app);
#endif

    editor.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

#ifdef __EMSCRIPTEN__
// Called from the page once the WebAssembly runtime and assets are ready.
extern "C" EMSCRIPTEN_KEEPALIVE int rf_main() {
    static char name[] = "framebyframe";
    char* argv[] = {name, nullptr};
    return appMain(1, argv);
}
#else
int main(int argc, char** argv) { return appMain(argc, argv); }
#endif
