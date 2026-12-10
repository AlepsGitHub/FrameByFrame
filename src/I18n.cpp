// FrameByFrame - app languages
#include "I18n.h"

#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_map>

namespace fs = std::filesystem;

namespace i18n {
namespace {
std::unordered_map<std::string, std::string> g_map;
std::unordered_map<std::string, std::string> g_cache;  // full strings (with icon / ##id) -> stable translated copies
std::string g_code = "en";

// leading private-use icon glyph(s) + spaces
size_t iconPrefix(const std::string& s) {
    size_t i = 0;
    while (i + 2 < s.size() && (unsigned char)s[i] == 0xEE) i += 3;
    if (i == 0) return 0;
    while (i < s.size() && s[i] == ' ') ++i;
    return i;
}
}  // namespace

std::vector<Language> available(const std::string& dir) {
    std::vector<Language> out{{"en", "English"}};
    std::error_code ec;
    for (auto& e : fs::directory_iterator(fs::u8path(dir), ec)) {
        if (e.path().extension() != ".txt") continue;
        std::ifstream f(e.path());
        std::string first;
        std::getline(f, first);  // "#name\tFrançais"
        std::string name = e.path().stem().u8string();
        if (first.rfind("#name\t", 0) == 0) name = first.substr(6);
        out.push_back({e.path().stem().u8string(), name});
    }
    return out;
}

bool load(const std::string& dir, const std::string& code) {
    g_map.clear();
    g_cache.clear();
    g_code = code;
    if (code == "en" || code.empty()) { g_code = "en"; return true; }
    std::ifstream f(fs::u8path(dir) / (code + ".txt"));
    if (!f) { g_code = "en"; return false; }
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::string k = line.substr(0, tab), v = line.substr(tab + 1);
        size_t p;
        while ((p = v.find("\\n")) != std::string::npos) v.replace(p, 2, "\n");
        if (!v.empty()) g_map[k] = v;
    }
    return true;
}

const std::string& current() { return g_code; }

const char* tr(const char* en) {
    if (g_map.empty() || !en || !*en) return en;
    auto c = g_cache.find(en);
    if (c != g_cache.end()) return c->second.empty() ? en : c->second.c_str();
    std::string s = en;
    size_t ip = iconPrefix(s);
    size_t hid = s.find("##");
    std::string core = s.substr(ip, (hid == std::string::npos ? s.size() : hid) - ip);
    auto it = g_map.find(core);
    std::string out;
    if (it != g_map.end()) out = s.substr(0, ip) + it->second + (hid == std::string::npos ? "" : s.substr(hid));
    auto& slot = g_cache[s];
    slot = out;
    return out.empty() ? en : slot.c_str();
}

std::string trs(const std::string& en) { return tr(en.c_str()); }

std::string trTip(const char* text) {
    if (g_map.empty()) return text;
    const char* whole = tr(text);
    if (whole != text) return whole;
    std::string s = text;
    auto bar = s.find('|');
    if (bar == std::string::npos) return s;
    std::string title = s.substr(0, bar), rest = s.substr(bar);
    // titles often end in "(Ctrl+X)": translate the words before it
    auto paren = title.find(" (");
    std::string words = paren == std::string::npos ? title : title.substr(0, paren);
    std::string tail = paren == std::string::npos ? "" : title.substr(paren);
    return trs(words) + tail + rest;
}

}  // namespace i18n
