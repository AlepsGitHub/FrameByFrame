// FrameByFrame - main editor UI (CapCut-style layout)
#pragma once
#include <SDL.h>

#include <atomic>
#include <map>
#include <set>
#include <memory>
#include <thread>
#include <string>
#include <vector>

#include "AudioMixer.h"
#include "Captions.h"
#include "Pro.h"
#include "BgRemove.h"
#include "Motion.h"
#include "Translate.h"
#include "Library.h"
#include "Exporter.h"
#include "FileBrowser.h"
#include "Project.h"
#include "Render.h"

struct ImFont;

struct UIFonts {
    ImFont* regular = nullptr;
    ImFont* bold = nullptr;
    ImFont* big = nullptr;
    ImFont* tiny = nullptr;
    ImFont* icons = nullptr;  // large icon-only font
    ImFont* title = nullptr;  // home screen headings
};

class Editor {
public:
    bool init(const std::string& assetsDir, UIFonts fonts);
    void shutdown();
    void frame();  // build the whole UI for this frame
    void onDropFile(const std::string& path);
    bool busy() const;  // true when the UI should keep redrawing continuously
    void importFiles(const std::vector<std::string>& paths);
    bool openProject(const std::string& path);
    // test helpers
    void selectFirstClip();
    void debugOpen(const std::string& what) {  // screenshots / tests
        if (what == "export") exportOpen_ = true;
        else if (what == "shortcuts") shortcutsOpen_ = true;
        else if (what == "fullscreen") previewMax_ = true;
        else if (what == "captionlist") { leftTab_ = 7; capView_ = 1; }
        else if (what == "pauses") pendingPauses_ = true;
        else if (what == "reframe") autoReframe(1080, 1920);
        else if (what == "settings") settingsOpen_ = true;
        else if (what == "settingspro") { settingsOpen_ = true; proFocus_ = true; }
        else if (what == "addtrack") openAddTrack_ = true;
        else if (what.rfind("feat:", 0) == 0) debugFeature(what.substr(5));
        else if (what.rfind("tab:", 0) == 0) forceTab_ = what.substr(4);
    }
    void setPlayhead(double t) { seek(t); }
    void addTextPreset(int idx);
    void setLeftTab(int t) { leftTab_ = t; }
    void play() { if (!playing_) togglePlay(); }
    void selectClip(int id) { selClip_ = id; }
    Project& project() { return proj_; }

private:
    // --- edit state & undo
    struct Snapshot { std::vector<Track> tracks; int w, h, nextId; uint32_t bg; std::string name; };
    Snapshot snap() const;
    void restore(const Snapshot& s);
    void pushUndo();
    void undo();
    void redo();
    void dirty() { needRender_ = true; modified_ = true; }

    // --- operations
    void addMediaToTimeline(int mediaId, int trackIdx = -1, double at = -1, bool withUndo = true);
    int insertTrack(TrackType type, int index);  // no undo; returns where it went
    void pruneEmptyTrack(int trackId);
    void splitAtPlayhead();
    void deleteSelected();
    void duplicateSelected();
    void extractAudio(int clipId);
    void addTrack(TrackType t);
    void resolveOverlaps(Track& t);
    bool trackHasOverlap(const Track& t) const;
    void setRatio(int w, int h);
    void newProject();
    void saveProject(bool saveAs);
    void removeMedia(int mediaId);
    void seek(double t);
    void togglePlay();
    void startAudio();
    void stopAudio();
    void pumpAudio();
    void toast(const std::string& msg);
    Clip* selected();
    Track* selectedTrack();

    // --- panels
    void drawTopBar(float x, float y, float w, float h);
    void drawLeftPanel(float x, float y, float w, float h);
    void drawMediaTab();
    void drawAudioTab();
    void drawTextTab();
    void drawFilterTab();
    void drawTransitionTab();
    void drawPlayer(float x, float y, float w, float h);
    void drawInspector(float x, float y, float w, float h);
    void drawTimeline(float x, float y, float w, float h);
    void drawExportDialog();
    void handleShortcuts();
    void updatePreviewTexture(int w, int h);
    void ensureMediaTexture(MediaItem& m);
    void startWaveform(MediaItem& m);
    // home screen & library
    void drawHome();
    void refreshLibrary();
    void freeLibraryTextures();
    void autosave(bool force);
    bool writeProject(const std::string& path, std::string& err);   // .fbf with thumbnail + version history
    void startPackage(const std::string& path);                      // one .fbf with every media file inside
    void drawPackageDialog();
    void drawVersionsDialog();
    int relinkMissing(Project& p, const std::vector<std::string>& dirs, int depth);  // returns number relinked
    void makeProjectThumb(std::vector<uint8_t>& rgba, int& w, int& h);
    void goHome();
    void startNewProject(int w, int h);
    void startFilmstrip(MediaItem& m);
    void applyXForm(Clip& c, const XForm& x);   // writes to the keyframe at the playhead, or the base transform
    void toggleKeyframe();
    void freezeFrame();
    void toggleReverse();
    void addSticker(const std::string& file);
    void loadStickers();
    void updateEffectThumbs();
    void drawStickerTab();
    void drawEffectsTab();
    void drawCaptionsTab();
    void applyCaptions(const std::vector<CaptionSegment>& segs);
    bool iconButton(const char* icon, const char* tip, bool enabled = true, bool active = false);
    void openImportDialog();
    void openProjectDialog();
    void updateFilterThumbs();

    Project proj_;
    std::string projectPath_;
    std::string assetsDir_;
    float leftW_ = 0, rightW_ = 0, timelineH_ = 0;
    int splitDrag_ = 0;
    bool shortcutsOpen_ = false;
    bool previewMax_ = false;
    std::string forceTab_;
    std::string inspTab_;
    bool openAddTrack_ = false;
    // pro layout (Premiere-style): tools, workspaces, meters, scopes
    int tool_ = 0;              // 0 select (V), 1 razor (C), 2 hand (H)
    int workspace_ = 0;         // 0 Edit, 1 Color, 2 Audio, 3 Captions
    float meterRawL_ = 0, meterRawR_ = 0, meterL_ = -90, meterR_ = -90, peakL_ = -90, peakR_ = -90;
    double peakTimeL_ = 0, peakTimeR_ = 0;
    bool clipL_ = false, clipR_ = false;  // went over 0 dB
    bool tcEdit_ = false;       // typing a timecode
    char tcBuf_[32] = "";
    bool safeMargins_ = false;
    bool mediaList_ = false;
    int exportRange_ = 0;       // 0 whole project, 1 In to Out    // project panel as a list
    int scopeMode_ = 0;         // 0 waveform, 1 RGB parade, 2 vectorscope, 3 histogram
    unsigned scopeTex_ = 0;
    double scopeT_ = -1;
    int scopeKind_ = -1;
    bool navDrag_ = false;
    int navEdge_ = 0;
    void drawMeters(float x, float y, float w, float h);
    void drawScopes(float x, float y, float w, float h);
    void drawMixer(float x, float y, float w, float h);
    void setWorkspace(int ws);
    void exportFrame();
    bool timecodeField(const char* id, float fontSize);
    int penDrag_ = -1;        // pen mask point being dragged
    // motion (stabilize / tracking) and proxies
    motion::Job motionJob_;
    int motionJobClip_ = -1;
    bool trackPick_ = false;   // drawing the box to track in the player
    bool erasePick_ = false;   // drawing a box to erase (object / watermark removal)
    int hlTarget_ = 1;
    tr::Job transJob_;
    int transLang_ = 2;          // index in tr::languages()
    bool transKeep_ = true;      // keep the original line above the translation
    char transEmail_[96] = "";
    std::vector<int> transIds_;  // caption clip ids being translated         // highlight reel length: 0=15s 1=30s 2=60s
    void buildHighlightReel(int clipId, const std::vector<std::pair<double, double>>& segs);
    bool trackBoxDrag_ = false;
    float trackBoxX0_ = 0, trackBoxY0_ = 0;
    bool useProxies_ = false;
    std::string uiLang_ = "en";
    int proxyGen_ = -1;
    void pumpMotion();
    void startTracking(Clip& c, float cx, float cy, float bw, float bh);
    int volDrag_ = -1;        // volume line point being dragged
    void addAdjustmentLayer();
    void groupSelected();     // compound clip from the selected clips
    void ungroupSelected();
    void debugFeature(const std::string& what);
    bool easePicker(Clip& c, int kfIndex);
    float addTrackAnchorX_ = 0, addTrackAnchorY_ = 0;
    int exportPreset_ = -1;
    // settings
    bool settingsOpen_ = false;
    int previewQuality_ = 0;            // 0 full, 1 half, 2 quarter
    int autosaveSecs_ = 20;
    std::string exportDir_;
    std::string updateRepo_ = "";       // "owner/repo" on GitHub for update checks
    std::string updateStatus_, updateUrl_;
    void loadSettings();
    void saveSettings();
    void drawSettings();
    // Pro features: small PRO pill, hover tip and the "it's a Pro feature" message
    void proBadge();
    void proTip(pro::Feature f);
    void proBlocked(pro::Feature f);
    bool proCheckbox(const char* label, bool* v, pro::Feature f);  // locked: shows off, click explains
    // Open-source edition: card pointing to the main app and the author's work (links in Links.h)
    void drawMainAppPromo(float width);
    void openLink(const char* url, const char* what);
    std::string proEmail_, proKey_, proMsg_;
    bool proFocus_ = false;
    void checkForUpdates();
    ModelDownloader updateDl_;
    std::string updateFile_;
    // voice-over recording
    SDL_AudioDeviceID recDev_ = 0;
    std::vector<float> recBuf_;
    bool recording_ = false, recMuteTimeline_ = true;
    double recStartT_ = 0, recCountdownEnd_ = -1;
    int recRate_ = 48000, recMicIdx_ = -1;
    float recLevel_ = 0;
    std::vector<std::string> mics_;
    void beginRecording();
    void stopRecording(bool keep);
    void pumpRecording();
    void drawVoiceOver();
    int importOne(const std::string& path);            // adds a file to the media bin, returns its id (-1 on failure)
    int addOnNewAudioTrack(int mediaId, double at, const char* name);
    // built-in sound library
    int libTab_ = 0;                    // 0 music, 1 sound effects
    std::string libPreview_;            // file being previewed
    uint64_t libPreviewEnd_ = 0;
    void drawSoundLibrary();
    void applyTemplate(int i);
    ModelDownloader installerDl_;
    std::string installerUrl_;
    void previewSound(const std::string& path);
    void addLibrarySound(const std::string& path, bool music);
    // text to speech
    std::vector<std::string> ttsVoices_;
    bool ttsLoaded_ = false;
    int ttsVoice_ = -1, ttsRate_ = 0;
    void textToSpeech(const Clip& c);
    // beats
    void detectBeats(MediaItem& m);
    // colour + fonts + reframe
    int curveCh_ = 0, hslBand_ = 0;
    int browserClip_ = -1;                  // clip a LUT / font pick applies to
    std::vector<std::pair<std::string, std::string>> fonts_list_;  // {name, path}
    bool fontsScanned_ = false;
    char fontSearch_[64] = {0};
    void scanFonts();
    void autoReframe(int w, int h);
    // AI background removal
    bgr::Job bgJob_;
    struct BgTask { std::string media; double t0, t1; };
    std::vector<BgTask> bgQueue_;
    void queueBgRemoval(const Clip& c);
    void pumpBgRemoval();
    double toastDur_ = 2.5;
    void drawToast(float X, float y, float W);
    int mediaFilter_ = 0;
    void drawShortcuts();
    unsigned int logoTex_ = 0;
    float logoAspect_ = 1;
    bool logoLoaded_ = false;
    void drawLogo(struct ImDrawList* dl, float x, float y, float h);
    UIFonts fonts_;
    bool modified_ = false;
    std::vector<Snapshot> undo_, redo_;

    // playback
    double playhead_ = 0;
    bool playing_ = false;
    SDL_AudioDeviceID audioDev_ = 0;
    double audioPos_ = 0, playStart_ = 0;
    long long samplesQueued_ = 0;
    Uint64 playStartTicks_ = 0;
    AudioMixer previewMixer_;

    // preview
    Compositor previewComp_;
    std::vector<uint8_t> previewPx_;
    unsigned int previewTex_ = 0;
    int previewW_ = 0, previewH_ = 0;
    bool needRender_ = true;
    double lastRenderedT_ = -1;

    // selection & timeline interaction
    int selClip_ = -1;
    float pps_ = 60.0f;  // pixels per second
    float scrollX_ = 0, scrollY_ = 0;
    bool snapping_ = true;
    enum class Drag { None, Scrub, Move, TrimL, TrimR, PlayerMove, PlayerScale, Box } drag_ = Drag::None;
    std::set<int> multiSel_;                 // extra selected clips (Ctrl/Shift-click or box select)
    std::map<int, double> groupOrig_;        // start times when a group drag began
    float boxX0_ = 0, boxY0_ = 0;
    float silenceMinGap_ = 0.5f;
    bool pendingPauses_ = false;
    void rippleDelete();
    int removeSilences(int clipId);          // returns number of pauses removed
    void toggleMarker();
    float dragMouseX_ = 0, dragMouseY_ = 0;
    Clip dragOrig_;
    XForm dragOrigX_;
    Snapshot dragSnap_;
    bool dragChanged_ = false;
    int dragSrcTrack_ = -1;
    int dragNewSlot_ = -1;
    bool fitPending_ = false;

    // panels
    int leftTab_ = 0;
    int inspectorTab_ = 0;
    int lastInspectedClip_ = -1;

    // filter thumbnails
    unsigned int filterTex_[(int)FilterPreset::Count] = {};
    int filterThumbFor_ = -2;
    int filterThumbW_ = 0, filterThumbH_ = 0;

    // dialogs
    FileBrowser browser_;
    bool exportOpen_ = false;
    ExportSettings exportSettings_;
    int exportResIdx_ = 2, exportFpsIdx_ = 2, exportQualityIdx_ = 1;
    Exporter exporter_;
    bool confirmNew_ = false;
    bool exportDownloaded_ = false;
    bool showHome_ = true;
    std::vector<ProjectInfo> library_;
    bool libraryLoaded_ = false;
    double lastAutosave_ = 0, lastSavedAt_ = 0;
    std::string homeSearch_;
    int homeSort_ = 0;
    int renameIdx_ = -1, deleteIdx_ = -1, versionsIdx_ = -1;
    std::vector<VersionInfo> versions_;
    bool packNext_ = false;
    std::thread packThread_;
    std::atomic<int> packState_{0};       // 0 idle, 1 running, 2 done, 3 failed
    std::atomic<float> packProgress_{0};
    std::atomic<bool> packCancel_{false};
    std::string packErr_, packPath_;
    std::string renameBuf_;
    Compositor thumbComp_;
    std::vector<std::unique_ptr<WaveformBuilder>> waveJobs_;
    std::vector<std::unique_ptr<FilmstripBuilder>> stripJobs_;
    struct StickerItem { std::string file; unsigned int tex = 0; };
    std::vector<StickerItem> stickers_;
    bool stickersLoaded_ = false;
    unsigned int effectTex_[(int)VideoEffect::Count] = {};
    int effectThumbFor_ = -2;
    // captions
    CaptionJob captionJob_;
    ModelDownloader downloader_;
    std::string modelPath_;
    CaptionOptions capOpt_;
    int capStyle_ = 0, capLangIdx_ = 0;
    float capPosY_ = 0.62f;
    bool capReplace_ = true;
    bool capAuto_ = true;
    bool capApplyAll_ = true;          // style edits on one caption apply to all
    bool capRemoveFillers_ = true;     // drop "um", "uh"...
    int capSource_ = 0;                // 0 all audio, 1 video clips, 2 audio tracks
    int capView_ = 0;                  // 0 generate, 1 edit list
    char capSearch_[128] = {0};
    void drawCaptionList();
    void exportSrt();               // auto-detect the spoken language
    std::string capLangCode_ = "en";    // used when auto-detect is off
    DetectedLanguage capDetected_;
    void startCaptions();
    bool capWasRunning_ = false;

    std::string toast_;
    double toastUntil_ = 0;
};
