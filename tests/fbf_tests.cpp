// Tests for the .fbf project format.  Run: build/fbf_tests
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>

#include "../src/FbfFile.h"
#include "../src/Project.h"

namespace fs = std::filesystem;
static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::string readAll(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), {}); }
static void writeAll(const fs::path& p, const std::string& d) { std::ofstream f(p, std::ios::binary); f << d; }
static uint32_t crc32(const std::string& d) {  // reference CRC32 (independent of miniz)
    uint32_t c = 0xFFFFFFFF;
    for (unsigned char b : d) { c ^= b; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320 & (0 - (c & 1))); }
    return ~c;
}

static Project sample(const fs::path& dir) {
    Project p;
    p.resetDefault();
    p.name = "Lagos sunset reel — été %=";  // unicode + characters the text format escapes
    p.width = 1080; p.height = 1920;
    for (int i = 0; i < 3; ++i) {
        std::string data(1500000 + i * 777777, '\0');
        std::mt19937 rng(i + 1);
        for (auto& ch : data) ch = (char)rng();
        fs::path mp = dir / ("clip" + std::to_string(i) + ".mp4");
        writeAll(mp, data);
        MediaItem m;
        m.id = p.newId(); m.path = mp.u8string(); m.name = mp.filename().u8string(); m.hasVideo = true; m.duration = 5;
        p.media.push_back(m);
        Clip c;
        c.id = p.newId(); c.mediaId = m.id; c.start = i * 5; c.in = 0; c.out = 5; c.scale = 1.25; c.rotation = 12.5;
        Keyframe kf; kf.t = 1.5; kf.x.scale = 2; kf.x.posX = 0.1;
        c.keyframes.push_back(kf);
        p.tracks[0].clips.push_back(c);
    }
    return p;
}

int main() {
    // ---- crypto test vectors
    CHECK(fbf::sha256Hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(fbf::sha256Hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    {
        std::string m(1000000, 'a');
        CHECK(fbf::sha256Hex(m.data(), m.size()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    }
    CHECK(fbf::hmacSha256Hex("Jefe", "what do ya want for nothing?", 28) ==
          "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");  // RFC 4231 case 2
    {  // RFC 8439 2.4.2
        uint8_t key[32], nonce[12] = {0, 0, 0, 0, 0, 0, 0, 0x4a, 0, 0, 0, 0};
        for (int i = 0; i < 32; ++i) key[i] = (uint8_t)i;
        std::string pt = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
        fbf::chacha20Xor(key, nonce, 1, (uint8_t*)&pt[0], pt.size());
        const uint8_t want[16] = {0x6e, 0x2e, 0x35, 0x9a, 0x25, 0x68, 0xf9, 0x80, 0x41, 0xba, 0x07, 0x28, 0xdd, 0x0d, 0x69, 0x81};
        CHECK(memcmp(pt.data(), want, 16) == 0);
        CHECK((uint8_t)pt.back() == 0x4d);
    }

    fs::path dir = fs::temp_directory_path() / "fbf_tests";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "media");
    Project p = sample(dir / "media");
    fs::path file = dir / "My project.fbf";
    std::vector<uint8_t> thumb(64 * 36 * 4);
    for (size_t i = 0; i < thumb.size(); ++i) thumb[i] = (uint8_t)(i * 7);

    // ---- round trip
    std::string err;
    fbf::SaveOptions so;
    so.thumb = &thumb; so.thumbW = 64; so.thumbH = 36;
    CHECK(fbf::save(p, file.u8string(), so, err));
    CHECK(!fs::exists(dir / "My project.fbf.saving"));  // atomic save leaves no temp file
    std::string bytes = readAll(file);
    CHECK(bytes.size() > 36 && (uint8_t)bytes[0] == 0x89 && bytes.substr(1, 3) == "FBF");
    CHECK(bytes.find("clip0.mp4") == std::string::npos);  // the timeline is encrypted, not readable text
    CHECK(fbf::isFbf(file.u8string()));
    {
        Project q;
        fbf::LoadInfo info;
        CHECK(fbf::load(q, file.u8string(), info, err));
        CHECK(info.signatureOk);
        CHECK(info.warnings.empty());
        CHECK(q.name == p.name);
        CHECK(!q.projectId.empty() && q.projectId.size() == 32);
        CHECK(q.media.size() == 3 && q.media[1].fileSize == 1500000 + 777777 && q.media[1].fingerprint.size() == 32);
        CHECK(q.tracks[0].clips.size() == 3 && q.tracks[0].clips[2].keyframes.size() == 1);
        CHECK(std::abs(q.tracks[0].clips[1].rotation - 12.5) < 1e-9);
        CHECK(info.thumb == thumb && info.thumbW == 64);
        fbf::Meta m; std::vector<uint8_t> t; int tw, th;
        CHECK(fbf::readInfo(file.u8string(), m, t, tw, th));
        CHECK(m.name == p.name && m.clips == 3 && m.mediaCount == 3 && m.width == 1080 && std::abs(m.duration - 15) < 1e-6 && t == thumb);
        CHECK(m.projectId == q.projectId);
        // saving again keeps the project id
        CHECK(fbf::save(q, file.u8string(), so, err));
        fbf::Meta m2; CHECK(fbf::readInfo(file.u8string(), m2, t, tw, th) && m2.projectId == m.projectId);
        bytes = readAll(file);
    }
    // two saves of the same project never produce the same bytes (fresh random salt each time)
    {
        fs::path f2 = dir / "again.fbf";
        Project q; fbf::LoadInfo li; fbf::load(q, file.u8string(), li, err);
        fbf::save(q, f2.u8string(), so, err);
        CHECK(readAll(f2).substr(16, 16) != bytes.substr(16, 16));
    }

    // ---- damage detection: flip one byte in every position class
    auto loadBytes = [&](const std::string& data, fbf::LoadInfo& info, std::string& e) {
        fs::path f = dir / "damaged.fbf";
        writeAll(f, data);
        Project q;
        return fbf::load(q, f.u8string(), info, e);
    };
    {
        // header byte
        std::string d = bytes; d[12] ^= 1;
        fbf::LoadInfo li; std::string e;
        CHECK(!loadBytes(d, li, e) && e.find("header") != std::string::npos);
    }
    {
        // the last 40 bytes are the SIGN chunk; the byte before it is inside PROJ (the last data chunk)
        std::string d = bytes; d[d.size() - 61] ^= 0x40;
        fbf::LoadInfo li; std::string e;
        CHECK(!loadBytes(d, li, e) && e.find("timeline") != std::string::npos);
    }
    {
        // META chunk body starts at 36 + 28; damage it -> still opens, with a warning
        std::string d = bytes; d[36 + 28 + 2] ^= 0x10;
        fbf::LoadInfo li; std::string e;
        CHECK(loadBytes(d, li, e));
        CHECK(!li.warnings.empty());
    }
    {
        // truncated file
        std::string d = bytes.substr(0, bytes.size() / 2);
        fbf::LoadInfo li; std::string e;
        bool ok = loadBytes(d, li, e);
        CHECK(!ok || !li.warnings.empty());
    }
    {
        // a file that was opened in a text editor / sent through a text-mode transfer (CRLF damage)
        std::string d = bytes; d.erase(4, 1);
        fbf::LoadInfo li; std::string e;
        CHECK(!loadBytes(d, li, e) && e.find("line endings") != std::string::npos);
    }
    {
        // tampering: change the header flags and repair the header CRC - the signature catches it
        std::string d = bytes; d[12] ^= 0x80;
        uint32_t c = crc32(d.substr(0, 32));
        for (int i = 0; i < 4; ++i) d[32 + i] = (char)(c >> (8 * i));
        fbf::LoadInfo li; std::string e;
        CHECK(loadBytes(d, li, e));
        CHECK(!li.signatureOk);
    }
    {
        // a project from a newer FrameByFrame: min reader version 2
        std::string d = bytes; d[10] = 2; d[11] = 0;
        uint32_t c = crc32(d.substr(0, 32));
        for (int i = 0; i < 4; ++i) d[32 + i] = (char)(c >> (8 * i));
        fbf::LoadInfo li; std::string e;
        CHECK(!loadBytes(d, li, e) && e.find("newer version") != std::string::npos);
    }
    {
        // not a project at all
        fbf::LoadInfo li; std::string e;
        CHECK(!loadBytes("hello world, this is definitely not a project file at all....", li, e) && e.find("isn't a FrameByFrame") != std::string::npos);
    }

    // ---- packaging: embed all media, delete the originals, open on "another computer"
    {
        fs::path pkg = dir / "Shared.fbf";
        fbf::SaveOptions po = so;
        po.package = true;
        float lastProgress = 0;
        po.progress = [&](float f) { lastProgress = f; };
        std::vector<std::string> originals;
        for (auto& m : p.media) originals.push_back(readAll(fs::u8path(m.path)));
        CHECK(fbf::save(p, pkg.u8string(), po, err));
        CHECK(lastProgress > 0.99f);
        CHECK(fs::file_size(pkg) > 1500000u * 3);
        fs::rename(dir / "media", dir / "media-gone");
        Project q;
        fbf::LoadInfo li;
        fs::path extract = dir / "unpacked";
        CHECK(fbf::load(q, pkg.u8string(), li, err, extract.u8string()));
        CHECK(li.meta.packaged && li.extractedMedia == 3 && li.signatureOk);
        for (size_t i = 0; i < q.media.size(); ++i) {
            CHECK(q.media[i].path.find("unpacked") != std::string::npos);
            CHECK(readAll(fs::u8path(q.media[i].path)) == originals[i]);
        }
        // opening it a second time re-uses the already unpacked files
        Project q2; fbf::LoadInfo li2;
        CHECK(fbf::load(q2, pkg.u8string(), li2, err, extract.u8string()) && li2.extractedMedia == 3);
        // damaged embedded media is skipped with a warning, the project still opens
        std::string d = readAll(pkg);
        d[d.size() / 2] ^= 0x55;
        writeAll(dir / "pkg-damaged.fbf", d);
        Project q3; fbf::LoadInfo li3;
        fs::remove_all(extract);
        CHECK(fbf::load(q3, (dir / "pkg-damaged.fbf").u8string(), li3, err, extract.u8string()));
        CHECK(li3.extractedMedia == 2 && !li3.warnings.empty());
        // packaging with a missing file fails cleanly
        CHECK(!fbf::save(p, (dir / "x.fbf").u8string(), po, err) && err.find("missing") != std::string::npos);
        CHECK(!fs::exists(dir / "x.fbf"));
        fs::rename(dir / "media-gone", dir / "media");
    }

    // ---- fingerprints find renamed files
    {
        fs::copy_file(fs::u8path(p.media[0].path), dir / "renamed copy.mp4");
        CHECK(fbf::fingerprint(p.media[0].path) == fbf::fingerprint((dir / "renamed copy.mp4").u8string()));
        CHECK(fbf::fingerprint(p.media[0].path) != fbf::fingerprint(p.media[1].path));
    }

    // ---- old ReelForge text projects still open
    {
        fs::path old = dir / "old.rfp";
        std::string text = serializeProject(p, old.u8string());
        text.replace(0, std::strlen("FRAMEBYFRAME"), "REELFORGE");
        writeAll(old, text);
        Project q;
        CHECK(loadProject(q, old.u8string(), err));
        CHECK(q.media.size() == 3 && q.tracks[0].clips.size() == 3);
        CHECK(!fbf::isFbf(old.u8string()));
        // saveProject() picks the format from the extension
        CHECK(saveProject(q, (dir / "converted.fbf").u8string()) && fbf::isFbf((dir / "converted.fbf").u8string()));
    }

    // ---- moved project folder: media found through the stored relative path
    {
        fs::path a = dir / "moveme";
        fs::create_directories(a / "footage");
        Project mp;
        mp.resetDefault();
        fs::copy_file(fs::u8path(p.media[0].path), a / "footage" / "x.mp4");
        MediaItem m; m.id = mp.newId(); m.path = (a / "footage" / "x.mp4").u8string(); m.name = "x.mp4";
        mp.media.push_back(m);
        CHECK(fbf::save(mp, (a / "p.fbf").u8string(), fbf::SaveOptions(), err));
        fs::rename(a, dir / "moved-elsewhere");
        Project q; fbf::LoadInfo li;
        CHECK(fbf::load(q, (dir / "moved-elsewhere" / "p.fbf").u8string(), li, err));
        CHECK(q.media.size() == 1 && fs::exists(fs::u8path(q.media[0].path)) && q.media[0].path.find("moved-elsewhere") != std::string::npos);
    }

    fs::remove_all(dir, ec);
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
