// FrameByFrame - caption translation (online, MyMemory translation service)
#include "Translate.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <urlmon.h>
#endif

namespace fs = std::filesystem;

namespace tr {

const std::vector<Lang>& languages() {
    static const std::vector<Lang> L = {
        {"en", "English"}, {"fr", "French"}, {"yo", "Yoruba"}, {"ha", "Hausa"}, {"ig", "Igbo"}, {"pcm", "Nigerian Pidgin"},
        {"sw", "Swahili"}, {"ar", "Arabic"}, {"es", "Spanish"}, {"pt", "Portuguese"}, {"de", "German"}, {"it", "Italian"},
        {"zh", "Chinese"}, {"hi", "Hindi"}, {"ru", "Russian"}, {"tr", "Turkish"}, {"ja", "Japanese"}, {"ko", "Korean"}};
    return L;
}

std::string urlEncode(const std::string& s) {
    std::string o;
    char b[4];
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
        else { std::snprintf(b, sizeof b, "%%%02X", c); o += b; }
    }
    return o;
}

static void appendUtf8(std::string& o, unsigned cp) {
    if (cp < 0x80) o += (char)cp;
    else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
    else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 63)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
}

std::string parseReply(const std::string& j) {
    size_t k = j.find("\"translatedText\"");
    if (k == std::string::npos) return "";
    k = j.find(':', k);
    if (k == std::string::npos) return "";
    k = j.find('"', k);
    if (k == std::string::npos) return "";
    std::string o;
    for (size_t i = k + 1; i < j.size(); ++i) {
        char c = j[i];
        if (c == '"') break;
        if (c != '\\' || i + 1 >= j.size()) { o += c; continue; }
        char e = j[++i];
        switch (e) {
            case 'n': o += '\n'; break;
            case 't': o += '\t'; break;
            case 'r': break;
            case '/': o += '/'; break;
            case 'u': {
                if (i + 4 >= j.size()) break;
                unsigned cp = (unsigned)std::strtoul(j.substr(i + 1, 4).c_str(), nullptr, 16);
                i += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 < j.size() && j[i + 1] == '\\' && j[i + 2] == 'u') {
                    unsigned lo = (unsigned)std::strtoul(j.substr(i + 3, 4).c_str(), nullptr, 16);
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    i += 6;
                }
                appendUtf8(o, cp);
                break;
            }
            default: o += e;
        }
    }
    // the service returns some HTML entities
    auto rep = [&](const char* a, const char* b) { size_t p; while ((p = o.find(a)) != std::string::npos) o.replace(p, std::strlen(a), b); };
    rep("&#39;", "'"); rep("&quot;", "\""); rep("&amp;", "&"); rep("&lt;", "<"); rep("&gt;", ">");
    return o;
}

std::vector<std::vector<int>> batches(const std::vector<std::string>& lines, size_t maxChars) {
    std::vector<std::vector<int>> out;
    std::vector<int> cur;
    size_t len = 0;
    for (int i = 0; i < (int)lines.size(); ++i) {
        size_t l = lines[i].size() + 1;
        if (!cur.empty() && len + l > maxChars) { out.push_back(cur); cur.clear(); len = 0; }
        cur.push_back(i);
        len += l;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

static bool httpGet(const std::string& url, const std::string& tmpFile, std::string& body) {
    bool ok = false;
#if defined(__EMSCRIPTEN__)
    (void)url; (void)tmpFile;
#elif defined(_WIN32)
    std::wstring wurl(url.begin(), url.end());
    ok = URLDownloadToFileW(nullptr, wurl.c_str(), fs::u8path(tmpFile).wstring().c_str(), 0, nullptr) == S_OK;
#else
    std::string cmd = "curl -L --fail --silent -o '" + tmpFile + "' '" + url + "'";
    ok = std::system(cmd.c_str()) == 0;
#endif
    if (!ok) return false;
    std::ifstream f(fs::u8path(tmpFile), std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    body = ss.str();
    std::error_code ec;
    fs::remove(fs::u8path(tmpFile), ec);
    return true;
}

static std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> v;
    std::string cur;
    for (char c : s) { if (c == '\n') { v.push_back(cur); cur.clear(); } else cur += c; }
    v.push_back(cur);
    return v;
}

Job::~Job() { cancel_ = true; if (th_.joinable()) th_.join(); }
void Job::reset() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
    cancel_ = false;
    running_ = finished_ = false;
    progress_ = 0;
    std::lock_guard<std::mutex> l(m_);
    err_.clear();
    out_.clear();
}

bool Job::start(const std::vector<std::string>& lines, const std::string& from, const std::string& to, const std::string& email, const std::string& tmpDir) {
#ifdef __EMSCRIPTEN__
    std::lock_guard<std::mutex> l(m_);
    err_ = "Translation needs the desktop app";
    finished_ = true;
    return false;
#endif
    if (running_) return false;
    reset();
    running_ = true;
    th_ = std::thread([=]() {
        std::vector<std::string> res(lines.size());
        auto groups = batches(lines, 450);
        std::error_code ec;
        fs::create_directories(fs::u8path(tmpDir), ec);
        std::string tmp = (fs::u8path(tmpDir) / "translate.json").u8string();
        std::string pair = urlEncode((from.empty() || from == "auto" ? std::string("en") : from) + "|" + to);
        auto ask = [&](const std::string& text, std::string& out) {
            std::string url = "https://api.mymemory.translated.net/get?q=" + urlEncode(text) + "&langpair=" + pair;
            if (!email.empty()) url += "&de=" + urlEncode(email);
            std::string body;
            if (!httpGet(url, tmp, body)) return false;
            if (body.find("QUOTA") != std::string::npos || body.find("\"responseStatus\":429") != std::string::npos) {
                std::lock_guard<std::mutex> l(m_);
                err_ = "The free translation limit for today is used up - add your email in the box to get more, or try tomorrow.";
                return false;
            }
            out = parseReply(body);
            return !out.empty();
        };
        for (size_t g = 0; g < groups.size() && !cancel_; ++g) {
            std::string joined;
            for (size_t k = 0; k < groups[g].size(); ++k) joined += (k ? "\n" : "") + lines[groups[g][k]];
            std::string got;
            bool ok = ask(joined, got);
            std::vector<std::string> parts = ok ? splitLines(got) : std::vector<std::string>();
            if (ok && parts.size() == groups[g].size()) {
                for (size_t k = 0; k < parts.size(); ++k) res[groups[g][k]] = parts[k];
            } else {  // lines got merged: one request per line
                for (int idx : groups[g]) {
                    if (cancel_) break;
                    std::string one;
                    if (ask(lines[idx], one)) res[idx] = one;
                    else {
                        std::lock_guard<std::mutex> l(m_);
                        if (err_.empty()) err_ = "Could not reach the translation service - check your internet connection.";
                    }
                    if (!err_.empty()) break;
                }
            }
            progress_ = (g + 1) / float(groups.size());
            if (!error().empty()) break;
        }
        {
            std::lock_guard<std::mutex> l(m_);
            out_ = std::move(res);
        }
        finished_ = true;
        running_ = false;
    });
    return true;
}

}  // namespace tr
