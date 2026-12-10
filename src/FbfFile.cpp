// FrameByFrame .fbf container - see FbfFile.h for the layout.
#include "FbfFile.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <sstream>

#include "miniz.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace fbf {

// ---------------------------------------------------------------------------------------------
// SHA-256 / HMAC
// ---------------------------------------------------------------------------------------------
namespace {
struct Sha256 {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t buf[64];
    size_t bufLen = 0;
    uint64_t total = 0;
    static uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const uint8_t* p) {
        static const uint32_t K[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
            0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
            0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
            0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
            0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
            0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t t1 = hh + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
            uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    void update(const void* data, size_t len) {
        const uint8_t* p = (const uint8_t*)data;
        total += len;
        while (len) {
            size_t n = std::min(len, 64 - bufLen);
            memcpy(buf + bufLen, p, n);
            bufLen += n; p += n; len -= n;
            if (bufLen == 64) { block(buf); bufLen = 0; }
        }
    }
    void final(uint8_t out[32]) {
        uint64_t bits = total * 8;
        uint8_t pad = 0x80;
        update(&pad, 1);
        uint8_t z = 0;
        while (bufLen != 56) update(&z, 1);
        uint8_t lb[8];
        for (int i = 0; i < 8; ++i) lb[i] = (uint8_t)(bits >> (56 - 8 * i));
        update(lb, 8);
        for (int i = 0; i < 8; ++i) { out[i * 4] = h[i] >> 24; out[i * 4 + 1] = h[i] >> 16; out[i * 4 + 2] = h[i] >> 8; out[i * 4 + 3] = h[i]; }
    }
};

std::string toHex(const uint8_t* d, size_t n) {
    static const char* x = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += x[d[i] >> 4]; s += x[d[i] & 15]; }
    return s;
}

struct Hmac {
    Sha256 inner, outer;
    explicit Hmac(const std::string& key) {
        uint8_t k[64] = {0};
        if (key.size() > 64) { Sha256 s; s.update(key.data(), key.size()); s.final(k); }
        else memcpy(k, key.data(), key.size());
        uint8_t ip[64], op[64];
        for (int i = 0; i < 64; ++i) { ip[i] = k[i] ^ 0x36; op[i] = k[i] ^ 0x5c; }
        inner.update(ip, 64); outer.update(op, 64);
    }
    void update(const void* d, size_t n) { inner.update(d, n); }
    void final(uint8_t out[32]) { uint8_t ih[32]; inner.final(ih); outer.update(ih, 32); outer.final(out); }
};

// ---------------------------------------------------------------------------------------------
// ChaCha20 (RFC 8439), streaming
// ---------------------------------------------------------------------------------------------
struct ChaCha {
    uint32_t st[16];
    uint8_t ks[64];
    int pos = 64;
    static uint32_t rd(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
    static uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
    ChaCha(const uint8_t key[32], const uint8_t nonce[12], uint32_t counter) {
        st[0] = 0x61707865; st[1] = 0x3320646e; st[2] = 0x79622d32; st[3] = 0x6b206574;
        for (int i = 0; i < 8; ++i) st[4 + i] = rd(key + 4 * i);
        st[12] = counter;
        for (int i = 0; i < 3; ++i) st[13 + i] = rd(nonce + 4 * i);
    }
    void next() {
        uint32_t x[16];
        memcpy(x, st, sizeof x);
#define QR(a, b, c, d) x[a] += x[b]; x[d] = rol(x[d] ^ x[a], 16); x[c] += x[d]; x[b] = rol(x[b] ^ x[c], 12); \
                       x[a] += x[b]; x[d] = rol(x[d] ^ x[a], 8);  x[c] += x[d]; x[b] = rol(x[b] ^ x[c], 7);
        for (int i = 0; i < 10; ++i) {
            QR(0, 4, 8, 12) QR(1, 5, 9, 13) QR(2, 6, 10, 14) QR(3, 7, 11, 15)
            QR(0, 5, 10, 15) QR(1, 6, 11, 12) QR(2, 7, 8, 13) QR(3, 4, 9, 14)
        }
#undef QR
        for (int i = 0; i < 16; ++i) {
            uint32_t v = x[i] + st[i];
            ks[i * 4] = v; ks[i * 4 + 1] = v >> 8; ks[i * 4 + 2] = v >> 16; ks[i * 4 + 3] = v >> 24;
        }
        st[12]++;
        pos = 0;
    }
    void apply(uint8_t* d, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            if (pos == 64) next();
            d[i] ^= ks[pos++];
        }
    }
};

// The app secret. Combined with each file's random salt, so no two files share a key.
// Official builds use a private key kept outside the public repository (src/FbfSecret.local.h).
// Open-source builds without it use the placeholder below: they make and open their own .fbf
// files, but cannot open files saved by official FrameByFrame builds (and vice versa).
#if __has_include("FbfSecret.local.h")
#include "FbfSecret.local.h"
#else
const char kSecret[] = "FrameByFrame/fbf/open-source-build/0000000000000000";
#endif

constexpr uint8_t kSig[8] = {0x89, 'F', 'B', 'F', 0x0D, 0x0A, 0x1A, 0x0A};
constexpr size_t kHeaderSize = 8 + 2 + 2 + 4 + 16 + 4;
constexpr size_t kChunkHeaderSize = 4 + 4 + 8 + 8 + 4;
constexpr uint32_t kFlagDeflate = 1, kFlagEncrypted = 2;
constexpr uint32_t kFileFlagPackaged = 1;

constexpr uint32_t fourcc(const char* s) { return (uint32_t)(uint8_t)s[0] | (uint32_t)(uint8_t)s[1] << 8 | (uint32_t)(uint8_t)s[2] << 16 | (uint32_t)(uint8_t)s[3] << 24; }
const uint32_t META = fourcc("META"), THMB = fourcc("THMB"), PROJ = fourcc("PROJ"), MEDI = fourcc("MEDI"), SIGN = fourcc("SIGN");

struct Keys {
    uint8_t enc[32];
    uint8_t nonceTail[8];
    std::string sign;
};
Keys deriveKeys(const uint8_t salt[16]) {
    Keys k;
    { Sha256 s; s.update(kSecret, sizeof kSecret - 1); s.update(salt, 16); s.update("enc", 3); s.final(k.enc); }
    { uint8_t t[32]; Sha256 s; s.update(salt, 16); s.update("nonce", 5); s.final(t); memcpy(k.nonceTail, t, 8); }
    { uint8_t t[32]; Sha256 s; s.update(kSecret, sizeof kSecret - 1); s.update(salt, 16); s.update("sign", 4); s.final(t);
      k.sign.assign((const char*)t, 32); }
    return k;
}
void chunkNonce(const Keys& k, uint32_t index, uint8_t nonce[12]) {
    nonce[0] = index; nonce[1] = index >> 8; nonce[2] = index >> 16; nonce[3] = index >> 24;
    memcpy(nonce + 4, k.nonceTail, 8);
}

void put16(std::string& b, uint16_t v) { b += (char)v; b += (char)(v >> 8); }
void put32(std::string& b, uint32_t v) { for (int i = 0; i < 4; ++i) b += (char)(v >> (8 * i)); }
void put64(std::string& b, uint64_t v) { for (int i = 0; i < 8; ++i) b += (char)(v >> (8 * i)); }
uint16_t get16(const uint8_t* p) { return p[0] | p[1] << 8; }
uint32_t get32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
uint64_t get64(const uint8_t* p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

uint32_t crc(const void* d, size_t n, uint32_t prev = 0) { return (uint32_t)mz_crc32(prev, (const unsigned char*)d, n); }

std::string chunkHeader(uint32_t type, uint32_t flags, uint64_t stored, uint64_t raw, uint32_t c) {
    std::string h;
    put32(h, type); put32(h, flags); put64(h, stored); put64(h, raw); put32(h, c);
    return h;
}

int64_t nowUnix() { return (int64_t)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

std::string escv(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '%' || c == '\n' || c == '\r' || c == '=') { char b[4]; snprintf(b, 4, "%%%02X", (unsigned char)c); o += b; }
        else o += c;
    }
    return o;
}
std::string unescv(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) { o += (char)std::stoi(s.substr(i + 1, 2), nullptr, 16); i += 2; }
        else o += s[i];
    }
    return o;
}

std::string metaText(const Meta& m) {
    std::ostringstream o;
    o.precision(10);
    o << "name=" << escv(m.name) << "\nid=" << m.projectId << "\napp=" << escv(m.appVersion) << "\nw=" << m.width << "\nh=" << m.height
      << "\nduration=" << m.duration << "\nclips=" << m.clips << "\nmedia=" << m.mediaCount << "\ncreated=" << m.created
      << "\nmodified=" << m.modified << "\npackaged=" << (m.packaged ? 1 : 0) << "\npackagedBytes=" << m.packagedBytes << "\n";
    return o.str();
}
Meta parseMeta(const std::string& t) {
    std::map<std::string, std::string> kv;
    std::istringstream in(t);
    std::string line;
    while (std::getline(in, line)) {
        auto e = line.find('=');
        if (e != std::string::npos) kv[line.substr(0, e)] = line.substr(e + 1);
    }
    auto num = [&](const char* k) { auto i = kv.find(k); return i == kv.end() ? 0.0 : std::atof(i->second.c_str()); };
    Meta m;
    m.name = unescv(kv["name"]); m.projectId = kv["id"]; m.appVersion = unescv(kv["app"]);
    m.width = (int)num("w"); m.height = (int)num("h"); m.duration = num("duration");
    m.clips = (int)num("clips"); m.mediaCount = (int)num("media");
    m.created = (int64_t)num("created"); m.modified = (int64_t)num("modified");
    m.packaged = num("packaged") != 0; m.packagedBytes = (uint64_t)num("packagedBytes");
    return m;
}

bool deflateBuf(const std::string& in, std::string& out) {
    mz_ulong n = mz_compressBound((mz_ulong)in.size());
    out.resize(n);
    if (mz_compress2((unsigned char*)&out[0], &n, (const unsigned char*)in.data(), (mz_ulong)in.size(), 9) != MZ_OK) return false;
    out.resize(n);
    return true;
}
bool inflateBuf(const std::string& in, size_t rawSize, std::string& out) {
    out.resize(rawSize);
    mz_ulong n = (mz_ulong)rawSize;
    if (rawSize == 0) return true;
    if (mz_uncompress((unsigned char*)&out[0], &n, (const unsigned char*)in.data(), (mz_ulong)in.size()) != MZ_OK) return false;
    return n == rawSize;
}

// A path that can't escape the folder it is joined to.
std::string safeFileName(std::string n) {
    n = fs::u8path(n).filename().u8string();
    std::string o;
    for (char c : n) o += (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || (unsigned char)c < 32) ? '_' : c;
    while (!o.empty() && (o[0] == '.' || o[0] == ' ')) o.erase(0, 1);
    if (o.empty()) o = "media";
    return o;
}

bool replaceFile(const fs::path& from, const fs::path& to) {
#ifdef _WIN32
    return MoveFileExW(from.wstring().c_str(), to.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code ec;
    fs::rename(from, to, ec);
    return !ec;
#endif
}

class Reader {
public:
    std::ifstream f;
    uint64_t size = 0;
    bool open(const std::string& path) {
        f.open(fs::u8path(path), std::ios::binary);
        if (!f) return false;
        f.seekg(0, std::ios::end);
        size = (uint64_t)f.tellg();
        f.seekg(0);
        return true;
    }
    bool read(void* d, size_t n) { f.read((char*)d, (std::streamsize)n); return (size_t)f.gcount() == n; }
    uint64_t tell() { return (uint64_t)f.tellg(); }
};

struct ChunkHead {
    uint32_t type = 0, flags = 0, crc = 0;
    uint64_t stored = 0, raw = 0;
    uint8_t bytes[kChunkHeaderSize];
};

bool readHeader(Reader& r, uint8_t hdr[kHeaderSize], std::string& err) {
    if (r.size < kHeaderSize || !r.read(hdr, kHeaderSize)) { err = "This file is empty or cut short."; return false; }
    if (memcmp(hdr, kSig, 8) != 0) {
        if (memcmp(hdr + 1, "FBF", 3) == 0) err = "This project file was damaged in transfer (line endings were changed). Re-copy it in binary mode.";
        else err = "This isn't a FrameByFrame project file.";
        return false;
    }
    if (crc(hdr, kHeaderSize - 4) != get32(hdr + kHeaderSize - 4)) { err = "The project file header is damaged."; return false; }
    uint16_t minReader = get16(hdr + 10);
    if (minReader > kVersion) {
        err = "This project was saved by a newer version of FrameByFrame. Please update the app to open it.";
        return false;
    }
    return true;
}

bool readChunkHead(Reader& r, ChunkHead& c) {
    if (!r.read(c.bytes, kChunkHeaderSize)) return false;
    c.type = get32(c.bytes); c.flags = get32(c.bytes + 4); c.stored = get64(c.bytes + 8); c.raw = get64(c.bytes + 16); c.crc = get32(c.bytes + 24);
    return true;
}

// Reads a small (non-media) chunk body, decrypts, inflates and checks it.
bool readSmallChunk(Reader& r, const ChunkHead& c, const Keys& k, uint32_t index, std::string& out) {
    if (c.stored > (uint64_t)512 * 1024 * 1024 || c.raw > (uint64_t)1024 * 1024 * 1024) return false;
    std::string body(c.stored, '\0');
    if (c.stored && !r.read(&body[0], c.stored)) return false;
    if (c.flags & kFlagEncrypted) {
        uint8_t n[12]; chunkNonce(k, index, n);
        ChaCha cc(k.enc, n, 1);
        cc.apply((uint8_t*)&body[0], body.size());
    }
    if (c.flags & kFlagDeflate) { if (!inflateBuf(body, c.raw, out)) return false; }
    else out.swap(body);
    return crc(out.data(), out.size()) == c.crc;
}

std::string chunkName(uint32_t t) {
    if (t == META) return "project details";
    if (t == THMB) return "preview picture";
    if (t == PROJ) return "timeline";
    if (t == MEDI) return "embedded media";
    return "section";
}
}  // namespace

// ---------------------------------------------------------------------------------------------
// Public helpers
// ---------------------------------------------------------------------------------------------
std::string sha256Hex(const void* data, size_t len) { Sha256 s; s.update(data, len); uint8_t o[32]; s.final(o); return toHex(o, 32); }
std::string hmacSha256Hex(const std::string& key, const void* data, size_t len) { Hmac h(key); h.update(data, len); uint8_t o[32]; h.final(o); return toHex(o, 32); }
void chacha20Xor(const uint8_t key[32], const uint8_t nonce[12], uint32_t counter, uint8_t* data, size_t len) { ChaCha c(key, nonce, counter); c.apply(data, len); }

std::string newProjectId() {
    std::random_device rd;
    uint8_t b[16];
    for (auto& x : b) x = (uint8_t)rd();
    uint64_t t = (uint64_t)std::chrono::steady_clock::now().time_since_epoch().count();
    for (int i = 0; i < 8; ++i) b[i] ^= (uint8_t)(t >> (8 * i));
    return toHex(b, 16);
}

std::string fingerprint(const std::string& mediaPath, uint64_t* sizeOut) {
    std::ifstream f(fs::u8path(mediaPath), std::ios::binary);
    if (!f) return "";
    f.seekg(0, std::ios::end);
    uint64_t size = (uint64_t)f.tellg();
    if (sizeOut) *sizeOut = size;
    Sha256 s;
    uint8_t sz[8];
    for (int i = 0; i < 8; ++i) sz[i] = (uint8_t)(size >> (8 * i));
    s.update(sz, 8);
    const uint64_t span = 1 << 20;
    std::vector<char> buf((size_t)std::min<uint64_t>(span, size));
    f.seekg(0);
    f.read(buf.data(), (std::streamsize)buf.size());
    s.update(buf.data(), (size_t)f.gcount());
    if (size > span) {
        uint64_t tail = std::min<uint64_t>(span, size - span);
        buf.resize((size_t)tail);
        f.seekg((std::streamoff)(size - tail));
        f.read(buf.data(), (std::streamsize)tail);
        s.update(buf.data(), (size_t)f.gcount());
    }
    uint8_t o[32];
    s.final(o);
    return toHex(o, 16);  // 128 bits is plenty to tell files apart
}

bool isFbf(const std::string& path) {
    std::ifstream f(fs::u8path(path), std::ios::binary);
    uint8_t s[8];
    if (!f.read((char*)s, 8)) return false;
    return memcmp(s, kSig, 8) == 0 || memcmp(s + 1, "FBF", 3) == 0;
}

// ---------------------------------------------------------------------------------------------
// Save
// ---------------------------------------------------------------------------------------------
bool save(const Project& src, const std::string& path, const SaveOptions& opt, std::string& err) {
    Project p = src;
    if (p.projectId.empty()) p.projectId = newProjectId();
    int64_t now = nowUnix();
    if (p.created == 0) p.created = now;

    // fill in size + fingerprint so the project can find its media again if files move
    std::vector<const MediaItem*> toPack;
    uint64_t packBytes = 0;
    for (auto& m : p.media) {
        if (m.sticker) continue;
        std::error_code ec;
        bool exists = fs::exists(fs::u8path(m.path), ec);
        if (exists && (m.fingerprint.empty() || m.fileSize != (uint64_t)fs::file_size(fs::u8path(m.path), ec)))
            m.fingerprint = fingerprint(m.path, &m.fileSize);
        if (opt.package) {
            if (!exists) { err = "Can't package: \"" + m.name + "\" is missing. Relink it first."; return false; }
            toPack.push_back(&m);
            packBytes += m.fileSize;
        }
    }

    Meta meta;
    meta.name = p.name; meta.projectId = p.projectId; meta.appVersion = kAppVersion;
    meta.width = p.width; meta.height = p.height; meta.duration = p.duration();
    for (auto& t : p.tracks) meta.clips += (int)t.clips.size();
    for (auto& m : p.media) if (!m.sticker) meta.mediaCount++;
    meta.created = p.created; meta.modified = opt.modifiedOverride ? opt.modifiedOverride : now;
    meta.packaged = opt.package; meta.packagedBytes = packBytes;

    uint8_t salt[16];
    { std::random_device rd; for (auto& b : salt) b = (uint8_t)rd(); }
    Keys k = deriveKeys(salt);

    std::string hdr(kSig, kSig + 8);
    put16(hdr, kVersion); put16(hdr, 1);
    put32(hdr, opt.package ? kFileFlagPackaged : 0);
    hdr.append((const char*)salt, 16);
    put32(hdr, crc(hdr.data(), hdr.size()));

    fs::path target = fs::u8path(path);
    fs::path tmp = target;
    tmp += ".saving";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) { err = "Can't write to this folder. Check that it isn't read-only."; return false; }
    out.write(hdr.data(), (std::streamsize)hdr.size());

    Hmac sig(k.sign);
    sig.update(hdr.data(), hdr.size());
    uint32_t index = 0;

    auto writeSmall = [&](uint32_t type, const std::string& raw) {
        std::string body;
        uint32_t flags = kFlagEncrypted;
        if (deflateBuf(raw, body) && body.size() < raw.size()) flags |= kFlagDeflate;
        else body = raw;
        uint8_t n[12]; chunkNonce(k, index, n);
        ChaCha cc(k.enc, n, 1);
        if (!body.empty()) cc.apply((uint8_t*)&body[0], body.size());
        std::string h = chunkHeader(type, flags, body.size(), raw.size(), crc(raw.data(), raw.size()));
        out.write(h.data(), (std::streamsize)h.size());
        out.write(body.data(), (std::streamsize)body.size());
        sig.update(h.data(), h.size());
        ++index;
    };

    writeSmall(META, metaText(meta));
    if (opt.thumb && opt.thumbW > 0 && opt.thumbH > 0 && opt.thumb->size() >= (size_t)opt.thumbW * opt.thumbH * 4) {
        std::string t;
        put32(t, (uint32_t)opt.thumbW); put32(t, (uint32_t)opt.thumbH);
        t.append((const char*)opt.thumb->data(), (size_t)opt.thumbW * opt.thumbH * 4);
        writeSmall(THMB, t);
    }
    writeSmall(PROJ, serializeProject(p, path));

    // embedded media, streamed so packaging a 4 GB clip doesn't need 4 GB of memory
    uint64_t done = 0;
    std::vector<char> buf(1 << 20);
    for (const MediaItem* m : toPack) {
        std::string sub;
        put32(sub, (uint32_t)m->id);
        std::string nm = fs::u8path(m->path).filename().u8string();
        put32(sub, (uint32_t)nm.size());
        sub += nm;
        uint64_t raw = sub.size() + m->fileSize;
        std::streampos headPos = out.tellp();
        std::string h = chunkHeader(MEDI, kFlagEncrypted, raw, raw, 0);
        out.write(h.data(), (std::streamsize)h.size());
        uint8_t n[12]; chunkNonce(k, index, n);
        ChaCha cc(k.enc, n, 1);
        uint32_t c = crc(sub.data(), sub.size());
        cc.apply((uint8_t*)&sub[0], sub.size());
        out.write(sub.data(), (std::streamsize)sub.size());
        std::ifstream in(fs::u8path(m->path), std::ios::binary);
        uint64_t left = m->fileSize;
        while (left && in) {
            if (opt.cancel && opt.cancel->load()) { out.close(); std::error_code ec; fs::remove(tmp, ec); err = "Cancelled."; return false; }
            in.read(buf.data(), (std::streamsize)std::min<uint64_t>(buf.size(), left));
            size_t got = (size_t)in.gcount();
            if (!got) break;
            c = crc(buf.data(), got, c);
            cc.apply((uint8_t*)buf.data(), got);
            out.write(buf.data(), (std::streamsize)got);
            left -= got; done += got;
            if (opt.progress && packBytes) opt.progress((float)((double)done / packBytes));
        }
        if (left) { out.close(); std::error_code ec; fs::remove(tmp, ec); err = "Couldn't read \"" + m->name + "\" while packaging."; return false; }
        std::streampos endPos = out.tellp();
        h = chunkHeader(MEDI, kFlagEncrypted, raw, raw, c);
        out.seekp(headPos);
        out.write(h.data(), (std::streamsize)h.size());
        out.seekp(endPos);
        sig.update(h.data(), h.size());
        ++index;
    }

    uint8_t mac[32];
    sig.final(mac);
    std::string sigBody((const char*)mac, 32);
    std::string h = chunkHeader(SIGN, 0, 32, 32, crc(mac, 32));
    out.write(h.data(), (std::streamsize)h.size());
    out.write(sigBody.data(), 32);
    out.flush();
    bool ok = (bool)out;
    out.close();
    if (!ok) { std::error_code ec; fs::remove(tmp, ec); err = "The disk is full or the file couldn't be written."; return false; }
    if (!replaceFile(tmp, target)) { std::error_code ec; fs::remove(tmp, ec); err = "Couldn't replace the old project file (is it open in another program?)."; return false; }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Load
// ---------------------------------------------------------------------------------------------
bool load(Project& p, const std::string& path, LoadInfo& info, std::string& err, const std::string& extractDirIn,
          std::function<void(float)> progress) {
    Reader r;
    if (!r.open(path)) { err = "Can't open the file. It may have been moved or deleted."; return false; }
    uint8_t hdr[kHeaderSize];
    if (!readHeader(r, hdr, err)) return false;
    Keys k = deriveKeys(hdr + 16);
    Hmac sig(k.sign);
    sig.update(hdr, kHeaderSize);

    std::string projText;
    bool haveProj = false, sawSign = false;
    struct Extracted { int id; std::string path; };
    std::vector<Extracted> extracted;
    uint32_t index = 0;
    uint64_t mediaTotal = 0;
    std::vector<char> buf(1 << 20);

    while (r.tell() < r.size) {
        ChunkHead c;
        if (!readChunkHead(r, c)) { info.warnings.push_back("The end of the file is missing (it may not have finished copying)."); break; }
        uint64_t bodyStart = r.tell();
        if (c.stored > r.size - bodyStart) {
            info.warnings.push_back("The file is cut short inside the " + chunkName(c.type) + ".");
            break;
        }
        if (c.type == SIGN) {
            uint8_t mac[32], want[32];
            sig.final(want);
            if (c.stored != 32 || !r.read(mac, 32) || memcmp(mac, want, 32) != 0) info.signatureOk = false;
            sawSign = true;
            break;
        }
        sig.update(c.bytes, kChunkHeaderSize);
        if (c.type == MEDI) {
            if (!haveProj) { r.f.seekg((std::streamoff)(bodyStart + c.stored)); ++index; continue; }
            uint8_t n[12]; chunkNonce(k, index, n);
            ChaCha cc(k.enc, n, 1);
            uint8_t sh[8];
            bool ok = c.stored >= 8 && r.read(sh, 8);
            if (ok) cc.apply(sh, 8);
            uint32_t id = ok ? get32(sh) : 0, nl = ok ? get32(sh + 4) : 0;
            ok = ok && nl < 4096 && 8 + (uint64_t)nl <= c.stored;
            std::string nm(nl, '\0');
            if (ok && nl) { ok = r.read(&nm[0], nl); cc.apply((uint8_t*)&nm[0], nl); }
            if (!ok) { info.warnings.push_back("An embedded media file is damaged."); r.f.seekg((std::streamoff)(bodyStart + c.stored)); ++index; continue; }
            uint32_t cr = crc(sh, 8);
            cr = crc(nm.data(), nm.size(), cr);
            fs::path dir = extractDirIn.empty() ? fs::u8path(path).parent_path() / "Media" : fs::u8path(extractDirIn);
            dir /= (p.projectId.empty() ? std::string("project") : p.projectId);
            std::error_code ec;
            fs::create_directories(dir, ec);
            fs::path dst = dir / fs::u8path(safeFileName(nm));
            uint64_t len = c.stored - 8 - nl;
            // already extracted earlier with identical size? skip re-writing it
            bool reuse = fs::exists(dst, ec) && fs::file_size(dst, ec) == len;
            fs::path part = dst; part += ".part";
            std::ofstream o;
            if (!reuse) o.open(part, std::ios::binary | std::ios::trunc);
            uint64_t left = len;
            while (left) {
                size_t want = (size_t)std::min<uint64_t>(buf.size(), left);
                if (!r.read(buf.data(), want)) break;
                cc.apply((uint8_t*)buf.data(), want);
                cr = crc(buf.data(), want, cr);
                if (!reuse) o.write(buf.data(), (std::streamsize)want);
                left -= want; mediaTotal += want;
                if (progress) progress((float)((double)r.tell() / r.size));
            }
            if (!reuse) o.close();
            if (left || cr != c.crc) {
                if (!reuse) fs::remove(part, ec);
                info.warnings.push_back("Embedded file \"" + nm + "\" is damaged and was skipped.");
            } else {
                if (!reuse) { fs::remove(dst, ec); fs::rename(part, dst, ec); }
                extracted.push_back({(int)id, dst.u8string()});
                info.extractedMedia++;
            }
            r.f.seekg((std::streamoff)(bodyStart + c.stored));
            ++index;
            continue;
        }
        std::string data;
        bool ok = readSmallChunk(r, c, k, index, data);
        r.f.clear();
        r.f.seekg((std::streamoff)(bodyStart + c.stored));
        if (!ok) {
            if (c.type == PROJ) { err = "The timeline inside this project is damaged. Try \"Restore previous version\" from the home screen."; return false; }
            info.warnings.push_back("The " + chunkName(c.type) + " is damaged and was skipped.");
        } else if (c.type == META) {
            info.meta = parseMeta(data);
        } else if (c.type == THMB && data.size() >= 8) {
            info.thumbW = (int)get32((const uint8_t*)data.data()); info.thumbH = (int)get32((const uint8_t*)data.data() + 4);
            if ((uint64_t)info.thumbW * info.thumbH * 4 + 8 == data.size()) info.thumb.assign(data.begin() + 8, data.end());
            else info.thumbW = info.thumbH = 0;
        } else if (c.type == PROJ) {
            Project np;
            std::string perr;
            if (!parseProject(np, data, perr, path)) { err = perr; return false; }
            p = std::move(np);
            if (p.projectId.empty()) p.projectId = info.meta.projectId;
            haveProj = true;
        }
        // unknown chunk types from newer versions are skipped on purpose
        ++index;
    }
    if (!haveProj) { err = "This project file doesn't contain a timeline (it may be damaged)."; return false; }
    if (!sawSign) info.signatureOk = false;

    // point media at its embedded copy when the original isn't on this computer
    for (auto& e : extracted)
        for (auto& m : p.media)
            if (m.id == e.id) {
                std::error_code ec;
                bool orig = fs::exists(fs::u8path(m.path), ec) && (m.fileSize == 0 || fs::file_size(fs::u8path(m.path), ec) == m.fileSize);
                if (!orig) m.path = e.path;
            }
    if (p.name.empty() || p.name == "Untitled project") if (!info.meta.name.empty()) p.name = info.meta.name;
    return true;
}

bool readInfo(const std::string& path, Meta& meta, std::vector<uint8_t>& thumb, int& tw, int& th) {
    Reader r;
    if (!r.open(path)) return false;
    uint8_t hdr[kHeaderSize];
    std::string err;
    if (!readHeader(r, hdr, err)) return false;
    Keys k = deriveKeys(hdr + 16);
    uint32_t index = 0;
    bool gotMeta = false;
    tw = th = 0;
    while (r.tell() < r.size) {
        ChunkHead c;
        if (!readChunkHead(r, c)) break;
        uint64_t bodyStart = r.tell();
        if (c.stored > r.size - bodyStart || c.type == SIGN || c.type == PROJ || c.type == MEDI) break;
        std::string data;
        bool ok = readSmallChunk(r, c, k, index, data);
        r.f.clear();
        r.f.seekg((std::streamoff)(bodyStart + c.stored));
        if (ok && c.type == META) { meta = parseMeta(data); gotMeta = true; }
        if (ok && c.type == THMB && data.size() >= 8) {
            int w = (int)get32((const uint8_t*)data.data()), h = (int)get32((const uint8_t*)data.data() + 4);
            if ((uint64_t)w * h * 4 + 8 == data.size()) { tw = w; th = h; thumb.assign(data.begin() + 8, data.end()); }
        }
        ++index;
    }
    return gotMeta;
}

}  // namespace fbf
