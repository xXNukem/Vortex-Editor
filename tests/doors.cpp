#include "document.h"
#include "workspace.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace w = vortex::world;
#define CHECK(test) do { if (!(test)) throw std::runtime_error( \
    "Line " + std::to_string(__LINE__) + " failed: " #test); } while (false)

namespace {
using namespace authoring;

// Reproduce the sample exclusively from the editor's original example art.
void generate(const fs::path& path) {
    auto art = readDocument(path.parent_path().parent_path()/"VE-016"/"VerticalShowcase.velevel");
    WallEditor editor;
    editor.startAutomatic();
    auto level = editor.document();
    level.materials = art.materials;
    level.spriteResources = art.spriteResources;
    editor.reset(std::move(level));
    const auto wall = [&](Point2D a,Point2D b,std::uint16_t finish = 1) {
        Issue issue;
        if (!editor.author(Add{a,b,finish},&issue))
            throw std::runtime_error("Wall failed "+std::to_string(int(issue.reason)));
    };
    const std::vector<Point2D> ring = {{-312,-176},{-280,-208},{280,-208},{312,-176},
        {312,176},{280,208},{-280,208},{-312,176}};
    for (std::size_t i = 0; i < ring.size(); ++i)
        wall(ring[i],ring[(i+1)%ring.size()],i%2 ? 1 : 8);
    for (int sign : {1,-1}) {
        for (double x : {-104.,104.}) wall({x,72.*sign},{x,208.*sign},2);
        for (int bay : {0,-1,1}) {
            const double x = bay*208., y = sign*72.;
            const int index = (sign > 0 ? 0 : 3)+bay+1;
            const double shift = index == 5 ? 20 : 0;
            const Point2D a{x-48,y-shift}, b{x+48,y+shift};
            wall({x-104,y},a);
            wall(b,{x+104,y});
            Door door;
            auto& d = door.spec;
            d.motion = std::array<w::Motion,6>{w::Motion::horizontal,w::Motion::hinge,
                w::Motion::splitHorizontal,w::Motion::vertical,w::Motion::splitVertical,w::Motion::translation}[index];
            d.thickness = 6;
            d.drive.openingRate = .7;
            d.drive.closingRate = .52;
            d.drive.radius = 98;
            d.drive.automatic = index == 0;
            d.drive.proximity = index == 0;
            d.drive.locked = index == 3;
            if (index == 3) d.drive.condition = "Gallery";
            if (index == 5) { d.offset = {12,-88}; d.lift = 12; d.drive.response = w::Response::stop; }
            d.top = index == 3 ? 52 : 64;
            door.materials = {std::uint16_t(index == 1 ? 11 : index == 2 ? 8 : 2),2,9,5,5};
            if (sign < 0) std::swap(door.materials[0],door.materials[1]);
            if (index == 4) door.materials[1] = 8;
            door.sounds = {1,2,3,5};
            CHECK(editor.author(Add{a,b,door.materials[0],0,0,door}));
        }
    }
    const auto faces = editor.document().automatic->faces;
    CHECK(faces.size() == 7);
    for (const auto& entry : faces) {
        const auto id = entry.first;
        const auto floor = id == editor.regionAt({0,0}) ? 3 : id == editor.regionAt({0,120}) ? 6 : 5;
        CHECK(editor.author(Paint{id,{std::uint16_t(floor),{}},{4,{}}}));
        if (id == editor.regionAt({-208,-120})) CHECK(editor.author(SetSpace{id,{0,52}}));
    }
    editor.activeSprite = 1;
    CHECK(editor.createSprite({214,-116}));
    CHECK(editor.createSprite({0,184}));
    editor.activeSprite = 2;
    for (double x : {-62.,62.})
        for (double y : {-57.,57.}) CHECK(editor.createSprite({x,y}));
    fs::create_directories(path.parent_path());
    writeDocument(path,editor.document());
}

void history() {
    WallTools tools;
    auto& editor = tools.editor;
    editor.startAutomatic();
    CHECK(tools.apply(Add{{-10,15},{90,65},4}));
    const auto& doc = editor.document();
    const auto id = doc.automatic->network->edges.front().id;
    const auto initial = doc.automatic;
    auto door = doorFromEdge(*initial,id);
    door.materials[1] = 9;
    CHECK(tools.apply(EditDoor{id,door}));
    CHECK(editor.selection().kind == Kind::Door && doc.supports().empty());
    const auto converted = doc.automatic;
    Preview3D scene;
    scene.syncGeometry(editor);
    CHECK(!scene.overlaps({scene.camera.x,scene.camera.y}));
    CHECK(tools.apply(Split{id,{40,40}}));
    CHECK(doc.automatic->doors.at(id).edges.size() == 2);
    CHECK(tools.apply(reshapeDoor(*doc.automatic,doc.automatic->doors.at(id),{{.125,2.25},{7.25,4.125}})));
    CHECK(doc.automatic->doors.at(id).spec.frame.a.x == .125);
    editor.undo();
    editor.undo();
    CHECK(*doc.automatic == *converted);
    editor.undo();
    CHECK(*doc.automatic == *initial);
    editor.redo();
    CHECK(tools.apply(EditDoor{id,std::nullopt,true}) && doc.supports().size() == 1);
    CHECK(doc.automatic->doors.empty());
    const auto& panel = doc.automatic->vertical->panels.at(id);
    CHECK(panel.material == 9 && panel.back() == 4);
    editor.undo();
    CHECK(tools.apply(EditDoor{id,std::nullopt}) && doc.supports().empty() && doc.automatic->doors.empty());
    editor.undo();
    CHECK(tools.apply(Add{{0,-50},{100,-20},4,0,0,door}));
    CHECK(doc.automatic->doors.size() == 2);
    editor.undo();
    door.spec.drive.maximum = 0;
    CHECK(!tools.apply(EditDoor{id,door}) && *doc.automatic == *converted);
    tools.first = {20,10};
    tools.setTool(WallTools::Tool::Select);
    tools.cancel();
    CHECK(!tools.first && *doc.automatic == *converted);
}

void simulate(const fs::path& path) {
    WallEditor editor;
    openDocument(path,editor);
    const auto& doc = editor.document();
    CHECK(saveVersion(doc) == 10 && doc.automatic->doors.size() == 6);
    Preview3D preview;
    preview.syncGeometry(editor);
    auto& doors = preview.doors;
    const auto id = doc.automatic->doors.begin()->first;
    CHECK(doc.automatic->doors.at(id).spec.motion == w::Motion::hinge);
    CHECK(preview.overlaps({0,72}));
    CHECK(preview.place({0,0,vortex::math::pi/2}));
    preview.active = true;
    doors.tick(editor,preview,.01);
    doors.use();
    const auto revision = editor.revision();
    for (int i = 0; i < 20; ++i) doors.tick(editor,preview,.1);
    preview.syncGeometry(editor);
    CHECK(doors.system.state(id).state == w::Phase::open && !preview.overlaps({0,72}));
    for (int i = 0; i < 8; ++i) preview.navigate(editor,1,0,.1);
    CHECK(preview.camera.y > 72);
    doors.reset(id);
    CHECK(preview.place({0,0,vortex::math::pi/2}));
    for (int i = 0; i < 8; ++i) preview.navigate(editor,1,0,.1);
    CHECK(preview.camera.y < 62);
    preview.active = false;
    for (const auto& [key,door] : doc.automatic->doors) {
        doors.reset(key);
        if (door.spec.drive.locked) {
            CHECK(!doors.command(key,w::Order::open));
            CHECK(doors.system.state(key).state == w::Phase::locked);
        }
        doors.grant = true;
        CHECK(doors.command(key,w::Order::open));
        for (int i = 0; i < 20; ++i) doors.tick(editor,preview,.1);
        CHECK(doors.system.state(key).state == (door.spec.motion == w::Motion::translation ?
              w::Phase::obstructed : w::Phase::open));
        doors.scrub(key,.37);
        doors.tick(editor,preview,.1);
        CHECK(doors.system.state(key).fraction == .37);
        doors.reset(key);
        doors.grant = false;
    }
    CHECK(editor.revision() == revision && !editor.dirty());
    CHECK(doors.audioError.empty());
}
}

int main(int argc,char** argv) try {
    CHECK(argc >= 2);
    const auto path = fs::u8path(argv[1]);
    if (argc == 3 && std::string(argv[2]) == "--generate") generate(path);
    history();
    simulate(path);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
