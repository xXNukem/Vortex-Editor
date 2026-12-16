#pragma once

#include "materials.h"

#include <vortex/core/geometry/planar_faces.h>
#include <vortex/core/geometry/vertical_range.h>
#include <vortex/core/geometry/planar_subdivision.h>
#include <vortex/render/first_person/planes/plane_regions.h>
#include <vortex/world/mechanism.h>

#include <array>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <variant>
#include <vector>

using Point2D = vortex::Point;
using WallId = std::uint64_t;

struct Wall {
    WallId id;
    Point2D a, b;
    std::uint16_t material = 0;
    std::optional<std::uint16_t> right = {};

    double length() const;
    bool valid() const;
    bool operator==(const Wall& other) const;
};

struct PlaneSurface {
    std::optional<std::uint16_t> material;
    vortex::Rgb color{}; // Solid color when no material is selected.

    bool valid(const Materials& materials) const { return !material || materials.count(*material); }
    bool operator==(const PlaneSurface& other) const;
};

using SpriteId = std::uint64_t;
using VertexId = std::uint64_t;
using EdgeId = std::uint64_t;
using RegionId = std::uint64_t;

namespace authoring {
struct Edge {
    EdgeId id;
    VertexId a, b;
    EdgeId origin = 0; // Initial imported edge, retained by split fragments.
};

struct Panel {
    WallId id, support; // Original stroke, retained even if its first piece disappears.
    std::uint16_t material;
    bool active;
    std::optional<std::uint16_t> right = {};
    std::uint16_t back() const { return right.value_or(material); }
    void assign(std::uint16_t left, std::uint16_t other) {
        material = left;
        right = left == other ? std::nullopt : std::optional<std::uint16_t>{other};
    }
};

struct Anchor {
    EdgeId edge;
    VertexId from; // Traverse with the bounded face on the left.
};

struct Face {
    Anchor anchor;
    PlaneSurface floor{{}, {94, 103, 111}};
    PlaneSurface ceiling{{}, {62, 77, 95}};
    vortex::VerticalRange space{0,64};
    std::uint16_t lower = 0, upper = 0, sides = 0;
};

// Immutable after publication. Only vertices and edges are authored.
// Core side i describes edges[i]. Local face zero is always the exterior.
struct Network {
    std::map<VertexId, Point2D> vertices;
    std::vector<Edge> edges;
    vortex::PlanarFaces topology{{{}}, {}};
    std::vector<RegionId> faceIds{0}, published;
    vortex::planes::RegionSet regions;
};

enum class Finish { Lower, Upper, Solid, BandLeft, BandRight };
using Trim = std::pair<EdgeId,Finish>;
struct Vertical {
    std::map<Trim,std::uint16_t> overrides;
    std::map<EdgeId, Panel> panels;
    std::map<WallId, Wall> supports; // Derived ray surfaces before camera preparation.
};

struct Door {
    vortex::world::Door spec{};
    std::array<std::uint16_t,5> materials{}; // Front, back, jambs, top, bottom.
    double repeatU = 1, repeatV = 1, offsetU = 0, offsetV = 0;
    bool mirror = false, masked = true;
    std::vector<std::uint16_t> frames{}; // Subsequent animated front/back materials.
    std::array<unsigned,4> sounds{}; // Open, close, travel, denied.
    double volume = .7, range = 384;
    std::optional<std::size_t> source{};
    VertexId a = 0, b = 0;
    std::vector<EdgeId> edges{};

    bool valid() const;
    bool operator==(const Door&) const;
};

struct Drawing {
    std::shared_ptr<const Network> network = std::make_shared<Network>();
    std::shared_ptr<const Vertical> vertical = std::make_shared<Vertical>();
    std::map<RegionId, Face> faces;
    std::map<EdgeId,Door> doors{}; // Persistent frame ID, normally the first edge.

    bool operator==(const Drawing& other) const;
};

enum class Kind { None, Vertex, Edge, Wall, Face, Door };
struct Selection {
    Kind kind = Kind::None;
    std::uint64_t id = 0;
};

struct Add {
    Point2D a, b;
    std::optional<std::uint16_t> material = 0; // nullopt creates a bare boundary.
    EdgeId contactA = 0, contactB = 0; // Nonzero projects that endpoint onto the specified edge.
    std::optional<Door> door{};
};
struct Split { EdgeId edge; Point2D at; };
// Both cuts project onto one atomic edge. Keep its boundary throughout.
struct OpenSpan { EdgeId edge; Point2D a, b; };
struct SetPanels { std::vector<EdgeId> edges; bool active; };
struct ErasePanel { EdgeId edge; };
struct SetWall {
    EdgeId edge;
    bool active;
    std::optional<std::uint16_t> material = {}; // Omit to keep the previous finish.
};
struct SetSpace { RegionId face; vortex::VerticalRange space; };
struct PaintTrim {
    RegionId face;
    Finish finish;
    std::optional<std::uint16_t> material;
    EdgeId edge = 0;
};
struct PaintWalls { RegionId face; std::uint16_t material; };
struct PaintSide { EdgeId edge; bool right; std::uint16_t material; };
struct WallSummary {
    std::size_t edges = 0, walls = 0, vertices = 0, neighbors = 0;
    std::optional<std::uint16_t> material;
    bool mixed = false;
};
WallSummary summarize(const Drawing&, RegionId);

struct Remove {
    EdgeId edge;
    RegionId floorFrom = 0, ceilingFrom = 0; // Conflicting finishes require explicit donors.
};
void paintTrim(Drawing&, const PaintTrim&);
struct Join { VertexId vertex; EdgeId keep = 0; };
struct Move { VertexId vertex; Point2D point; };
struct EditDoor {
    EdgeId id;
    std::optional<Door> value; // Empty removes the mechanism.
    bool wall = false; // Restore its fixed panels on removal.
};
struct Reshape { std::map<VertexId,Point2D> points; };
struct Translate {
    std::set<VertexId> vertices;
    std::set<SpriteId> sprites;
    Point2D shift{};
};
struct Paint { RegionId face; PlaneSurface floor, ceiling; };
using Operation = std::variant<Add, Split, OpenSpan, SetWall, SetPanels, ErasePanel, Remove, Move, Translate, EditDoor, Reshape, Join, Paint, PaintWalls, PaintSide, SetSpace, PaintTrim>;
void paintPanels(const Drawing&, Vertical&, const Operation&);

enum class Error {
    None, Inactive, Reference, Material, Coincidence, Geometry, Topology, Ambiguous,
    Merge, JoinFinish, Preparation, Exhausted, Allocation
};

struct Issue {
    Error reason = Error::None;
    EdgeId edge = 0;
    RegionId first = 0, second = 0;
    bool floorConflict = false, ceilingConflict = false;
    vortex::SubdivisionIssue subdivision{};
    vortex::PlanarFaceIssue topology{};
    vortex::planes::FaceRegionIssue preparation{};
};

struct Ids {
    VertexId vertex = 1;
    EdgeId edge = 1;
    WallId wall = 1;
    RegionId face = 1;
};
} // namespace authoring
