// FrameByFrame - Pro features and licence keys
#include "Pro.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "Library.h"



namespace fs = std::filesystem;

namespace pro {

namespace {
bool g_unlocked = false;
std::string g_email;

std::string normEmail(std::string e) {
    e.erase(std::remove_if(e.begin(), e.end(), [](unsigned char c) { return std::isspace(c); }), e.end());
    for (auto& c : e) c = (char)std::tolower((unsigned char)c);
    return e;
}

}  // namespace

bool built() {
#ifdef FBF_PRO
    return true;
#else
    return false;
#endif
}

bool licensing() {
    return false;
}

bool unlocked() { return built(); }  // open-source edition: everything is unlocked
std::string licensedTo() { return licensing() && unlocked() ? g_email : std::string(); }

bool verify(const std::string& email, const std::string& key) {
    (void)email; (void)key;
    return false;
}

void load() {
    g_unlocked = false;
    if (!licensing()) return;
    std::ifstream f(fs::u8path(appConfigFile("licence.txt")));
    std::string email, key;
    std::getline(f, email);
    std::getline(f, key);
    if (!email.empty() && verify(email, key)) { g_unlocked = true; g_email = normEmail(email); }
}

bool activate(const std::string& email, const std::string& key, std::string& err) {
    if (!licensing()) { err = "This edition has every feature unlocked already."; return false; }
    if (normEmail(email).find('@') == std::string::npos) { err = "Type the email address you bought Pro with."; return false; }
    if (!verify(email, key)) { err = "That key doesn't match this email. Check both and try again."; return false; }
    std::ofstream f(fs::u8path(appConfigFile("licence.txt")));
    f << normEmail(email) << "\n" << key << "\n";
    g_unlocked = true;
    g_email = normEmail(email);
    return true;
}

void deactivate() {
    std::error_code ec;
    fs::remove(fs::u8path(appConfigFile("licence.txt")), ec);
    g_unlocked = false;
    g_email.clear();
}

const char* name(Feature f) {
    switch (f) {
        case Feature::AutoCaptions: return "Auto captions";
        case Feature::Export4K: return "2K and 4K export";
        case Feature::ExportHEVC: return "HEVC (H.265) export";
        case Feature::HardwareEncode: return "Graphics-card exports";
        case Feature::ReduceNoise: return "Reduce noise (AI)";
        case Feature::EnhanceVoice: return "Enhance voice";
        case Feature::TextToSpeech: return "Text to speech";
        case Feature::AutoDuck: return "Auto-duck";
    }
    return "";
}

std::string lockedTip(Feature f) {
    std::string what;
    switch (f) {
        case Feature::AutoCaptions: what = "Turns speech into captions automatically, word by word."; break;
        case Feature::Export4K: what = "Export in 2K and 4K. The free version exports up to 1080p."; break;
        case Feature::ExportHEVC: what = "Smaller files at the same quality with H.265. The free version exports H.264."; break;
        case Feature::HardwareEncode: what = "Much faster exports with your NVIDIA, AMD or Intel graphics card."; break;
        case Feature::ReduceNoise: what = "Removes fan, generator, wind and street noise from speech."; break;
        case Feature::EnhanceVoice: what = "Clearer, fuller, more even voice."; break;
        case Feature::TextToSpeech: what = "Reads your text aloud with a computer voice."; break;
        case Feature::AutoDuck: what = "Music dips automatically when people talk."; break;
    }
    std::string tail = built() ? "Unlock it in Settings > FrameByFrame Pro." : "Not available in the free version. Get FrameByFrame Pro to use it.";
    return std::string(name(f)) + "  -  PRO|" + what + "\n\n" + tail;
}

#ifdef FBF_TESTS
void unlockForTests() { g_unlocked = true; }
#endif

int maxShortSide() { return unlocked() ? 2160 : 1080; }

}  // namespace pro
