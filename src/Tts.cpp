#include "Tts.h"

#include "Pro.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <sapi.h>
#endif

namespace tts {

#ifdef FBF_PRO

#ifdef _WIN32
// GUIDs written out so no extra import library is needed
static const GUID kCLSID_SpVoice = {0x96749377, 0x3391, 0x11D2, {0x9E, 0xE3, 0x00, 0xC0, 0x4F, 0x79, 0x73, 0x96}};
static const GUID kIID_ISpVoice = {0x6C44DF74, 0x72B9, 0x4992, {0xA1, 0xEC, 0xEF, 0x99, 0x6E, 0x04, 0x22, 0xD4}};
static const GUID kCLSID_SpStream = {0x715D9C59, 0x4442, 0x11D2, {0x96, 0x05, 0x00, 0xC0, 0x4F, 0x8E, 0xE6, 0x28}};
static const GUID kIID_ISpStream = {0x12E3CCA9, 0x7518, 0x44C5, {0xA5, 0xE7, 0xBA, 0x5A, 0x79, 0xCB, 0x92, 0x9E}};
static const GUID kSPDFID_WaveFormatEx = {0xC31ADBAE, 0x527F, 0x4ff5, {0xA2, 0x30, 0xF6, 0x2B, 0xB6, 0x1F, 0xF7, 0x0C}};
static const GUID kCLSID_SpObjectTokenCategory = {0xA910187F, 0x0C7A, 0x45AC, {0x92, 0xCC, 0x59, 0xED, 0xAF, 0xB7, 0x7B, 0x53}};
static const GUID kIID_ISpObjectTokenCategory = {0x2D3D3845, 0x39AF, 0x4850, {0xBB, 0xF9, 0x40, 0xB4, 0x97, 0x80, 0x01, 0x1D}};

static std::wstring widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    if (!w.empty() && w.back() == 0) w.pop_back();
    return w;
}
static std::string narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    if (!s.empty() && s.back() == 0) s.pop_back();
    return s;
}

struct ComInit {
    bool ok;
    ComInit() { ok = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) || true; }
    ~ComInit() { CoUninitialize(); }
};

static std::vector<ISpObjectToken*> voiceTokens() {
    std::vector<ISpObjectToken*> out;
    ISpObjectTokenCategory* cat = nullptr;
    if (FAILED(CoCreateInstance(kCLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, kIID_ISpObjectTokenCategory, (void**)&cat))) return out;
    if (SUCCEEDED(cat->SetId(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices", FALSE))) {
        IEnumSpObjectTokens* en = nullptr;
        if (SUCCEEDED(cat->EnumTokens(nullptr, nullptr, &en)) && en) {
            ISpObjectToken* t = nullptr;
            ULONG got = 0;
            while (en->Next(1, &t, &got) == S_OK && got) out.push_back(t);
            en->Release();
        }
    }
    cat->Release();
    return out;
}

bool available() { return true; }

std::vector<std::string> voices() {
    ComInit com;
    std::vector<std::string> names;
    for (ISpObjectToken* t : voiceTokens()) {
        LPWSTR desc = nullptr;
        if (SUCCEEDED(t->GetStringValue(nullptr, &desc)) && desc) { names.push_back(narrow(desc)); CoTaskMemFree(desc); }
        else names.push_back("Voice " + std::to_string(names.size() + 1));
        t->Release();
    }
    return names;
}

bool speakToWav(const std::string& text, int voice, int rate, const std::string& wavPath, std::string& err) {
    if (!pro::unlocked()) { err = "Text to speech is a FrameByFrame Pro feature"; return false; }
    ComInit com;
    ISpVoice* v = nullptr;
    if (FAILED(CoCreateInstance(kCLSID_SpVoice, nullptr, CLSCTX_ALL, kIID_ISpVoice, (void**)&v))) { err = "Windows speech isn't available on this PC"; return false; }
    if (voice >= 0) {
        auto toks = voiceTokens();
        if (voice < (int)toks.size()) v->SetVoice(toks[voice]);
        for (auto* t : toks) t->Release();
    }
    v->SetRate(rate);
    ISpStream* st = nullptr;
    if (FAILED(CoCreateInstance(kCLSID_SpStream, nullptr, CLSCTX_ALL, kIID_ISpStream, (void**)&st))) { v->Release(); err = "Couldn't create the audio file"; return false; }
    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1;
    wfx.nSamplesPerSec = 48000;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = 2;
    wfx.nAvgBytesPerSec = 96000;
    std::wstring wp = widen(wavPath);
    bool ok = false;
    if (SUCCEEDED(st->BindToFile(wp.c_str(), SPFM_CREATE_ALWAYS, &kSPDFID_WaveFormatEx, &wfx, 0))) {
        v->SetOutput(st, TRUE);
        std::wstring wt = widen(text);
        ok = SUCCEEDED(v->Speak(wt.c_str(), SPF_DEFAULT | SPF_IS_NOT_XML, nullptr));
        v->WaitUntilDone(60000);
        st->Close();
    }
    st->Release();
    v->Release();
    if (!ok) err = "Windows speech couldn't read that text";
    return ok;
}

#else

static bool hasEspeak() {
#ifdef __EMSCRIPTEN__
    return false;
#else
    return std::system("command -v espeak-ng >/dev/null 2>&1") == 0;
#endif
}
bool available() { return hasEspeak(); }
std::vector<std::string> voices() {
    if (!hasEspeak()) return {};
    return {"English (female)", "English (male)", "English (US)"};
}
bool speakToWav(const std::string& text, int voice, int rate, const std::string& wavPath, std::string& err) {
    if (!pro::unlocked()) { err = "Text to speech is a FrameByFrame Pro feature"; return false; }
#ifdef __EMSCRIPTEN__
    (void)text; (void)voice; (void)rate; (void)wavPath;
    err = "Text to speech works in the Windows app";
    return false;
#else
    if (!hasEspeak()) { err = "Install espeak-ng for text to speech on Linux"; return false; }
    std::string txt = std::filesystem::path(wavPath).string() + ".txt";
    if (FILE* f = std::fopen(txt.c_str(), "wb")) { std::fwrite(text.data(), 1, text.size(), f); std::fclose(f); }
    const char* vs[] = {"en+f3", "en+m3", "en-us"};
    std::string cmd = "espeak-ng -v " + std::string(vs[std::max(0, std::min(2, voice))]) + " -s " + std::to_string(175 + rate * 12) +
                      " -f '" + txt + "' -w '" + wavPath + "'";
    bool ok = std::system(cmd.c_str()) == 0;
    std::remove(txt.c_str());
    if (!ok) err = "espeak-ng failed";
    return ok;
#endif
}
#endif

#else
// Free version: text to speech is a Pro feature.
bool available() { return false; }
std::vector<std::string> voices() { return {}; }
bool speakToWav(const std::string&, int, int, const std::string&, std::string& err) {
    err = "Text to speech is a FrameByFrame Pro feature";
    return false;
}
#endif  // FBF_PRO

}  // namespace tts
