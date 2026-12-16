#include "game.h"
#include "document.h"
#include "picking.h"
#include "workspace.h"
#include "ui.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <vortex/core/geometry/segment.h>

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;
void check(bool result,const char* message) {
    if (!result) throw std::runtime_error(std::string(message) + " " + SDL_GetError());
}
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}

void capture(SDL_Renderer* renderer,const fs::path& path,const SDL_Rect* rectangle = nullptr) {
    std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> image(
        SDL_RenderReadPixels(renderer,rectangle),SDL_DestroySurface);
    check(image && SDL_SavePNG(image.get(),path.u8string().c_str()),"capture");
}

void edits(WallEditor& editor,const fs::path& folder,vortex::CameraPose pose) {
    const auto& doc = editor.document();
    const auto& net = *doc.automatic->network;
    const auto& data = *doc.game;
    check(!net.edges.empty() && !doc.sprites.empty(),"no editable geometry");
    auto edge = net.edges.front();
    double closest = 1e9;
    const Point2D camera{pose.x,pose.y}, forward{std::cos(pose.angle),std::sin(pose.angle)};
    for (auto e : net.edges) {
        const auto& panels = doc.automatic->vertical->panels;
        if (!panels.count(e.id)) continue;
        if (!panels.count(edge.id)) edge = e;
        if (!panels.at(e.id).active) continue;
        const auto hit = vortex::raySegmentDistance(net.vertices.at(e.a),net.vertices.at(e.b),camera,forward,closest);
        if (hit && *hit > 0) { edge = e; closest = *hit; }
    }
    const auto mid = vortex::segmentPoint(net.vertices.at(edge.a),net.vertices.at(edge.b),.5);
    const auto count = net.edges.size();
    auto start = Clock::now();
    check(editor.author(authoring::Split{edge.id,mid}),"split");
    check(doc.automatic->network->edges.size() == count+1,"not split");
    std::cout << " split=" << elapsed(start);
    editor.undo();
    check(!editor.dirty(),"undo split");
    editor.redo();
    if (!doc.automatic->doors.empty()) {
        auto [key,door] = *doc.automatic->doors.begin();
        door.spec.thickness = 2.5;
        door.spec.drive.initial = .45;
        door.spec.drive.maximum = 1;
        door.mirror = !door.mirror;
        check(editor.author(authoring::EditDoor{key,door}),"edit door");
    }
    if (!doc.materials.empty() && doc.automatic->vertical->panels.at(edge.id).active) {
        auto mat = doc.materials.rbegin()->first;
        if (doc.automatic->vertical->panels.at(edge.id).material == mat) mat = 0;
        check(editor.author(authoring::PaintSide{edge.id,false,mat}),"paint side");
        check(editor.author(authoring::PaintSide{edge.id,true,mat}),"paint back");
    }
    auto sprite = doc.sprites.begin()->second;
    for (const auto& entry : doc.sprites)
        if (entry.second.resource != UINT16_MAX) { sprite = entry.second; break; }
    editor.selectSprite(sprite.id);
    auto copy = sprite;
    copy.position.x += .25;
    if (sprite.resource != UINT16_MAX) {
        const double distance = std::min(closest*.55,64.);
        copy.position = {pose.x+distance*forward.x,pose.y+distance*forward.y};
        copy.height = distance*.38;
        copy.z = 24;
    }
    check(editor.previewSprite(copy),"move");
    editor.commit();
    if (!data.source.entities.empty()) check(editor.setGameField({"Entity",0,0},.123),"property");
    if (!doc.automatic->faces.empty()) {
        const auto here = editor.regionAt(camera);
        const auto id = here ? here : doc.automatic->faces.begin()->first;
        auto z = editor.space(id);
        z.ceiling += 16;
        check(editor.author(authoring::SetSpace{id,z}),"raise");
    }
    const auto file = folder/"edited.velevel";
    saveDocument(file,editor);
    const auto edited = readDocument(file);
    check(*doc.automatic == *edited.automatic && doc.sprites == edited.sprites &&
        doc.edits == edited.edits && edited.game && editor.dirty(),"lost edits");
    while (editor.canUndo()) editor.undo();
    check(!editor.dirty(),"history did not return to import");
    while (editor.canRedo()) editor.redo();
    check(editor.dirty(),"redo");
}

void exercise(SDL_Window* window,SDL_Renderer* renderer,Workspace& ws,char** argv,std::size_t n) {
    const auto dir = fs::u8path(argv[3])/argv[1];
    fs::create_directories(dir);
    auto& editor = ws.tools.editor;
    auto& preview = ws.preview;
    ws.files.openGame(argv[1],argv[2],n,ws.tools);
    check(ws.files.stage() == FileStage::Idle && editor.document().game,"open game");
    std::cout << argv[1] << " level=" << n+1 << " api=" << preview.gpuApi << std::endl;
    auto frame = [&] {
        pollEvents(window,ws);
        beginFrame(window,ws);
        check(drawWorkspace(ws),"draw workspace");
        renderFrame(renderer);
    };
    for (int i = 0; i < 6; ++i) {
        frame();
        if (i == 5) capture(renderer,dir/"map.png");
        check(SDL_RenderPresent(renderer),"map present");
    }
    check(!preview.active && !editor.dirty(),"initial map");
    ws.tools.settingsOpen = true;
    frame();
    SDL_RenderPresent(renderer);
    frame();
    capture(renderer,dir/"grid.png");
    SDL_RenderPresent(renderer);
    ws.tools.settingsOpen = false;
    ws.tools.defaults.origin = {3.17,-98.000000000002};
    ws.tools.defaults.radius = 11;
    const auto preset = ws.tools.defaults;
    const std::string ini = ImGui::SaveIniSettingsToMemory();
    ws.tools.defaults = {};
    ImGui::LoadIniSettingsFromMemory(ini.data(),ini.size());
    check(ws.tools.defaults == preset && !editor.dirty(),"user grid preferences");
    check(ini.find(std::string("Game.")+argv[1]+"="+argv[2]) != ini.npos,"path settings");
    std::vector<double> mapUpdates;
    auto start = Clock::now();
    for (int i = 0; i < 25; ++i) {
        const auto begin = Clock::now();
        ws.view.pan({1,1});
        frame();
        mapUpdates.push_back(elapsed(begin));
        check(SDL_RenderPresent(renderer),"pan present");
    }
    std::cout << " map=" << elapsed(start)/25;
    std::sort(mapUpdates.begin(),mapUpdates.end());
    std::cout << " mapUpdate=" << mapUpdates[12] << " mapP95=" << mapUpdates[23];
    start = Clock::now();
    for (int i = 0; i < 100; ++i)
        (void)hitAt(ws.view,ws.tools,{float(200+i*5),float(200+i)},preview);
    std::cout << " pick=" << elapsed(start)/100;
    const auto built = ws.tools.index.builds();
    start = Clock::now();
    for (int i = 0; i < 1000; ++i)
        (void)targetAt(ws.view,ws.tools,{float(200+i%500),float(200+i%260)},true);
    std::cout << " snap=" << elapsed(start)/1000 << " builds=" << built;
    check(built && ws.tools.index.builds() == built,"snap index rebuilt during queries");
    const auto origin = preview.camera;
    std::cout << " camera=" << origin.x << "," << origin.y << "," << origin.angle << "," << preview.eyeZ()
              << " overlaps=" << preview.overlaps({origin.x,origin.y}) << std::endl;
    auto view = origin;
    const auto draw = [&](bool gpu,const char* label,int frames) {
        preview.selectBackend(gpu ? Backend::GPU : Backend::CPU);
        preview.camera = view;
        SDL_SetRenderScale(renderer,1,1);
        const SDL_Rect region{0,0,768,432};
        const SDL_FRect destination{0,0,float(region.w),float(region.h)};
        std::vector<double> times, updates;
        for (int frameIndex = -1; frameIndex < frames; ++frameIndex) {
            start = Clock::now();
            check(preview.update(editor,renderer,region.w,region.h),"preview");
            if (frameIndex >= 0) updates.push_back(elapsed(start));
            check(preview.usingGpu == gpu,"unexpected backend");
            check(SDL_RenderClear(renderer) && SDL_RenderTexture(renderer,preview.texture.get(),nullptr,&destination),"submit");
            if (frameIndex < 0) capture(renderer,dir/(std::string(label)+".png"),&region);
            check(SDL_RenderPresent(renderer),"preview present");
            if (frameIndex >= 0) times.push_back(elapsed(start));
            preview.camera.angle += .006;
        }
        std::sort(times.begin(),times.end());
        std::sort(updates.begin(),updates.end());
        std::cout << " " << label << "=" << times[frames/2] << " p95=" << times[frames*95/100]
                  << " update=" << updates[frames/2] << std::endl;
    };
    draw(false,"cpu",30);
#ifdef VORTEX_EDITOR_GPU
    draw(true,"gpu",30);
#endif
    ws.author.active=true;
    for (auto gpu:{false,true}) {
#ifndef VORTEX_EDITOR_GPU
        if (gpu) continue;
#endif
        preview.selectBackend(gpu?Backend::GPU:Backend::CPU);
        auto& a=ws.author;
        a.document=editor.resetRevision();
        a.eye={origin.x,origin.y,preview.eyeZ()};
        a.yaw=origin.angle;
        std::vector<double> processing,wall;
        const int count=gpu?40:20;
        for (int i=-2;i<count;++i) {
            a.yaw+=.002;
            start=Clock::now();
            frame();
            if (i>=0) processing.push_back(elapsed(start));
            if (i==-1) capture(renderer,dir/(gpu?"author-gpu.png":"author-cpu.png"));
            check(a.scene.texture && a.scene.metalOrGpu==gpu,"author backend");
            check(SDL_RenderPresent(renderer),"author presentation");
            if (i>=0) wall.push_back(elapsed(start));
        }
        std::sort(processing.begin(),processing.end());
        std::sort(wall.begin(),wall.end());
        std::cout<<" author-"<<(gpu?"gpu":"cpu")<<"="<<wall[count/2]<<" update="<<processing[count/2]
                 <<" p95="<<wall[count*95/100]<<" builds="<<a.scene.geometry<<std::endl;
        a.yaw=origin.angle;
    }
    ws.author.active=false;
    preview.active = true;
    std::vector<double> times;
    for (int i = -2; i < 20; ++i) {
        preview.camera.angle += .006;
        start = Clock::now();
        frame();
        check(bool(preview.texture),"native preview");
#ifdef VORTEX_EDITOR_GPU
        check(preview.usingGpu,"native GPU fallback");
#endif
        if (i == -1) capture(renderer,dir/"workspace.png");
        check(SDL_RenderPresent(renderer),"native present");
        if (i >= 0) times.push_back(elapsed(start));
    }
    preview.active = false;
    std::sort(times.begin(),times.end());
    std::cout << " native=" << preview.texture->w << "x" << preview.texture->h
              << " wall=" << times[10] << " p95=" << times[19] << std::endl;
    // Inspect an original mechanism independently of spawn visibility.
    const auto& doors = editor.document().automatic->doors;
    for (const auto& entry : doors) {
        const auto id = entry.first;
        const auto& d = entry.second.spec;
        const auto mid = vortex::segmentPoint(d.frame.a,d.frame.b,.5);
        const auto angle = std::atan2(d.frame.b.y-d.frame.a.y,d.frame.b.x-d.frame.a.x)+vortex::math::pi/2;
        const auto offset = std::min(48.,d.width()*.6);
        view = {mid.x-offset*std::cos(angle),mid.y-offset*std::sin(angle),angle};
        if (preview.overlaps({view.x,view.y}) && doors.size() > 1) continue;
        check(editor.pick({authoring::Kind::Door,id}),"door selection");
        preview.doors.reset(id);
        draw(false,"door-cpu",3);
#ifdef VORTEX_EDITOR_GPU
        draw(true,"door-gpu",3);
#endif
        preview.doors.grant = true;
        check(preview.doors.command(id,vortex::world::Order::open),"door activation");
        preview.doors.tick(editor,preview,.45/d.drive.openingRate);
        draw(false,"moving-cpu",3);
#ifdef VORTEX_EDITOR_GPU
        draw(true,"moving-gpu",3);
#endif
        preview.doors.reset(id);
        preview.doors.grant = false;
        view = origin;
        break;
    }
    check(doors.empty() || editor.selection().kind == authoring::Kind::Door,"no door camera");
    edits(editor,dir,origin);
    draw(false,"edited-cpu",3);
#ifdef VORTEX_EDITOR_GPU
    draw(true,"edited-gpu",3);
#endif
    while (editor.canUndo()) editor.undo();
    preview.camera = origin;
    preview.navigate(editor,1,0,.08);
    check(!editor.dirty(),"navigation changed level");
    ws.files.request(FileAction::Game,ws.tools);
    for (int i = 0; i < 40; ++i) {
        frame();
        if (i == 39) capture(renderer,dir/"browser.png");
        SDL_RenderPresent(renderer);
    }
    check(ws.files.stage() == FileStage::Game,"browser");
}
}

int main(int argc,char** argv) {
    if (argc < 4 || !SDL_Init(SDL_INIT_VIDEO)) return 2;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    Workspace workspace;
    if (!createEditorWindow(&window,&renderer) || !initUI(window,renderer,workspace,nullptr)) return 2;
    SDL_SetRenderVSync(renderer,0);
    int status = 0;
    try {
        exercise(window,renderer,workspace,argv,argc > 4 ? std::stoul(argv[4])-1 : 0);
    } catch (const std::exception& e) {
        std::cerr << "FAIL " << e.what() << std::endl;
        status = 1;
    }
    shutdownUI(workspace);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
