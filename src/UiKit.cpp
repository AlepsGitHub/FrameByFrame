#include "UiKit.h"
#include "I18n.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "imgui_internal.h"

#include <vector>
#include <algorithm>
#include <cfloat>
namespace ui {

static void splitFormat(const char* id, const char* fmt, std::string& label, std::string& valueFmt) {
    const char* p = fmt;
    while (*p) {
        if (*p == '%' && p[1] == '%') { p += 2; continue; }
        if (*p == '%') break;
        ++p;
    }
    label.assign(fmt, p);
    while (!label.empty() && label.back() == ' ') label.pop_back();
    valueFmt = *p ? p : "%.2f";
    if (label.empty()) {  // fall back to the visible part of the id ("Opacity##x")
        const char* e = ImGui::FindRenderedTextEnd(id);
        label.assign(id, e);
    }
    // "%%" inside the label is a literal percent sign
    std::string l;
    for (size_t i = 0; i < label.size(); ++i) { l += label[i]; if (label[i] == '%' && i + 1 < label.size() && label[i + 1] == '%') ++i; }
    label = i18n::trs(l);
}

static bool sliderImpl(const char* id, float* v, float vmin, float vmax, const char* fmt, ImGuiSliderFlags flags, bool isInt) {
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    if (win->SkipItems) return false;
    ImGuiContext& g = *GImGui;
    const ImGuiID gid = win->GetID(id);
    std::string label, valueFmt;
    splitFormat(id, fmt, label, valueFmt);

    const float w = ImGui::CalcItemWidth();
    const float rowH = ImGui::GetTextLineHeight();
    const float h = rowH + 18;
    ImVec2 pos = win->DC.CursorPos;
    ImRect bb(pos, ImVec2(pos.x + w, pos.y + h));
    ImGui::ItemSize(bb, 0);
    if (!ImGui::ItemAdd(bb, gid, &bb, ImGuiItemFlags_Inputable)) return false;

    bool logScale = (flags & ImGuiSliderFlags_Logarithmic) && vmin > 0 && vmax > vmin;
    auto toT = [&](float x) {
        if (vmax <= vmin) return 0.0f;
        if (logScale) return (float)(std::log(std::max(x, vmin) / vmin) / std::log(vmax / vmin));
        return (x - vmin) / (vmax - vmin);
    };
    auto fromT = [&](float t) {
        t = ImClamp(t, 0.0f, 1.0f);
        float x = logScale ? vmin * std::pow(vmax / vmin, t) : vmin + (vmax - vmin) * t;
        return isInt ? std::round(x) : x;
    };

    // typing mode (double-click or Ctrl+click), using ImGui's own temporary input
    bool tempActive = ImGui::TempInputIsActive(gid);
    bool hovered = ImGui::ItemHoverable(bb, gid, g.LastItemData.ItemFlags);
    if (!tempActive) {
        bool clicked = hovered && ImGui::IsMouseClicked(0, ImGuiInputFlags_None, gid);
        bool dbl = hovered && g.IO.MouseClickedCount[0] == 2 && ImGui::TestKeyOwner(ImGuiKey_MouseLeft, gid);
        if (dbl || (clicked && g.IO.KeyCtrl)) tempActive = true;
        else if (clicked) {
            ImGui::SetActiveID(gid, win);
            ImGui::SetFocusID(gid, win);
            ImGui::FocusWindow(win);
            g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right);
        }
    }
    if (tempActive) {
        if (isInt) {
            int iv = (int)*v;
            bool r = ImGui::TempInputScalar(bb, gid, label.c_str(), ImGuiDataType_S32, &iv, valueFmt.c_str(), &vmin, &vmax);
            if (r) *v = (float)iv;
            return r;
        }
        return ImGui::TempInputScalar(bb, gid, label.c_str(), ImGuiDataType_Float, v, valueFmt.c_str(), &vmin, &vmax);
    }

    const float pad = 7;
    ImRect track(ImVec2(bb.Min.x + pad, bb.Min.y + rowH + 9), ImVec2(bb.Max.x - pad, bb.Min.y + rowH + 13));
    bool changed = false;
    if (g.ActiveId == gid) {
        if (g.IO.MouseDown[0]) {
            float t = (g.IO.MousePos.x - track.Min.x) / std::max(1.0f, track.GetWidth());
            float nv = fromT(t);
            if (nv != *v) { *v = nv; changed = true; }
        } else {
            ImGui::ClearActiveID();
        }
    }
    if (changed) ImGui::MarkItemEdited(gid);

    // draw
    ImDrawList* dl = win->DrawList;
    bool active = g.ActiveId == gid;
    char buf[96];
    if (isInt) ImFormatString(buf, sizeof buf, valueFmt.c_str(), (int)*v);
    else ImFormatString(buf, sizeof buf, valueFmt.c_str(), *v);
    ImU32 labelCol = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    dl->AddText(ImVec2(bb.Min.x + 2, bb.Min.y), hovered || active ? ImGui::GetColorU32(ImGuiCol_Text) : labelCol, label.c_str());
    ImVec2 vs = ImGui::CalcTextSize(buf);
    float vx = bb.Max.x - vs.x - 2;
    dl->AddRectFilled(ImVec2(vx - 6, bb.Min.y - 1), ImVec2(bb.Max.x + 2, bb.Min.y + rowH + 1), IM_COL32(255, 255, 255, active ? 22 : 10), 4);
    dl->AddText(ImVec2(vx - 2, bb.Min.y), active ? kCyan : ImGui::GetColorU32(ImGuiCol_Text), buf);

    float t = ImClamp(toT(*v), 0.0f, 1.0f);
    float zeroT = (vmin < 0 && vmax > 0 && !logScale) ? toT(0) : 0.0f;
    float kx = track.Min.x + track.GetWidth() * t;
    float zx = track.Min.x + track.GetWidth() * zeroT;
    dl->AddRectFilled(track.Min, track.Max, IM_COL32(58, 58, 68, 255), 3);
    float f0 = std::min(kx, zx), f1 = std::max(kx, zx);
    if (f1 - f0 > 0.5f) {
        int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(ImVec2(f0, track.Min.y), ImVec2(f1, track.Max.y), kCyan, 3);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, ImVec2(track.Min.x, 0), ImVec2(track.Max.x, 0), kCyan, kCyan);
    }
    if (zeroT > 0) dl->AddLine(ImVec2(zx, track.Min.y - 3), ImVec2(zx, track.Max.y + 3), IM_COL32(120, 120, 135, 255), 1);
    float r = active ? 8.0f : hovered ? 7.0f : 6.0f;
    ImVec2 kc(kx, (track.Min.y + track.Max.y) * 0.5f);
    dl->AddCircleFilled(ImVec2(kc.x, kc.y + 1.5f), r + 1, IM_COL32(0, 0, 0, 90));
    dl->AddCircleFilled(kc, r, IM_COL32(255, 255, 255, 255));
    if (active) dl->AddCircle(kc, r + 3, IM_COL32(36, 130, 238, 90), 0, 2);
    if (hovered && !active) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return changed;
}

bool SliderFloat(const char* id, float* v, float vmin, float vmax, const char* fmt, ImGuiSliderFlags flags) {
    return sliderImpl(id, v, vmin, vmax, fmt ? fmt : "%.2f", flags, false);
}

bool SliderInt(const char* id, int* v, int vmin, int vmax, const char* fmt, ImGuiSliderFlags flags) {
    float f = (float)*v;
    bool r = sliderImpl(id, &f, (float)vmin, (float)vmax, fmt ? fmt : "%d", flags, true);
    if (r) *v = (int)std::lround(f);
    return r;
}

bool GradientButton(const char* label, ImVec2 size) {
    label = i18n::tr(label);
    ImGuiStyle& st = ImGui::GetStyle();
    ImVec2 ts = ImGui::CalcTextSize(label, nullptr, true);
    if (size.x <= 0) size.x = ts.x + st.FramePadding.x * 2 + (size.x < 0 ? ImGui::GetContentRegionAvail().x + size.x - ts.x - st.FramePadding.x * 2 : 0);
    if (size.y <= 0) size.y = ts.y + st.FramePadding.y * 2;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool r = ImGui::InvisibleButton(label, size);
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 q(p.x + size.x, p.y + size.y);
    if (hov) dl->AddRectFilled(ImVec2(p.x - 2, p.y + 3), ImVec2(q.x + 2, q.y + 5), IM_COL32(77, 160, 255, 60), st.FrameRounding + 2);
    int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(p, q, IM_COL32_WHITE, st.FrameRounding);
    ImU32 a = act ? IM_COL32(31, 112, 205, 255) : hov ? IM_COL32(80, 157, 245, 255) : kCyan;
    ImU32 b = act ? IM_COL32(60, 135, 220, 255) : hov ? IM_COL32(110, 178, 255, 255) : kPurple;
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, ImVec2(q.x, p.y), a, a);
    ImVec2 tp(p.x + (size.x - ts.x) * 0.5f, p.y + (size.y - ts.y) * 0.5f);
    const char* end = ImGui::FindRenderedTextEnd(label);
    dl->AddText(ImVec2(tp.x, tp.y + 1), IM_COL32(0, 0, 0, 70), label, end);
    dl->AddText(tp, IM_COL32_WHITE, label, end);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return r;
}

bool Pill(const char* label, bool active, ImVec2 size) {
    label = i18n::tr(label);
    ImGuiStyle& st = ImGui::GetStyle();
    ImVec2 ts = ImGui::CalcTextSize(label, nullptr, true);
    if (size.x <= 0) size.x = ts.x + st.FramePadding.x * 2;
    if (size.y <= 0) size.y = ts.y + st.FramePadding.y * 2;
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool r = ImGui::InvisibleButton(label, size);
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 q(p.x + size.x, p.y + size.y);
    ImU32 bg = active ? IM_COL32(36, 130, 238, 38) : hov ? IM_COL32(255, 255, 255, 20) : IM_COL32(255, 255, 255, 9);
    dl->AddRectFilled(p, q, bg, size.y * 0.5f);
    if (active) dl->AddRect(p, q, IM_COL32(36, 130, 238, 160), size.y * 0.5f, 0, 1.2f);
    ImVec2 tp(p.x + (size.x - ts.x) * 0.5f, p.y + (size.y - ts.y) * 0.5f);
    dl->AddText(tp, active ? kCyan : ImGui::GetColorU32(ImGuiCol_Text), label, ImGui::FindRenderedTextEnd(label));
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return r;
}

static ImFont* g_titleFont = nullptr;
void SetTitleFont(ImFont* f) { g_titleFont = f; }

void Tip(const char* text0) {
    if (!text0 || !*text0) return;
    std::string translated = i18n::trTip(text0);
    const char* text = translated.c_str();
    const char* bar = std::strchr(text, '|');
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 9));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10);
    ImGui::BeginTooltip();
    if (!bar) {
        ImGui::TextUnformatted(text);
    } else {
        std::string title(text, bar);
        // keyboard shortcut in brackets is shown as a key cap after the title
        std::string key;
        auto lp = title.rfind(" ("), rp = title.rfind(')');
        if (lp != std::string::npos && rp == title.size() - 1) { key = title.substr(lp + 2, rp - lp - 2); title = title.substr(0, lp); }
        if (g_titleFont) ImGui::PushFont(g_titleFont);
        ImGui::TextUnformatted(title.c_str());
        if (g_titleFont) ImGui::PopFont();
        if (!key.empty()) {
            ImGui::SameLine(0, 10);
            ImVec2 p = ImGui::GetCursorScreenPos();
            ImVec2 ks = ImGui::CalcTextSize(key.c_str());
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(ImVec2(p.x, p.y - 1), ImVec2(p.x + ks.x + 12, p.y + ks.y + 2), IM_COL32(255, 255, 255, 22), 5);
            dl->AddText(ImVec2(p.x + 6, p.y), IM_COL32(200, 200, 215, 255), key.c_str());
            ImGui::Dummy(ImVec2(ks.x + 12, ks.y));
        }
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 270);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.72f, 0.72f, 0.8f, 1));
        ImGui::TextUnformatted(bar + 1);
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
    ImGui::EndTooltip();
    ImGui::PopStyleVar(2);
}

bool ZoomSlider(const char* id, float* v, float vmin, float vmax, float width) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = ImGui::GetFrameHeight();
    ImGui::InvisibleButton(id, ImVec2(width, h));
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    float x0 = p.x + 8, x1 = p.x + width - 8, cy = p.y + h * 0.5f;
    bool changed = false;
    if (act) {
        float t = ImClamp((ImGui::GetIO().MousePos.x - x0) / (x1 - x0), 0.0f, 1.0f);
        float nv = vmin + (vmax - vmin) * t;
        if (nv != *v) { *v = nv; changed = true; }
    }
    if (hov && ImGui::GetIO().MouseWheel != 0) { *v = ImClamp(*v + ImGui::GetIO().MouseWheel * (vmax - vmin) * 0.05f, vmin, vmax); changed = true; }
    float t = ImClamp((*v - vmin) / (vmax - vmin), 0.0f, 1.0f);
    float kx = x0 + (x1 - x0) * t;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(p.x, p.y + 2), ImVec2(p.x + width, p.y + h - 2), IM_COL32(255, 255, 255, hov || act ? 14 : 8), (h - 4) * 0.5f);
    // ticks
    for (int i = 0; i <= 8; ++i) {
        float tx = x0 + (x1 - x0) * i / 8.0f;
        dl->AddLine(ImVec2(tx, cy + 5), ImVec2(tx, cy + (i % 4 == 0 ? 8.0f : 7.0f)), IM_COL32(255, 255, 255, 40));
    }
    dl->AddRectFilled(ImVec2(x0, cy - 2), ImVec2(x1, cy + 2), IM_COL32(70, 70, 82, 255), 2);
    if (kx > x0 + 1) {
        int vb = dl->VtxBuffer.Size;
        dl->AddRectFilled(ImVec2(x0, cy - 2), ImVec2(kx, cy + 2), kCyan, 2);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, vb, dl->VtxBuffer.Size, ImVec2(x0, 0), ImVec2(x1, 0), kCyan, kCyan);
    }
    float r = act ? 7.5f : hov ? 7.0f : 6.0f;
    dl->AddCircleFilled(ImVec2(kx, cy + 1.5f), r + 1, IM_COL32(0, 0, 0, 90));
    dl->AddCircleFilled(ImVec2(kx, cy), r, IM_COL32_WHITE);
    if (act) dl->AddCircle(ImVec2(kx, cy), r + 3, IM_COL32(36, 130, 238, 90), 0, 2);
    if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return changed;
}

void Section(const char* title) {
    title = i18n::tr(title);
    ImGui::Dummy(ImVec2(0, 4));
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.62f, 0.62f, 0.7f, 1));
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    float tw = ImGui::CalcTextSize(title).x;
    float y = p.y + ImGui::GetTextLineHeight() * 0.5f + 1;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x + tw + 10, y), ImVec2(p.x + w, y), IM_COL32(255, 255, 255, 18), 1);
}

bool Checkbox(const char* label, bool* v) {
    label = i18n::tr(label);
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (w->SkipItems) return false;
    ImGuiID id = w->GetID(label);
    const char* end = ImGui::FindRenderedTextEnd(label);
    float sw = 30, sh = 17, gap = 8;
    ImVec2 p = w->DC.CursorPos;
    float avail = ImGui::GetContentRegionAvail().x;
    float wrapW = std::max(40.0f, avail - sw - gap);
    ImVec2 ts = ImGui::CalcTextSize(label, end, false, wrapW);
    float h = std::max(sh, ts.y) + 4;
    float totalW = (end != label) ? sw + gap + ts.x : sw;
    ImRect bb(p, ImVec2(p.x + totalW, p.y + h));
    ImGui::ItemSize(bb);
    if (!ImGui::ItemAdd(bb, id)) return false;
    bool hov, held;
    bool pressed = ImGui::ButtonBehavior(bb, id, &hov, &held);
    if (pressed) { *v = !*v; ImGui::MarkItemEdited(id); }
    ImGuiStorage* st = ImGui::GetStateStorage();
    float anim = st->GetFloat(id, *v ? 1.f : 0.f);
    anim += ((*v ? 1.f : 0.f) - anim) * std::min(1.0f, ImGui::GetIO().DeltaTime * 18);
    st->SetFloat(id, anim);
    ImDrawList* dl = w->DrawList;
    ImVec2 s0(p.x, p.y + (h - sh) * 0.5f), s1(s0.x + sw, s0.y + sh);
    ImU32 off = hov ? IM_COL32(78, 82, 98, 255) : IM_COL32(58, 61, 74, 255);
    dl->AddRectFilled(s0, s1, off, sh * 0.5f);
    if (anim > 0.01f) {
        int vs = dl->VtxBuffer.Size;
        dl->AddRectFilled(s0, s1, IM_COL32(255, 255, 255, (int)(255 * anim)), sh * 0.5f);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, vs, dl->VtxBuffer.Size, s0, s1, kCyan, kCyan);
    }
    float kx = s0.x + sh * 0.5f + (sw - sh) * anim;
    dl->AddCircleFilled(ImVec2(kx, s0.y + sh * 0.5f + 1), sh * 0.5f - 2, IM_COL32(0, 0, 0, 60));
    dl->AddCircleFilled(ImVec2(kx, s0.y + sh * 0.5f), sh * 0.5f - 2.5f, IM_COL32(255, 255, 255, 255));
    if (end != label) {
        ImU32 tc = ImGui::GetColorU32(ImGuiCol_Text);
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + sw + gap, p.y + (h - ts.y) * 0.5f), tc, label, end, wrapW);
    }
    return pressed;
}

bool Segmented(const char* id, const char* const* labels, int count, int* sel, float width) {
    if (count <= 0) return false;
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (w->SkipItems) return false;
    if (width <= 0) width = ImGui::GetContentRegionAvail().x;
    ImGui::PushID(id);
    float h = 30, pad = 3;
    ImVec2 p = w->DC.CursorPos;
    ImDrawList* dl = w->DrawList;
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), IM_COL32(30, 32, 40, 255), 9);
    // widths proportional to text; scale font if the row is too narrow
    ImFont* f = ImGui::GetFont();
    float fs = ImGui::GetFontSize();
    float textSum = 0;
    std::vector<float> tw(count);
    std::vector<const char*> tl(count);
    for (int i = 0; i < count; ++i) tl[i] = i18n::tr(labels[i]);
    labels = tl.data();
    for (int i = 0; i < count; ++i) { tw[i] = f->CalcTextSizeA(fs, FLT_MAX, 0, labels[i]).x; textSum += tw[i]; }
    float minPad = 10;
    float inner = width - pad * 2;
    if (textSum + minPad * count > inner) {
        float k = std::max(0.6f, (inner - minPad * count) / textSum);
        fs *= k;
        textSum = 0;
        for (int i = 0; i < count; ++i) { tw[i] *= k; textSum += tw[i]; }
    }
    float extra = std::max(0.0f, inner - textSum) / count;
    float x = p.x + pad;
    bool changed = false;
    for (int i = 0; i < count; ++i) {
        float sw2 = tw[i] + extra;
        ImVec2 a(x, p.y + pad), b(x + sw2, p.y + h - pad);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("seg", ImVec2(sw2, h - pad * 2))) { if (*sel != i) changed = true; *sel = i; }
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (*sel == i) {
            int vs = dl->VtxBuffer.Size;
            dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 255), 7);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, vs, dl->VtxBuffer.Size, a, b, IM_COL32(29, 104, 190, 255), IM_COL32(29, 104, 190, 255));
        } else if (hov) dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 14), 7);
        ImU32 tc = *sel == i ? IM_COL32(255, 255, 255, 255) : (hov ? IM_COL32(235, 237, 245, 255) : IM_COL32(160, 164, 178, 255));
        ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, labels[i]);
        dl->AddText(f, fs, ImVec2(x + (sw2 - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), tc, labels[i]);
        x += sw2;
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(width, h));
    ImGui::PopID();
    return changed;
}

}  // namespace ui
