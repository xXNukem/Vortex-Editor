#pragma once

#include "walls.h"

// The camera stores the world point at the canvas midpoint. Screen positions use
// ImGui window coordinates, before framebuffer scaling. World Y increases upward.
struct Viewport2D {
    using Point = Point2D;
    Point center{};

    void setCanvas(Point midpoint, double uiScale);
    Point worldToScreen(Point world) const;
    Point screenToWorld(Point screen) const;
    double zoom() const;
    double screenUnitsPerWorldUnit() const { return uiScale_ * zoom(); }
    double gridStep() const;
    void zoomAt(Point cursor, double wheel);
    void pan(Point screenDelta);

private:
    Point midpoint_{};
    double uiScale_ = 1;
    double wheelSteps_ = 0;
};

struct WallTools {
    enum class Part { None, Body, A, B };
    WallEditor editor;
    enum class Tool { Select, Wall, Camera };
    Tool tool = Tool::Select;
    bool snap = true;
    int interval = 32;
    std::optional<Point2D> first; // Wall start or pending camera anchor.
    Part drag = Part::None;
    Point2D grab{};

    Point2D snapped(Point2D point) const;
    void cancel();
    void setTool(Tool next);
};

struct SDL_Window;
struct Preview3D;
void drawViewport(Viewport2D& view, WallTools& tools, Preview3D& preview, SDL_Window* window, bool allowInput);
