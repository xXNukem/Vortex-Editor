#pragma once

// The camera stores the world point at the canvas midpoint. Screen positions use
// ImGui window coordinates, before framebuffer scaling. World Y increases upward.
struct Viewport2D {
    struct Point { double x, y; };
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

void drawViewport(Viewport2D& view);
