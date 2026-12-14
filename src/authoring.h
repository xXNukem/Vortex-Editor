#pragma once

#include "materials.h"

#include <vortex/core/geometry/planar_faces.h>
#include <vortex/core/geometry/planar_subdivision.h>
#include <vortex/render/first_person/planes/plane_regions.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

using Point2D = vortex::Point;
using WallId = std::uint64_t;

struct Wall {
    WallId id;
    Point2D a, b;
    std::uint16_t material = 0;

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

using VertexId = std::uint64_t;
using EdgeId = std::uint64_t;
using RegionId = std::uint64_t;

namespace authoring {
struct Edge {
    EdgeId id;
    VertexId a, b;
};

struct Panel {
    WallId id, support; // Original stroke, retained even if its first piece disappears.
    std::uint16_t material;
    bool active;
};

struct Anchor {
    EdgeId edge;
    VertexId from; // Traverse with the bounded face on the left.
};

struct Face {
    Anchor anchor;
    PlaneSurface floor{{}, {94, 103, 111}};
    PlaneSurface ceiling{{}, {62, 77, 95}};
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

struct Vertical {
    std::map<EdgeId, Panel> panels;
    std::map<WallId, Wall> supports; // Derived ray surfaces before camera preparation.
};

struct Drawing {
    std::shared_ptr<const Network> network = std::make_shared<Network>();
    std::shared_ptr<const Vertical> vertical = std::make_shared<Vertical>();
    std::map<RegionId, Face> faces;

    bool operator==(const Drawing& other) const;
};

enum class Kind { None, Vertex, Edge, Wall, Face };
struct Selection {
    Kind kind = Kind::None;
    std::uint64_t id = 0;
};

struct Add {
    Point2D a, b;
    std::optional<std::uint16_t> material = 0; // nullopt creates a bare boundary.
    EdgeId contactA = 0, contactB = 0; // Nonzero projects that endpoint onto the specified edge.
};
struct Split { EdgeId edge; Point2D at; };
// Both cuts project onto one atomic edge. Keep its boundary throughout.
struct OpenSpan { EdgeId edge; Point2D a, b; };
struct SetWall {
    EdgeId edge;
    bool active;
    std::optional<std::uint16_t> material = {}; // Omit to keep the previous finish.
};
struct Remove {
    EdgeId edge;
    RegionId floorFrom = 0, ceilingFrom = 0; // Conflicting finishes require explicit donors.
};
struct Move { VertexId vertex; Point2D point; };
struct Paint { RegionId face; PlaneSurface floor, ceiling; };
using Operation = std::variant<Add, Split, OpenSpan, SetWall, Remove, Move, Paint>;

enum class Error {
    None, Inactive, Reference, Material, Coincidence, Geometry, Topology, Ambiguous,
    Merge, Preparation, Exhausted, Allocation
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
