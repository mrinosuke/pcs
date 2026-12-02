#include "UIInternal.h"

using namespace ui;

void ApplyTheme() {
    ImGuiStyle& style = ImGui::GetStyle();
    ImGui::StyleColorsDark();

    style.WindowRounding    = 0.0f;
    style.ChildRounding     = 12.0f;
    style.FrameRounding     = 10.0f;
    style.PopupRounding     = 12.0f;
    style.ScrollbarRounding = 8.0f;
    style.WindowPadding     = ImVec2(14, 14);
    style.FramePadding      = ImVec2(12, 9);
    style.ItemSpacing       = ImVec2(10, 10);
    style.FrameBorderSize   = 1.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg]       = ImVec4(0.03f, 0.04f, 0.07f, 1.0f);
    c[ImGuiCol_Text]           = kText;
    c[ImGuiCol_TextDisabled]   = kMuted;
    c[ImGuiCol_Border]         = ImVec4(0.30f, 0.45f, 0.75f, 0.45f);
    c[ImGuiCol_FrameBg]        = ImVec4(0.08f, 0.11f, 0.19f, 0.95f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.17f, 0.28f, 1.00f);
    c[ImGuiCol_FrameBgActive]  = ImVec4(0.15f, 0.22f, 0.36f, 1.00f);
    c[ImGuiCol_TextSelectedBg] = ImVec4(0.00f, 0.44f, 0.91f, 0.45f);
}

void LoadAppFonts(AppState& app) {
    ImGuiIO& io = ImGui::GetIO();
    const char* regularPath = "C:\\Windows\\Fonts\\segoeui.ttf";
    const char* boldPath    = "C:\\Windows\\Fonts\\segoeuib.ttf";

    if (GetFileAttributesA(regularPath) != INVALID_FILE_ATTRIBUTES) {
        app.fontRegular = io.Fonts->AddFontFromFileTTF(regularPath, 18.0f);   // ImGui widgets
        app.fontBig     = io.Fonts->AddFontFromFileTTF(regularPath, 32.0f);   // custom drawing
    }
    if (GetFileAttributesA(boldPath) != INVALID_FILE_ATTRIBUTES) {
        app.fontBold = io.Fonts->AddFontFromFileTTF(boldPath, 32.0f);
    }
    if (!app.fontRegular) app.fontRegular = io.Fonts->AddFontDefault();
    if (!app.fontBig)     app.fontBig = app.fontRegular;
    if (!app.fontBold)    app.fontBold = app.fontBig;
}
