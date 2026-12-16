#include "ui.h"
#include "appearance.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#ifdef VORTEX_EDITOR_GPU
#include <vortex/gpu/presenter.h>
#endif
#include <algorithm>
#include <string>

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
#ifdef VORTEX_EDITOR_GPU
    *window = SDL_CreateWindow("Vortex Editor", width, height, flags);
    if (!*window) return false;
    *renderer = vortex::gpu::createPresenter(*window, SDL_GPU_SHADERFORMAT_MSL |
        SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_SPIRV);
    if (*renderer) return true;
    const std::string error = SDL_GetError();
    SDL_Log("GPU presenter unavailable: %s", error.c_str());
    *renderer = SDL_CreateRenderer(*window, nullptr);
    if (!*renderer) {
        SDL_DestroyWindow(*window);
        *window = nullptr;
        return false;
    }
    SDL_SetStringProperty(SDL_GetRendererProperties(*renderer), "editor.gpu.error", error.c_str());
    return true;
#else
    return SDL_CreateWindowAndRenderer("Vortex Editor", width, height, flags, window, renderer);
#endif
}

void pollEvents(SDL_Window* window, Workspace& workspace) {
    SDL_Event event;
    const auto id = SDL_GetWindowID(window);
    auto& preview = workspace.play.running()?workspace.play.player:workspace.preview;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_RENDER_DEVICE_RESET && event.render.windowID == id) {
            preview.resetGraphics();
            workspace.author.scene.release();
            workspace.thumbnails.clear();
            workspace.spriteThumbnails.clear();
            workspace.spriteThumbnailRevision = 0;
        }
        if (workspace.author.looking && event.type==SDL_EVENT_MOUSE_MOTION && event.motion.windowID==id) {
            workspace.author.motion.x+=event.motion.xrel;
            workspace.author.motion.y+=event.motion.yrel;
            continue;
        }
        if (preview.captured && event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == id) {
            preview.mouseDelta += event.motion.xrel;
            continue; // Relative look motion must not move ImGui's pointer.
        }
        workspace.view.navigation.observe(event, id);
        ImGui_ImplSDL3_ProcessEvent(&event);
        const bool closing = event.type == SDL_EVENT_QUIT ||
            (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == id);
        const bool lostFocus = (event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
            event.type == SDL_EVENT_WINDOW_HIDDEN || event.type == SDL_EVENT_WINDOW_MINIMIZED) &&
            event.window.windowID == id;
        if (closing || lostFocus) {
            workspace.view.navigation.cancel("window deactivated");
            if (workspace.tools.drag != WallTools::Part::None) workspace.tools.cancel();
            preview.release(window);
            workspace.author.release(window);
            workspace.author.cancel(workspace.tools);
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

    workspace.tools.editor.startAutomatic();
    workspace.tools.setTool(WallTools::Tool::Wall);
    workspace.window = window;
    loadWorkspace(workspace);
#ifdef VORTEX_EDITOR_GPU
    if (const auto* api = vortex::gpu::presenterApi(renderer)) workspace.preview.gpuApi = api;
    else workspace.preview.gpuError = SDL_GetStringProperty(SDL_GetRendererProperties(renderer),
                                                            "editor.gpu.error", "GPU presenter unavailable");
#else
    workspace.preview.gpuError = "Built without Vortex GPU";
#endif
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
    workspace.play.stop(workspace.window);
    workspace.author.release(workspace.window);
    workspace.author.scene.release();
    workspace.preview.doors.closeAudio();
    workspace.preview.release(workspace.window);
    const auto requested = workspace.preview.requested;
    const double body = workspace.preview.bodyHeight, step = workspace.preview.maxStep;
    const double eye = workspace.preview.eyeOffset;
    workspace.preview.resetGraphics();
    workspace.preview = {};
    workspace.preview.requested = requested;
    workspace.preview.bodyHeight = body;
    workspace.preview.maxStep = step;
    workspace.preview.eyeOffset = eye;
    workspace.thumbnails.clear();
    workspace.spriteThumbnails.clear();
    ImGuiIO& io = ImGui::GetIO();
    if (io.BackendRendererUserData) ImGui_ImplSDLRenderer3_Shutdown();
    if (io.BackendPlatformUserData) ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
}
