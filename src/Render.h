// FrameByFrame - CPU compositor (video layers, filters, transitions, text)
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Media.h"
#include "Project.h"

// Loads the bundled TTF fonts once (call at startup). Returns false if none found.
bool loadTextFonts(const std::string& fontDir);

struct Rect { float x0 = 0, y0 = 0, x1 = 0, y1 = 0; };

class TextRenderer {
public:
    // Draw a text clip. localT = seconds since clip start.
    void draw(uint8_t* canvas, int cw, int ch, const Clip& c, double localT, float opacity, float pxScale);
    // Bounding box of a text clip on a canvas (no animation applied).
    Rect bounds(const Clip& c, int cw, int ch, float pxScale);

private:
    struct Glyph { int w = 0, h = 0, xoff = 0, yoff = 0; float adv = 0; std::vector<uint8_t> bmp; };
    const Glyph& glyph(int weight, int px, uint32_t cp);
    struct Layout { std::vector<std::vector<uint32_t>> lines; std::vector<float> widths; float lineH = 0, ascent = 0, scale = 0; int px = 0; int weight = 0; };
    Layout layout(const Clip& c, float pxScale);
    std::map<uint64_t, Glyph> cache_;
};

class Compositor {
public:
    // Render the project at time t into an RGBA canvas of cw x ch.
    void render(const Project& p, double t, int cw, int ch, std::vector<uint8_t>& out, bool transparent = false);
    // On-canvas rectangle of a clip (for selection handles in the player).
    Rect clipRect(const Project& p, const Clip& c, int cw, int ch, double t);
    DecoderPool& pool() { return pool_; }

private:
    void drawVideoClip(const Project& p, uint8_t* canvas, int cw, int ch, const Clip& c, double t, float opMul,
                       float offX, float offY, float extraScale, const Rect& clip, bool fades);
    DecoderPool pool_;
    TextRenderer text_;
    RGBAImage blurTmp_;
    RGBAImage adjTmp_, fixTmp_, sharpTmp_;
    struct SlowCache { double t0 = -1, t1 = -1; int w = 0, h = 0; RGBAImage a, b, out; };
    std::map<int, SlowCache> slow_;
    struct NestedState { std::unique_ptr<Compositor> comp; RGBAImage img; };
    std::map<int, NestedState> nested_;
};

float clipFadeFactor(const Clip& c, double localT);
// Apply a clip's filter + colour adjustments to an image in place (used for filter previews).
void applyClipLook(const Clip& c, RGBAImage& img);
