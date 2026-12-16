#include "elevations.h"
#include "walls.h"
#include "game.h"

#include <vortex/core/geometry/contour.h>
#include <cstddef>
#include <map>

namespace {
using Side = vortex::first_person::BoundarySide;
bool compatible(const Side& a, const Side& b) {
    return a.space == b.space && a.physical == b.physical && a.solid == b.solid &&
           a.upper == b.upper && a.lower == b.lower;
}
}

Elevations::Boundary Elevations::describe(const WallEditor& editor,std::size_t i) {
    using namespace authoring;
    const auto& drawing=editor.document().automatic;
    const auto& net=*drawing->network;
    const auto& walls=*drawing->vertical;
    const auto e=net.edges[i];
    const auto sides=net.topology.sides[i];
    const auto panel=walls.panels.find(e.id);
    const bool active=panel!=walls.panels.end() && panel->second.active;
    const auto side = [&](std::size_t index, bool right) {
        const auto face = net.faceIds[index];
        const auto card = face ? drawing->faces.at(face) : Face{};
        const auto finish = [&](Finish kind, std::uint16_t fallback) {
            const auto it = walls.overrides.find({e.id,kind});
            return it == walls.overrides.end() ? fallback : it->second;
        };
        Side result{editor.space(face),finish(Finish::Lower,card.lower),
                    finish(Finish::Upper,card.upper),finish(Finish::Solid,card.sides)};
        if (active) result.physical = right ? panel->second.back() : panel->second.material;
        return result;
    };
    Boundary edge{net.vertices.at(e.a),net.vertices.at(e.b),side(sides.left,false),side(sides.right,true)};
    // The unbounded exterior supplies no plane and imposes no step.
    if (!sides.left && !edge.right.space.solid) edge.left.space = edge.right.space;
    if (!sides.right && !edge.left.space.solid) edge.right.space = edge.left.space;
    return edge;
}

void Elevations::rebuild(const WallEditor& editor) {
    using namespace authoring;
    spaces.clear();
    strips.clear();
    boundaries.clear();
    bands.clear();
    const auto& drawing = editor.document().automatic;
    if (!drawing) return;
    const auto& game = editor.document().game;
    const bool secondary = game && game->source.grid.secondaryHeights.has_value();
    bool elevated = secondary;
    for (const auto& entry : drawing->faces) {
        const auto z = editor.space(entry.first);
        spaces.push_back(z);
        elevated |= !(z == vortex::VerticalRange{0,64});
    }
    if (!elevated) {
        spaces.clear();
        return;
    }
    const auto& net = *drawing->network;
    const auto& walls = *drawing->vertical;
    std::map<WallId,std::size_t> last;
    boundaries.reserve(net.edges.size());
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const auto e = net.edges[i];
        const auto panel = walls.panels.find(e.id);
        const bool active = panel != walls.panels.end() && panel->second.active;
        auto edge=describe(editor,i);
        if (secondary) {
            for (auto kind : {Finish::BandLeft,Finish::BandRight}) {
                const auto it = walls.overrides.find({e.id,kind});
                if (it == walls.overrides.end()) continue;
                if (kind == Finish::BandRight) strips.push_back({edge.a,edge.b,it->second});
                else strips.push_back({edge.b,edge.a,it->second});
            }
        }
        if (!active && edge.left.space == edge.right.space) continue;
        const WallId support = active ? panel->second.support : 0;
        auto& previous = last[support];
        if (previous) {
            auto& base = boundaries[previous-1];
            if (base.b.x == edge.a.x && base.b.y == edge.a.y &&
                compatible(base.left,edge.left) && compatible(base.right,edge.right) &&
                vortex::contourSide(base.a,base.b,edge.b) == 0) {
                base.b = edge.b;
                continue;
            }
        }
        boundaries.push_back(edge);
        previous = boundaries.size();
    }
}

void Elevations::prepare(const LevelDocument& level, vortex::Point origin) {
    bands.clear();
    for (const auto& edge : boundaries)
        vortex::first_person::appendBoundary(bands,edge.a,edge.b,origin,edge.left,edge.right);
    if (!strips.empty()) {
        const auto z = *level.game->source.grid.secondaryHeights;
        const double scale = level.game->scale();
        for (const auto& strip : strips) {
            const auto face = vortex::prepareRaySurface(strip.a,strip.b,origin,strip.material,1);
            if (face.facesCamera) bands.push_back({face,z.floor*scale,z.ceiling*scale});
        }
    }
    for (auto& band : bands) {
        const auto it = level.materials.find(band.surface.material);
        band.masked = it != level.materials.end() && it->second.masked();
    }
}
