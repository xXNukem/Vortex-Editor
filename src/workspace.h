#pragma once

#include "viewport.h"

struct Workspace {
    int zoomPercent = 0; // Auto
    bool resources = true;
    bool viewport = true;
    bool inspector = true;
    bool resetLayout = true;
    Viewport2D view;
    WallTools tools;
};

void loadWorkspace(Workspace& workspace);
bool drawWorkspace(Workspace& workspace);
