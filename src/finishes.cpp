#include "authoring.h"

#include <set>
#include <utility>

namespace authoring {
void paintTrim(Drawing& drawing, const PaintTrim& trim) {
    auto vertical = std::make_shared<Vertical>(*drawing.vertical);
    if (trim.edge) {
        const Trim key{trim.edge,trim.finish};
        if (trim.material) vertical->overrides[key] = *trim.material;
        else vertical->overrides.erase(key);
    } else {
        if (!trim.material) throw Issue{Error::Material};
        auto& face = drawing.faces.at(trim.face);
        if (trim.finish == Finish::Lower) face.lower = *trim.material;
        if (trim.finish == Finish::Upper) face.upper = *trim.material;
        if (trim.finish == Finish::Solid) face.sides = *trim.material;
        const auto& net = *drawing.network;
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            const auto sides = net.topology.sides[i];
            const auto a = net.faceIds[sides.left], b = net.faceIds[sides.right];
            if (a != trim.face && b != trim.face) continue;
            const auto other = a == trim.face ? b : a;
            const auto adjacent = other ? drawing.faces.at(other).space : vortex::VerticalRange{};
            const Trim key{net.edges[i].id,trim.finish};
            // A pit sees the higher neighbor's lower band. An explicit
            // assignment on the pit changes only this shared edge.
            if (other && !adjacent.solid && !face.space.solid &&
                ((trim.finish == Finish::Lower && adjacent.floor > face.space.floor) ||
                 (trim.finish == Finish::Upper && adjacent.ceiling < face.space.ceiling)))
                vertical->overrides[key] = *trim.material;
            else vertical->overrides.erase(key);
        }
    }
    drawing.vertical = std::move(vertical);
}

void paintPanels(const Drawing& drawing, Vertical& vertical, const Operation& operation) {
    if (const auto* side = std::get_if<PaintSide>(&operation)) {
        auto& p = vertical.panels.at(side->edge);
        p.assign(side->right ? p.material : side->material, side->right ? side->material : p.back());
    } else {
        const auto paint = std::get<PaintWalls>(operation);
        if (!drawing.faces.count(paint.face)) throw Issue{Error::Reference};
        const auto& net = *drawing.network;
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            auto found = vertical.panels.find(net.edges[i].id);
            if (found == vertical.panels.end() || !found->second.active) continue;
            auto& p = found->second;
            const auto sides = net.topology.sides[i];
            p.assign(net.faceIds[sides.left] == paint.face ? paint.material : p.material,
                     net.faceIds[sides.right] == paint.face ? paint.material : p.back());
        }
    }
}

WallSummary summarize(const Drawing& drawing, RegionId id) {
    WallSummary result;
    std::set<VertexId> vertices;
    std::set<RegionId> neighbors;
    const auto& net = *drawing.network;
    const auto& panels = drawing.vertical->panels;
    const auto include = [&](std::uint16_t material) {
        if (result.material && result.material != material) result.mixed = true;
        result.material = material;
    };
    for (std::size_t i = 0; i < net.edges.size(); ++i) {
        const auto sides = net.topology.sides[i];
        const auto left = net.faceIds[sides.left], right = net.faceIds[sides.right];
        if (left != id && right != id) continue;
        const auto edge = net.edges[i];
        ++result.edges;
        vertices.insert(edge.a);
        vertices.insert(edge.b);
        const auto other = left == id ? right : left;
        if (other && other != id) neighbors.insert(other);
        const auto it = panels.find(edge.id);
        if (it == panels.end() || !it->second.active) continue;
        ++result.walls;
        if (left == id) include(it->second.material);
        if (right == id) include(it->second.back());
    }
    result.vertices = vertices.size();
    result.neighbors = neighbors.size();
    if (result.mixed) result.material.reset();
    return result;
}
}
