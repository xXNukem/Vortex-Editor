#include "appearance.h"
#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_sdl3.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <string>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "Line %d failed: %s\n", __LINE__, #condition); \
    std::exit(1); \
} } while (false)

static void checkLayout() {
    auto* left = ImGui::FindWindowByName("Resources");
    auto* center = ImGui::FindWindowByName("Viewport");
    auto* right = ImGui::FindWindowByName("Inspector");
    CHECK(left && center && right);
    CHECK(left->DockId && center->DockId && right->DockId);
    CHECK(left->Pos.x < center->Pos.x && center->Pos.x < right->Pos.x);
    CHECK(center->Size.x > left->Size.x && center->Size.x > right->Size.x);
}

int main(int, char**) {
    CHECK(uiScale(1, 1, 0) == 1);
    CHECK(uiScale(2, 2, 0) == 1);
    CHECK(uiScale(1.5f, 1, 0) == 1.5f);
    CHECK(uiScale(1.5f, 1, 125) == 1.875f);
    CHECK(uiScale(2, 2, 125) == 1.25f);
    CHECK(uiScale(0, 0, 0) == 1);

    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* window;
    SDL_Renderer* renderer;
    CHECK(SDL_CreateWindowAndRenderer("Editor tests", 960, 600,
        SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer));

    const auto path = std::filesystem::temp_directory_path() /
                      ("vortex-test-" + std::to_string(SDL_GetTicksNS()) + ".ini");
    const auto filename = path.u8string();
    const char* ini = filename.c_str();
    CHECK(SDL_SaveFile(ini, "\n", 1)); // Ignore any legacy working-directory settings.
    Workspace workspace;
    CHECK(initUI(window, renderer, workspace, ini));
    auto frame = [&] {
        beginFrame(window, workspace);
        CHECK(drawWorkspace(workspace));
        renderFrame(renderer);
        CHECK(SDL_RenderPresent(renderer));
    };
    frame();
    frame();
    checkLayout();

    const auto original = ImGui::GetStyle();
    auto* font = ImGui::GetIO().Fonts->Fonts[0];
    for (int zoom : {150, 200, 125, 0, 150, 0}) {
        workspace.zoomPercent = zoom;
        frame();
    }
    const auto& style = ImGui::GetStyle();
    CHECK(style.FontScaleMain == original.FontScaleMain);
    CHECK(style.FramePadding.x == original.FramePadding.x);
    CHECK(style.DockingSeparatorSize == original.DockingSeparatorSize);
    CHECK(ImGui::GetIO().Fonts->Fonts[0] == font);

    int w, h, pw, ph;
    CHECK(SDL_GetWindowSize(window, &w, &h));
    CHECK(SDL_GetWindowSizeInPixels(window, &pw, &ph));
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = SDL_GetWindowID(window);
    event.motion.x = w - 24;
    event.motion.y = h - 24;
    CHECK(ImGui_ImplSDL3_ProcessEvent(&event));
    beginFrame(window, workspace);
    const auto& io = ImGui::GetIO();
    CHECK(io.DisplaySize.x == w && io.DisplaySize.y == h);
    CHECK(std::abs(io.DisplayFramebufferScale.x * w - pw) < 1);
    CHECK(std::abs(io.DisplayFramebufferScale.y * h - ph) < 1);
    CHECK(io.MousePos.x == event.motion.x && io.MousePos.y == event.motion.y);
    CHECK(ImGui::GetFontBaked()->RasterizerDensity == io.DisplayFramebufferScale.x);
    CHECK(drawWorkspace(workspace));
    ImGui::GetForegroundDrawList()->AddRectFilled({io.MousePos.x - 4, io.MousePos.y - 4},
        {io.MousePos.x + 4, io.MousePos.y + 4}, IM_COL32(255, 0, 0, 255));
    renderFrame(renderer);
    SDL_Surface* pixels = SDL_RenderReadPixels(renderer, nullptr);
    CHECK(pixels && pixels->w == pw && pixels->h == ph);
    Uint8 r, g, b, a;
    CHECK(SDL_ReadSurfacePixel(pixels, (w - 24) * pw / w, (h - 24) * ph / h, &r, &g, &b, &a));
    CHECK(r == 255 && g == 0 && b == 0);
    SDL_DestroySurface(pixels);
    CHECK(SDL_RenderPresent(renderer));
    std::printf("SDL %d (%s), ImGui %s, window %dx%d, pixels %dx%d\n",
                SDL_GetVersion(), SDL_GetRendererName(renderer), IMGUI_VERSION, w, h, pw, ph);

    // Combine two tabs, hide a panel, then restart ImGui with the same settings.
    ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(), ImGui::FindWindowByName("Inspector"));
    frame();
    CHECK(ImGui::FindWindowByName("Inspector")->DockId == 0);
    ImGui::DockBuilderDockWindow("Inspector", ImGui::FindWindowByName("Viewport")->DockId);
    workspace.resources = false;
    workspace.zoomPercent = 125;
    frame();
    frame();
    shutdownUI();

    workspace = {};
    CHECK(initUI(window, renderer, workspace, ini));
    frame();
    frame();
    CHECK(!workspace.resources && !ImGui::FindWindowByName("Resources"));
    CHECK(workspace.zoomPercent == 125);
    CHECK(ImGui::GetStyle().FontScaleMain == original.FontScaleMain * 1.25f);
    auto* inspector = ImGui::FindWindowByName("Inspector");
    auto* viewport = ImGui::FindWindowByName("Viewport");
    CHECK(inspector && viewport && viewport->DockId && inspector->DockId == viewport->DockId);
    workspace.resources = true;
    frame();
    CHECK(ImGui::FindWindowByName("Resources")->DockId != 0);
    workspace.inspector = false;
    frame();
    workspace.resetLayout = true;
    frame();
    frame();
    checkLayout();
    CHECK(workspace.inspector && workspace.zoomPercent == 125);
    SDL_Event close{};
    close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    close.window.windowID = SDL_GetWindowID(window);
    CHECK(SDL_PushEvent(&close));
    CHECK(!pollEvents(window));
    shutdownUI();
    CHECK(SDL_RemovePath(ini));
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
