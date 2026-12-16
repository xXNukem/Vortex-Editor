#include "doors.h"
#include "game.h"

#include <vortex/core/geometry/segment.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <tuple>

namespace authoring {
namespace {
auto fields(const Door& door) {
    const auto& d = door.spec;
    const auto& m = d.drive;
    return std::tie(d.frame.a.x,d.frame.a.y,d.frame.b.x,d.frame.b.y,d.bottom,d.top,d.thickness,
        d.motion,d.reverse,d.distance,d.pivot,d.angle,d.offset.x,d.offset.y,d.lift,
        m.openingRate,m.closingRate,m.maximum,m.wait,m.initial,m.automatic,m.locked,m.manual,
        m.proximity,m.external,m.radius,m.condition,m.group,m.response,m.state,door.materials,
        door.repeatU,door.repeatV,door.offsetU,door.offsetV,door.mirror,door.masked,door.frames,door.sounds,
        door.volume,door.range,door.source,door.a,door.b,door.edges);
}

bool equal(Point2D a,Point2D b) { return a.x == b.x && a.y == b.y; }

const Edge& find(const Network& net,EdgeId id) {
    for (const auto& edge : net.edges) if (edge.id == id) return edge;
    throw Issue{Error::Reference,id};
}
}

bool Door::operator==(const Door& other) const { return fields(*this) == fields(other); }

bool Door::valid() const {
    return spec.valid() && frames.size() <= 65535 && repeatU >= .01 && repeatU <= 64 && repeatV >= .01 && repeatV <= 64 &&
        std::abs(offsetU) <= 1e6 && std::abs(offsetV) <= 1e6 && volume >= 0 && volume <= 1 &&
        range > 0 && range <= 1e9 && std::all_of(sounds.begin(),sounds.end(),[](auto n) { return n <= 5; });
}

EdgeId doorAt(const Drawing& drawing,EdgeId edge) {
    if (!edge) return 0;
    for (const auto& [id,door] : drawing.doors)
        if (std::find(door.edges.begin(),door.edges.end(),edge) != door.edges.end()) return id;
    return 0;
}

Door doorFromEdge(const Drawing& drawing,EdgeId id) {
    Door door;
    const auto& net = *drawing.network;
    const auto& e = find(net,id);
    const auto& panel = drawing.vertical->panels.at(id);
    door.edges = {id};
    door.a = e.a;
    door.b = e.b;
    door.spec.frame = {net.vertices.at(e.a),net.vertices.at(e.b)};
    const auto sides = net.topology.sides[&e-net.edges.data()];
    const auto space = [&](std::size_t i) { return drawing.faces.at(net.faceIds[i]).space; };
    if (sides.left || sides.right) {
        const auto z = sides.left && sides.right ? vortex::verticalOpening(space(sides.left),space(sides.right))
                                                : space(sides.left ? sides.left : sides.right);
        if (z.clearance() > 0) {
            door.spec.bottom = z.floor;
            door.spec.top = z.ceiling;
        }
    }
    door.materials.fill(panel.back());
    door.materials[1] = panel.material;
    return door;
}

void setDoorPanels(Drawing& drawing,Vertical& walls,const Door& door,bool fixed) {
    const auto& net = *drawing.network;
    for (auto id : door.edges) {
        auto& panel = walls.panels.at(id);
        panel.active = fixed;
        if (fixed) {
            const auto& e = find(net,id);
            const auto t = [&](VertexId v) {
                return vortex::closestSegmentFraction(door.spec.frame.a,door.spec.frame.b,net.vertices.at(v));
            };
            const bool forward = t(e.a)<t(e.b);
            panel.assign(door.materials[forward ? 1 : 0],door.materials[forward ? 0 : 1]);
        }
    }
}

void validateDoors(const Drawing& drawing) {
    if (drawing.doors.empty()) return;
    const auto& net = *drawing.network;
    std::map<EdgeId,const Edge*> index;
    for (const auto& edge : net.edges) index.emplace(edge.id,&edge);
    std::map<EdgeId,const Door*> used;
    for (const auto& [id,door] : drawing.doors) {
        const auto line = door.spec.frame;
        if (!door.valid() || door.edges.empty() || !id ||
            !equal(net.vertices.at(door.a),line.a) || !equal(net.vertices.at(door.b),line.b))
            throw Issue{Error::Geometry,id};
        double length = 0;
        std::set<EdgeId> pieces;
        for (auto key : door.edges) {
            if (!pieces.insert(key).second) throw Issue{Error::Coincidence,key};
            const auto prior = used.emplace(key,&door);
            if (drawing.vertical->panels.at(key).active || (!prior.second &&
                (!door.source || !prior.first->second->source || prior.first->second->edges != door.edges)))
                throw Issue{Error::Coincidence,key};
            const auto& e = *index.at(key);
            const auto a = net.vertices.at(e.a), b = net.vertices.at(e.b);
            for (auto p : {a,b}) {
                const auto q = vortex::closestSegmentPoint(line.a,line.b,p);
                if (std::hypot(p.x-q.x,p.y-q.y) > 1e-8*door.spec.width()) throw Issue{Error::Geometry,key};
            }
            length += std::hypot(a.x-b.x,a.y-b.y);
        }
        if (std::abs(length-door.spec.width()) > 1e-8*door.spec.width()) throw Issue{Error::Geometry,id};
    }
}

Reshape reshapeDoor(const Drawing& drawing,const Door& door,vortex::Segment frame) {
    Reshape change;
    const auto& net = *drawing.network;
    for (auto id : door.edges) {
        const auto& e = find(net,id);
        for (auto key : {e.a,e.b}) {
            const double t = vortex::closestSegmentFraction(door.spec.frame.a,door.spec.frame.b,net.vertices.at(key));
            change.points[key] = key == door.a ? frame.a : key == door.b ? frame.b :
                                 vortex::segmentPoint(frame.a,frame.b,t);
        }
    }
    return change;
}

void importDoors(LevelDocument& doc) {
    const auto& game = *doc.game;
    const auto& level = game.source;
    DynamicLinks links;
    const auto& bindings = links.get(doc);
    auto next = std::make_shared<Drawing>(*doc.automatic);
    auto walls = std::make_shared<Vertical>(*next->vertical);
    const auto& net = *next->network;
    for (std::size_t i = 0; i < level.dynamics.size(); ++i) {
        const auto& item = level.dynamics[i];
        if (!item.door) continue;
        Door door;
        door.source = i;
        door.edges = bindings[i].edges;
        auto& spec = door.spec = *item.door;
        spec.frame = {game.position(spec.frame.a),game.position(spec.frame.b)};
        spec.offset = game.position(spec.offset);
        if (level.presentation.yDown) spec.angle = -spec.angle;
        for (auto value : {&spec.top,&spec.bottom,&spec.thickness,&spec.distance,&spec.lift,&spec.drive.radius})
            *value *= game.scale();
        const auto& boundary = level.boundaries.at(item.boundary);
        const auto material = [](auto id) {
            return id == vortex::world::none ? std::uint16_t{} : std::uint16_t(id+1);
        };
        door.materials.fill(material(boundary.front));
        if (boundary.back != vortex::world::none) door.materials[1] = material(boundary.back);
        if (level.presentation.yDown) std::swap(door.materials[0],door.materials[1]);
        if (!item.frames.empty()) {
            if (item.frames.front() != vortex::world::none)
                door.materials[0] = door.materials[1] = material(item.frames.front());
            for (std::size_t n = 1; n < item.frames.size(); ++n)
                door.frames.push_back(material(item.frames[n]));
        }
        for (auto key : door.edges) {
            const auto& e = find(net,key);
            for (auto v : {e.a,e.b}) {
                if (equal(net.vertices.at(v),spec.frame.a)) door.a = v;
                if (equal(net.vertices.at(v),spec.frame.b)) door.b = v;
            }
        }
        if (!door.a || !door.b || door.edges.empty()) throw std::runtime_error("Door has no complete frame.");
        setDoorPanels(*next,*walls,door,false);
        // A provider can publish independent mechanisms on the same line.
        // Keep their source records and drives independently addressable.
        auto key = door.edges.front();
        if (next->doors.count(key)) key = UINT64_MAX-i;
        if (!next->doors.emplace(key,std::move(door)).second)
            throw std::runtime_error("Duplicate door identity.");
    }
    if (!next->doors.empty()) {
        buildSupports(net,*walls);
        next->vertical = std::move(walls);
        try { validateDoors(*next); }
        catch (const Issue&) { throw std::runtime_error("Invalid door geometry in provider."); }
        doc.automatic = std::move(next);
    }
}
}
