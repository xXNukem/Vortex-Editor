#pragma once

#include <vortex/render/first_person/walls/vertical_bands.h>

#include <vector>

struct LevelDocument;
class WallEditor;

// UI-thread snapshot. The engine consumes absolute Z and both directed sides.
struct Elevations {
    struct Boundary {
        vortex::Point a, b;
        vortex::first_person::BoundarySide left, right;
    };
    std::vector<vortex::VerticalRange> spaces;
    std::vector<Boundary> boundaries;
    std::vector<vortex::first_person::VerticalBand> bands;

    void rebuild(const WallEditor&);
    void prepare(const LevelDocument&, vortex::Point origin);
};
