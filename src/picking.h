#pragma once

#include "viewport.h"
#include <imgui.h>

struct Hit {
    WallTools::Part part = WallTools::Part::None;
    std::uint64_t id = 0;
    std::size_t corner = 0;
    authoring::Selection pick{};
    EdgeId edge = 0;
    bool camera = false;
};

Target targetAt(const Viewport2D&, const WallTools&, ImVec2 mouse, bool drawing);
Point2D insertionAt(const Viewport2D&, const WallTools&, ImVec2, EdgeId);
Hit hitAt(const Viewport2D&, const WallTools&, ImVec2 mouse, const Preview3D&);
void selectHit(WallTools&, const Hit&, Point2D world,bool extend);
void highlightHit(const Viewport2D&, const WallTools&, const Hit&, const Preview3D&);
