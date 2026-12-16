#pragma once

#include "walls.h"

#include <optional>
#include <vector>

enum class Capture { Free, Lattice, Vertex, Segment, Midpoint, Intersection, Aligned };

struct Target {
    Point2D query{}, display{};
    VertexId vertex = 0;
    EdgeId edge = 0;
    Capture kind = Capture::Free;
    Point2D a{}, b{};
    std::optional<Point2D> guideX{}, guideY{};
};

struct SnapRequest {
    Point2D cursor{}, fallback{};
    double radius = 0;
    std::optional<Point2D> anchor{};
    const authoring::Translate* moving = nullptr;
    WallId ignoreWall = 0;
    RegionId ignoreRegion = 0;
    bool pick = false, hideOpen = false;
};

// Geometry only. Selection, preferences, hover and camera changes never
// rebuild the two coordinate orders or the sorted segment bounds.
class SnapIndex {
public:
    Target resolve(const WallEditor&, const GridSettings&, const SnapRequest&);
    std::size_t builds() const { return builds_; }
private:
    struct Node {
        Point2D point;
        VertexId id;
        bool junction;
        WallId wall = 0;
        RegionId region = 0;
    };
    struct Line {
        Point2D a,b;
        VertexId first,last;
        EdgeId id;
        std::uint64_t owner;
        double low, high, prefix;
    };
    void prepare(const WallEditor&);
    std::vector<Node> byX_, byY_;
    std::vector<Line> lines_;
    std::weak_ptr<const authoring::Network> network_;
    std::size_t builds_ = 0;
    std::uint64_t revision_{}, regions_{};
    bool automatic_ = false;
};
