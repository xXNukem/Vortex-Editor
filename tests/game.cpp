#include "game.h"
#include "ui.h"
#include <SDL3/SDL.h>
#ifdef VORTEX_EDITOR_GPU
#include <vortex/gpu/presenter.h>
#endif
#include "workspace.h"
#include "door_preview.h"
#include "viewport.h"
#include "document.h"
#include <chrono>
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <filesystem>

namespace fs = std::filesystem;
static void check(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

static std::string contents(const fs::path& path) {
    std::ifstream input(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(input),{}};
}

using Clock = std::chrono::steady_clock;
static double elapsed(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}

int main(int argc, char** argv) try {
    if (argc == 1) {
        vortex::world::Level level;
        level.name = "High tide";
        level.properties = {{"signed", -3}, {"signed", 0.25}, {"label","Station"}};
        level.boundaries.push_back({{{0,0},{1,1}}});
        level.boundaries.push_back({{{1,1},{2,0}}});
        level.dynamics.push_back({"Gate", {1,1}, 0, 0, vortex::world::none, {}, {1}});
        auto doc = importGameLevel("local",0,level);
        WallEditor editor;
        editor.reset(std::move(doc));
        check(editor.setGameField({"Level",0,0},std::int64_t(42)), "field edit");
        check(editor.dirty(),"field dirty");
        editor.undo();
        check(!editor.dirty(),"field undo");
        editor.redo();
        check(editor.dirty(),"field redo");
        check(!editor.setGameField({"Dynamic",0,0},2.0),"invalid progress");
        check(!editor.setGameField({"Level",0,0},2.0),"wrong type");
        DynamicLinks links;
        auto group = links.get(editor.document()).at(0);
        check(group.edges.size() == 2 && editor.author(authoring::SetPanels{group.edges,false}),"group");
        check(editor.document().supports().empty(),"linked panel still active");
        editor.undo();
        check(editor.document().supports().size() == 2,"group undo");
        check(editor.author(authoring::Split{group.edges.front(),{32,32}}),"linked split");
        check(links.get(editor.document()).at(0).edges.size() == 3,"lost fragment");
        const auto dir = fs::temp_directory_path()/("vortex-game-"+std::to_string(Clock::now().time_since_epoch().count()));
        check(fs::create_directory(dir),"scratch directory");
        const auto path = dir/"copy.velevel";
        writeDocument(path,editor.document());
        const auto copy = readDocument(path);
        check(saveVersion(copy) == 8 && copy.game && copy.game->provider == "local" &&
              copy.edits == editor.document().edits && *copy.automatic == *editor.document().automatic &&
              links.get(copy).at(0).edges.size() == 3,"standalone copy");
        fs::remove(path);
        fs::remove(dir);
        level.presentation.start = 2;
        try { importGameLevel("invalid",0,level); }
        catch (const std::invalid_argument&) { return 0; }
        throw std::runtime_error("invalid start accepted");
    }
    if (argc == 2) {
        const auto copy = readDocument(fs::u8path(argv[1]));
        check(copy.game && contentVersion(copy) == 8,"expected an independent game copy");
        for (const auto& entry : copy.materials) check(bool(entry.second.image),"missing texture");
        for (const auto& entry : copy.spriteResources) check(bool(entry.second.image),"missing sprite");
        std::cout << copy.game->provider << " edits=" << copy.edits.size() << " providers="
                  << gameProviders().size() << " edges=" << copy.automatic->network->edges.size() << std::endl;
        return 0;
    }
    auto source = openGameSource(argv[1],argv[2]);
    SDL_Window* window=nullptr;
    SDL_Renderer* renderer=nullptr;
    if (SDL_getenv("VORTEX_TEST_CATALOG_FRAMES")) {
        check(SDL_Init(SDL_INIT_VIDEO) && createEditorWindow(&window,&renderer),"catalog presentation");
        SDL_HideWindow(window);
#ifdef VORTEX_EDITOR_GPU
        const auto* api=vortex::gpu::presenterApi(renderer);
        check(api && *api,"GPU presentation required");
        std::cout<<"Presenter "<<api<<std::endl;
#endif
    }
    int failures = 0;
    for (std::size_t n = 0; n < source->count(); ++n) try {
        auto start = Clock::now();
        auto level = source->read(n);
        auto ms = elapsed(start);
        start = Clock::now();
        auto doc = importGameLevel(argv[1],n,std::move(level));
        const auto& net = *doc.automatic->network;
        std::size_t doors = 0, locked = 0, animated = 0;
        for (const auto& item : doc.game->source.dynamics) if (item.door) {
            ++doors;
            if (item.door->motion == vortex::world::Motion::sequence) {
                ++animated;
                check(!item.frames.empty(),"missing frame sequence");
                for (auto frame : item.frames)
                    check(frame < doc.game->source.materials.size(),"unresolved sequence");
            }
            locked += item.door->drive.locked;
        }
        check(doors == doc.automatic->doors.size(),"incomplete door import");
        std::cout << argv[1] << " " << n << " read=" << ms << " load=" << elapsed(start)
                  << " edges=" << net.edges.size() << " walls=" << doc.supports().size()
                  << " faces=" << doc.automatic->faces.size() << " sectors=" << doc.game->sectors.size()
                  << " degenerate=" << doc.game->degenerate << " conflicts=" << doc.game->conflicts
                  << " start=" << doc.game->source.presentation.start << " doors=" << doors << " locked=" << locked;
        if (argc > 3) {
            const fs::path dir = fs::u8path(argv[3])/argv[1];
            fs::create_directories(dir);
            const auto one = dir/"a.velevel", two = dir/"b.velevel";
            start = Clock::now();
            writeDocument(one,doc);
            std::cout << " save=" << elapsed(start);
            start = Clock::now();
            auto loaded = readDocument(one);
            std::cout << " reopen=" << elapsed(start);
            check(loaded.game && loaded.sprites == doc.sprites && *loaded.automatic == *doc.automatic,"drawing changed");
            const auto verify = [](const auto& a, const auto& b) {
                check(a == b,"catalog changed");
                for (const auto& [id,resource] : a) {
                    const auto& image = b.at(id).image;
                    check(image && image->bytes == resource.image->bytes,"image changed");
                }
            };
            verify(doc.materials,loaded.materials);
            verify(doc.spriteResources,loaded.spriteResources);
            writeDocument(two,loaded);
            check(contents(one) == contents(two),"round trip differs");

            WallTools tools;
            auto& editor = tools.editor;
            editor.reset(std::move(loaded));
            {
                Workspace ws;
                auto& e=ws.tools.editor;
                e.reset(doc);
                ws.preview.syncGeometry(e);
                const auto c=ws.preview.camera;
                auto& a=ws.author;
                const Lens lens({c.x,c.y,ws.preview.eyeZ()},c.angle,-.21,800,600,400);
                const auto build=Clock::now();
                a.scene.sync(e,ws.preview.doors,lens,true,true);
                std::cout<<" meshMs="<<elapsed(build)<<" quads="<<a.scene.fixed.size();
                const auto begin=Clock::now();
                for (int j=0;j<20;++j) a.scene.trace(lens,{double(400+j),300});
                std::cout<<" traceMs="<<elapsed(begin)/20;
                check(!a.scene.fixed.empty(),"empty 3D scene");
                if (renderer) {
                    const auto render=[&](Backend backend) {
                        check(a.scene.draw(lens,{},renderer,backend),"catalog render");
                        check(a.scene.metalOrGpu==(backend==Backend::GPU),"catalog fallback");
                        const SDL_Rect region{0,0,800,600};
                        const SDL_FRect dst{0,0,800,600};
                        check(SDL_RenderTexture(renderer,a.scene.texture.get(),nullptr,&dst),"catalog blit");
                        using Image=std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;
                        Image image(SDL_RenderReadPixels(renderer,&region),SDL_DestroySurface);
                        check(image && image->w==800 && image->h==600,"readback");
                        Image result(SDL_ConvertSurface(image.get(),SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
                        check(bool(result),"RGBA");
                        return result;
                    };
                    const auto cpu=render(Backend::CPU);
                    std::cout<<" authorCPU=1";
#ifdef VORTEX_EDITOR_GPU
                    const auto gpu=render(Backend::GPU);
                    std::size_t changed=0;
                    for (int y=0;y<600;++y) {
                        const auto row=[&](const auto& im) {
                            return reinterpret_cast<const Uint32*>(static_cast<Uint8*>(im->pixels)+im->pitch*y);
                        };
                        const auto* a=row(cpu);
                        const auto* b=row(gpu);
                        for (int x=0;x<800;++x) changed+=a[x]!=b[x];
                    }
                    std::cout<<" authorGPU=1 different="<<changed;
                    if (const auto* path=SDL_getenv("VORTEX_TEST_CATALOG_CAPTURE")) {
                        const auto folder=fs::u8path(path)/argv[1]/std::to_string(n);
                        fs::create_directories(folder);
                        check(SDL_SavePNG(cpu.get(),(folder/"cpu.png").u8string().c_str()) &&
                              SDL_SavePNG(gpu.get(),(folder/"gpu.png").u8string().c_str()),"catalog capture");
                    }
#endif
                    SDL_PumpEvents();
                }
                const auto& q=a.scene.fixed.front();
                const auto mid=(q.corners[0].position+q.corners[2].position)*.5;
                const auto normal=unit(cross(q.corners[1].position-q.corners[0].position,
                                             q.corners[3].position-q.corners[0].position));
                if (length(normal)>0) {
                    const auto from=mid+normal*2;
                    a.scene.trace(Lens(from,std::atan2(-normal.y,-normal.x),std::asin(-normal.z),10,10,5),{5,5});
                    if (!a.scene.hits.empty()) a.choose(ws.tools,a.scene.hits.front(),false);
                }
                check(!e.dirty(),"3D selection modified level");
                const auto original=e.document().automatic;
                if (!original->faces.empty()) {
                    const auto id=original->faces.begin()->first;
                    check(a.height(ws.tools,{SurfaceKind::Ceiling,id},.125),"3D height");
                    e.undo();
                    check(e.document().automatic==original && !e.dirty(),"restore 3D height");
                }
                ws.preview.collision=false;
                check(ws.play.start(ws),"preview start");
                if (renderer) {
                    auto& player=ws.play.player;
                    player.navigate(*ws.play.snapshot,.25,0,.016);
                    player.selectBackend(Backend::CPU);
                    check(player.update(*ws.play.snapshot,renderer,800,600) && !player.usingGpu,"Play CPU");
                    std::cout<<" playCPU=1";
#ifdef VORTEX_EDITOR_GPU
                    player.selectBackend(Backend::GPU);
                    check(player.update(*ws.play.snapshot,renderer,800,600) && player.usingGpu,"Play GPU");
                    std::cout<<" playGPU=1";
#endif
                }
                ws.play.pause(nullptr);
                ws.play.stop(nullptr);
                check(e.document().automatic==original && !e.dirty(),"restore after Play");
            }
            const auto revision = editor.revision(), objects = editor.spriteRevision();
            start = Clock::now();
            tools.loadGrid();
            const auto g = tools.grid;
            std::cout << " gridMs=" << elapsed(start) << " grid=" << g.width << "x" << g.height
                      << " snap=" << g.interval << " origin=" << g.origin.x << "," << g.origin.y;
            check(g.valid() && g.automatic && g.relative && !editor.dirty(),"initial grid");
            const auto& native = doc.game->source.grid;
            if (native.width && native.height) {
                const auto p = doc.game->position(native.origin);
                check(g.width == native.spacing*doc.game->scale() && g.width == g.height &&
                      p.x == g.origin.x && p.y == g.origin.y,"native grid");
            }
            if (!net.vertices.empty()) {
                const auto p = net.vertices.begin()->second;
                start = Clock::now();
                const auto hit = tools.index.resolve(editor,g,{p,p,g.radius});
                std::cout << " indexMs=" << elapsed(start);
                check(hit.vertex && editor.pick({authoring::Kind::Vertex,hit.vertex}),"indexed vertex");
                const auto moved = tools.motion(Viewport2D{},p,{1.25*g.interval,-.2*g.interval});
                check(moved.display.x == p.x+g.interval && moved.display.y == p.y,"relative movement");
            }
            if (!net.edges.empty()) check(editor.pick({authoring::Kind::Edge,net.edges.front().id}),"edge");
            if (!doc.sprites.empty()) editor.selectSprite(doc.sprites.begin()->first);
            check(!editor.dirty(),"selection changed data");
            auto manual = g;
            manual.automatic = false;
            manual.width = 3.125;
            manual.height = 9.685;
            manual.origin = {-35.825,13.7087};
            manual.interval = .0625;
            tools.changeGrid(manual);
            if (!net.vertices.empty()) {
                const auto p = net.vertices.begin()->second;
                check(tools.index.resolve(editor,manual,{p,p,manual.radius}).vertex &&
                      tools.index.builds() == 1,"selection rebuilt geometry index");
            }
            check(editor.revision() == revision && editor.spriteRevision() == objects &&
                  !editor.canUndo() && editor.dirty(),"grid invalidated geometry");
            writeDocument(two,editor.document());
            const auto restored = readDocument(two);
            check(saveVersion(restored) == (doors ? 10u : 9u) && restored.grid && restored.grid->initial == g &&
                  restored.grid->current == manual && *restored.automatic == *doc.automatic &&
                  restored.sprites == doc.sprites && restored.edits == doc.edits,"custom grid round trip");
            verify(doc.materials,restored.materials);
            verify(doc.spriteResources,restored.spriteResources);
            writeDocument(dir/"c.velevel",restored);
            check(contents(two) == contents(dir/"c.velevel"),"grid save unstable");
            tools.changeGrid(g);
            check(!editor.dirty(),"grid restore");
            std::cout << " gridRound=1";
            namespace w = vortex::world;
            const auto previewNetwork = editor.document().automatic->network;
            DoorPreview preview;
            preview.sync(editor);
            for (const auto& [id,door] : doc.automatic->doors) {
                check(door.source && editor.pick({authoring::Kind::Door,id}),"unbound door");
                auto& clock = preview.system.state(id);
                const auto& drive = preview.system.drive(id);
                preview.grant = true;
                preview.scrub(id,0);
                check(preview.command(id,w::Order::open),"open");
                clock.advance(drive,.5*drive.maximum/drive.openingRate,[](double,double){return false;});
                check(clock.fraction > 0 && clock.fraction < drive.maximum,"door clock");
                for (auto& leaf : preview.pose(id)) check(leaf.top > leaf.bottom,"invalid pose");
                check(preview.command(id,w::Order::close),"close");
                clock.advance(drive,drive.maximum/drive.closingRate,[](double,double){return false;});
                check(!clock.fraction,"not closed");
                preview.reset(id);
                auto changed = door;
                changed.mirror = !door.mirror;
                check(editor.author(authoring::EditDoor{id,changed}) && editor.dirty(),"cannot edit door");
                check(editor.document().automatic->network == previewNetwork,"rebuilt graph");
                editor.undo();
                check(!editor.dirty(),"door undo");
            }
            if (doors) {
                editor.redo();
                check(editor.dirty(),"door redo");
                writeDocument(two,editor.document());
                check(*readDocument(two).automatic == *editor.document().automatic,"edited door lost");
                editor.undo();
            }
            std::cout << " tested=" << doors << " animated=" << animated;
        }
        std::cout << std::endl;
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "FAIL " << argv[1] << " " << n << " " << e.what() << std::endl;
    }
    if (renderer) {
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
    }
    return failures ? 1 : 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
