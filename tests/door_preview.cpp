#include "document.h"
#include "picking.h"
#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
void check(bool result,const char* name) {
    if (!result) throw std::runtime_error(std::string(name)+" "+SDL_GetError());
}
using Image = std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
Image capture(SDL_Renderer* renderer,const fs::path& out,const std::string& name,SDL_Rect* area = nullptr) {
    Image surface{SDL_RenderReadPixels(renderer,area),SDL_DestroySurface};
    check(bool(surface),"read");
    if (!out.empty()) check(SDL_SavePNG(surface.get(),(out/(name+".png")).u8string().c_str()),"save");
    return surface;
}
std::size_t differences(SDL_Surface* a,SDL_Surface* b) {
    std::size_t n = 0;
    check(a->format == b->format && a->w == b->w && a->h == b->h && SDL_BYTESPERPIXEL(a->format) == 4,"format");
    for (int y = 0; y < a->h; ++y) {
        const auto row = [y](SDL_Surface* s) {
            return reinterpret_cast<const Uint32*>(static_cast<Uint8*>(s->pixels)+s->pitch*y);
        };
        for (int x = 0; x < a->w; ++x) n += row(a)[x] != row(b)[x];
    }
    return n;
}
void exercise(SDL_Window* window,SDL_Renderer* renderer,Workspace& ws,const fs::path& example,
              bool gpu,const fs::path& out) {
    auto& p = ws.preview;
    auto& editor = ws.tools.editor;
    auto& player = p.doors;
    openDocument(example,editor);
    const auto& doors = editor.document().automatic->doors;
    check(doors.size() == 6,"door count");
    ws.view.fitRequested = true;
    ws.tools.setTool(WallTools::Tool::Select);
    check(editor.pick({authoring::Kind::Door,doors.begin()->first}),"selection");
    std::cout << "Device " << (gpu ? p.gpuApi : "CPU") << std::endl;
    auto frame = [&] {
        pollEvents(window,ws);
        beginFrame(window,ws);
        check(drawWorkspace(ws),"draw");
        renderFrame(renderer);
    };
    for (int i = 0; i < 6; ++i) {
        frame();
        if (i == 5) {
            check(editor.selection().kind == authoring::Kind::Door && ws.inspector,"inspector");
            capture(renderer,out,"plan");
            const auto v = ws.view.worldToScreen({0,72});
            const auto hit = hitAt(ws.view,ws.tools,{float(v.x),float(v.y)},p);
            check(hit.pick.kind == authoring::Kind::Door,"picking");
        }
        check(SDL_RenderPresent(renderer),"present");
    }
    SDL_SetRenderScale(renderer,1,1);
    SDL_Rect area{0,0,800,450};
    const SDL_FRect target{0,0,float(area.w),float(area.h)};
    const auto render = [&](bool metal) {
        check(p.update(editor,renderer,area.w,area.h),"render");
        check(p.usingGpu == metal,"wrong backend");
        check(SDL_RenderClear(renderer) && SDL_RenderTexture(renderer,p.texture.get(),nullptr,&target),"submit");
    };
    const auto image = [&](bool metal,const std::string& name) {
        p.selectBackend(metal ? Backend::GPU : Backend::CPU);
        render(metal);
        auto result = capture(renderer,out,name+(metal ? "-gpu" : "-cpu"),&area);
        check(SDL_RenderPresent(renderer),"present");
        return result;
    };
    for (const auto& [id,door] : doors) {
        const auto line = door.spec.frame;
        const auto mid = vortex::segmentPoint(line.a,line.b,.5);
        check(p.place({mid.x,0,std::copysign(vortex::math::pi/2,mid.y)}),"placement");
        Image closed{nullptr,SDL_DestroySurface};
        const auto key = std::to_string(id);
        for (int t : {0,47,100}) {
            player.scrub(id,t/100.);
            const auto name = key+"-"+std::to_string(t);
            auto cpu = image(false,name);
            if (gpu) {
                auto hardware = image(true,name);
                const auto n = differences(cpu.get(),hardware.get());
                std::cout << name << " delta=" << n << std::endl;
                // Detect missing faces or systematic depth/UV discrepancies.
                check(n < 360,"backend mismatch");
            }
            if (!t) closed = std::move(cpu);
            else check(differences(closed.get(),cpu.get()) > 1000,"no visible motion");
        }
        player.reset(id);
    }
    const auto id = doors.begin()->first;
    check(p.place({0,0,vortex::math::pi/2}),"entry");
    for (bool hardware : {false,true}) {
        if (hardware && !gpu) continue;
        p.selectBackend(hardware ? Backend::GPU : Backend::CPU);
        std::vector<double> samples;
        for (int i = -4; i < 60; ++i) {
            const auto start = Clock::now();
            player.scrub(id,(i+4)/64.);
            render(hardware);
            const auto ms = std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            if (i >= 0) samples.push_back(ms);
            check(SDL_RenderPresent(renderer),"present");
        }
        std::sort(samples.begin(),samples.end());
        std::cout << (hardware ? "GPU" : "CPU") << " moving 800x450 submit ms median=" << samples[30]
                  << " p95=" << samples[57] << std::endl;
    }
    player.scrub(id,.52);
    p.active = true;
    std::vector<double> native;
    for (int i = 0; i < 70; ++i) {
        const auto start = Clock::now();
        player.scrub(id,i == 69 ? .52 : i/130.);
        frame();
        check(p.usingGpu == gpu,"unexpected native fallback");
        if (i == 69) capture(renderer,out,"inspector");
        check(SDL_RenderPresent(renderer),"present");
        if (i >= 8 && i < 68)
            native.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
    }
    std::sort(native.begin(),native.end());
    std::cout << "Workspace moving " << p.texture->w << "x" << p.texture->h << " present ms median="
              << native[30] << " p95=" << native[57] << std::endl;
    check(!editor.dirty(),"preview modified document");
}
}

int main(int argc,char** argv) {
    if (argc < 2 || !SDL_Init(SDL_INIT_VIDEO)) return 2;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    Workspace ws;
    if (!createEditorWindow(&window,&renderer) || !initUI(window,renderer,ws,nullptr)) return 2;
    SDL_SetRenderVSync(renderer,0);
    int status = 0;
    try {
        fs::path out;
        if (argc > 3) { out = fs::u8path(argv[3]); fs::create_directories(out); }
        exercise(window,renderer,ws,fs::u8path(argv[1]),argc > 2 && std::string(argv[2]) == "--gpu",out);
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        status = 1;
    }
    shutdownUI(ws);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
