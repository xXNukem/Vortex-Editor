#include "picking.h"
#include "preview.h"

#include <imgui_internal.h>
#include <vortex/core/geometry/segment.h>
#include <algorithm>
#include <cmath>

namespace {
using Part = WallTools::Part;
ImVec2 screen(const Viewport2D& view, Point2D p) {
    const auto v = view.worldToScreen(p);
    return {float(v.x), float(v.y)};
}
}

// Screen distances choose a target. Pass the unprojected query to Core.
Target targetAt(const Viewport2D& view, const WallTools& tools, ImVec2 mouse, bool drawing) {
    const auto raw = view.screenToWorld({mouse.x, mouse.y});
    const auto grid = drawing ? tools.snapped(raw) : raw;
    Target result{grid,grid};
    const auto& drawingData = tools.editor.document().automatic;
    if (!drawingData || (drawing && tools.bypass)) return result;
    const auto& net = *drawingData->network;
    const float ui = ImGui::GetStyle().FontScaleMain;
    const auto distance = [&](Point2D p) {
        const auto v = screen(view,p);
        return std::hypot(v.x-mouse.x, v.y-mouse.y);
    };
    float radius = 8*ui;
    if (drawing || !ImGui::GetIO().KeyAlt) {
        for (const auto& [id,p] : net.vertices) {
            const float d = distance(p);
            if (d <= radius) {
                radius = d;
                result = {p,p,id};
            }
        }
        if (result.vertex) return result;
    }
    radius = 6*ui;
    for (auto e : net.edges) {
        const auto a = net.vertices.at(e.a), b = net.vertices.at(e.b);
        const double margin = radius / view.screenUnitsPerWorldUnit();
        if (raw.x < a.x-margin || raw.x > b.x+margin || raw.y < std::min(a.y,b.y)-margin ||
            raw.y > std::max(a.y,b.y)+margin) continue;
        const auto d = distance(vortex::closestSegmentPoint(a,b,raw));
        if (d > radius) continue;
        radius = d;
        const auto projected = vortex::closestSegmentPoint(a,b,grid);
        const bool onGrid = projected.x == grid.x && projected.y == grid.y;
        result = {onGrid ? grid : raw, onGrid ? grid : vortex::closestSegmentPoint(a,b,raw), 0, e.id};
    }
    return result;
}

// A coarse snap must not turn a valid insertion into a duplicate endpoint.
Point2D insertionAt(const Viewport2D& view, const WallTools& tools, ImVec2 mouse, EdgeId edge) {
    const auto raw = view.screenToWorld({mouse.x, mouse.y});
    const auto target = targetAt(view,tools,mouse,true);
    if (target.edge != edge) return raw;
    const auto& net = *tools.editor.document().automatic->network;
    for (auto e : net.edges) {
        if (e.id != edge) continue;
        const double t = vortex::closestSegmentFraction(net.vertices.at(e.a),net.vertices.at(e.b),target.query);
        if (t > 0 && t < 1) return target.query;
        break;
    }
    return raw;
}

// Pick in ImGui coordinates. End handles outrank bodies, including at a crossing.
Hit hitAt(const Viewport2D& view, const WallTools& tools, ImVec2 mouse, const Preview3D& preview) {
    const auto& automatic = tools.editor.document().automatic;

    const auto target = targetAt(view, tools, mouse, false);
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
        if (a.x == b.x && a.y == b.y) continue;
        const float d = distance(ImLineClosestPoint(a, b, mouse));
        if (d <= body) {
            body = d;
            id = key;
            part = Part::Body;
        }
    }
    // Wall endpoints first, then the closest sprite marker, then wall bodies.
    if (!target.vertex && part != Part::A && part != Part::B) {
        float nearest = 14 * ui;
        for (const auto& [key, sprite] : tools.editor.document().sprites) {
            const float d = distance(screen(view, sprite.position));
            if (d <= nearest) {
                nearest = d;
                id = key;
                part = Part::Sprite;
            }
        }
    }
    const auto& editor = tools.editor;
    const auto world = view.screenToWorld({mouse.x, mouse.y});
    const auto& io = ImGui::GetIO();
    if (automatic) {
        using authoring::Kind;
        const auto& panels = automatic->vertical->panels;
        Hit hit;
        if (!io.KeyShift) {
            if (target.vertex) {
                hit.pick = {Kind::Vertex,target.vertex};
                hit.part = Part::Shared;
            } else if (part == Part::Sprite && !(target.edge && io.KeyAlt)) return {part,id};
            else if (target.edge) {
                hit.edge = target.edge;
                const auto panel = panels.find(target.edge);
                if (!io.KeyAlt && panel != panels.end() && panel->second.active)
                    hit.pick = {Kind::Wall,panel->second.id};
                else hit.pick = {Kind::Edge,target.edge};
            } else if (distance(screen(view,{preview.camera.x,preview.camera.y})) <= 7*ui)
                hit.camera = true;
        }
        if (!hit.pick.id && !hit.camera)
            if (const auto face = editor.regionAt(world)) hit.pick = {Kind::Face,face};
        return hit;
    }
    if (part != Part::None && !io.KeyShift) return {part,id};
    if (const auto current = editor.selectedRegion()) {
        const auto& points = editor.document().regions.at(current).contour;
        Hit hit;
        float radius = 8*ui;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto d = distance(screen(view,points[i]));
            if (d <= radius) {
                radius = d;
                hit = {Part::Vertex,current,i};
            }
        }
        if (hit.id) return hit;
    }
    if (const auto face = editor.regionAt(world)) return {Part::Region,face};
    return {};
}

void selectHit(WallTools& tools, const Hit& hit, Point2D world) {
    auto& editor = tools.editor;
    tools.issue = {};
    tools.grab = world;
    tools.drag = hit.part;
    if (hit.part == Part::Sprite) editor.selectSprite(hit.id);
    else if (hit.pick.id) {
        editor.pick(hit.pick);
        if (hit.part == Part::Shared)
            tools.moving = editor.document().automatic->network->vertices.at(hit.pick.id);
    } else if (hit.part == Part::Region) editor.selectRegion(hit.id);
    else if (hit.part == Part::Vertex) tools.vertex = hit.corner;
    else {
        editor.select(hit.id);
        if (hit.camera) tools.setTool(WallTools::Tool::Camera);
    }
}

void highlightHit(const Viewport2D& view, const WallTools& tools, const Hit& hit, const Preview3D& preview) {
    constexpr auto color = IM_COL32(255,199,112,210);
    const auto ui = ImGui::GetStyle().FontScaleMain;
    auto* list = ImGui::GetWindowDrawList();
    const auto ring = [&](Point2D p, float radius = 8) {
        list->AddCircle(screen(view,p),radius*ui,color,0,2*ui);
    };
    const auto line = [&](Point2D a, Point2D b) {
        list->AddLine(screen(view,a),screen(view,b),color,2*ui);
    };
    const auto& doc = tools.editor.document();
    if (hit.camera) ring({preview.camera.x,preview.camera.y},12);
    else if (hit.part == Part::Sprite) ring(doc.sprites.at(hit.id).position,16);
    else if (hit.pick.id) {
        const auto& net = *doc.automatic->network;
        if (hit.part == Part::Shared) return ring(net.vertices.at(hit.pick.id));
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            const auto e = net.edges[i];
            const auto sides = net.topology.sides[i];
            if (hit.edge ? e.id == hit.edge :
                net.faceIds[sides.left] == hit.pick.id || net.faceIds[sides.right] == hit.pick.id)
                line(net.vertices.at(e.a),net.vertices.at(e.b));
        }
    } else if (hit.part == Part::Region || hit.part == Part::Vertex) {
        const auto& points = doc.regions.at(hit.id).contour;
        if (hit.part == Part::Vertex) return ring(points[hit.corner]);
        for (std::size_t i = 0; i < points.size(); ++i) line(points[i],points[(i+1)%points.size()]);
    } else if (hit.id) {
        const auto& wall = doc.walls.at(hit.id);
        if (hit.part == Part::Body) line(wall.a,wall.b);
        else ring(hit.part == Part::A ? wall.a : wall.b);
    }
}

void WallTools::contextMenu(const Viewport2D& view, bool hovered, Preview3D& preview) {
    using namespace authoring;
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        const auto mouse = ImGui::GetMousePos();
        auto hit = hitAt(view,*this,mouse,preview);
        if (hit.edge || hit.part == Part::Shared) {
            selectHit(*this,hit,view.screenToWorld({mouse.x,mouse.y}));
            drag = Part::None;
            insertion = insertionAt(view,*this,mouse,hit.edge);
            ImGui::OpenPopup("Edit boundary");
        }
    }
    auto* list = ImGui::GetWindowDrawList();
    if (!ImGui::BeginPopup("Edit boundary")) return;
    if (const auto edge = selectedEdge()) {
        const auto& net = *editor.document().automatic->network;
        for (const auto e : net.edges) {
            if (e.id != edge) continue;
            const auto a = net.vertices.at(e.a), b = net.vertices.at(e.b);
            const auto t = vortex::closestSegmentFraction(a,b,insertion);
            const auto p = vortex::segmentPoint(a,b,t);
            list->AddCircleFilled(screen(view,p),6*ImGui::GetStyle().FontScaleMain,IM_COL32(103,205,244,255));
            ImGui::TextDisabled("%.3f, %.3f",p.x,p.y);
            if (ImGui::MenuItem("Insert Vertex",nullptr,false,t>0 && t<1)) apply(Split{edge,insertion});
            break;
        }
    } else if (editor.selection().kind == Kind::Vertex && ImGui::MenuItem("Delete Vertex"))
        apply(Join{editor.selection().id});
    ImGui::EndPopup();
}
