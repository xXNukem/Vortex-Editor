#include "workspace.h"
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <fstream>
#include <stdexcept>

namespace fs=std::filesystem;
namespace vw=vortex::world;
fs::path prepareTrial(const Workspace&,vw::Trial&,std::optional<vortex::CameraPose>);

bool PlaySession::start(Workspace& w,std::optional<vortex::CameraPose> here) {
    stop(w.window);
    error.clear();
    w.author.release(w.window);
    w.author.cancel(w.tools);
    w.view.navigation.cancel("Play");
    w.preview.release(w.window);
    if (!here && fromCamera) {
        if (w.author.active) here=vortex::CameraPose{w.author.eye.x,w.author.eye.y,w.author.yaw};
        else here=w.preview.camera;
    }
    origin=here;
    try {
        snapshot=std::make_unique<WallEditor>();
        snapshot->reset(w.tools.editor.document());
        if (native) {
            vw::Trial trial;
            auto executable=prepareTrial(w,trial,here);
            // A packaged workspace may carry the provider's game alongside the
            // editor. Resolve only the executable named by the linked provider.
            if (!executable.empty() && SDL_GetBasePath()) {
                const auto local=fs::u8path(SDL_GetBasePath())/"runtimes"/executable.filename();
                if (fs::is_regular_file(local)) executable=local;
            }
            if (executable.empty() || !fs::is_regular_file(executable))
                throw std::runtime_error("No native executable registered by this source");
            const auto unique=fs::temp_directory_path()/("VortexPlay-"+std::to_string(SDL_GetTicksNS()));
            if (!fs::create_directory(unique)) throw std::runtime_error("Cannot create isolated session");
            folder=unique;
            trial.write(folder/"input");
            const auto app=executable.u8string(),path=folder.u8string();
            const char* args[]={app.c_str(),"--vortex-play",path.c_str(),nullptr};
            process=SDL_CreateProcess(args,false);
            if (!process) throw std::runtime_error(SDL_GetError());
        } else {
            auto& base=w.preview;
            player.active=true;
            player.requested=base.requested;
            player.gpuApi=base.gpuApi;
            player.slide=base.slide;
            player.collision=base.collision;
            player.walkSpeed=base.walkSpeed;
            player.bodyHeight=base.bodyHeight;
            player.eyeOffset=base.eyeOffset;
            player.maxStep=base.maxStep;
            player.gravity=true;
            player.syncGeometry(*snapshot);
            player.doors.grant=base.doors.grant;
            player.resetCamera(snapshot->document());
            const auto& doc=snapshot->document();
            if (!here && doc.game && doc.game->source.presentation.start!=vw::none) {
                const auto it=doc.sprites.find(doc.game->source.presentation.start+1);
                if (it!=doc.sprites.end()) here=vortex::CameraPose{it->second.position.x,it->second.position.y,player.camera.angle};
            }
            if (!here && !doc.game) here=base.camera;
            if (here && !player.place(*here))
                throw std::runtime_error("Player does not fit here. Choose a clear floor or adjust the player dimensions.");
        }
        return true;
    } catch (const std::exception& e) {
        error=e.what();
        stop(w.window);
        return false;
    }
}
void PlaySession::pause(SDL_Window* window) {
    player.release(window);
    paused=!paused;
    if (process) {
        std::error_code ec;
        if (paused) std::ofstream(folder/"pause").put('1');
        else fs::remove(folder/"pause",ec);
    }
}
void PlaySession::stop(SDL_Window* window) {
    if (process) {
        std::ofstream(folder/"stop").put('1');
        int code{};
        for (int i=0;i<80 && !SDL_WaitProcess(process,false,&code);++i) SDL_Delay(5);
        if (!SDL_WaitProcess(process,false,&code)) SDL_KillProcess(process,true);
        SDL_DestroyProcess(process);
        process=nullptr;
    }
    if (!folder.empty()) {
        std::error_code ec;
        for (const auto* name:{"input","pause","stop","status","frame.bmp","settings.cfg"}) fs::remove(folder/name,ec);
        fs::remove(folder,ec);
        folder.clear();
    }
    paused=false;
    player.release(window);
    player.resetGraphics();
    player={};
    snapshot.reset();
}
void PlaySession::toolbar(Workspace& w) {
    ImGui::BeginDisabled(running());
    ImGui::PushStyleColor(ImGuiCol_Button,IM_COL32(29,114,82,255));
    if (ImGui::Button("Play")) start(w);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ImGui::ArrowButton("##origin",ImGuiDir_Down)) ImGui::OpenPopup("Launch");
    if (ImGui::BeginPopup("Launch")) {
        ImGui::RadioButton("Vortex Preview",!native);
        if (ImGui::IsItemClicked()) native=false;
        ImGui::BeginDisabled(!w.tools.editor.document().game);
        if (ImGui::RadioButton("Game Runtime",native)) native=true;
        ImGui::EndDisabled();
        ImGui::Separator();
        if (ImGui::RadioButton("From Player Start",!fromCamera)) fromCamera=false;
        if (ImGui::RadioButton("From Editor Camera",fromCamera)) fromCamera=true;
        auto& p=w.preview;
        bool changed=ImGui::Checkbox("Collision",&p.collision);
        changed|=ImGui::SliderFloat("Player speed",&p.walkSpeed,1,512,"%.1f",ImGuiSliderFlags_AlwaysClamp);
        const double low=.01,high=4096;
        changed|=ImGui::DragScalar("Radius",ImGuiDataType_Double,&p.slide.radius,.25f,&low,&high,
                                  "%.2f",ImGuiSliderFlags_AlwaysClamp);
        p.navigationMenu();
        if (changed) ImGui::MarkIniSettingsDirty();
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!running());
    if (ImGui::Button(paused?"Resume":"Pause")) pause(w.window);
    ImGui::SameLine();
    if (ImGui::Button("Restart")) start(w,origin);
    ImGui::SameLine();
    if (ImGui::Button("Stop")) stop(w.window);
    ImGui::EndDisabled();
    if (running()) { ImGui::SameLine(); ImGui::TextDisabled("%s",native?"Game Runtime":"Vortex Preview"); }
}
void PlaySession::draw(Workspace& w,bool allow) {
    if (process) {
        ImGui::TextWrapped("Game Runtime in separate window. Return here for Pause, Restart or Stop.");
        int code{};
        if (SDL_WaitProcess(process,false,&code)) {
            std::ifstream in(folder/"status");
            std::string result;
            std::getline(in,result);
            if (code) error=result.empty()?"Game Runtime stopped before initialization":result;
            stop(w.window);
        }
        return;
    }
    if (!paused) {
        const auto dt=std::min(.1,double(ImGui::GetIO().DeltaTime));
        player.settle(dt);
        player.doors.tick(*snapshot,player,dt);
    }
    drawPreview(player,*snapshot,w.window,allow && !paused);
}
