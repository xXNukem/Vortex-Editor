#pragma once

#include "document_ui.h"
#include "preview.h"
#include "viewport.h"

struct Workspace {
    int zoomPercent = 0; // Auto
    bool resources = true;
    bool viewport = true;
    bool inspector = true;
    bool resetLayout = true;
    Viewport2D view;
    Preview3D preview;
    WallTools tools;
    DocumentUI files;
    SDL_Window* window = nullptr;
};

void loadWorkspace(Workspace& workspace);
bool drawWorkspace(Workspace& workspace);
