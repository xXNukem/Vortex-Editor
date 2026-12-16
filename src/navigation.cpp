#include "navigation.h"
#include "viewport.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_version.h>
#include <SDL3/SDL_video.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <cmath>
#include <cstdio>
#include <utility>

namespace {
bool tracePinch() {
    static const bool enabled = [] {
        const auto* value = SDL_getenv("VORTEX_EDITOR_PINCH_DEBUG");
        return value && SDL_strcmp(value,"1") == 0;
    }();
    return enabled;
}

InputProfile identify(SDL_MouseID id) {
    if (id == SDL_TOUCH_MOUSEID) return InputProfile::Trackpad;
    const auto* name = id ? SDL_GetMouseNameForID(id) : nullptr;
    if (name) {
        if (SDL_strcasestr(name, "trackpad") || SDL_strcasestr(name, "touchpad"))
            return InputProfile::Trackpad;
        if (SDL_strcasestr(name, "mouse")) return InputProfile::Mouse;
    }
    return InputProfile::Automatic;
}
#ifdef __APPLE__
constexpr auto fallback = InputProfile::Trackpad;
#else
constexpr auto fallback = InputProfile::Mouse;
#endif
}

void Navigation::observe(const SDL_Event& event, SDL_WindowID window) {
    // ImGui owns both wheel deltas. Only retain identification from SDL.
    if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.windowID == window)
        device_ = identify(event.wheel.which);
#if SDL_VERSION_ATLEAST(3, 4, 0)
    if ((event.type == SDL_EVENT_WINDOW_FOCUS_GAINED || event.type == SDL_EVENT_WINDOW_FOCUS_LOST) &&
        event.window.windowID == window)
        focusLost_ = event.type == SDL_EVENT_WINDOW_FOCUS_LOST;

    if (event.type != SDL_EVENT_PINCH_BEGIN && event.type != SDL_EVENT_PINCH_UPDATE &&
        event.type != SDL_EVENT_PINCH_END) return;
    const auto& gesture = event.pinch;
    const auto log = [&](const char* result) {
        if (!tracePinch()) return;
        const char* phase = event.type == SDL_EVENT_PINCH_BEGIN ? "BEGIN" :
                            event.type == SDL_EVENT_PINCH_END ? "END" : "UPDATE";
        SDL_Log("[pinch] %s window=%u editor=%u scale=%.9g %s",phase,
                unsigned(gesture.windowID),unsigned(window),double(gesture.scale),result);
    };

    // Cocoa sends SDL_SendPinch with no window. In that case reject a
    // conflicting SDL focus, then let the actual ImGui canvas claim the gesture.
    if (gesture.windowID && gesture.windowID != window) return log("discarded: other window");
    if (focusLost_) return log("discarded: focus lost");
    if (!gesture.windowID) {
        auto* focus = SDL_GetMouseFocus();
        if (!focus) focus = SDL_GetKeyboardFocus();
        if (focus && SDL_GetWindowID(focus) != window) {
            // The matching END might be delivered to the other window.
            pinch_ = {};
            return log("discarded: other window focused");
        }
    }

    if (event.type == SDL_EVENT_PINCH_BEGIN) {
        pinch_.active = true;
        pinch_.blocked = false;
    } else if (!pinch_.active) {
        return log("discarded: no active gesture");
    } else if (event.type == SDL_EVENT_PINCH_END) {
        // The last updates can arrive in the same frame as END.
        pinch_.active = false;
    } else {
        if (pinch_.blocked) return log("discarded: gesture outside canvas");
        if (!std::isfinite(gesture.scale) || gesture.scale <= 0) return log("discarded: invalid scale");
        // Six camera steps double the zoom. Adding logs multiplies all
        // incremental factors without applying sensitivity more than once.
        pinch_.steps += 6 * std::log2(double(gesture.scale));
        ++pinch_.updates;
    }
    pinch_.pending = true;
    log("queued");
#endif
}

void Navigation::cancel(const char* reason) {
    if ((pinch_.active || pinch_.pending) && tracePinch())
        SDL_Log("[pinch] discarded: %s, updates=%u",reason,pinch_.updates);
    button_ = -1;
    pinch_ = {};
    blocked_ = true;
}

void Navigation::wheel(Viewport2D& view, double x, double y, double dx, double dy,
                       bool shift, bool shortcut, double pinchSteps,FlightInput* flight) const {
    if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(pinchSteps)) return;
    if (flight && shift && !pinchSteps) { flight->elevation=dy; return; }
    auto mode = profile == InputProfile::Automatic ? device_ : profile;
    if (mode == InputProfile::Automatic) mode = fallback;
    if (pinchSteps || shortcut || (mode == InputProfile::Mouse && !shift && !dx)) {
        const double steps = pinchSteps ? pinchSteps : dy;
        if (flight) { flight->zoom=steps*(invertZoom?-zoom:zoom); return; }
        view.zoomAt({x,y}, steps * (invertZoom ? -zoom : zoom));
        return;
    }
    if (shift || mode == InputProfile::Mouse) {
        if (!dx) dx = dy;
        dy = 0;
    }
    // ImGui X is already negated by its SDL backend. Preserve OS natural scrolling.
    const double scale = scroll * (mode == InputProfile::Mouse ? 36 : 10) *
                         view.screenUnitsPerWorldUnit() / view.zoom();
    if (flight) {
        flight->dx=dx*scale*(invertX?-1:1);
        flight->dy=dy*scale*(invertY?-1:1);
        return;
    }
    view.pan({dx * scale * (invertX ? -1 : 1), dy * scale * (invertY ? -1 : 1)});
}

bool Navigation::interact(Viewport2D& view, bool enabled, bool hovered, int tool,FlightInput* flight) {
    const auto& io = ImGui::GetIO();
    const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape);
    const bool switching = tool_ >= 0 && tool_ != tool && (button_ >= 0 || pinch_.active || pinch_.pending);
    tool_ = tool;
    if (!enabled || escape || switching || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
        cancel(!enabled ? "canvas disabled" : escape ? "Escape" : switching ? "tool changed" : "popup");
        if (io.MouseWheel || io.MouseWheelH) lastWheel_ = ImGui::GetTime();
        return false;
    }
    if (hovered) {
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        if (ImGui::IsItemClicked(ImGuiMouseButton_Middle)) button_ = ImGuiMouseButton_Middle;
        if (ImGui::IsKeyDown(ImGuiKey_Space) && ImGui::IsItemClicked())
            button_ = ImGuiMouseButton_Left;
    }
    if (button_ >= 0) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (!ImGui::IsMouseDown(button_)) button_ = -1;
        else if (!ImGui::IsMouseClicked(button_) && ImGui::IsMousePosValid(&io.MousePosPrev) &&
                 ImGui::IsMousePosValid())
        {
            if (flight) { flight->dx=io.MouseDelta.x; flight->dy=io.MouseDelta.y; }
            else view.pan({io.MouseDelta.x,io.MouseDelta.y});
        }
        if (pinch_.active || pinch_.pending) {
            if (tracePinch()) SDL_Log("[pinch] discarded: pan drag");
            pinch_ = {};
        }
        return false;
    }
    if (pinch_.active || pinch_.pending) {
        // A gesture begun over a panel cannot transfer into the canvas.
        pinch_.blocked |= !hovered || !ImGui::IsMousePosValid();
        const double steps = std::exchange(pinch_.steps,0.);
        const auto count = std::exchange(pinch_.updates,0u);
        const bool report = std::exchange(pinch_.pending,false) && tracePinch();
        const double before = report ? view.zoom() : 0;
        if (!pinch_.blocked && steps != 0)
            wheel(view,io.MousePos.x,io.MousePos.y,0,0,false,false,steps,flight);
        if (report)
            SDL_Log("[pinch] frame %s updates=%u cursor=(%.1f,%.1f) zoom=%.12g -> %.12g",
                    pinch_.blocked ? "discarded: outside canvas" : "accepted",count,
                    double(io.MousePos.x),double(io.MousePos.y),before,view.zoom());
    } else if (io.MouseWheelH || io.MouseWheel) {
        const auto now = ImGui::GetTime();
        // SDL does not expose a momentum phase. Keep a panel's stream out of the map.
        if (now - lastWheel_ > .18) blocked_ = false;
        lastWheel_ = now;
        blocked_ |= !hovered;
        if (!blocked_) wheel(view,io.MousePos.x,io.MousePos.y,io.MouseWheelH,io.MouseWheel,
                             io.KeyShift,io.KeyCtrl,0,flight);
    }
    return hovered;
}

void Navigation::read(const char* line) {
    int mode, x, y, z;
    float a, b;
    if (std::sscanf(line,"Navigation=%d,%f,%f,%d,%d,%d",&mode,&a,&b,&x,&y,&z) == 6 &&
        mode >= 0 && mode <= 2 && a >= .1f && a <= 4 && b >= .1f && b <= 4) {
        profile = InputProfile(mode);
        zoom = a;
        scroll = b;
        invertX = x != 0;
        invertY = y != 0;
        invertZoom = z != 0;
    }
}

void Navigation::menu() {
    if (!ImGui::BeginMenu("Navigation")) return;
    int mode = int(profile);
    bool changed = ImGui::Combo("Profile",&mode,"Automatic\0Mouse\0Trackpad\0");
    profile = InputProfile(mode);
    ImGui::TextDisabled("Automatic fallback: %s", fallback == InputProfile::Mouse ? "Mouse" : "Trackpad");
    changed |= ImGui::SliderFloat("Zoom",&zoom,.1f,4,"%.2fx",ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::SliderFloat("Scroll",&scroll,.1f,4,"%.2fx",ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::Checkbox("Invert horizontal",&invertX);
    changed |= ImGui::Checkbox("Invert vertical",&invertY);
    changed |= ImGui::Checkbox("Invert zoom",&invertZoom);
    if (ImGui::Button("Restore defaults")) {
        *this = {};
        changed = true;
    }
    if (changed) ImGui::MarkIniSettingsDirty();
    ImGui::EndMenu();
}
