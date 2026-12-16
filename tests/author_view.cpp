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

void generate(const fs::path& out) {
    using namespace authoring;
    auto art=readDocument(out.parent_path().parent_path()/"VE-016"/"VerticalShowcase.velevel");
    WallEditor editor;
    editor.startAutomatic();
    auto level=editor.document();
    level.materials=art.materials;
    level.spriteResources=art.spriteResources;
    editor.reset(std::move(level));
    auto add=[&](Point2D a,Point2D b,std::optional<std::uint16_t> material) {
        check(editor.author(Add{a,b,material}),"stroke");
    };
    const std::vector<Point2D> ring={{-240,-160},{180,-160},{240,-100},{240,100},{180,160},{-240,160}};
    for (std::size_t i=0;i<ring.size();++i) add(ring[i],ring[(i+1)%ring.size()],i%2?1:2);
    auto parent=editor.regionAt({0,0});
    check(editor.author(SetSpace{parent,{0,112}}),"hall height");
    check(editor.author(Paint{parent,{3,{}},{4,{}}}),"hall paint");
    const auto box=[&](double x,double y,double dx,double dy,double z,std::uint16_t mat) {
        add({x,y},{x+dx,y},{});
        add({x+dx,y},{x+dx,y+dy},{});
        add({x+dx,y+dy},{x,y+dy},{});
        add({x,y+dy},{x,y},{});
        const auto id=editor.regionAt({x+1,y+1});
        check(editor.author(SetSpace{id,{z,112}}),"box Z");
        check(editor.author(Paint{id,{mat,{}},{4,{}}}),"box paint");
        check(editor.author(PaintTrim{id,Finish::Lower,8}),"trim");
    };
    box(-48,-127,116,56,-28,6);
    box(-132,75,82,56,16,5);
    Door door;
    door.materials={11,2,8,8,8};
    door.spec.thickness=5;
    door.spec.top=84;
    door.spec.motion=vortex::world::Motion::splitHorizontal;
    add({-198,65},{-240,65},1);
    add({-138,65},{130,65},1);
    check(editor.author(Add{{-198,65},{-138,65},11,0,0,door}),"door");
    door.spec.motion=vortex::world::Motion::hinge;
    door.materials[0]=8;
    check(editor.author(Add{{130,65},{202,65},8,0,0,door}),"hinge");
    editor.activeSprite=1;
    check(editor.createSprite({-82,88}),"lamp");
    editor.activeSprite=2;
    for (auto x:{-72.,108.}) for (auto y:{-44.,44.}) check(editor.createSprite({x,y}),"marker");
    StairFlight stairs;
    stairs.start={-54,0};
    stairs.count=7;
    stairs.run=22;
    stairs.width=68;
    stairs.tread=5;
    stairs.riser=8;
    std::string message;
    parent=editor.regionAt({0,0});
    const auto before=editor.document().automatic;
    if (!stairs.generate(editor,parent,message)) throw std::runtime_error(message);
    const auto after=editor.document().automatic;
    editor.undo();
    check(editor.document().automatic==before,"atomic stairs undo");
    editor.redo();
    check(editor.document().automatic==after,"atomic stairs redo");
    box(100,-55,78,110,42,5);
    fs::create_directories(out.parent_path());
    writeDocument(out,editor.document());
}

void exercise(SDL_Window* window,SDL_Renderer* renderer,Workspace& ws,const fs::path& example,
              bool gpu,const fs::path& out) {
    auto& e=ws.tools.editor;
    auto& a=ws.author;
    openDocument(example,e);
    const auto start=e.document().automatic;
    const auto id=e.regionAt({1,0});
    check(e.space(id).floor==18,"third step");
    ws.tools.setTool(WallTools::Tool::Select);
    ws.preview.selectBackend(Backend::CPU);
    a.active=true;
    const auto frame=[&](bool save,const char* name) {
        pollEvents(window,ws);
        beginFrame(window,ws);
        check(drawWorkspace(ws),"draw");
        renderFrame(renderer);
        if (save && !out.empty()) capture(renderer,out,name);
        check(SDL_RenderPresent(renderer),"present");
    };
    frame(false,"");
    a.eye={-136,-91,64}; a.yaw=.59; a.pitch=-.27;
    a.choose(ws.tools,{{SurfaceKind::Floor,id},{1,0,18}},false);
    frame(false,"");
    frame(true,"author-cpu");
    if (gpu) ws.preview.selectBackend(Backend::GPU);
    frame(true,"author-gpu");
    if (gpu && !a.scene.metalOrGpu) throw std::runtime_error("GPU error "+a.scene.error);
    const auto builds=a.scene.geometry;
    const Lens camera(a.eye,a.yaw,a.pitch,801,501,400);
    const auto t=Clock::now();
    for (int i=0;i<500;++i) {
        a.scene.trace(camera,{400.5+i%3,250.5});
        check(!a.scene.hits.empty(),"pick");
    }
    const auto us=std::chrono::duration<double,std::micro>(Clock::now()-t).count()/500;
    const auto begin=Clock::now();
    for (int i=0;i<24;++i) { a.yaw+=.0002; frame(false,""); }
    std::cout<<"render "<<(a.scene.metalOrGpu?ws.preview.gpuApi:"CPU")<<" "<<a.scene.texture->w<<"x"
             <<a.scene.texture->h<<" pick_us="<<us<<" frame_ms="<<
        std::chrono::duration<double,std::milli>(Clock::now()-begin).count()/24<<std::endl;
    check(a.scene.geometry==builds,"static cache");
    // Use real projected points to exercise surface selection, relative drag,
    // a discarded draft, a multi-plane transaction and independent view state.
    const auto floor=[&](Point2D p){
        auto key=e.regionAt(p);
        return Aim{{SurfaceKind::Floor,key},vortex::spatial::at(p,e.space(key).floor),120};
    };
    const auto third=floor({1,0}),fourth=floor({23,0});
    const auto planePoint=camera.project(third.point);
    a.scene.trace(camera,planePoint.xy());
    check(!a.scene.hits.empty() && a.scene.hits.front().surface==third.surface,"visible tread");
    a.choose(ws.tools,third,false);
    a.grab=third;
    a.handle=0;
    a.dragging=true;
    a.anchor=planePoint.xy();
    a.mouse={a.anchor.x,a.anchor.y-34};
    ws.tools.grid.relative=true;
    a.move(ws.tools,camera);
    check(a.draft && !a.invalid && a.draft->space(id).floor>18 && !e.dirty(),"height draft");
    a.cancel(ws.tools);
    check(!a.draft && e.document().automatic==start,"cancel draft");
    a.choose(ws.tools,fourth,true);
    check(ws.tools.planes.size()==2 && a.height(ws.tools,a.selected,2),"group lift");
    check(e.space(id).floor==20 && e.space(fourth.surface.id).floor==26,"group separation");
    e.undo();
    check(e.document().automatic==start && !e.dirty(),"group undo");
    a.choose(ws.tools,fourth,true);
    check(ws.tools.planes.size()==1,"group toggle");
    a.choose(ws.tools,third,false);
    a.copy(ws.tools);
    a.hover=fourth;
    a.paste(ws.tools,fourth.point);
    check(e.space(fourth.surface.id).floor==18,"paste finish and Z");
    e.undo();
    const auto platform=floor({-91,103});
    a.choose(ws.tools,platform,false);
    a.copy(ws.tools);
    check(a.placeIsland(e,{-150,-60}),"copy island");
    check(e.space(e.regionAt({-150,-60})).floor==16,"island space");
    e.undo();
    check(a.placeIsland(e,{},true),"erase island");
    check(e.space(e.regionAt({-91,103})).floor==0,"restore parent");
    e.undo();
    check(e.document().automatic==start && !e.dirty(),"island undo");
    StairFlight test;
    test.start={-205,-55};
    test.run=15;
    test.width=24;
    test.descending=true;
    std::string warning;
    const auto hall=e.regionAt(test.start);
    check(test.generate(e,hall,warning),"descending stairs");
    check(e.space(e.regionAt({-204,-55})).floor==-6,"descending step");
    check(!test.generate(e,hall,warning),"reject overlap");
    e.undo();
    check(e.document().automatic==start && !e.dirty(),"stairs undo");
    a.choose(ws.tools,third,false);
    check(!a.height(ws.tools,a.selected,1000),"reject inversion");
    check(a.height(ws.tools,a.selected,4),"raise");
    const auto edited=e.document().automatic;
    check(e.space(id).floor==22 && e.dirty(),"change");
    check(ws.play.start(ws,vortex::CameraPose{-132,-90,0}),"preview");
    frame(true,"play");
    check(ws.play.snapshot->space(id).floor==22,"unsaved level");
    ws.play.player.lift=6;
    ws.play.pause(window);
    frame(false,"");
    check(ws.play.player.lift==6,"pause settling");
    ws.play.player.settle(.1);
    check(ws.play.player.lift<6,"gravity");
    ws.play.pause(window);
    check(ws.play.start(ws,ws.play.origin),"restart");
    ws.play.stop(window);
    check(e.document().automatic==edited && a.active && e.selection().id==id,"restore");
    e.undo();
    check(e.document().automatic==start && !e.dirty(),"undo");
    e.redo();
    check(e.document().automatic==edited,"redo");
    check(a.paint(ws.tools,a.selected,3),"paint");
    e.undo();
    check(!a.height(ws.tools,a.selected,-2e6),"reject range");
    frame(false,"");
    // Run the canvas with deterministic ImGui input even without physical
    // window focus. Only the platform focus gate lives outside this path.
    auto& io=ImGui::GetIO();
    const auto canvas=[&](bool enabled=true) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({40,40});
        ImGui::SetNextWindowSize({540,410});
        ImGui::Begin("Input fixture",nullptr,ImGuiWindowFlags_NoDecoration);
        a.draw(ws,enabled);
        ImGui::End();
        ImGui::Render();
    };
    io.AddFocusEvent(true);
    a.eye={1,0,85};
    a.yaw=0;
    a.pitch=-1.569;
    canvas();
    const auto x=float(a.canvasOrigin.x+a.canvasSize.x*.5);
    const auto y=float(a.canvasOrigin.y+a.canvasSize.y*.5);
    io.AddMousePosEvent(x,y);
    canvas();
    check(a.hover.surface==third.surface,"hovered floor");
    io.AddMouseButtonEvent(0,true);
    canvas();
    check(a.dragging && a.selected==third.surface && e.document().automatic==edited,"click without jump");
    io.AddMousePosEvent(x,y-38);
    canvas();
    check(a.draft && !a.invalid && e.document().automatic==edited,"drag preview only");
    io.AddKeyEvent(ImGuiKey_Escape,true);
    canvas();
    check(!a.draft && !a.dragging && e.document().automatic==edited,"escape restores");
    io.AddMouseButtonEvent(0,false);
    io.AddKeyEvent(ImGuiKey_Escape,false);
    canvas();
    io.AddMousePosEvent(x,y);
    canvas();
    io.AddKeyEvent(ImGuiMod_Shift,true);
    canvas();
    io.AddMouseWheelEvent(0,1);
    canvas();
    if (e.space(id).floor!=26) std::cerr<<"wheel="<<io.MouseWheel<<" shift="<<io.KeyShift<<" hover="<<a.hover.surface.id<<" z="<<e.space(id).floor<<"\n";
    check(e.space(id).floor==26,"shift wheel step");
    io.AddKeyEvent(ImGuiMod_Shift,false);
    canvas(false);
    e.undo();
    check(e.document().automatic==edited,"wheel undo");
}
}

int main(int argc,char** argv) {
    if (argc==3 && std::string(argv[2])=="--generate") { generate(fs::u8path(argv[1])); return 0; }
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
