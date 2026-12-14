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
    Thumbnails thumbnails, spriteThumbnails;
    std::uint64_t spriteThumbnailRevision = 0;
    std::uint64_t thumbnailRevision = 0;
    SDL_Window* window = nullptr;
};

void loadWorkspace(Workspace& workspace);
bool drawWorkspace(Workspace& workspace);
