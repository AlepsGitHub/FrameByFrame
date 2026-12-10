// FrameByFrame - the .fbf project file format
//
//  Layout (little-endian):
//    Header   : 8-byte signature 89 'F' 'B' 'F' 0D 0A 1A 0A, u16 version, u16 minReaderVersion,
//               u32 flags, u8 salt[16], u32 crc32(header)
//    Chunks   : u32 type, u32 flags (1 = deflate, 2 = encrypted), u64 storedSize, u64 rawSize,
//               u32 crc32(raw data), then storedSize bytes
//               META  project name, size, length, ids, app version     (compressed + encrypted)
//               THMB  preview picture                                  (compressed + encrypted)
//               PROJ  the timeline                                     (compressed + encrypted)
//               MEDI  one embedded media file (packaged projects)      (encrypted, streamed)
//               SIGN  HMAC-SHA256 over the header and every chunk's type/size/crc
//
//  Encryption: ChaCha20 with a per-file random salt; key = SHA-256(app secret || salt),
//  nonce = chunk index || SHA-256(salt || "nonce")[0..8]. Every chunk has its own CRC32 so damage
//  is detected and the undamaged parts can still be recovered.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Project.h"

namespace fbf {

constexpr uint16_t kVersion = 1;
constexpr const char* kAppVersion = "4.5.0";

struct Meta {
    std::string name;
    std::string projectId;   // 32 hex chars, stays the same for the life of a project
    std::string appVersion;  // app that last saved it
    int width = 0, height = 0;
    double duration = 0;
    int clips = 0, mediaCount = 0;
    int64_t created = 0, modified = 0;  // unix time
    bool packaged = false;
    uint64_t packagedBytes = 0;
};

struct SaveOptions {
    const std::vector<uint8_t>* thumb = nullptr;  // RGBA preview
    int thumbW = 0, thumbH = 0;
    bool package = false;                          // embed every media file
    std::function<void(float)> progress;           // 0..1 while packaging
    std::atomic<bool>* cancel = nullptr;
    int64_t modifiedOverride = 0;                  // keep an original date (migration)
};

struct LoadInfo {
    Meta meta;
    std::vector<uint8_t> thumb;
    int thumbW = 0, thumbH = 0;
    bool signatureOk = true;          // false: changed outside FrameByFrame (or damaged)
    std::vector<std::string> warnings;
    int extractedMedia = 0;
};

bool isFbf(const std::string& path);

// Saves atomically (temp file + replace), so a crash or power cut can never leave a half-written project.
bool save(const Project& p, const std::string& path, const SaveOptions& opt, std::string& err);

// Loads a project. Packaged media is extracted into extractDir (default: next to the library).
bool load(Project& p, const std::string& path, LoadInfo& info, std::string& err, const std::string& extractDir = "",
          std::function<void(float)> progress = nullptr);

// Fast read of the name / sizes / preview only (for the home screen).
bool readInfo(const std::string& path, Meta& meta, std::vector<uint8_t>& thumb, int& tw, int& th);

// Content fingerprint used to find moved or renamed media: SHA-256 of size + first and last 1 MB.
std::string fingerprint(const std::string& mediaPath, uint64_t* sizeOut = nullptr);

std::string newProjectId();

// Exposed for tests.
std::string sha256Hex(const void* data, size_t len);
std::string hmacSha256Hex(const std::string& key, const void* data, size_t len);
void chacha20Xor(const uint8_t key[32], const uint8_t nonce[12], uint32_t counter, uint8_t* data, size_t len);

}  // namespace fbf
