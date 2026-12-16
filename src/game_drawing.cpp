#include "game.h"
#include "document.h"

#include <vortex/core/geometry/contour.h>
#include <vortex/core/geometry/segment.h>

#include <cmath>
#include <stdexcept>

namespace {
namespace w = vortex::world;
using w::Id;
using w::none;
using namespace authoring;

struct Stroke {
    Id boundary = none, cell = none;
    Id front = none, back = none;
    bool physical = false, movable = false;
    Id band = none;
};

struct Import {
    LevelDocument& doc;
    GameData& game;
    const w::Level& level;
    const w::Grid& grid;
    std::vector<Point2D> points;
    std::vector<vortex::IndexedSegment> segments;
    std::vector<Stroke> strokes;
    Network net;
    Vertical vertical;
    std::map<RegionId,Face> cards;
    vortex::PlanarSubdivision graph;

    Import(LevelDocument& d, GameData& g) : doc(d), game(g), level(g.source), grid(level.grid) {}

    void line(Point2D a, Point2D b, Stroke stroke) {
        if (a.x == b.x && a.y == b.y) {
            ++game.degenerate;
            return;
        }
        segments.push_back({points.size(),points.size()+1});
        points.push_back(game.position(a));
        points.push_back(game.position(b));
        strokes.push_back(stroke);
    }

    Point2D corner(double x, double y) const {
        return {grid.origin.x + x*grid.spacing,grid.origin.y + y*grid.spacing};
    }

    Id cellAt(Point2D p) const {
        const double x = std::floor((p.x-grid.origin.x)/grid.spacing);
        const double y = std::floor((p.y-grid.origin.y)/grid.spacing);
        if (!(x >= 0 && x < grid.width && y >= 0 && y < grid.height)) return none;
        return Id(x) + Id(y)*grid.width;
    }

    // Only the common side of two filled unit squares is buried. Insets and
    // diagonals retain their individual silhouettes.
    bool buried(const vortex::Segment& s, Id cell) const {
        if (grid.cells[cell].shape != vortex::CellShape::full) return false;
        auto mid = vortex::segmentPoint(s.a,s.b,.5);
        mid.x += (s.b.y-s.a.y)*-.25;
        mid.y += (s.b.x-s.a.x)*.25;
        const auto neighbor = cellAt(mid);
        return neighbor != none && neighbor != cell && grid.cells[neighbor].shape == vortex::CellShape::full;
    }

    void partition() {
        const auto full = vortex::CellShape::full;
        for (Id i = 0; i < grid.cells.size(); ++i) {
            const auto& c = grid.cells[i];
            if (c.shape == full) continue;
            const auto x = i%grid.width, y = i/grid.width;
            const auto seam = [&](const w::Cell* adjacent, Point2D a, Point2D b) {
                if (adjacent) {
                    if (adjacent->shape == full) return;
                    const auto& s = adjacent->space;
                    if (s.floor == c.space.floor && s.ceiling == c.space.ceiling && s.heights == c.space.heights) return;
                }
                line(a,b,{none,i});
            };
            seam(grid.at(x+1,y),corner(x+1,y),corner(x+1,y+1));
            seam(grid.at(x,y+1),corner(x,y+1),corner(x+1,y+1));
            if (!x) seam(nullptr,corner(x,y),corner(x,y+1));
            if (!y) seam(nullptr,corner(x,y),corner(x+1,y));
        }
    }

    void collect() {
        Id explicitId = 0;
        w::visitBoundaries(level,[&](const w::Boundary& edge,Id cell) {
            if (cell != none && buried(edge.line,cell)) return;
            const auto id = cell == none ? explicitId++ : none;
            line(edge.line.a,edge.line.b,{id,cell,edge.front,edge.back,edge.obstructed.value_or(!edge.portal),
                                         edge.obstructed.has_value()});
        });
        w::visitSecondaryFaces(grid,[&](vortex::Segment s, Id material, Id cell) {
            line(s.a,s.b,{none,cell,none,none,false,false,material});
        });
        partition();
        // Polygon-only providers may publish part of an outline as a wall.
        // Cancel shared polygon interiors before subdivision.
        for (const auto& region : level.regions) {
            std::map<std::pair<Id,Id>,unsigned> uses;
            for (const auto& p : region.polygons) {
                if (p.vertices.size() < 3) continue;
                auto a = p.vertices.back();
                for (auto b : p.vertices) { ++uses[std::minmax(a,b)]; a = b; }
            }
            for (const auto& [pair,count] : uses)
                if (count == 1) line(region.vertices[pair.first],region.vertices[pair.second],{});
        }
    }

    std::uint16_t finish(Id material) const {
        return material == none ? 0 : static_cast<std::uint16_t>(material+1);
    }

    void panels() {
        for (Id i = 0; i < graph.vertices.size(); ++i) net.vertices.emplace(doc.next.vertex++,graph.vertices[i]);
        for (const auto& e : graph.edges) {
            const auto id = doc.next.edge++;
            net.edges.push_back({id,e.a+1,e.b+1,id});
            Id left = none, right = none;
            bool physical = false, active = false;
            for (Id source : e.sources) {
                const auto& s = strokes[source];
                if (s.cell != none) {
                    auto& cells = game.cells[id];
                    if (std::find(cells.begin(),cells.end(),s.cell) == cells.end()) cells.push_back(s.cell);
                }
                if (s.boundary != none) game.boundaries[id].push_back(s.boundary);
                const auto& seg = segments[source];
                // Native directed fronts face right. Reflection exchanges sides.
                const bool reverse = (graph.inputVertices[seg.a] > graph.inputVertices[seg.b]) != level.presentation.yDown;
                if (s.band != none)
                    vertical.overrides[{id,reverse ? Finish::BandRight : Finish::BandLeft}] = finish(s.band);
                if (!s.physical && !s.movable) continue;
                physical = true;
                active |= s.physical;
                const auto assign = [&](Id& side,Id material) {
                    if (material == none) return;
                    if (side != none && side != material) ++game.conflicts;
                    side = material;
                };
                assign(reverse ? left : right,s.front);
                assign(reverse ? right : left,s.back);
            }
            if (!physical) continue;
            const auto wall = doc.next.wall++;
            Panel panel{wall,wall,0,active};
            panel.assign(finish(left == none ? right : left),finish(right == none ? left : right));
            vertical.panels.emplace(id,panel);
        }
    }

    void assign(Face& face, const w::Space& space) const {
        if (space.heights) {
            const auto& z = *space.heights;
            face.space = {z.floor * game.scale(),z.ceiling * game.scale(),z.solid};
            if (!face.space.valid()) throw std::runtime_error("Unrepresentable region heights.");
        }
        if (doc.materials.count(finish(space.floor))) face.floor.material = finish(space.floor);
        if (doc.materials.count(finish(space.ceiling))) face.ceiling.material = finish(space.ceiling);
    }

    void faces() {
        std::vector<Point2D> ring;
        for (Id i = 1; i < net.topology.faces.size(); ++i) {
            const auto use = net.topology.faces[i].outer.front();
            const auto& edge = net.edges[use.edge];
            const auto from = use.reversed ? edge.b : edge.a;
            const auto a = net.vertices.at(from), b = net.vertices.at(use.reversed ? edge.a : edge.b);
            auto sample = vortex::segmentPoint(a,b,.5);
            // Probe just inside the directed outer ring for the source binding.
            const auto offset = std::min(1e-5,1e-5/std::hypot(b.x-a.x,b.y-a.y));
            sample.x = (sample.x - (b.y-a.y)*offset) / game.scale();
            sample.y = (sample.y + (b.x-a.x)*offset) / game.scale() * (level.presentation.yDown ? -1 : 1);
            const auto id = doc.next.face++;
            net.faceIds.push_back(id);
            Face face{{edge.id,from}};
            const auto cell = cellAt(sample);
            if (cell != none) assign(face,grid.cells[cell].space);
            for (Id r = 0; r < level.regions.size(); ++r) {
                const auto& area = level.regions[r];
                for (const auto& polygon : area.polygons) {
                    ring.clear();
                    for (auto index : polygon.vertices) ring.push_back(area.vertices.at(index));
                    if (vortex::classifyContour(ring,sample,sample) == vortex::ContourLocation::outside) continue;
                    game.sectors[id] = r;
                    assign(face,area.space);
                    break;
                }
                if (game.sectors.count(id)) break;
            }
            if (cell == none && !game.sectors.count(id) && !level.regions.empty()) {
                for (const auto& part : net.topology.faces[i].outer) {
                    const auto entry = game.boundaries.find(net.edges[part.edge].id);
                    if (entry == game.boundaries.end()) continue;
                    const auto r = level.boundaries[entry->second.front()].region;
                    if (r != none) { game.sectors[id] = r; assign(face,level.regions[r].space); break; }
                }
            }
            cards.emplace(id,face);
        }
    }

    void run() {
        collect();
        vortex::SubdivisionIssue issue;
        if (!vortex::buildPlanarSubdivision(points,segments,graph,&issue))
            throw std::runtime_error("Source subdivision failed (" + std::to_string(int(issue.reason)) + ").");
        if (!vortex::extractPlanarFaces(graph, net.topology))
            throw std::runtime_error("Source has unrepresentable planar faces.");
        panels();
        faces();
        finishDrawing(doc,std::move(net),std::move(vertical),std::move(cards),graph);
    }
};
}

void buildGameDrawing(LevelDocument& doc, GameData& game) {
    Import(doc,game).run();
}
