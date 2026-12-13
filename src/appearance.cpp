#include "appearance.h"

#include <imgui.h>

float uiScale(float displayScale, float pixelDensity, int zoomPercent) {
    // SDL display scale includes the density already handled by the framebuffer.
    const float system = displayScale > 0 && pixelDensity > 0 ? displayScale / pixelDensity : 1.0f;
    return system * (zoomPercent == 0 ? 1.0f : zoomPercent / 100.0f);
}

void applyStyle(float scale) {
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle{};
    style.FontSizeBase = 16.0f;
    style.FontScaleMain = scale;
    style.WindowPadding = {14, 14};
    style.FramePadding = {8, 5};
    style.ItemSpacing = {10, 7};
    style.WindowRounding = 6;
    style.PopupRounding = 5;
    style.FrameRounding = style.GrabRounding = 3;
    style.TabRounding = 3;
    style.TabBarOverlineSize = 2;
    style.DockingNodeHasCloseButton = false; // Each tab already has a close button.
    style.DockingSeparatorSize = 4;
    style.ScaleAllSizes(scale);

    auto* c = style.Colors;
    const ImColor chrome(24, 27, 30), panel(32, 35, 39), raised(43, 47, 51);
    const ImColor hover(55, 62, 65), active(62, 76, 57), accent(195, 239, 115);
    c[ImGuiCol_Text] = ImColor(231, 234, 237);
    c[ImGuiCol_TextDisabled] = ImColor(155, 163, 171);
    c[ImGuiCol_WindowBg] = panel;
    c[ImGuiCol_PopupBg] = ImColor(37, 40, 44);
    c[ImGuiCol_MenuBarBg] = c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgCollapsed] = chrome;
    c[ImGuiCol_TitleBgActive] = raised;
    c[ImGuiCol_Border] = ImColor(61, 66, 72);
    c[ImGuiCol_Separator] = c[ImGuiCol_DockingEmptyBg] = ImColor(18, 20, 23);
    c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = chrome;
    c[ImGuiCol_TabSelected] = raised;
    c[ImGuiCol_TabDimmedSelected] = panel;
    c[ImGuiCol_TabSelectedOverline] = c[ImGuiCol_CheckMark] = c[ImGuiCol_NavCursor] = accent;
    c[ImGuiCol_TabDimmedSelectedOverline] = ImColor(90, 101, 88);
    c[ImGuiCol_Button] = c[ImGuiCol_Header] = raised;
    c[ImGuiCol_TabHovered] = c[ImGuiCol_ButtonHovered] = c[ImGuiCol_HeaderHovered] = hover;
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = active;
    c[ImGuiCol_SeparatorHovered] = c[ImGuiCol_ResizeGripHovered] = ImColor(134, 168, 87);
    c[ImGuiCol_SeparatorActive] = c[ImGuiCol_ResizeGripActive] = accent;
    c[ImGuiCol_ResizeGrip] = ImColor(195, 239, 115, 50);
    c[ImGuiCol_DockingPreview] = ImColor(195, 239, 115, 90);
}
