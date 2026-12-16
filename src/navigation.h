#pragma once

#include <SDL3/SDL_events.h>

struct Viewport2D;

enum class InputProfile { Automatic, Mouse, Trackpad };

struct FlightInput { double dx{},dy{},zoom{},elevation{}; };
struct Navigation {
    InputProfile profile = InputProfile::Automatic;
    float zoom = 1, scroll = 1;
    bool invertX = false, invertY = false, invertZoom = false;

    void observe(const SDL_Event& event, SDL_WindowID window);
    void cancel(const char* reason);
    bool interact(Viewport2D& view, bool enabled, bool hovered, int tool,FlightInput* flight=nullptr);
    void menu();
    void read(const char* line);
    void wheel(Viewport2D& view, double x, double y, double dx, double dy,
               bool shift, bool shortcut, double pinchSteps = 0,FlightInput* flight=nullptr) const;
private:
    InputProfile device_ = InputProfile::Automatic;
    int button_ = -1, tool_ = -1;
    double lastWheel_ = -1;
    bool blocked_ = false, focusLost_ = false;
    struct Pinch {
        double steps = 0;
        unsigned updates = 0;
        bool active = false, pending = false, blocked = false;
    } pinch_;
};
