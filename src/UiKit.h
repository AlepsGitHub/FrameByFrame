// FrameByFrame - custom widgets for a cleaner, CapCut-like look
#pragma once
#include "imgui.h"

namespace ui {

// Brand colours
constexpr ImU32 kCyan = IM_COL32(36, 130, 238, 255);    // FrameByFrame blue (the single accent colour)
constexpr ImU32 kPurple = IM_COL32(36, 130, 238, 255);  // same blue: no two-colour gradients

// Property slider: label on the left, value on the right, a thin track with a round knob below.
// Same arguments as ImGui::SliderFloat. The format's text before the first % is the label.
// Double-click the value to type a number.
bool SliderFloat(const char* id, float* v, float vmin, float vmax, const char* fmt = "%.2f", ImGuiSliderFlags flags = 0);
bool SliderInt(const char* id, int* v, int vmin, int vmax, const char* fmt = "%d", ImGuiSliderFlags flags = 0);

// Primary action button with the brand cyan -> purple gradient.
bool GradientButton(const char* label, ImVec2 size = ImVec2(0, 0));

// Pill-shaped toggle (segmented control item). Returns true when clicked.
bool Pill(const char* label, bool active, ImVec2 size = ImVec2(0, 0));

// Tooltip with a bold title and a short explanation. Text is "Title|What it does" (or plain text).
void Tip(const char* text);
void SetTitleFont(ImFont* f);

// Zoom control: thin rounded track with a gradient fill and a round knob (log scale).
bool ZoomSlider(const char* id, float* v, float vmin, float vmax, float width);

// Toggle switch with a label (drop-in for ImGui::Checkbox). Long labels wrap instead of overflowing.
bool Checkbox(const char* label, bool* v);

// Segmented tab row that always fits its width (segments shrink to their text, text scales down if needed).
// Returns true when the selection changed.
bool Segmented(const char* id, const char* const* labels, int count, int* sel, float width = -1);

// Section title with a hairline under it.
void Section(const char* title);

}  // namespace ui
