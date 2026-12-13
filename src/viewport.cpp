#include "viewport.h"
#include "preview.h"

#include <SDL3/SDL_rect.h>
#include <imgui.h>
#include <imgui_internal.h>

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

Point2D WallTools::snapped(Point2D point) const {
    if (!snap) return point;
    return {std::round(point.x / interval) * interval, std::round(point.y / interval) * interval};
}

void WallTools::cancel() {
    first.reset();
    drag = Part::None;
    editor.cancel();
}

void WallTools::setTool(Tool next) {
    if (tool == next) return;
    editor.commit();
    cancel();
    tool = next;
    if (tool == Tool::Wall) editor.select(0);
}

namespace {
using Part = WallTools::Part;
using Tool = WallTools::Tool;

void collisionControls(Preview3D& preview, float font) {
    ImGui::Checkbox("Collision", &preview.collision);
    ImGui::SetItemTooltip("Slide along walls. Clear to move freely.");
    ImGui::SameLine();
    ImGui::BeginDisabled(!preview.collision);
    ImGui::SetNextItemWidth(5.4f * font);
    char label[16];
    std::snprintf(label, sizeof(label), "R %.0f", preview.slide.radius);
    if (ImGui::BeginCombo("##radius", label)) {
        for (int radius : {4, 8, 12, 16}) {
            std::snprintf(label, sizeof(label), "R %d", radius);
            if (ImGui::Selectable(label, radius == preview.slide.radius)) preview.slide.radius = radius;
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Camera radius in world units");
    ImGui::EndDisabled();
}

void toolbar(WallTools& tools, Preview3D& preview, ImVec2 size) {
    const auto& style = ImGui::GetStyle();
    const float font = ImGui::GetFontSize();
    const float pad = style.FramePadding.x;
    const auto top = ImGui::GetCursorScreenPos();
    const bool wrap = size.x < (preview.active ? 24 : 31) * font && size.y > 5 * ImGui::GetFrameHeight();
    const float height = (wrap ? 2 : 1) * ImGui::GetFrameHeightWithSpacing();
    auto* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(top, {top.x + size.x, top.y + height}, ImGui::GetColorU32(ImGuiCol_MenuBarBg));
    ImGui::SetCursorScreenPos({top.x + pad, top.y + style.ItemSpacing.y * 0.5f});
    auto button = [](const char* label, bool active) {
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive));
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
        }
        const bool pressed = ImGui::Button(label);
        if (active) ImGui::PopStyleColor(2);
        return pressed;
    };
    if (button("2D", !preview.active)) preview.active = false;
    ImGui::SameLine();
    if (button("3D", preview.active)) preview.active = true;
    ImGui::SetItemTooltip("Click the preview to look around. WASD to move, Esc to release.");
    ImGui::SameLine();
    if (preview.active) {
        if (ImGui::Button(size.x < 28 * font ? "Reset" : "Reset Camera"))
            preview.resetCamera(tools.editor.document());
        ImGui::SetItemTooltip("Reset the preview camera to the level bounds");
        if (wrap) ImGui::SetCursorPosX(pad);
        else ImGui::SameLine();
        collisionControls(preview, font);
        const float space = top.x + size.x - ImGui::GetItemRectMax().x - style.ItemSpacing.x - pad;
        const char* hint = preview.captured ? "WASD to move   Esc to release" : "Click to look   WASD to move";
        if (ImGui::CalcTextSize(hint).x > space) hint = preview.captured ? "Esc to release" : "Click to look";
        if (ImGui::CalcTextSize(hint).x <= space) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", hint);
        }
        ImGui::SetCursorScreenPos({top.x, top.y + height});
        return;
    }
    if (button("Select", tools.tool == Tool::Select)) tools.setTool(Tool::Select);
    ImGui::SetItemTooltip("Select or move walls (V)");
    ImGui::SameLine();
    if (button("Wall", tools.tool == Tool::Wall)) tools.setTool(Tool::Wall);
    ImGui::SetItemTooltip("Click two endpoints to create a wall (W)");
    const bool narrow = wrap && size.x < 20 * font;
    if (narrow) ImGui::SetCursorPosX(pad);
    else ImGui::SameLine();
    if (button("Camera", tools.tool == Tool::Camera)) tools.setTool(Tool::Camera);
    ImGui::SetItemTooltip("Place camera (C). Click to position, drag to aim, Esc to cancel.");
    if (wrap && !narrow) ImGui::SetCursorPosX(pad);
    else ImGui::SameLine();
    ImGui::Checkbox("Snap", &tools.snap);
    ImGui::SetItemTooltip("Snap to grid (G)");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(4.5f * font);
    char label[8];
    std::snprintf(label, sizeof(label), "%d", tools.interval);
    if (ImGui::BeginCombo("##interval", label)) {
        for (int step : {1, 2, 4, 8, 16, 32, 64, 128}) {
            std::snprintf(label, sizeof(label), "%d", step);
            if (ImGui::Selectable(label, tools.interval == step)) tools.interval = step;
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Snap interval in world units");
    ImGui::SetCursorScreenPos({top.x, top.y + height});
}

ImVec2 screen(const Viewport2D& view, Point2D point) {
    const auto p = view.worldToScreen(point);
    return {static_cast<float>(p.x), static_cast<float>(p.y)};
}

bool clipLine(ImVec2 min, ImVec2 max, ImVec2& a, ImVec2& b) {
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y))
        return false;
    const SDL_FRect bounds{min.x, min.y, max.x - min.x, max.y - min.y};
    return SDL_GetRectAndLineIntersectionFloat(&bounds, &a.x, &a.y, &b.x, &b.y);
}

// Pick in ImGui coordinates. End handles outrank bodies, including at a crossing.
void pick(const Viewport2D& view, WallTools& tools, ImVec2 mouse) {
    const float ui = ImGui::GetStyle().FontScaleMain;
    float handle = 8 * ui, body = 5 * ui;
    WallId id = 0;
    Part part = Part::None;
    const auto* selected = tools.editor.selected();
    auto distance = [&](ImVec2 p) { return std::hypot(p.x - mouse.x, p.y - mouse.y); };
    for (const auto& [key, wall] : tools.editor.walls()) {
        auto a = screen(view, wall.a), b = screen(view, wall.b);
        const float da = distance(a), db = distance(b);
        const float nearest = std::min(da, db);
        if (nearest < handle || (nearest == handle && (!selected || id != selected->id))) {
            handle = nearest;
            id = key;
            part = da <= db ? Part::A : Part::B;
        }
        if (part == Part::A || part == Part::B) continue;
        if (!clipLine(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), a, b) ||
            (a.x == b.x && a.y == b.y)) continue;
        const float d = distance(ImLineClosestPoint(a, b, mouse));
        if (d <= body) {
            body = d;
            id = key;
            part = Part::Body;
        }
    }
    tools.editor.select(id);
    tools.drag = part;
    tools.grab = view.screenToWorld({mouse.x, mouse.y});
}

void editCanvas(const Viewport2D& view, WallTools& tools, bool hovered) {
    auto& editor = tools.editor;
    const auto mouse = ImGui::GetMousePos();
    if (hovered && ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        const auto world = view.screenToWorld({mouse.x, mouse.y});
        if (tools.tool == Tool::Select) {
            pick(view, tools, mouse);
        } else if (!tools.first) {
            tools.first = tools.snapped(world);
        } else if (editor.create(*tools.first, tools.snapped(world))) {
            tools.first.reset();
        }
    }
    if (tools.drag == Part::None) return;
    const bool released = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (!hovered || (!released && !ImGui::IsItemActive())) {
        if (released || !ImGui::IsItemActive()) tools.cancel();
        return;
    }
    const auto drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
    if (drag.x == 0 && drag.y == 0) {
        editor.cancel();
        if (released) tools.drag = Part::None;
        return;
    }
    const auto world = view.screenToWorld({mouse.x, mouse.y});
    const auto& wall = *editor.selected();
    // Always use the original wall and grab position, never a rounded preview.
    const Point2D delta{world.x - tools.grab.x, world.y - tools.grab.y};
    auto moved = [&](Point2D p) { return tools.snapped({p.x + delta.x, p.y + delta.y}); };
    if (tools.drag == Part::A) editor.preview(moved(wall.a), wall.b);
    if (tools.drag == Part::B) editor.preview(wall.a, moved(wall.b));
    if (tools.drag == Part::Body) {
        const auto shift = tools.snapped(delta);
        editor.preview({wall.a.x + shift.x, wall.a.y + shift.y},
                       {wall.b.x + shift.x, wall.b.y + shift.y});
    }
    if (released) {
        editor.commit();
        tools.drag = Part::None;
    }
}

void cameraMarker(const Viewport2D& view, const vortex::CameraPose& pose, bool overlap, bool pending) {
    const auto p = screen(view, {pose.x, pose.y});
    const float ui = ImGui::GetStyle().FontScaleMain;
    const float reach = 33 * ui;
    if (!ImGui::IsRectVisible({p.x - reach, p.y - reach}, {p.x + reach, p.y + reach})) return;
    const auto color = overlap ? IM_COL32(255, 119, 96, 255) :
                       pending ? IM_COL32(255, 205, 112, 255) : IM_COL32(100, 211, 250, 255);
    auto* list = ImGui::GetWindowDrawList();
    // The map flips world Y. Marker dimensions stay in logical UI units.
    auto offset = [&](double angle, float length) -> ImVec2 {
        return {p.x + float(std::cos(angle)) * length * ui, p.y - float(std::sin(angle)) * length * ui};
    };
    const auto left = offset(pose.angle + Preview3D::fov / 2, 32);
    const auto right = offset(pose.angle - Preview3D::fov / 2, 32);
    list->AddTriangleFilled(p, left, right, color & IM_COL32(255, 255, 255, 36));
    list->AddLine(p, left, color, ui);
    list->AddLine(p, right, color, ui);
    list->AddTriangleFilled(offset(pose.angle, 21), offset(pose.angle + .55, 9),
                            offset(pose.angle - .55, 9), color);
    list->AddCircleFilled(p, 6 * ui, ImGui::GetColorU32(ImGuiCol_WindowBg));
    list->AddCircle(p, 5 * ui, color, 0, 2 * ui);
    list->AddCircleFilled(p, 1.5f * ui, color);
}

vortex::CameraPose placeCamera(const Viewport2D& view, WallTools& tools, Preview3D& preview, bool hovered) {
    auto& anchor = tools.first;
    if (!hovered || ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        anchor.reset();
        return preview.camera;
    }
    const auto mouse = ImGui::GetMousePos();
    const auto world = view.screenToWorld({mouse.x, mouse.y});
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) anchor = world;
    if (!anchor) {
        if (preview.overlaps({world.x, world.y}))
            ImGui::SetTooltip("%s", preview.collision ? "Too close to a wall." : "Inside wall clearance. Collision is off.");
        return preview.camera;
    }
    vortex::CameraPose candidate{anchor->x, anchor->y, preview.camera.angle};
    const auto drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
    if (drag.x != 0 || drag.y != 0) {
        // Starting on the marker rotates the camera without rounding its position.
        const auto current = screen(view, {preview.camera.x, preview.camera.y});
        const auto start = screen(view, *anchor);
        if (std::hypot(start.x - current.x, start.y - current.y) <= 5 * ImGui::GetStyle().FontScaleMain) {
            candidate.x = preview.camera.x;
            candidate.y = preview.camera.y;
        }
        if (world.x != candidate.x || world.y != candidate.y)
            candidate.angle = std::atan2(world.y - candidate.y, world.x - candidate.x);
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (!preview.place(candidate)) ImGui::SetTooltip("Too close to a wall. Choose a clear position.");
    } else if (ImGui::IsItemActive()) {
        return candidate;
    }
    anchor.reset();
    return preview.camera;
}

void drawWalls(const Viewport2D& view, const WallTools& tools, ImVec2 min, ImVec2 max, bool hovered) {
    auto* list = ImGui::GetWindowDrawList();
    list->PushClipRect(min, max, true);
    const float ui = ImGui::GetStyle().FontScaleMain;
    const auto selected = ImGui::GetColorU32(ImGuiCol_CheckMark);
    const auto preview = IM_COL32(103, 205, 244, 255);
    auto handle = [&](ImVec2 p, ImU32 color) {
        if (p.x < min.x || p.x >= max.x || p.y < min.y || p.y >= max.y) return;
        list->AddCircleFilled(p, 5 * ui, color);
        list->AddCircleFilled(p, 2.5f * ui, ImGui::GetColorU32(ImGuiCol_WindowBg));
    };
    auto segment = [&](Point2D a, Point2D b, ImU32 color, bool handles) {
        auto p = screen(view, a), q = screen(view, b);
        const auto start = p, end = q;
        if (clipLine(min, max, p, q))
            list->AddLine(p, q, color, (handles ? 3 : 2) * ui);
        if (handles) { handle(start, color); handle(end, color); }
    };
    const auto* current = tools.editor.current();
    for (const auto& [id, wall] : tools.editor.walls()) {
        if (current && current->id == id) continue;
        segment(wall.a, wall.b, IM_COL32(210, 216, 226, 255), false);
    }
    if (current) {
        const bool moving = current != tools.editor.selected();
        segment(current->a, current->b, moving ? preview : selected, true);
    }
    if (tools.tool == Tool::Wall && hovered) {
        const auto mouse = ImGui::GetMousePos();
        const auto target = tools.snapped(view.screenToWorld({mouse.x, mouse.y}));
        if (tools.first) segment(*tools.first, target, preview, true);
        else handle(screen(view, target), preview);
    }
    list->PopClipRect();
}
} // namespace

void drawViewport(Viewport2D& view, WallTools& tools, Preview3D& preview, SDL_Window* window, bool allowInput) {
    const auto available = ImGui::GetContentRegionAvail();
    if (available.y > 3 * ImGui::GetFrameHeight()) toolbar(tools, preview, available);
    if (preview.active) {
        if (tools.tool == Tool::Camera) tools.first.reset();
        return drawPreview(preview, tools.editor, window, allowInput);
    }
    preview.release(window);
    const ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 1 || size.y < 1) return;
    const float row = ImGui::GetFrameHeight();
    const bool compact = size.x < 32 * ImGui::GetFontSize() && size.y >= 4 * row;
    const float barHeight = size.y < 2 * row ? 0 :
        (compact ? 2 : 1) * row + 2 * ImGui::GetStyle().FramePadding.y;

    ImGui::InvisibleButton("##canvas", {size.x, size.y - barHeight},
                           ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonLeft);
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    view.setCanvas({(min.x + max.x) * 0.5, (min.y + max.y) * 0.5}, ImGui::GetStyle().FontScaleMain);

    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
    if (hovered) {
        const auto& io = ImGui::GetIO();
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            const ImVec2 prev = io.MousePosPrev;
            if (!ImGui::IsItemActivated() && prev.x >= min.x && prev.x < max.x &&
                prev.y >= min.y && prev.y < max.y)
                view.pan({io.MouseDelta.x, io.MouseDelta.y});
        }
        if (tools.drag == Part::None && ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY) && io.MouseWheel != 0)
            view.zoomAt({io.MousePos.x, io.MousePos.y}, io.MouseWheel);
    }
    const bool placing = tools.tool == Tool::Camera;
    if (!placing) editCanvas(view, tools, hovered);
    preview.syncGeometry(tools.editor);
    const auto camera = placing ? placeCamera(view, tools, preview, hovered && allowInput) : preview.camera;
    drawGrid(view, min, max);
    auto* list = ImGui::GetWindowDrawList();
    list->PushClipRect(min, max, true);
    cameraMarker(view, camera, preview.overlaps({camera.x, camera.y}), placing && tools.first.has_value());
    list->PopClipRect();
    drawWalls(view, tools, min, max, hovered);
    if (barHeight > 0)
        statusBar(view, {min.x, max.y}, {max.x, max.y + barHeight}, hovered, compact);
}
