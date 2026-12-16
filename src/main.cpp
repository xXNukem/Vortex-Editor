#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <SDL3/SDL_main.h>

#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace {
struct Startup {
    std::filesystem::path file, workspaceDirectory;
    std::string provider, original;
    std::size_t level = 0;
    bool gpu = false, author=false;
    Vec eye{};
    double yaw{},pitch{};
    Point2D floorPoint{};
    bool preview = false, isolated = false, selectDoor = false;
    vortex::CameraPose pose{};
};

int run(SDL_Window* window, SDL_Renderer* renderer, const Startup& startup) {
    std::string iniPath;
    if (!startup.workspaceDirectory.empty()) {
        iniPath = (startup.workspaceDirectory/"workspace.ini").u8string();
    } else if (char* directory = startup.isolated ? nullptr : SDL_GetPrefPath("Vortex", "Vortex Editor")) {
        iniPath = std::string(directory) + "workspace.ini";
        SDL_free(directory);
    } else if (!startup.isolated) {
        SDL_Log("Preferences unavailable: %s", SDL_GetError());
    }

    Workspace workspace;
    if (!initUI(window, renderer, workspace, iniPath.empty() ? nullptr : iniPath.c_str()))
        return 1;

    if (startup.gpu) workspace.preview.selectBackend(Backend::GPU);
    if (!startup.provider.empty()) {
        workspace.files.openGame(startup.provider,startup.original,startup.level,workspace.tools);
        if (workspace.files.stage() == FileStage::Idle)
            SDL_Log("Opened %s level %zu in 2D (presenter %s)",startup.provider.c_str(),startup.level+1,
                    workspace.preview.gpuApi.c_str());
    } else if (!startup.file.empty()) {
        auto& files = workspace.files;
        files.request(FileAction::Open,workspace.tools);
        files.fileChosen(startup.file,workspace.tools);
        auto& preview = workspace.preview;
        if (startup.selectDoor && files.stage() == FileStage::Idle) {
            auto& editor = workspace.tools.editor;
            const auto& drawing = editor.document().automatic;
            if (drawing && !drawing->doors.empty()) {
                workspace.tools.setTool(WallTools::Tool::Select);
                workspace.inspector = workspace.viewport = workspace.view.fitRequested = true;
                const auto& entry = *drawing->doors.begin();
                editor.pick({authoring::Kind::Door,entry.first});
                preview.syncGeometry(editor);
                const auto& line = entry.second.spec.frame;
                const auto center = vortex::segmentPoint(line.a,line.b,.5);
                auto pose = preview.camera;
                pose.angle = std::atan2(center.y-pose.y,center.x-pose.x);
                preview.place(pose);
                SDL_Log("2D door %llu selected. Inspector visible. Presenter %s",
                        static_cast<unsigned long long>(entry.first),
                        preview.gpuApi.empty() ? "SDL" : preview.gpuApi.c_str());
            }
        }
        if (startup.preview && files.stage() == FileStage::Idle) {
            preview.syncGeometry(workspace.tools.editor);
            workspace.play.start(workspace,startup.pose);
            workspace.tools.setTool(WallTools::Tool::Select);
            auto& editor = workspace.tools.editor;
            if (workspace.play.running() && editor.document().automatic) {
                const auto face = editor.regionAt({startup.pose.x,startup.pose.y});
                if (face) editor.pick({authoring::Kind::Face,face});
            }
        }
    }

    bool reportAuthor=startup.author;
    if (startup.author && workspace.files.stage()==FileStage::Idle) {
        auto& e=workspace.tools.editor;
        auto& a=workspace.author;
        workspace.tools.setTool(WallTools::Tool::Select);
        workspace.inspector=workspace.viewport=a.active=true;
        a.document=e.resetRevision();
        a.eye=startup.eye;
        a.yaw=startup.yaw;
        a.pitch=startup.pitch;
        const auto id=e.regionAt(startup.floorPoint);
        if (id) a.choose(workspace.tools,{{SurfaceKind::Floor,id},
                         vortex::spatial::at(startup.floorPoint,e.space(id).floor)},false);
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
        if (reportAuthor && workspace.author.scene.texture && ImGui::GetFrameCount()>=4) {
            const auto& a=workspace.author;
            SDL_Log("3D Author %s %dx%d floor %llu Inspector %s",
                    a.scene.metalOrGpu?workspace.preview.gpuApi.c_str():"CPU",a.scene.texture->w,a.scene.texture->h,
                    static_cast<unsigned long long>(a.selected.id),workspace.inspector?"open":"closed");
            reportAuthor=false;
        }
        if (reportPreview && workspace.play.running() && workspace.play.player.texture) {
            const auto& preview = workspace.play.player;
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
        else if (arg == "--select-door") startup.selectDoor = true;
        else if (arg == "--gpu") startup.gpu = true;
        else if (arg == "--workspace-dir" && i+1 < argc) {
            startup.workspaceDirectory = std::filesystem::u8path(argv[++i]);
            std::error_code error;
            if (!std::filesystem::is_directory(startup.workspaceDirectory,error)) return 2;
        }
        else if (arg == "--game" && i+3 < argc && startup.provider.empty()) {
            startup.provider = argv[++i];
            startup.original = argv[++i];
            std::string number(argv[++i]);
            const auto end = number.data()+number.size();
            const auto parsed = std::from_chars(number.data(),end,startup.level);
            if (parsed.ec != std::errc{} || parsed.ptr != end || !startup.level) return 2;
            --startup.level;
        }
        else if (arg=="--author" && i+1<argc) {
            auto& p=startup.eye;
            auto& q=startup.floorPoint;
            char tail;
            if (std::sscanf(argv[++i],"%lf,%lf,%lf,%lf,%lf,%lf,%lf%c",&p.x,&p.y,&p.z,
                            &startup.yaw,&startup.pitch,&q.x,&q.y,&tail)!=7 ||
                !(std::abs(startup.pitch)<1.57) || !std::isfinite(startup.yaw) ||
                !(vortex::spatial::length(p)<1e10) || !std::isfinite(q.x) || !std::isfinite(q.y)) return 2;
            startup.author=true;
        }
        else if (arg == "--preview" && i+1 < argc) {
            auto& p = startup.pose;
            char tail;
            if (std::sscanf(argv[++i],"%lf,%lf,%lf%c",&p.x,&p.y,&p.angle,&tail) != 3 ||
                !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.angle)) return 2;
            startup.preview = true;
        } else if (startup.file.empty()) startup.file = std::filesystem::u8path(arg);
        else return 2;
    }
    if (!startup.provider.empty() && (!startup.file.empty() || startup.preview)) return 2;
    if (startup.author && (startup.preview || startup.selectDoor)) return 2;
    if (startup.isolated && !startup.workspaceDirectory.empty()) return 2;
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
