#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace {
struct Startup {
    std::filesystem::path file;
    bool preview = false, isolated = false;
    vortex::CameraPose pose{};
};

int run(SDL_Window* window, SDL_Renderer* renderer, const Startup& startup) {
    std::string iniPath;
    if (char* directory = startup.isolated ? nullptr : SDL_GetPrefPath("Vortex", "Vortex Editor")) {
        iniPath = std::string(directory) + "workspace.ini";
        SDL_free(directory);
    } else if (!startup.isolated) {
        SDL_Log("Preferences unavailable: %s", SDL_GetError());
    }

    Workspace workspace;
    if (!initUI(window, renderer, workspace, iniPath.empty() ? nullptr : iniPath.c_str()))
        return 1;

    if (!startup.file.empty()) {
        auto& files = workspace.files;
        files.request(FileAction::Open,workspace.tools);
        files.fileChosen(startup.file,workspace.tools);
        auto& preview = workspace.preview;
        if (startup.preview && files.stage() == FileStage::Idle) {
            preview.syncGeometry(workspace.tools.editor);
            preview.active = preview.place(startup.pose);
            workspace.tools.setTool(WallTools::Tool::Select);
            auto& editor = workspace.tools.editor;
            if (preview.active && editor.document().automatic) {
                const auto face = editor.regionAt({startup.pose.x,startup.pose.y});
                if (face) editor.pick({authoring::Kind::Face,face});
            }
        }
    }

    if (!SDL_SetRenderVSync(renderer, 1))
        SDL_Log("VSync unavailable: %s", SDL_GetError());
    bool reportPreview = startup.preview;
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
        if (reportPreview && workspace.preview.active && workspace.preview.texture) {
            const auto& preview = workspace.preview;
            SDL_Log("Preview %s %dx%d at %.3f,%.3f, Z %.3f",
                    preview.usingGpu ? preview.gpuApi.c_str() : "CPU",
                    preview.texture->w,preview.texture->h,preview.camera.x,preview.camera.y,preview.eyeZ());
            reportPreview = false;
        }
        if (!running) break;
    }

    shutdownUI(workspace);
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    Startup startup;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--isolated") startup.isolated = true;
        else if (arg == "--preview" && i+1 < argc) {
            auto& p = startup.pose;
            char tail;
            if (std::sscanf(argv[++i],"%lf,%lf,%lf%c",&p.x,&p.y,&p.angle,&tail) != 3 ||
                !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.angle)) return 2;
            startup.preview = true;
        } else if (startup.file.empty()) startup.file = std::filesystem::u8path(arg);
        else return 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL initialization failed: %s", SDL_GetError());
        return 1;
    }

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    int result = 1;
    if (createEditorWindow(&window, &renderer)) {
        result = run(window, renderer, startup);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
    } else {
        SDL_Log("SDL window or renderer creation failed: %s", SDL_GetError());
    }
    SDL_Quit();
    return result;
}
