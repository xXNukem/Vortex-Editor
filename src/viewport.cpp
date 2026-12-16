#include "workspace.h"
#include "door_ui.h"
#include "grid_ui.h"
#include "game.h"
#include "preview.h"
#include "picking.h"

#include <SDL3/SDL_rect.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <vortex/core/geometry/polygon.h>
#include <vortex/core/geometry/segment.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

void Viewport2D::setCanvas(Point midpoint, double uiScale) {
    midpoint_ = midpoint;
    uiScale_ = uiScale;
}

void Viewport2D::fit(const LevelDocument& doc, double width, double height) {
    fitRequested = false;
    Point low{},high{};
    bool empty = true;
    const auto include = [&](Point p) {
        if (empty) low = high = p;
        empty = false;
        low.x = std::min(low.x,p.x);
        low.y = std::min(low.y,p.y);
        high.x = std::max(high.x,p.x);
        high.y = std::max(high.y,p.y);
    };
    if (doc.automatic)
        for (const auto& v : doc.automatic->network->vertices) include(v.second);
    for (const auto& wall : doc.walls) { include(wall.second.a); include(wall.second.b); }
    for (const auto& region : doc.regions)
        for (auto v : region.second.contour) include(v);
    if (empty || !doc.game)
        for (const auto& sprite : doc.sprites) include(sprite.second.position);
    if (empty) return;
    center = {low.x*.5+high.x*.5,low.y*.5+high.y*.5};
    const auto scale = .9*std::min(width/std::max(1.,high.x-low.x),height/std::max(1.,high.y-low.y));
    wheelSteps_ = std::clamp(6*std::log2(scale/uiScale_),-36.,48.);
}

double Viewport2D::zoom() const {
    return std::exp2(wheelSteps_ / 6.0);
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
void statusBar(Viewport2D& view, const WallTools& tools, ImVec2 min, ImVec2 max, bool hovered, bool compact) {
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
    if (ImGui::Button("Center")) view.center = tools.grid.origin;
    ImGui::SetItemTooltip("Center on the grid origin");

    char metrics[160], position[96] = "X  --    Y  --";
    const auto step = tools.grid.visualStep(view.zoom());
    const auto mode = tools.bypass || !tools.grid.snap ? "Off" :
        tools.grid.relative ? "Rel" : tools.grid.absolute ? "Abs" : "Free";
    std::snprintf(metrics,sizeof(metrics),"Grid %.5g x %.5g   %s %.6g   %.4g%%",
                  step.x,step.y,mode,tools.grid.interval,view.zoom()*100);
    const float metricsX = std::max(min.x + pad, buttonX - 2 * pad - ImGui::CalcTextSize(metrics).x);
    const float baseline = buttonY + style.FramePadding.y;
    list->PushClipRect(min, {buttonX, max.y}, true);
    list->AddText({metricsX, baseline}, ImGui::GetColorU32(ImGuiCol_Text), metrics);
    list->PopClipRect();
    if (hovered) {
        const auto mouse = ImGui::GetMousePos();
        auto world = view.screenToWorld({mouse.x, mouse.y});
        if (tools.drag != WallTools::Part::None && tools.feedback.kind != Capture::Free) world = tools.feedback.display;
        std::snprintf(position, sizeof(position), "X %.8g   Y %.8g", world.x, world.y);
    }
    list->PushClipRect(min, {compact ? max.x : metricsX - pad, max.y}, true);
    list->AddText({min.x + pad, baseline - (compact ? row : 0)},
                  ImGui::GetColorU32(hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled), position);
    list->PopClipRect();
}
} // namespace

Point2D WallTools::snapped(Point2D point) const {
    return bypass ? point : grid.placement(point);
}

bool WallTools::apply(const authoring::Operation& operation) {
    floorFrom = ceilingFrom = 0;
    const auto& doc = editor.document();
    const auto previous = doc.automatic ? doc.automatic->network : nullptr;
    if (!editor.author(operation, &issue)) return false;
    if (doc.automatic->network != previous && !std::holds_alternative<authoring::Translate>(operation)) {
        group = {};
        multiSelect = false;
    }
    return true;
}

EdgeId WallTools::selectedEdge() const {
    const auto selected = editor.selection();
    if (selected.kind == authoring::Kind::Edge) return selected.id;
    if (selected.kind == authoring::Kind::Wall)
        for (const auto& entry : editor.document().automatic->vertical->panels)
            if (entry.second.id == selected.id) return entry.first;
    return 0;
}

void WallTools::cancel() {
    planes.clear();
    mechanism=0;
    group = {};
    multiSelect = false;
    feedback = {};
    issue = {};
    contact = 0;
    first.reset();
    failedAt.reset();
    outline.clear();
    editor.clearRegionError();
    drag = Part::None;
    editor.cancel();
}

void WallTools::setTool(Tool next) {
    if (tool == next) return;
    if (drag == Part::None) editor.commit();
    cancel();
    tool = next;
    if (tool == Tool::Wall || tool == Tool::Door || tool == Tool::Sprite || tool == Tool::Region) editor.select(0);
}

void WallTools::finishRegion() {
    if (tool == Tool::Region && editor.createRegion(outline)) setTool(Tool::Select);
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

void toolbar(Workspace& w, ImVec2 size) {
    auto& tools=w.tools;
    auto& preview=w.preview;
    const auto& style = ImGui::GetStyle();
    const float font = ImGui::GetFontSize();
    const float pad = style.FramePadding.x;
    const auto top = ImGui::GetCursorScreenPos();
    const bool wrap = size.x < (preview.active ? 24 : 70) * font && size.y > 5 * ImGui::GetFrameHeight();
    const bool narrow = wrap && !preview.active && size.x < 33 * font;
    const float height = (w.play.running() ? 1 : w.author.active ? 2 : narrow ? 3 : wrap ? 2 : 1) * ImGui::GetFrameHeightWithSpacing();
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
    ImGui::BeginDisabled(w.play.running());
    if (button("2D", !preview.active && !w.author.active)) {
        w.author.release(w.window);
        w.author.cancel(tools);
        w.author.active=preview.active=false;
    }
    ImGui::SameLine();
    if (button("3D", w.author.active)) {
        if (tools.drag!=WallTools::Part::None) tools.cancel();
        preview.active=false;
        w.author.active=true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (!preview.active) w.play.toolbar(w);
    if (w.play.running()) {
        ImGui::SetCursorScreenPos({top.x,top.y+height});
        return;
    }
    if (w.author.active) {
        ImGui::SetCursorPosX(pad);
        w.author.controls(w);
        ImGui::SetCursorScreenPos({top.x,top.y+height});
        return;
    }
    if (!preview.active && wrap) ImGui::SetCursorPosX(pad);
    else if (!preview.active) ImGui::SameLine();
    if (preview.active) {
        if (ImGui::Button(size.x < 28 * font ? "Reset" : "Reset Camera"))
            preview.resetCamera(tools.editor.document());
        ImGui::SetItemTooltip("Reset the preview camera to the level bounds");
        if (wrap) ImGui::SetCursorPosX(pad);
        else ImGui::SameLine();
        collisionControls(preview, font);
        const float space = top.x + size.x - ImGui::GetItemRectMax().x - style.ItemSpacing.x - pad;
        const char* hint = preview.captured ? "WASD to move   E for door   Esc to release" : "Click to look   WASD to move";
        if (ImGui::CalcTextSize(hint).x > space) hint = preview.captured ? "Esc to release" : "Click to look";
        if (ImGui::CalcTextSize(hint).x <= space) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", hint);
        }
        ImGui::SetCursorScreenPos({top.x, top.y + height});
        return;
    }
    if (button("Select", tools.tool == Tool::Select)) tools.setTool(Tool::Select);
    ImGui::SetItemTooltip("%s", tools.editor.document().automatic ?
        "Select (V). Shift for faces, Alt for edges. Ctrl/Cmd-click to group vertices, edges and objects." :
        "Select or move items (V). Shift-click to target regions only.");
    ImGui::SameLine();
    if (button("Wall", tools.tool == Tool::Wall)) tools.setTool(Tool::Wall);
    ImGui::SetItemTooltip("Click two endpoints to create a wall (W)");
    if (tools.editor.document().automatic) {
        ImGui::SameLine();
        if (button("Door",tools.tool == Tool::Door)) tools.setTool(Tool::Door);
        ImGui::SetItemTooltip("Draw a door between two points (D). Right-click a wall to convert it.");
    }
    if (narrow) ImGui::SetCursorPosX(pad);
    else ImGui::SameLine();
    if (button("Camera", tools.tool == Tool::Camera)) tools.setTool(Tool::Camera);
    ImGui::SetItemTooltip("Place camera (C). Click to position, drag to aim, Esc to cancel.");
    ImGui::SameLine();
    if (button("Sprite", tools.tool == Tool::Sprite)) tools.setTool(Tool::Sprite);
    ImGui::SetItemTooltip("Place the active sprite (S). Esc returns to Select.");
    {
        ImGui::SameLine();
        if (button("Region", tools.tool == Tool::Region)) tools.setTool(Tool::Region);
        ImGui::SetItemTooltip("%s",tools.editor.document().automatic ?
            "Region (R). Draw a connected open boundary. Click the first point to close." :
            "Draw a region (R). Click the first vertex or press Enter to finish.");
    }
    ImGui::SameLine();
    gridToolbar(tools);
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

bool nearStart(const Viewport2D& view, const WallTools& tools, ImVec2 mouse) {
    if (tools.outline.size() < 3) return false;
    const auto first = tools.outline.front();
    const auto p = screen(view, first);
    const auto target = targetAt(view,tools,mouse,true).display;
    return (target.x == first.x && target.y == first.y) ||
           (tools.grid.snap && !tools.bypass && tools.grid.vertices &&
            std::hypot(p.x-mouse.x,p.y-mouse.y) <= tools.grid.radius*ImGui::GetStyle().FontScaleMain);
}

void editCanvas(const Viewport2D& view, WallTools& tools, Preview3D& preview, bool hovered) {
    auto& editor = tools.editor;
    const auto mouse = ImGui::GetMousePos();
    if (hovered && ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        const auto world = view.screenToWorld({mouse.x, mouse.y});
        if (tools.tool == Tool::Select) {
            const auto hit = hitAt(view,tools,mouse,preview);
            selectHit(tools,hit,world,ImGui::GetIO().KeyCtrl);
            if (hit.edge && hit.pick.kind != authoring::Kind::Door && !ImGui::GetIO().KeyCtrl && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                tools.cancel();
                tools.apply(authoring::Split{hit.edge,insertionAt(view,tools,mouse,hit.edge)});
            }
        } else if (tools.tool == Tool::Region && !editor.document().automatic) {
            if (nearStart(view, tools, mouse)) tools.finishRegion();
            else {
                editor.clearRegionError();
                tools.outline.push_back(targetAt(view,tools,mouse,true).display);
            }
        } else if (tools.tool == Tool::Sprite) {
            editor.createSprite(targetAt(view,tools,mouse,true).display);
        } else if (editor.document().automatic) {
            tools.stroke(targetAt(view,tools,mouse,true),preview);
        } else if (!tools.first) {
            tools.first = targetAt(view,tools,mouse,true).display;
        } else if (editor.create(*tools.first, targetAt(view,tools,mouse,true).display)) {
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
        tools.feedback = {};
        tools.group.shift = {};
        if (tools.drag == Part::Shared) tools.moving = editor.document().automatic->network->vertices.at(editor.selection().id);
        tools.outline.clear();
        if (released) tools.drag = Part::None;
        return;
    }
    const auto world = view.screenToWorld({mouse.x, mouse.y});
    // Keep the grab offset. Recompute from the committed anchor every frame.
    const Point2D delta{world.x-tools.grab.x,world.y-tools.grab.y};
    const auto moved = [&](Point2D p) {
        tools.feedback = tools.motion(view,p,delta);
        return tools.feedback.display;
    };
    const auto shiftFrom = [&](Point2D p) {
        const auto target = moved(p);
        return Point2D{target.x-p.x,target.y-p.y};
    };
    if (tools.drag == Part::Group) {
        tools.group.shift = shiftFrom(tools.pivot);
        if (released) {
            if (tools.group.shift.x || tools.group.shift.y) tools.apply(tools.group);
            tools.group.shift = {};
            tools.drag = Part::None;
        }
        return;
    }
    if (tools.drag == Part::Shared) {
        const auto selected = editor.selection();
        if (selected.kind != authoring::Kind::Vertex) return tools.cancel();
        tools.moving = moved(editor.document().automatic->network->vertices.at(selected.id));
        if (released) {
            const auto prior = editor.document().automatic->network->vertices.at(selected.id);
            if (prior.x != tools.moving.x || prior.y != tools.moving.y)
                tools.apply(authoring::Move{selected.id,tools.moving});
            tools.drag = Part::None;
        }
        return;
    }
    if (tools.drag == Part::Region || tools.drag == Part::Vertex) {
        const auto id = editor.selectedRegion();
        if (!id) return tools.cancel();
        const auto& region = editor.document().regions.at(id);
        tools.outline = region.contour;
        if (tools.drag == Part::Vertex) {
            auto& point = tools.outline[tools.vertex];
            point = moved(point);
        } else {
            const auto shift = shiftFrom(region.contour.front());
            for (auto& point : tools.outline) {
                point.x += shift.x;
                point.y += shift.y;
            }
        }
        if (released) {
            editor.editRegion({std::move(tools.outline), region.floor, region.ceiling});
            tools.outline.clear();
            tools.drag = Part::None;
        }
        return;
    }
    if (tools.drag == Part::Sprite) {
        auto sprite = *editor.selectedSprite();
        sprite.position = moved(sprite.position);
        editor.previewSprite(sprite);
    } else {
        const auto& wall = *editor.selected();
        if (tools.drag == Part::A) editor.preview(moved(wall.a), wall.b);
        if (tools.drag == Part::B) editor.preview(wall.a, moved(wall.b));
        if (tools.drag == Part::Body) {
            const auto shift = shiftFrom(wall.a);
            editor.preview({wall.a.x + shift.x, wall.a.y + shift.y},
                           {wall.b.x + shift.x, wall.b.y + shift.y});
        }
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

void drawSprites(const Viewport2D& view, const WallTools& tools, const Thumbnails& icons, bool hovered) {
    auto* list = ImGui::GetWindowDrawList();
    const float ui = ImGui::GetStyle().FontScaleMain;
    const float radius = 14 * ui;
    auto marker = [&](const SpriteObject& sprite, bool selected, bool ghost) {
        auto position = sprite.position;
        if (!ghost && tools.group.sprites.count(sprite.id)) {
            selected = true;
            position.x += tools.group.shift.x;
            position.y += tools.group.shift.y;
        }
        const auto p = screen(view, position);
        if (!selected && !ghost && view.zoom() < .36 && tools.editor.document().game) {
            list->AddCircleFilled(p,std::max(1.3f,float(view.zoom()*10))*ui,IM_COL32(105,216,203,220),6);
            return;
        }
        const ImVec2 min{p.x - radius, p.y - radius}, max{p.x + radius, p.y + radius};
        if (!ImGui::IsRectVisible(min, max)) return;
        const auto icon = icons.find(sprite.resource);
        auto* image = icon == icons.end() ? nullptr : icon->second.texture.get();
        const auto color = ghost ? IM_COL32(103, 205, 244, 255) :
                           selected ? ImGui::GetColorU32(ImGuiCol_CheckMark) : IM_COL32(176, 191, 212, 180);
        list->AddRectFilled(min, max, IM_COL32(14, 19, 28, 155), 3 * ui);
        if (image) {
            const float scale = (radius - ui) / std::max(image->w, image->h);
            const float w = scale * image->w, h = scale * image->h;
            const float u = sprite.flipX ? 1.f : 0.f, v = sprite.flipY ? 1.f : 0.f;
            list->AddImage(reinterpret_cast<ImTextureID>(image), {p.x - w, p.y - h}, {p.x + w, p.y + h},
                           {u, v}, {1 - u, 1 - v}, IM_COL32(255, 255, 255, ghost ? 160 : 255));
        } else {
            list->AddLine(min, max, IM_COL32(255, 123, 92, 255), 2 * ui);
            list->AddLine({min.x, max.y}, {max.x, min.y}, IM_COL32(255, 123, 92, 255), 2 * ui);
        }
        list->AddRect(min, max, color, 3 * ui, selected ? 2 * ui : ui);
        list->AddCircleFilled(p, 2 * ui, color);
    };
    const auto* current = tools.editor.currentSprite();
    for (const auto& [id, sprite] : tools.editor.document().sprites)
        if (!current || current->id != id) marker(sprite, false, false);
    if (current) marker(*current, true, false);
    if (tools.tool == Tool::Sprite && hovered) {
        const auto mouse = ImGui::GetMousePos();
        if (tools.editor.activeSprite)
            marker({0, *tools.editor.activeSprite, targetAt(view,tools,mouse,true).display}, false, true);
        else ImGui::SetTooltip("Import or select a sprite in Resources");
    }
}

void drawRegions(const Viewport2D& view, const WallTools& tools, ImVec2 min, ImVec2 max, bool hovered) {
    auto* list = ImGui::GetWindowDrawList();
    const auto& editor = tools.editor;
    const auto ui = ImGui::GetStyle().FontScaleMain;
    const bool drawing = tools.tool == Tool::Region;
    const bool invalid = !editor.regionError().empty();
    const auto error = IM_COL32(255, 119, 96, 255);
    const auto accent = IM_COL32(111, 226, 190, 255);
    auto handle = [&](ImVec2 p, ImU32 color, float r) {
        if (p.x >= min.x && p.x < max.x && p.y >= min.y && p.y < max.y)
            list->AddRectFilled({p.x - r * ui, p.y - r * ui}, {p.x + r * ui, p.y + r * ui}, color);
    };
    auto line = [&](ImVec2 a, ImVec2 b, ImU32 color, float weight) {
        if (clipLine(min, max, a, b)) list->AddLine(a, b, color, weight * ui);
    };
    std::vector<ImVec2> points;
    for (const auto& [id, region] : editor.document().regions) {
        const bool selected = id == editor.selectedRegion();
        const auto color = selected ? (invalid ? error : accent) : IM_COL32(104, 170, 214, 215);
        const auto& ring = region.contour;
        const auto bounds = vortex::polygonBounds(ring.size(), [&](auto i) { return ring[i]; });
        if (!ImGui::IsRectVisible(screen(view, {bounds.low.x, bounds.high.y}),
                                  screen(view, {bounds.high.x, bounds.low.y}))) continue;
        points.clear();
        for (auto vertex : ring) points.push_back(screen(view, vertex));
        // ImGui wants clockwise screen coordinates. World Y points up.
        if (bounds.area2 > 0) std::reverse(points.begin(), points.end());
        // An antialiased ImGui fill reserves two indices' worth of vertices per point.
        if (points.size() <= std::numeric_limits<ImDrawIdx>::max() / 2 &&
            std::all_of(points.begin(), points.end(), [](ImVec2 p) {
                return std::isfinite(p.x) && std::isfinite(p.y);
            })) {
            list->AddConcavePolyFilled(points.data(), int(points.size()),
                selected ? IM_COL32(72, 196, 159, 54) : IM_COL32(91, 158, 219, 31));
        }
        auto previous = points.back();
        for (auto point : points) {
            line(previous, point, color, selected ? 3 : 1.5f);
            if (selected) handle(point, color, 5);
            previous = point;
        }
    }
    const auto& draft = tools.outline;
    const auto color = invalid ? error : IM_COL32(255, 205, 112, 255);
    for (std::size_t i = 0; i < draft.size(); ++i) {
        const auto p = screen(view, draft[i]);
        if (i || !drawing) line(screen(view, draft[i ? i - 1 : draft.size() - 1]), p, color, 2);
        handle(p, color, i ? 4 : 6);
    }
    if (drawing && hovered) {
        const auto mouse = ImGui::GetMousePos();
        const bool closing = nearStart(view, tools, mouse);
        const auto p = screen(view, closing ? draft.front() : targetAt(view,tools,mouse,true).display);
        if (!draft.empty()) line(screen(view, draft.back()), p, color, 2);
        handle(p, closing ? accent : color, closing ? 7 : 4);
    }
    if (invalid || drawing) {
        const auto* text = invalid ? editor.regionError().c_str() : "Click to add   Enter to close   Backspace to undo point   Esc to cancel";
        const float width = std::max(1.f, max.x - min.x - 24 * ui);
        const auto size = ImGui::CalcTextSize(text, nullptr, false, width);
        const ImVec2 pos{min.x + 12 * ui, min.y + 10 * ui};
        list->AddRectFilled(min, {max.x, pos.y + size.y + 8 * ui}, IM_COL32(14, 19, 28, 230));
        list->AddText(nullptr, 0, pos, color, text, nullptr, width);
    }
}

void drawWalls(const Viewport2D& view, const WallTools& tools, ImVec2 min, ImVec2 max, bool hovered) {
    auto* list = ImGui::GetWindowDrawList();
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
    if (const auto& drawing = tools.editor.document().automatic) {
        const auto& net = *drawing->network;
        const auto pick = tools.editor.selection();
        const auto focus = tools.selectedEdge();
        using authoring::Kind;
        const auto point = [&](VertexId id) {
            if (tools.drag == Part::Shared && pick.id == id) return tools.moving;
            auto p = net.vertices.at(id);
            if (tools.drag == Part::Group && tools.group.vertices.count(id)) {
                p.x += tools.group.shift.x;
                p.y += tools.group.shift.y;
            }
            return p;
        };
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            const auto e = net.edges[i];
            const auto panel = drawing->vertical->panels.find(e.id);
            const bool solid = panel != drawing->vertical->panels.end() && panel->second.active;
            if (!solid && !tools.showBoundaries) continue;
            auto p = screen(view, point(e.a)), q = screen(view, point(e.b));
            if (!clipLine(min,max,p,q)) continue;
            const auto sides = net.topology.sides[i];
            const bool face = pick.kind == Kind::Face &&
                (net.faceIds[sides.left] == pick.id || net.faceIds[sides.right] == pick.id);
            if (sides.left != sides.right && (face || view.zoom() >= .24)) {
                const auto left = tools.editor.space(net.faceIds[sides.left]);
                const auto right = tools.editor.space(net.faceIds[sides.right]);
                const auto tint = left.solid || right.solid ? IM_COL32(208,103,116,175) :
                    !(left == right) ? IM_COL32(165,139,255,170) : IM_COL32(75,158,224,85);
                list->AddLine(p,q,face ? IM_COL32(92,231,173,205) : tint,8*ui);
            }
            const bool highlight = focus == e.id ||
                (tools.group.vertices.count(e.a) && tools.group.vertices.count(e.b)) ||
                (pick.kind == Kind::Vertex && (pick.id == e.a || pick.id == e.b));
            if (solid) list->AddLine(p,q, highlight ? selected : IM_COL32(221,227,236,255), (highlight ? 3 : view.zoom() < .24 ? 1 : 2)*ui);
            else {
                const auto length = std::hypot(q.x-p.x,q.y-p.y);
                for (float d = 0; d < length; d += 10*ui) {
                    const auto at = [&](float t) {
                        return ImVec2{p.x+(q.x-p.x)*t/length, p.y+(q.y-p.y)*t/length};
                    };
                    list->AddLine(at(d),at(std::min(length,d+5*ui)),
                                  highlight ? selected : IM_COL32(255,194,91,255), 2*ui);
                }
            }
        }
        if (tools.showVertices && (view.zoom() >= .35 || !tools.editor.document().game))
            for (const auto& [id,p] : net.vertices)
                handle(screen(view, point(id)), tools.group.vertices.count(id) ||
                       (pick.kind == Kind::Vertex && pick.id == id) ? selected : IM_COL32(168,195,215,255));
    }
    const auto* current = tools.editor.current();
    for (const auto& [id, wall] : tools.editor.walls()) {
        if (current && current->id == id) continue;
        segment(wall.a, wall.b, IM_COL32(210, 216, 226, 255), false);
    }
    if (current) {
        const bool moving = current != tools.editor.selected();
        segment(current->a, current->b, moving ? preview : selected, true);
    }
    if ((tools.tool == Tool::Wall || tools.tool == Tool::Door || (tools.tool == Tool::Region && tools.editor.document().automatic)) && hovered) {
        const auto mouse = ImGui::GetMousePos();
        const auto target = targetAt(view, tools, mouse, true);
        const auto end = screen(view,target.display);
        const auto start = tools.first.value_or(target.display);
        const double dx = target.display.x-start.x, dy = target.display.y-start.y;
        const bool invalid = tools.first && (!std::hypot(dx,dy) ||
            (tools.issue.reason != authoring::Error::None && tools.failedAt &&
             target.display.x == tools.failedAt->x && target.display.y == tools.failedAt->y));
        const auto color = invalid ? IM_COL32(255,118,83,255) : preview;
        if (tools.first) segment(start, target.display, color, true);
        else handle(end, color);
        if (target.vertex || target.edge) list->AddCircle(end, 8*ui, selected, 0, 2*ui);
        char text[160];
        if (tools.first) {
            std::snprintf(text,sizeof(text),"%.12g, %.12g  >  %.12g, %.12g   %.9g u   %.1f deg%s",
                start.x,start.y,target.display.x,target.display.y,std::hypot(dx,dy),std::atan2(dy,dx)*180/vortex::math::pi,
                invalid ? "   Invalid" : "");
        } else std::snprintf(text,sizeof(text),"%.12g, %.12g",target.display.x,target.display.y);
        const auto size = ImGui::CalcTextSize(text);
        const ImVec2 pos{std::max(min.x+5*ui,std::min(end.x+14*ui,max.x-size.x-5*ui)),
                         std::max(min.y+5*ui,std::min(end.y+14*ui,max.y-size.y-5*ui))};
        list->AddRectFilled({pos.x-4*ui,pos.y-3*ui},{pos.x+size.x+4*ui,pos.y+size.y+3*ui},
                            IM_COL32(17,24,32,235),3*ui);
        list->AddText(pos,color,text);
    }
}
} // namespace

void drawViewport(Workspace& w,bool allowInput) {
    auto& view=w.view;
    auto& tools=w.tools;
    auto& preview=w.preview;
    auto* window=w.window;
    const auto& icons=w.spriteThumbnails;
    const auto available = ImGui::GetContentRegionAvail();
    if (available.y > 3 * ImGui::GetFrameHeight()) toolbar(w, available);
    if (w.play.running()) {
        view.navigation.cancel("playing");
        return w.play.draw(w,allowInput);
    }
    if (w.author.active) return w.author.draw(w,allowInput && SDL_GetKeyboardFocus()==window);
    if (preview.active) {
        view.navigation.cancel("3D preview");
        if (tools.drag != Part::None) tools.cancel();
        if (tools.tool == Tool::Camera) tools.first.reset();
        return drawPreview(preview, tools.editor, window, allowInput);
    }
    preview.release(window);
    const ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 1 || size.y < 1) {
        view.navigation.cancel("empty canvas");
        return;
    }
    const float row = ImGui::GetFrameHeight();
    const bool compact = size.x < 45 * ImGui::GetFontSize() && size.y >= 4 * row;
    const float barHeight = size.y < 2 * row ? 0 :
        (compact ? 2 : 1) * row + 2 * ImGui::GetStyle().FramePadding.y;

    ImGui::InvisibleButton("##canvas", {size.x, size.y - barHeight},
                           ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonLeft);
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    view.setCanvas({(min.x + max.x) * 0.5, (min.y + max.y) * 0.5}, ImGui::GetStyle().FontScaleMain);

    if (view.fitRequested) {
        view.fit(tools.editor.document(),max.x-min.x,max.y-min.y);
        // The dock builder publishes final panel sizes on the next frame.
        view.fitRequested = ImGui::GetFrameCount() == 1;
    }
    tools.bypass = ImGui::IsKeyDown(ImGuiKey_X) && !ImGui::GetIO().WantTextInput;
    const bool hovered = view.navigation.interact(view, allowInput && tools.drag == Part::None,
        ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride), int(tools.tool));
    const bool editing = tools.drag != Part::None ? allowInput && ImGui::IsItemHovered() : hovered;
    const bool placing = tools.tool == Tool::Camera;
    if (!placing) editCanvas(view, tools, preview, editing);
    preview.syncGeometry(tools.editor);
    const auto camera = placing ? placeCamera(view, tools, preview, hovered && allowInput) : preview.camera;
    drawGrid(view,tools,min,max);
    auto* list = ImGui::GetWindowDrawList();
    list->PushClipRect(min, max, true);
    if (!tools.editor.document().automatic) drawRegions(view, tools, min, max, hovered && allowInput);
    cameraMarker(view, camera, preview.overlaps({camera.x, camera.y}), placing && tools.first.has_value());
    drawWalls(view, tools, min, max, hovered);
    drawDoors(view,tools,preview.doors);
    if (tools.showSprites) drawSprites(view, tools, icons, hovered && allowInput);
    const auto& doc = tools.editor.document();
    if (tools.showDynamics && doc.game) {
        const auto& links = tools.dynamics.get(doc);
        for (std::size_t i = 0; i < links.size(); ++i) {
            const auto& d = doc.game->source.dynamics[i];
            if (d.door) continue;
            const auto object = doc.sprites.find(d.entity+1);
            if (d.entity != vortex::world::none && object == doc.sprites.end()) continue;
            if (d.boundary != vortex::world::none && links[i].edges.empty()) continue;
            const auto center = links[i].edges.empty() ? doc.game->position(d.position) : links[i].center;
            const auto p = screen(view,object != doc.sprites.end() ? object->second.position : center);
            const float size = view.zoom() < .35 ? 2 : 5;
            list->AddRect({p.x-size,p.y-size},{p.x+size,p.y+size},IM_COL32(255,176,83,205));
        }
    }
    drawSnapFeedback(view,tools,min,max,editing);
    if (hovered && tools.tool == Tool::Select && tools.drag == Part::None)
        highlightHit(view,tools,hitAt(view,tools,ImGui::GetMousePos(),preview),preview);
    if (tools.tool == Tool::Select && tools.editor.document().automatic)
        tools.contextMenu(view,hovered,preview);
    using Error = authoring::Error;
    const auto error = tools.issue.reason;
    if (error != Error::None && error != Error::Merge) {
        const char* message = error == Error::JoinFinish ? "Choose a finish in Inspector before joining." :
            error == Error::Ambiguous ? "Cannot prove face continuity. Try a smaller edit." :
            error == Error::Coincidence ? "Overlapping finishes. Select the existing edge to change it." :
            error == Error::Geometry ? "Invalid endpoints or contact. Adjust the target or press Esc." :
            error == Error::Exhausted ? "No more identifiers or geometry capacity." :
            "Edit rejected. Check the boundary and its references.";
        list->AddRectFilled(min, {max.x, min.y+row}, IM_COL32(45,28,25,240));
        list->AddText({min.x+8,min.y+3},IM_COL32(255,179,128,255),message);
    }
    list->PopClipRect();
    if (barHeight > 0)
        statusBar(view, tools, {min.x, max.y}, {max.x, max.y + barHeight}, hovered, compact);
}

void WallTools::stroke(const Target& target,Preview3D& preview) {
    auto& tools=*this;
    if (!tools.first) {
        tools.issue = {};
        tools.first = target.display;
        tools.firstQuery = target.query;
        tools.contact = target.edge;
        if (tools.tool == Tool::Region) tools.outline = {target.display};
    } else {
        const bool open = tools.tool == Tool::Region;
        const std::optional<std::uint16_t> material = open ? std::nullopt :
            std::optional<std::uint16_t>{editor.activeMaterial.value_or(0)};
        tools.failedAt = target.display;
        authoring::Add stroke{tools.firstQuery,target.query,material,tools.contact,target.edge};
        if (tools.tool == Tool::Door) {
            auto& door = stroke.door.emplace();
            door.materials.fill(*material);
            const auto space = preview.spaceAt(vortex::segmentPoint(*tools.first,target.display,.5));
            door.spec.bottom = space.floor;
            door.spec.top = space.ceiling;
        }
        if (tools.apply(stroke)) {
            tools.contact = 0;
            if (open && !tools.outline.empty() && (target.display.x != tools.outline[0].x ||
                                                   target.display.y != tools.outline[0].y)) {
                tools.first = tools.firstQuery = target.display;
            } else {
                tools.first.reset();
                tools.outline.clear();
            }
        }
    }
}
