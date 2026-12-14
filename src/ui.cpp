#include "ui.h"
#include "appearance.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>

bool createEditorWindow(SDL_Window** window, SDL_Renderer** renderer) {
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    float scale = SDL_GetDisplayContentScale(display);
    if (scale <= 0) scale = 1.0f;
    int width = static_cast<int>(1440 * scale);
    int height = static_cast<int>(900 * scale);
    SDL_Rect bounds;
    if (SDL_GetDisplayUsableBounds(display, &bounds)) {
        width = std::min(width, bounds.w);
        height = std::min(height, bounds.h);
    }

    const auto flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    return SDL_CreateWindowAndRenderer("Vortex Editor", width, height, flags, window, renderer);
}

void pollEvents(SDL_Window* window, Workspace& workspace) {
    SDL_Event event;
    const auto id = SDL_GetWindowID(window);
    auto& preview = workspace.preview;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_RENDER_DEVICE_RESET && event.render.windowID == id) {
            preview.texture.reset();
            workspace.thumbnails.clear();
        }
        if (preview.captured && event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == id) {
            preview.mouseDelta += event.motion.xrel;
            continue; // Relative look motion must not move ImGui's pointer.
        }
        ImGui_ImplSDL3_ProcessEvent(&event);
        const bool closing = event.type == SDL_EVENT_QUIT ||
            (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == id);
        const bool lostFocus = (event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
            event.type == SDL_EVENT_WINDOW_HIDDEN || event.type == SDL_EVENT_WINDOW_MINIMIZED) &&
            event.window.windowID == id;
        if (closing || lostFocus) {
            preview.release(window);
            if (workspace.tools.tool == WallTools::Tool::Camera) workspace.tools.first.reset();
        }
        if (closing) workspace.files.request(FileAction::Exit, workspace.tools);
    }
}

bool initUI(SDL_Window* window, SDL_Renderer* renderer, Workspace& workspace, const char* iniPath) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    io.IniFilename = iniPath;
    if (!ImGui_ImplSDL3_InitForSDLRenderer(window, renderer) ||
        !ImGui_ImplSDLRenderer3_Init(renderer)) {
        SDL_Log("Dear ImGui initialization failed: %s", SDL_GetError());
        shutdownUI(workspace);
        return false;
    }

    workspace.window = window;
    loadWorkspace(workspace);
    io.Fonts->AddFontDefaultVector();
    return true;
}

void beginFrame(SDL_Window* window, const Workspace& workspace) {
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    const float scale = uiScale(SDL_GetWindowDisplayScale(window), SDL_GetWindowPixelDensity(window),
                                workspace.zoomPercent);
    if (ImGui::GetFrameCount() == 0 || scale != ImGui::GetStyle().FontScaleMain)
        applyStyle(scale);
    ImGui::NewFrame();
}

void renderFrame(SDL_Renderer* renderer) {
    ImGui::Render();
    ImDrawData* data = ImGui::GetDrawData();
    // Vertices and mouse events stay in window units. SDL maps vertices to pixels once.
    SDL_SetRenderScale(renderer, data->FramebufferScale.x, data->FramebufferScale.y);
    SDL_SetRenderDrawColor(renderer, 18, 20, 23, 255);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(data, renderer);
}

void shutdownUI(Workspace& workspace) {
    workspace.preview.release(workspace.window);
    workspace.preview = {};
    workspace.thumbnails.clear();
    ImGuiIO& io = ImGui::GetIO();
    if (io.BackendRendererUserData) ImGui_ImplSDLRenderer3_Shutdown();
    if (io.BackendPlatformUserData) ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
}
