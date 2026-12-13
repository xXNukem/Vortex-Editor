#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <string>

namespace {
int run(SDL_Window* window, SDL_Renderer* renderer) {
    std::string iniPath;
    if (char* directory = SDL_GetPrefPath("Vortex", "Vortex Editor")) {
        iniPath = std::string(directory) + "workspace.ini";
        SDL_free(directory);
    } else {
        SDL_Log("Preferences unavailable: %s", SDL_GetError());
    }

    Workspace workspace;
    if (!initUI(window, renderer, workspace, iniPath.empty() ? nullptr : iniPath.c_str()))
        return 1;

    if (!SDL_SetRenderVSync(renderer, 1))
        SDL_Log("VSync unavailable: %s", SDL_GetError());
    while (true) {
        pollEvents(window, workspace);
        if (workspace.files.stage() == FileStage::Exit) break;
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
            if (workspace.files.stage() == FileStage::Idle) {
                SDL_Delay(50);
                continue;
            }
            SDL_RestoreWindow(window);
        }

        beginFrame(window, workspace);
        const bool running = drawWorkspace(workspace);
        renderFrame(renderer);
        SDL_RenderPresent(renderer);
        if (!running) break;
    }

    shutdownUI(workspace);
    return 0;
}
} // namespace

int main(int, char**) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL initialization failed: %s", SDL_GetError());
        return 1;
    }

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    int result = 1;
    if (createEditorWindow(&window, &renderer)) {
        result = run(window, renderer);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
    } else {
        SDL_Log("SDL window or renderer creation failed: %s", SDL_GetError());
    }
    SDL_Quit();
    return result;
}
