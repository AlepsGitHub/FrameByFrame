// FrameByFrame feature tests (batches of new editing features)
#include "Pro.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "Project.h"
#include "Render.h"
#include "Media.h"
#include "AudioMixer.h"
#include "Motion.h"
#include "Exporter.h"
#include "Proxy.h"
#include "Translate.h"
#include <thread>
#include <chrono>
#include <filesystem>

static int fails = 0, passes = 0;
#define CHECK(c, ...) do { if (c) ++passes; else { ++fails; std::printf("FAIL %s:%d ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

bool serializeOk(const Project& p, Project& q) {
    std::string txt = serializeProject(p), err;
    return parseProject(q, txt, err);
}

static void px(const std::vector<uint8_t>& img, int w, int x, int y, int rgb[3]) {
    const uint8_t* q = &img[((size_t)y * w + x) * 4];
    rgb[0] = q[0]; rgb[1] = q[1]; rgb[2] = q[2];
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
#ifdef FBF_PRO
    pro::unlockForTests();  // the tests cover the Pro features too
#endif
    std::string video = argc > 1 ? argv[1] : "/tmp/fbf-test/bg.mp4";
    // ---- easing
    for (int e = 0; e < (int)Ease::Count; ++e) {
        CHECK(std::fabs(applyEase((Ease)e, 1) - 1) < 1e-3, "ease %d end", e);
        if ((Ease)e != Ease::Hold) CHECK(std::fabs(applyEase((Ease)e, 0)) < 1e-3, "ease %d start", e);
    }
    CHECK(applyEase(Ease::In, 0.5f) < 0.2f, "ease in slow start");
    CHECK(applyEase(Ease::Out, 0.5f) > 0.8f, "ease out fast start");
    CHECK(applyEase(Ease::Back, 0.8f) > 1.0f, "overshoot goes past");
    CHECK(applyEase(Ease::Hold, 0.99f) == 0, "hold");

    // ---- project with media
    Project p;
    MediaItem m;
    m.id = p.newId();
    m.path = video;
    std::string err;
    CHECK(probeMedia(m, err), "probe %s", err.c_str());
    p.media.push_back(m);
    Track mainT;
    mainT.id = p.newId(); mainT.type = TrackType::Video; mainT.main = true; mainT.name = "Main";
    Clip c;
    c.id = p.newId(); c.mediaId = m.id; c.in = 0; c.out = std::min(2.0, m.duration);
    Keyframe k0; k0.t = 0; k0.x = c.base(); k0.ease = Ease::Linear;
    Keyframe k1; k1.t = 1; k1.x = c.base(); k1.x.posX = 1;
    c.keyframes = {k0, k1};
    c.volEnv = {{0, 1}, {0.5, 0.2f}, {1.5, 2}};
    mainT.clips.push_back(c);
    Track adjT;
    adjT.id = p.newId(); adjT.type = TrackType::Video; adjT.name = "Adjustment";
    Clip a;
    a.id = p.newId(); a.adjustment = true; a.mediaId = -1; a.in = 0; a.out = 2;
    a.filter = FilterPreset::Mono; a.filterStrength = 1;
    a.mask = MaskType::Pen;
    a.maskPts = {{-1, -1}, {0, -1}, {0, 1}, {-1, 1}};  // left half only
    a.maskFeather = 0.002f;
    adjT.clips.push_back(a);
    p.tracks = {adjT, mainT};

    CHECK(std::fabs(p.tracks[1].clips[0].xformAt(0.5).posX - 0.5f) < 1e-3, "linear keyframe midpoint");
    p.tracks[1].clips[0].keyframes[0].ease = Ease::In;
    CHECK(p.tracks[1].clips[0].xformAt(0.5).posX < 0.2f, "ease-in keyframe midpoint");
    CHECK(std::fabs(p.tracks[1].clips[0].volumeAt(0.25) - 0.6f) < 1e-3, "volume line interp");
    CHECK(std::fabs(p.tracks[1].clips[0].volumeAt(3) - 2) < 1e-3, "volume line hold end");

    Project q;
    CHECK(serializeOk(p, q), "round trip");
    if (q.tracks.size() == 2) {
        const Clip& qa = q.tracks[0].clips[0];
        const Clip& qc = q.tracks[1].clips[0];
        CHECK(qa.adjustment, "adjustment kept");
        CHECK(qa.mask == MaskType::Pen && qa.maskPts.size() == 4 && std::fabs(qa.maskPts[1].x) < 1e-4, "pen points kept");
        CHECK(qc.keyframes.size() == 2 && qc.keyframes[0].ease == Ease::In && qc.keyframes[1].ease == Ease::Smooth, "ease kept");
        CHECK(qc.volEnv.size() == 3 && std::fabs(qc.volEnv[1].g - 0.2f) < 1e-4, "volume line kept");
    }

    // ---- render: adjustment layer with a left-half pen mask turns the left half grey
    p.tracks[1].clips[0].keyframes.clear();
    Compositor comp;
    std::vector<uint8_t> img;
    int W = 320, H = 180;
    comp.render(p, 0.5, W, H, img);
    auto sat = [&](int x, int y) { int c3[3]; px(img, W, x, y, c3); return std::max({c3[0], c3[1], c3[2]}) - std::min({c3[0], c3[1], c3[2]}); };
    // compare a column on the left vs right at many rows: left should be grey
    int leftSat = 0, rightSat = 0;
    for (int y = 5; y < H - 5; y += 5) { leftSat += sat(W / 4, y); rightSat += sat(3 * W / 4, y); }
    std::vector<uint8_t> plain;
    Project p2 = p;
    p2.tracks[0].hidden = true;
    comp.render(p2, 0.5, W, H, plain);
    int plainLeft = 0;
    for (int y = 5; y < H - 5; y += 5) { const uint8_t* qq = &plain[((size_t)y * W + W / 4) * 4]; plainLeft += std::max({qq[0], qq[1], qq[2]}) - std::min({qq[0], qq[1], qq[2]}); }
    std::printf("saturation: left %d (was %d), right %d\n", leftSat, plainLeft, rightSat);
    CHECK(leftSat < plainLeft / 4 || plainLeft < 50, "adjustment greyed the masked side");
    // whole-frame adjustment (no mask)
    p.tracks[0].clips[0].mask = MaskType::None;
    comp.render(p, 0.5, W, H, img);
    int all = 0;
    for (int y = 5; y < H - 5; y += 5) all += sat(3 * W / 4, y);
    CHECK(all < 40, "unmasked adjustment greys everything (%d)", all);

    // ================= batch 2
    {   // stabilization: measured camera path matches the crop motion we put in
        motion::Job job;
        std::string e;
        CHECK(job.startStabilize("/tmp/fbf-test/shaky.mp4", "", e), "start stabilize %s", e.c_str());
        while (job.running()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        auto sd = motion::findShake("/tmp/fbf-test/shaky.mp4");
        CHECK(sd && sd->ready && sd->x.size() >= 100, "shake analysed");
        if (sd && sd->ready) {
            // expected content x = -(crop x) * 192/960
            double num = 0, da = 0, db = 0, ma = 0, mb = 0;
            int n = (int)sd->x.size();
            std::vector<double> ex(n);
            // compare frame-to-frame steps (slow drift does not matter for stabilizing)
            for (int i = 0; i < n; ++i) ex[i] = -(14 * std::sin(i * 1.7) + 9 * std::sin(i * 0.9)) * 0.2;
            std::vector<double> se, sv;
            for (int i = 2; i < n; ++i) { se.push_back(ex[i] - ex[i - 1]); sv.push_back(sd->x[i] - sd->x[i - 1]); }
            n = (int)se.size();
            for (int i = 0; i < n; ++i) { ma += se[i]; mb += sv[i]; }
            ma /= n; mb /= n;
            for (int i = 0; i < n; ++i) { num += (se[i] - ma) * (sv[i] - mb); da += (se[i] - ma) * (se[i] - ma); db += (sv[i] - mb) * (sv[i] - mb); }
            double corr = num / std::sqrt(da * db + 1e-9);
            std::printf("camera path correlation %.3f\n", corr);
            CHECK(corr > 0.9, "camera path found (%.3f)", corr);
            // end to end: frame-to-frame motion of the rendered picture drops a lot
            Project sp;
            MediaItem sm; sm.id = sp.newId(); sm.path = "/tmp/fbf-test/shaky.mp4";
            probeMedia(sm, e);
            sp.media.push_back(sm);
            sp.width = 960; sp.height = 540;
            Track t; t.id = sp.newId(); t.type = TrackType::Video; t.main = true;
            Clip c; c.id = sp.newId(); c.mediaId = sm.id; c.in = 0; c.out = 3.9;
            t.clips.push_back(c);
            sp.tracks = {t};
            auto jitter = [&](float strength) {
                sp.tracks[0].clips[0].stabilize = strength;
                Compositor cp;
                std::vector<uint8_t> a, b;
                double total = 0;
                int W = 240, H = 135;
                for (int i = 10; i < 60; ++i) {
                    cp.render(sp, i / 30.0 + 0.01, W, H, b);
                    if (!a.empty()) {  // best whole-frame shift between consecutive frames
                        int bestDx = 0, bestDy = 0; long best = -1;
                        for (int dy = -8; dy <= 8; ++dy)
                            for (int dx = -8; dx <= 8; ++dx) {
                                long sad = 0;
                                for (int y = 20; y < H - 20; y += 2)
                                    for (int x = 20; x < W - 20; x += 2) sad += std::abs((int)a[((size_t)y * W + x) * 4 + 1] - (int)b[((size_t)(y + dy) * W + x + dx) * 4 + 1]);
                                if (best < 0 || sad < best) { best = sad; bestDx = dx; bestDy = dy; }
                            }
                        total += std::hypot(bestDx, bestDy);
                    }
                    std::swap(a, b);
                }
                return total;
            };
            double raw = jitter(0), stab = jitter(1.0f);
            std::printf("frame-to-frame shake: raw %.0f px, stabilized %.0f px\n", raw, stab);
            CHECK(stab < raw * 0.4, "stabilized picture is steadier");
        }
    }
    {   // tracking a moving white square: x = 80 + t*100 (+20 centre), y = 150 + 60 sin(2t) (+20)
        motion::Job job;
        std::string e;
        float bx = (100.0f / 640) * 2 - 1, by = (170.0f / 360) * 2 - 1;
        CHECK(job.startTrack("/tmp/fbf-test/track.mp4", 0, 3.8, bx, by, 60.0f / 640, 60.0f / 360, e), "start track");
        while (job.running()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        motion::TrackResult r = job.takeTrack();
        CHECK(r.pts.size() > 50, "track points %d", (int)r.pts.size());
        double worst = 0;
        for (size_t i = 0; i < r.pts.size(); ++i) {
            double t = r.t0 + i / r.rate;
            double ex = (80 + t * 100 + 20) / 640 * 2 - 1, ey = (150 + 60 * std::sin(t * 2) + 20) / 360 * 2 - 1;
            double err = std::hypot((r.pts[i].x - ex) * 320, (r.pts[i].y - ey) * 180);
            if (err > worst) std::printf("  t=%.2f got (%.1f,%.1f) want (%.1f,%.1f)\n", t, (r.pts[i].x + 1) * 320, (r.pts[i].y + 1) * 180, (ex + 1) * 320, (ey + 1) * 180);
            worst = std::max(worst, err);
        }
        std::printf("tracking worst error %.1f px\n", worst);
        CHECK(worst < 6, "tracker stays on the object (%.1f px)", worst);
        // follow: a text clip follows the tracked clip
        Project fp;
        MediaItem tm; tm.id = fp.newId(); tm.path = "/tmp/fbf-test/track.mp4";
        probeMedia(tm, e);
        fp.media.push_back(tm);
        fp.width = 640; fp.height = 360;
        Track vt; vt.id = fp.newId(); vt.type = TrackType::Video; vt.main = true;
        Clip vc; vc.id = fp.newId(); vc.mediaId = tm.id; vc.in = 0; vc.out = 3.8;
        vc.trackPts = r.pts; vc.trackT0 = r.t0; vc.trackRate = r.rate;
        vt.clips.push_back(vc);
        Track tt; tt.id = fp.newId(); tt.type = TrackType::Text;
        Clip txt; txt.id = fp.newId(); txt.text = "X"; txt.in = 0; txt.out = 3.8; txt.followId = vc.id; txt.followAnchor = 0; txt.posX = -0.5f;
        tt.clips.push_back(txt);
        fp.tracks = {tt, vt};
        Compositor cp;
        Rect r0 = cp.clipRect(fp, fp.tracks[0].clips[0], 640, 360, 0.0);
        Rect r2 = cp.clipRect(fp, fp.tracks[0].clips[0], 640, 360, 2.0);
        float moved = ((r2.x0 + r2.x1) - (r0.x0 + r0.x1)) / 2;
        std::printf("text followed the object by %.0f px (object moved 200)\n", moved);
        CHECK(std::fabs(moved - 200) < 12, "text follows the object");
        Project q;
        CHECK(serializeOk(fp, q) && q.tracks[1].clips[0].trackPts.size() == r.pts.size() && q.tracks[0].clips[0].followId == vc.id, "tracking saved");
    }
    {   // in-between frame: a square at x=100 and x=140 gives one at ~120
        RGBAImage a, b, o;
        a.w = b.w = 320; a.h = b.h = 180;
        a.px.assign(320 * 180 * 4, 40); b.px = a.px;
        for (int y = 60; y < 100; ++y)
            for (int x = 0; x < 40; ++x) {
                for (int c = 0; c < 3; ++c) { a.px[((size_t)y * 320 + 100 + x) * 4 + c] = 250; b.px[((size_t)y * 320 + 140 + x) * 4 + c] = 250; }
            }
        motion::interpolate(a, b, 0.5f, o);
        double sx = 0, sw = 0;
        for (int x = 0; x < 320; ++x) { double v = o.px[((size_t)80 * 320 + x) * 4] - 40; if (v > 100) { sx += x * v; sw += v; } }
        double cx = sw > 0 ? sx / sw : -1;
        std::printf("in-between square centre %.1f (want 139.5)\n", cx);
        CHECK(std::fabs(cx - 139.5) < 4, "motion-compensated in-between frame");
    }
    {   // proxy
        std::string dir = "/tmp/fbf-proxy-test";
        std::filesystem::remove_all(dir);
        proxy::setCacheDir(dir);
        proxy::request("/tmp/fbf-test/shaky.mp4");
        for (int i = 0; i < 600 && proxy::status("/tmp/fbf-test/shaky.mp4") < 2 && proxy::status("/tmp/fbf-test/shaky.mp4") > -2; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::string pp = proxy::readyPath("/tmp/fbf-test/shaky.mp4");
        CHECK(!pp.empty(), "proxy made");
        MediaItem pm; pm.path = pp; std::string e;
        CHECK(!pp.empty() && probeMedia(pm, e) && pm.height == 540 && pm.duration > 3.8, "proxy plays (%dx%d %.2fs)", pm.width, pm.height, pm.duration);
    }

    // ================= batch 3
    {   // highlights: the loud/busy window wins
        std::vector<float> sc(120, 0);
        for (int i = 40; i < 46; ++i) sc[i] = 5;   // 20s..23s
        for (int i = 90; i < 96; ++i) sc[i] = 4;   // 45s..48s
        auto h = motion::pickHighlights(sc, 0.5, 0, 6, 3);
        CHECK(h.size() == 2 && std::fabs(h[0].first - 20) < 0.01 && std::fabs(h[1].first - 45) < 0.01, "highlight picks (%d)", (int)h.size());
    }
    {   // translation reply parsing (the service itself needs the internet)
        std::string j = "{\"responseData\":{\"translatedText\":\"Bawo ni\\nE ku \\u00e0\\u00e1r\\u1ecd &#39;ok&#39;\",\"match\":1}}";
        std::string r = tr::parseReply(j);
        CHECK(r == "Bawo ni\nE ku \xc3\xa0\xc3\xa1r\xe1\xbb\x8d 'ok'", "parse reply [%s]", r.c_str());
        auto b = tr::batches({std::string(300, 'a'), std::string(100, 'b'), std::string(100, 'c')}, 450);
        CHECK(b.size() == 2 && b[0].size() == 2 && b[1].size() == 1, "batches");
        CHECK(tr::urlEncode("a b|c") == "a%20b%7Cc", "url encode");
    }
    {   // object removal: the white square in track.mp4 (x 80..120, y 150..190 at t=0) disappears
        Project ep;
        MediaItem em; em.id = ep.newId(); em.path = "/tmp/fbf-test/track.mp4"; probeMedia(em, err);
        ep.media.push_back(em);
        ep.width = 640; ep.height = 360;
        Track t; t.id = ep.newId(); t.type = TrackType::Video; t.main = true;
        Clip c2; c2.id = ep.newId(); c2.mediaId = em.id; c2.in = 0; c2.out = 1;
        t.clips.push_back(c2);
        ep.tracks = {t};
        Clip::EraseBox bx; bx.x = 100.0f / 320 - 1; bx.y = 170.0f / 180 - 1; bx.w = 28.0f / 320; bx.h = 28.0f / 180;
        Compositor cp;
        std::vector<uint8_t> before, after;
        cp.render(ep, 0.0, 640, 360, before);
        ep.tracks[0].clips[0].erase.push_back(bx);
        cp.render(ep, 0.0, 640, 360, after);
        auto meanG = [&](const std::vector<uint8_t>& im) { double s2 = 0; int n = 0; for (int y = 160; y < 180; ++y) for (int x = 90; x < 110; ++x) { s2 += im[((size_t)y * 640 + x) * 4 + 1]; ++n; } return s2 / n; };
        std::printf("erase: square brightness %.0f -> %.0f (background ~40)\n", meanG(before), meanG(after));
        CHECK(meanG(before) > 200 && meanG(after) < 70, "object erased");
        Project q;
        CHECK(serializeOk(ep, q) && q.tracks[0].clips[0].erase.size() == 1 && std::fabs(q.tracks[0].clips[0].erase[0].h - bx.h) < 1e-4, "erase saved");
    }
    {   // compound clip: render + audio + save
        Project inner;
        MediaItem im; im.id = inner.newId(); im.path = video; probeMedia(im, err);
        inner.media.push_back(im);
        inner.width = 320; inner.height = 180;
        Track it; it.id = inner.newId(); it.type = TrackType::Video;
        Clip ic; ic.id = inner.newId(); ic.mediaId = im.id; ic.in = 0; ic.out = 1; ic.start = 0; ic.scale = 0.5f;  // half size: corners transparent
        it.clips.push_back(ic);
        inner.tracks = {it};
        Project outer;
        outer.media = inner.media;
        outer.width = 320; outer.height = 180;
        outer.bgColor = 0xFF0000FF;  // red background (ABGR)
        Track ot; ot.id = outer.newId(); ot.type = TrackType::Video; ot.main = true;
        Clip cc; cc.id = outer.newId(); cc.mediaId = -1; cc.nested = std::make_shared<Project>(inner); cc.in = 0; cc.out = 1;
        ot.clips.push_back(cc);
        outer.tracks = {ot};
        Compositor cp;
        std::vector<uint8_t> img;
        cp.render(outer, 0.5, 320, 180, img);
        const uint8_t* corner = &img[((size_t)5 * 320 + 5) * 4];
        std::vector<uint8_t> ref;
        Project flat = inner; flat.bgColor = 0xFF0000FF;
        cp.render(flat, 0.5, 320, 180, ref);
        long diff = 0;
        for (size_t i = 0; i < img.size(); i += 4) diff += std::abs((int)img[i + 1] - (int)ref[i + 1]);
        std::printf("compound vs flat render: corner (%d,%d,%d), avg diff %.2f\n", corner[0], corner[1], corner[2], diff / (img.size() / 4.0));
        CHECK(corner[0] > 200 && corner[1] < 40, "see-through areas show what is below");
        CHECK(diff / (img.size() / 4.0) < 3, "compound looks the same as the clips inside");
        Project q;
        CHECK(serializeOk(outer, q) && q.tracks[0].clips[0].nested && q.tracks[0].clips[0].nested->tracks.size() == 1 &&
              std::fabs(q.tracks[0].clips[0].nested->tracks[0].clips[0].scale - 0.5f) < 1e-4, "compound saved");
    }

    {   // export only the In-Out range (1.0 s .. 2.5 s of the clip)
        Project ep;
        MediaItem em; em.id = ep.newId(); em.path = "/tmp/fbf-test/sample.mp4"; std::string e2; probeMedia(em, e2);
        ep.media.push_back(em);
        ep.width = 320; ep.height = 180;
        Track t; t.id = ep.newId(); t.type = TrackType::Video; t.main = true;
        Clip c2; c2.id = ep.newId(); c2.mediaId = em.id; c2.in = 0; c2.out = std::min(4.0, em.duration);
        t.clips.push_back(c2);
        ep.tracks = {t};
        ExportSettings es;
        es.path = "/tmp/fbf_range.mp4"; es.shortSide = 180; es.fps = 30; es.hardware = false;
        es.rangeStart = 1.0; es.rangeEnd = 2.5;
        Exporter ex;
        ex.start(ep, es);
        while (!ex.finished()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        MediaItem out; out.path = es.path; std::string e3;
        bool ok = ex.error().empty() && probeMedia(out, e3);
        std::printf("range export: %.2f s (want 1.50) %s\n", out.duration, ex.error().c_str());
        CHECK(ok && std::fabs(out.duration - 1.5) < 0.12, "In-Out export length");
        Project q; ep.inPoint = 1; ep.outPoint = 2.5;
        CHECK(serializeOk(ep, q) && std::fabs(q.inPoint - 1) < 1e-6 && std::fabs(q.outPoint - 2.5) < 1e-6, "In/Out saved");
    }
    {   // solo + track gain in the mixer
        Project ap;
        MediaItem am; am.id = ap.newId(); am.path = "assets/sounds/music/Afro groove.m4a"; std::string e2; probeMedia(am, e2);
        ap.media.push_back(am);
        Track t1; t1.id = ap.newId(); t1.type = TrackType::Audio; t1.name = "A1";
        Clip c1; c1.id = ap.newId(); c1.mediaId = am.id; c1.in = 0; c1.out = 2;
        t1.clips.push_back(c1);
        Track t2 = t1; t2.id = ap.newId(); t2.clips[0].id = ap.newId();
        ap.tracks = {t1, t2};
        auto level = [&](Project& pp) {
            AudioMixer mx; std::vector<float> b(48000 * 2);
            mx.mix(pp, 0.5, 48000, b.data());
            double e = 0; for (float v : b) e += v * v; return std::sqrt(e / b.size());
        };
        double both = level(ap);
        ap.tracks[0].solo = true;
        double solo = level(ap);
        ap.tracks[0].solo = false; ap.tracks[0].gain = 0; ap.tracks[1].gain = 0;
        double silent = level(ap);
        std::printf("mixer rms: both %.4f, solo %.4f, faders down %.6f\n", both, solo, silent);
        CHECK(both > 0 ? std::fabs(solo / both - 0.5) < 0.05 : true, "solo plays one track");
        CHECK(silent < 1e-6, "faders down = silence");
    }
    std::printf("%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
