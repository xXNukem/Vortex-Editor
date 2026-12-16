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
Target targetAt(const Viewport2D& view,const WallTools& tools,ImVec2 mouse,bool drawing) {
    const auto raw = view.screenToWorld({mouse.x,mouse.y});
    auto options = tools.grid;
    if (drawing && (!options.snap || tools.bypass)) return {raw,raw};
    if (!drawing) {
        if (!tools.editor.document().automatic) return {raw,raw};
        const bool overview = tools.editor.document().game && view.zoom() < .35;
        options.vertices = tools.showVertices && !overview && !ImGui::GetIO().KeyAlt;
        options.segments = true;
        options.midpoints = options.intersections = false;
    }
    const double radius = (drawing ? options.radius : 8.)/view.zoom();
    SnapRequest request{raw,drawing ? options.placement(raw) : raw,radius};
    request.pick = !drawing;
    request.hideOpen = !tools.showBoundaries;
    request.anchor = tools.first;
    if (!request.anchor && !tools.outline.empty()) request.anchor = tools.outline.back();
    return tools.index.resolve(tools.editor,options,request);
}

Target WallTools::motion(const Viewport2D& view,Point2D anchor,Point2D delta) const {
    const Point2D cursor{anchor.x+delta.x,anchor.y+delta.y};
    if (bypass || !grid.snap) return {cursor,cursor};
    const auto target = grid.movement(anchor,delta);
    if (!grid.captureMoves && !grid.horizontal && !grid.vertical)
        return {target,target,0,0,(grid.relative || grid.absolute) ? Capture::Lattice : Capture::Free};
    auto options = grid;
    if (!grid.captureMoves)
        options.vertices = options.segments = options.intersections = options.midpoints = false;
    SnapRequest request{cursor,target,grid.radius/view.zoom(),anchor,&group};
    request.hideOpen = !showBoundaries;
    if (const auto* wall = editor.selected()) request.ignoreWall = wall->id;
    request.ignoreRegion = editor.selectedRegion();
    return index.resolve(editor,options,request);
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
    if (tools.showSprites && !target.vertex && part != Part::A && part != Part::B) {
        float nearest = (tools.editor.document().game && view.zoom() < .36 ? 4 : 14) * ui;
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
                const auto door = io.KeyAlt ? 0 : authoring::doorAt(*automatic,target.edge);
                if (door) hit.pick = {Kind::Door,door};
                else if (!io.KeyAlt && panel != panels.end() && panel->second.active)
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

// Ctrl/Command toggles the endpoints of an edge, a vertex or an object.
// A plain drag on any member translates the entire retained selection.
void WallTools::selectGroup(EdgeId edge,VertexId vertex,SpriteId sprite,bool extend,Point2D world) {
    const auto& doc = editor.document();
    if (!doc.automatic) return;
    VertexId second = 0;
    if (edge) {
        const auto& net = *doc.automatic->network;
        for (auto e : net.edges) if (e.id == edge) {
            vertex = e.a;
            second = e.b;
            break;
        }
    }
    const bool member = sprite ? group.sprites.count(sprite) :
        vertex && group.vertices.count(vertex) && (!second || group.vertices.count(second));
    // A wall click acquires both endpoints for this drag. Only an explicit
    // multi-selection should keep them together on the next vertex click.
    if (!extend && (!multiSelect || !member)) group = {};
    multiSelect = extend || (multiSelect && member);
    group.shift = {};
    if (!vertex && !sprite) return;
    if (extend && member) {
        group.vertices.erase(vertex);
        group.vertices.erase(second);
        group.sprites.erase(sprite);
        drag = Part::None;
        return;
    }
    if (sprite) {
        group.sprites.insert(sprite);
        pivot = doc.sprites.at(sprite).position;
    } else {
        const auto& points = doc.automatic->network->vertices;
        group.vertices.insert(vertex);
        pivot = points.at(vertex);
        if (second) {
            group.vertices.insert(second);
            if (vortex::closestSegmentFraction(pivot,points.at(second),world) > .5) pivot = points.at(second);
        }
    }
    if (group.vertices.size()+group.sprites.size() > 1) drag = Part::Group;
}

void selectHit(WallTools& tools, const Hit& hit, Point2D world,bool extend) {
    auto& editor = tools.editor;
    tools.issue = {};
    tools.grab = world;
    tools.feedback = {};
    tools.drag = hit.part;
    if (!extend && (hit.pick.kind!=authoring::Kind::Face || !tools.planes.count(hit.pick.id)))
        tools.planes.clear();
    tools.mechanism=0;
    if (hit.pick.kind==authoring::Kind::Face) {
        if (extend && tools.planes.count(hit.pick.id)) tools.planes.erase(hit.pick.id);
        else tools.planes[hit.pick.id]=false;
    }
    if (editor.document().automatic)
        tools.selectGroup(hit.edge,hit.part == Part::Shared ? hit.pick.id : 0,
                          hit.part == Part::Sprite ? hit.id : 0,extend,world);
    if (hit.pick.kind == authoring::Kind::Door) {
        const auto& d = *editor.document().automatic;
        const auto& pieces = d.doors.at(hit.pick.id).edges;
        for (auto e : d.network->edges) {
            if (std::find(pieces.begin(),pieces.end(),e.id) == pieces.end()) continue;
            for (auto v : {e.a,e.b}) {
                if (tools.drag == Part::None) tools.group.vertices.erase(v);
                else tools.group.vertices.insert(v);
            }
        }
    }
    if (extend && tools.drag == Part::None && (hit.edge || hit.part == Part::Shared || hit.part == Part::Sprite)) {
        editor.select(0);
        return;
    }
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
            selectHit(*this,hit,view.screenToWorld({mouse.x,mouse.y}),false);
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
            if (editor.selection().kind == Kind::Wall && ImGui::MenuItem("Convert to Door"))
                apply(EditDoor{edge,doorFromEdge(*editor.document().automatic,edge)});
            else if (ImGui::MenuItem("Insert Vertex",nullptr,false,t>0 && t<1)) apply(Split{edge,insertion});
            break;
        }
    } else if (editor.selection().kind == Kind::Door) {
        const auto key = editor.selection().id;
        if (ImGui::MenuItem("Convert to Wall")) apply(EditDoor{key,std::nullopt,true});
        if (ImGui::MenuItem("Delete Door")) apply(EditDoor{key,std::nullopt});
    } else if (editor.selection().kind == Kind::Vertex && ImGui::MenuItem("Delete Vertex"))
        apply(Join{editor.selection().id});
    ImGui::EndPopup();
}
