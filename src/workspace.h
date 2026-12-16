#pragma once

#include "document_ui.h"
#include "preview.h"
#include "viewport.h"
#include "author_view.h"
#include "play.h"

struct Workspace {
    int zoomPercent = 0; // Auto
    bool resources = true;
    bool viewport = true;
    bool inspector = true;
    bool resetLayout = true;
    std::uint64_t displayed = 0;
    std::string resourceFilter;
    Viewport2D view;
    Preview3D preview;
    AuthorView author;
    PlaySession play;
    WallTools tools;
    DocumentUI files;
    Thumbnails thumbnails, spriteThumbnails;
    std::uint64_t spriteThumbnailRevision = 0;
    std::uint64_t thumbnailRevision = 0;
    SDL_Window* window = nullptr;
};

void loadWorkspace(Workspace& workspace);
bool drawWorkspace(Workspace& workspace);
