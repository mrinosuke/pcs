#include "UIInternal.h"

namespace ui {

const ImVec4 kText      (0.950f, 0.970f, 1.000f, 1.0f);
const ImVec4 kMuted     (0.580f, 0.640f, 0.760f, 1.0f);
const ImVec4 kBlue      (0.000f, 0.440f, 0.910f, 1.0f);
const ImVec4 kBlueHover (0.140f, 0.580f, 1.000f, 1.0f);
ImVec4 kCyan            (0.000f, 0.840f, 1.000f, 1.0f);

// Accent presets (Settings -> Accent color). kCyan is read live by every
// Col(kCyan) call, so switching recolors the whole UI immediately.
const struct { const char* name; ImVec4 col; } kAccents[6] = {
    { "Cyan",   ImVec4(0.00f, 0.84f, 1.00f, 1.0f) },
    { "Violet", ImVec4(0.62f, 0.45f, 1.00f, 1.0f) },
    { "Emerald",ImVec4(0.10f, 0.85f, 0.55f, 1.0f) },
    { "Amber",  ImVec4(1.00f, 0.70f, 0.15f, 1.0f) },
    { "Rose",   ImVec4(1.00f, 0.35f, 0.55f, 1.0f) },
    { "Sky",    ImVec4(0.35f, 0.65f, 1.00f, 1.0f) },
};
void ApplyAccent(int idx) { kCyan = kAccents[std::clamp(idx, 0, 5)].col; }
const char* AccentName(int idx) { return kAccents[std::clamp(idx, 0, 5)].name; }
const ImVec4 kGreen     (0.240f, 0.870f, 0.540f, 1.0f);
const ImVec4 kAmber     (1.000f, 0.740f, 0.240f, 1.0f);
const ImVec4 kRed       (0.960f, 0.320f, 0.370f, 1.0f);

float S = 1.0f;
ImFont* fReg = nullptr;
ImFont* fBold = nullptr;

float Clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
float Lerp(float a, float b, float t) { return a + (b - a) * t; }

float EaseOutCubic(float t) { t = Clamp01(t); float u = 1.0f - t; return 1.0f - u * u * u; }

float EaseOutBack(float t) {
    t = Clamp01(t);
    const float c1 = 1.70158f, c3 = c1 + 1.0f;
    float u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}

float EaseInOut(float t) {
    t = Clamp01(t);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

float Damp(float a, float b, float dt, float speed) {
    return a + (b - a) * (1.0f - std::exp(-speed * dt));
}

void Spring(float& pos, float& vel, float target, float dt) {
    dt = std::min(dt, 0.033f);
    const float k = 190.0f, c = 17.0f;      // damping ratio ~0.6 -> a little overshoot
    vel += ((target - pos) * k - vel * c) * dt;
    pos += vel * dt;
}

ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.z, b.z, t), Lerp(a.w, b.w, t));
}

ImU32 Col(const ImVec4& c, float alphaMul) {
    ImVec4 v = c;
    v.w *= Clamp01(alphaMul);
    return ImGui::ColorConvertFloat4ToU32(v);
}

ImU32 ColA(ImU32 c, float alphaMul) {
    int a = (int)(((c >> IM_COL32_A_SHIFT) & 0xFF) * Clamp01(alphaMul));
    return (c & ~((ImU32)0xFF << IM_COL32_A_SHIFT)) | ((ImU32)a << IM_COL32_A_SHIFT);
}

float TextW(ImFont* f, float size, const char* s) {
    if (!f) return 0.0f;
    return f->CalcTextSizeA(size, FLT_MAX, 0.0f, s).x;
}

void Text(ImDrawList* dl, ImFont* f, float size, ImVec2 pos, ImU32 col, const char* s) {
    dl->AddText(f, size, pos, col, s);
}

void TextCenter(ImDrawList* dl, ImFont* f, float size, ImVec2 center, ImU32 col, const char* s) {
    float w = TextW(f, size, s);
    dl->AddText(f, size, ImVec2(center.x - w * 0.5f, center.y - size * 0.5f), col, s);
}

std::string FitText(ImFont* f, float size, const std::string& s, float maxW) {
    if (TextW(f, size, s.c_str()) <= maxW) return s;
    std::string out = s;
    while (out.size() > 1 && TextW(f, size, (out + "...").c_str()) > maxW) out.pop_back();
    return out + "...";
}

} // namespace ui
