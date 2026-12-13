#include "viewport.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

void Viewport2D::setCanvas(Point midpoint, double uiScale) {
    midpoint_ = midpoint;
    uiScale_ = uiScale;
}

double Viewport2D::zoom() const {
    return std::exp2(wheelSteps_ / 6.0);
}

double Viewport2D::gridStep() const {
    // Keep minor divisions between 20 and 40 logical units, independent of density.
    return std::exp2(std::ceil(std::log2(20.0 / zoom())));
}

Viewport2D::Point Viewport2D::worldToScreen(Point world) const {
    const double scale = screenUnitsPerWorldUnit();
    return {midpoint_.x + (world.x - center.x) * scale,
            midpoint_.y - (world.y - center.y) * scale};
}

Viewport2D::Point Viewport2D::screenToWorld(Point screen) const {
    const double scale = screenUnitsPerWorldUnit();
    return {center.x + (screen.x - midpoint_.x) / scale,
            center.y - (screen.y - midpoint_.y) / scale};
}

void Viewport2D::zoomAt(Point cursor, double wheel) {
    // Six wheel steps double the scale. Apply only the change in cursor offset.
    const double previous = screenUnitsPerWorldUnit();
    wheelSteps_ = std::clamp(wheelSteps_ + wheel, -36.0, 48.0);
    const double delta = 1.0 / previous - 1.0 / screenUnitsPerWorldUnit();
    center.x += (cursor.x - midpoint_.x) * delta;
    center.y -= (cursor.y - midpoint_.y) * delta;
}

void Viewport2D::pan(Point screenDelta) {
    const double scale = screenUnitsPerWorldUnit();
    center.x -= screenDelta.x / scale;
    center.y += screenDelta.y / scale;
}

namespace {
constexpr ImU32 axisX = IM_COL32(224, 116, 105, 255);
constexpr ImU32 axisY = IM_COL32(99, 197, 164, 255);

void drawGrid(const Viewport2D& view, ImVec2 min, ImVec2 max) {
    auto* list = ImGui::GetWindowDrawList();
    list->PushClipRect(min, max, true);
    const float ui = ImGui::GetStyle().FontScaleMain;
    const double step = view.gridStep();
    const double spacing = step * view.screenUnitsPerWorldUnit();
    const auto origin = view.worldToScreen({0, 0});

    // Start near the camera so indices depend on the visible extent, even far from zero.
    const auto major = view.worldToScreen({
        view.center.x - std::remainder(view.center.x, 4 * step),
        view.center.y - std::remainder(view.center.y, 4 * step)});
    auto lines = [&](double start, double end, double anchor, double axis, bool vertical) {
        const int first = static_cast<int>(std::ceil((start - anchor) / spacing));
        for (int i = first; anchor + i * spacing < end; ++i) {
            const double p = anchor + i * spacing;
            if (std::abs(p - axis) < 0.5) continue;
            const ImU32 color = i % 4 == 0 ? IM_COL32(55, 62, 70, 255) : IM_COL32(34, 39, 45, 255);
            const float pos = static_cast<float>(std::floor(p));
            if (vertical) list->AddLineV(pos, min.y, max.y, color);
            else list->AddLineH(min.x, max.x, pos, color);
        }
    };
    lines(min.x, max.x, major.x, origin.x, true);
    lines(min.y, max.y, major.y, origin.y, false);

    const float inset = ImGui::GetFontSize();
    const float x = static_cast<float>(origin.x);
    const float y = static_cast<float>(origin.y);
    const bool showX = y >= min.y && y < max.y;
    const bool showY = x >= min.x && x < max.x;
    if (showX) {
        list->AddLineH(min.x, max.x, y, axisX, 1.5f * ui, ImDrawFlags_StrokeCenter);
        if (y >= min.y + inset * 1.5f)
            list->AddText({max.x - inset, y - inset * 1.25f}, axisX, "X");
    }
    if (showY) {
        list->AddLineV(x, min.y, max.y, axisY, 1.5f * ui, ImDrawFlags_StrokeCenter);
        if (x < max.x - inset)
            list->AddText({x + inset * 0.35f, min.y + inset * 0.4f}, axisY, "Y");
    }
    if (showX && showY) {
        list->AddCircleFilled({x, y}, 5 * ui, ImGui::GetColorU32(ImGuiCol_WindowBg));
        list->AddCircle({x, y}, 5 * ui, ImGui::GetColorU32(ImGuiCol_CheckMark), 0, 1.5f * ui);
    }
    list->PopClipRect();
}

void statusBar(Viewport2D& view, ImVec2 min, ImVec2 max, bool hovered, bool compact) {
    auto* list = ImGui::GetWindowDrawList();
    const auto& style = ImGui::GetStyle();
    const float pad = style.FramePadding.x;
    const float row = ImGui::GetFrameHeight();
    const float buttonWidth = ImGui::CalcTextSize("Center").x + 2 * pad;
    const float buttonX = std::max(min.x, max.x - buttonWidth - pad);
    const float buttonY = max.y - row - style.FramePadding.y;
    list->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_MenuBarBg));
    list->AddLineH(min.x, max.x, min.y, ImGui::GetColorU32(ImGuiCol_Border));
    ImGui::SetCursorScreenPos({buttonX, buttonY});
    if (ImGui::Button("Center")) view.center = {};
    ImGui::SetItemTooltip("Center on the world origin");

    char metrics[64], position[96] = "X  --    Y  --";
    std::snprintf(metrics, sizeof(metrics), "Grid %.4g    %.5g%%", view.gridStep(), view.zoom() * 100);
    const float metricsX = std::max(min.x + pad, buttonX - 2 * pad - ImGui::CalcTextSize(metrics).x);
    const float baseline = buttonY + style.FramePadding.y;
    list->PushClipRect(min, {buttonX, max.y}, true);
    list->AddText({metricsX, baseline}, ImGui::GetColorU32(ImGuiCol_Text), metrics);
    list->PopClipRect();
    if (hovered) {
        const auto mouse = ImGui::GetMousePos();
        const auto world = view.screenToWorld({mouse.x, mouse.y});
        std::snprintf(position, sizeof(position), "X %.3f   Y %.3f", world.x, world.y);
    }
    list->PushClipRect(min, {compact ? max.x : metricsX - pad, max.y}, true);
    list->AddText({min.x + pad, baseline - (compact ? row : 0)},
                  ImGui::GetColorU32(hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled), position);
    list->PopClipRect();
}
} // namespace

void drawViewport(Viewport2D& view) {
    const ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 1 || size.y < 1) return;
    const float row = ImGui::GetFrameHeight();
    const bool compact = size.x < 32 * ImGui::GetFontSize() && size.y >= 4 * row;
    const float barHeight = size.y < 2 * row ? 0 :
        (compact ? 2 : 1) * row + 2 * ImGui::GetStyle().FramePadding.y;

    ImGui::InvisibleButton("##canvas", {size.x, size.y - barHeight}, ImGuiButtonFlags_MouseButtonMiddle);
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    view.setCanvas({(min.x + max.x) * 0.5, (min.y + max.y) * 0.5}, ImGui::GetStyle().FontScaleMain);

    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    if (hovered) {
        const auto& io = ImGui::GetIO();
        if (ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            const ImVec2 prev = io.MousePosPrev;
            if (!ImGui::IsItemActivated() && prev.x >= min.x && prev.x < max.x &&
                prev.y >= min.y && prev.y < max.y)
                view.pan({io.MouseDelta.x, io.MouseDelta.y});
        }
        if (ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY) && io.MouseWheel != 0)
            view.zoomAt({io.MousePos.x, io.MousePos.y}, io.MouseWheel);
    }
    if (barHeight > 0)
        statusBar(view, {min.x, max.y}, {max.x, max.y + barHeight}, hovered, compact);
    drawGrid(view, min, max);
}
