#pragma once

#include "document_ui.h"
#include "preview.h"
#include "viewport.h"

struct Thumbnail {
    std::weak_ptr<const TextureImage> source;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};
};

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
    std::map<std::uint16_t, Thumbnail> thumbnails;
    std::uint64_t thumbnailRevision = 0;
    SDL_Window* window = nullptr;
};

void loadWorkspace(Workspace& workspace);
bool drawWorkspace(Workspace& workspace);
