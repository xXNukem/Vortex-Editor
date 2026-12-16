#pragma once

#include <vortex/core/geometry/point.h>

#include <array>
#include <string>
#include <string_view>

struct LevelDocument;

// Editor units. A cell can be rectangular. The snap pitch is independent.
struct GridSettings {
    using Color = std::array<float,4>;
    bool automatic = true, visible = true, axes = true, adaptive = true;
    double width = 32, height = 32;
    vortex::Point origin{};
    int divisions = 1, major = 4;
    float opacity = 1;
    Color minorColor{.134f,.153f,.177f,1}, majorColor{.216f,.243f,.275f,1};
    Color axisX{.88f,.455f,.412f,1}, axisY{.388f,.773f,.643f,1};
    bool snap = true, absolute = true, relative = false;
    bool vertices = true, segments = true, midpoints = false, intersections = true;
    bool horizontal = false, vertical = false, captureMoves = false;
    double interval = 32, radius = 8;

    bool valid() const;
    bool operator==(const GridSettings&) const;
    vortex::Point placement(vortex::Point raw) const;
    vortex::Point movement(vortex::Point anchor, vortex::Point delta) const;
    vortex::Point visualStep(double zoom) const;
};

struct DocumentGrid {
    GridSettings initial, current;
    bool operator==(const DocumentGrid& other) const {
        return initial == other.initial && current == other.current;
    }
};

GridSettings detectGrid(const LevelDocument& document, GridSettings defaults = {});
std::string gridPreference(const GridSettings&);
bool readGridPreference(std::string_view, GridSettings&);
