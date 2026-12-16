#pragma once

#include "walls.h"
#include "navigation.h"
#include <SDL3/SDL_render.h>

// The camera stores the world point at the canvas midpoint. Screen positions use
// ImGui window coordinates, before framebuffer scaling. World Y increases upward.
struct Viewport2D {
    using Point = Point2D;
    Point center{};
    Navigation navigation;

    void setCanvas(Point midpoint, double uiScale);
    Point worldToScreen(Point world) const;
    Point screenToWorld(Point screen) const;
    double zoom() const;
    double screenUnitsPerWorldUnit() const { return uiScale_ * zoom(); }
    int snapStep = 0;
    double gridStep() const;
    void zoomAt(Point cursor, double wheel);
    void pan(Point screenDelta);

private:
    Point midpoint_{};
    double uiScale_ = 1;
    double wheelSteps_ = 0;
};

struct Preview3D;
struct WallTools {
    enum class Part { None, Body, A, B, Sprite, Region, Vertex, Shared };
    WallEditor editor;
    enum class Tool { Select, Wall, Camera, Sprite, Region };
    Tool tool = Tool::Select;
    bool snap = true, bypass = false;
    int interval = 32;
    std::optional<Point2D> first; // Wall start or pending camera anchor.
    std::optional<Point2D> failedAt;
    EdgeId contact = 0;
    Point2D insertion{};
    double splitPercent = 50;
    void contextMenu(const Viewport2D&, bool hovered, Preview3D&);
    Point2D firstQuery{}, moving{};
    authoring::Issue issue{};
    RegionId floorFrom = 0, ceilingFrom = 0;
    bool apply(const authoring::Operation& operation);
    EdgeId selectedEdge() const;
    Part drag = Part::None;
    Point2D grab{};
    vortex::planes::Contour outline; // Uncommitted creation or drag.
    std::size_t vertex = 0;
    void finishRegion();

    Point2D snapped(Point2D point) const;
    void cancel();
    void setTool(Tool next);
};

struct Thumbnail {
    std::weak_ptr<const TextureImage> source;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};
};

using Thumbnails = std::map<std::uint16_t, Thumbnail>;

struct SDL_Window;
struct Preview3D;
void drawViewport(Viewport2D& view, WallTools& tools, Preview3D& preview, SDL_Window* window,
                  bool allowInput, const Thumbnails& icons);
