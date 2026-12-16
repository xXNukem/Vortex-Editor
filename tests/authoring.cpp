#include "authoring.h"
#include "document.h"
#include "preview.h"
#include "walls.h"

#include <SDL3/SDL.h>
#include <png.h>
#include <nlohmann/json.hpp>
#include <fstream>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#define REQUIRE(test) do { if (!(test)) throw std::runtime_error( \
    "Authoring line " + std::to_string(__LINE__) + " failed: " #test); } while (false)

namespace {
using namespace authoring;
using namespace std::filesystem;

const Drawing& drawing(const WallEditor& editor) {
    return *editor.document().automatic;
}

VertexId vertex(const WallEditor& editor, Point2D point) {
    for (const auto& [id, p] : drawing(editor).network->vertices)
        if (p.x == point.x && p.y == point.y) return id;
    throw std::runtime_error("Missing vertex");
}

EdgeId edge(const WallEditor& editor, Point2D a, Point2D b) {
    const auto start = vertex(editor, a), end = vertex(editor, b);
    for (auto e : drawing(editor).network->edges)
        if ((e.a == start && e.b == end) || (e.a == end && e.b == start)) return e.id;
    throw std::runtime_error("Missing edge");
}

void rectangle(WallEditor& editor, double x, double y, double w, double h) {
    REQUIRE(editor.create({x,y},{x+w,y}));
    REQUIRE(editor.create({x+w,y},{x+w,y+h}));
    REQUIRE(editor.create({x+w,y+h},{x,y+h}));
    REQUIRE(editor.create({x,y+h},{x,y}));
}

void image(const path& file, bool mask) {
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    png.width = png.height = 8;
    png.format = PNG_FORMAT_RGBA;
    std::array<std::uint8_t, 256> data{};
    for (std::size_t i = 0; i < 64; ++i) {
        data[i*4] = 220;
        data[i*4+1] = static_cast<std::uint8_t>(i*3);
        data[i*4+2] = 45;
        data[i*4+3] = mask && i%3 == 1 ? 0 : 255;
    }
    REQUIRE(png_image_write_to_file(&png, file.string().c_str(), 0, data.data(), 0, nullptr));
}

void acceptance(SDL_Renderer* renderer, const path& dir) {
    WallEditor editor;
    editor.startAutomatic();
    rectangle(editor,0,0,80,80);
    const auto stable = editor.regionAt({10,10});
    const auto shape = drawing(editor).network;
    for (auto range : {vortex::VerticalRange{0,0},{24,16},{NAN,64},{0,INFINITY},{-1e9,1}})
        REQUIRE(!editor.author(SetSpace{stable,range}));
    REQUIRE(editor.author(SetSpace{stable,{-24,128}}));
    REQUIRE(drawing(editor).network == shape);
    REQUIRE(editor.author(Add{{10,10},{20,10},std::nullopt}));
    REQUIRE(editor.author(Add{{20,10},{20,20},std::nullopt}));
    REQUIRE(editor.author(Add{{20,20},{10,20},std::nullopt}));
    REQUIRE(editor.author(Add{{10,20},{10,10},std::nullopt}));
    const auto nested = editor.regionAt({15,15});
    REQUIRE(nested != stable && drawing(editor).faces.at(nested).space.floor == -24);
    REQUIRE(summarize(drawing(editor),nested).walls == 0);
    for (int i=0;i<5;++i) editor.undo();
    REQUIRE(editor.author(Split{1,{20,1}}));
    REQUIRE(!editor.author(Split{1,{20,0}}));
    REQUIRE(!editor.author(Split{1,{-40,0}}));
    REQUIRE(editor.author(Split{1,{10,0}}));
    const auto node = vertex(editor,{10,0});
    REQUIRE(editor.author(Move{node,{9,-8}}));
    REQUIRE(editor.author(Join{node}));
    REQUIRE(editor.regionAt({10,10}) == stable && editor.document().supports().size() == 4);
    editor.undo();
    REQUIRE(vertex(editor,{9,-8}) == node);
    editor.redo();
    REQUIRE(editor.author(SetWall{1,true,7}));
    REQUIRE(!editor.author(Join{vertex(editor,{20,0})}));
    REQUIRE(editor.author(Join{vertex(editor,{20,0}),1}));
    REQUIRE(editor.document().supports().at(1).material == 7);
    editor.startAutomatic();
    REQUIRE(editor.create({0,0},{80,80}));
    REQUIRE(editor.author(Split{1,{25,15}}) && vertex(editor,{20,20}));
    editor.startAutomatic();
    REQUIRE(editor.create({0,0},{80,0}) && editor.create({80,0},{40,60}) && editor.create({40,60},{0,0}));
    const auto triangle = editor.regionAt({40,10});
    REQUIRE(editor.author(PaintWalls{triangle,5}));
    REQUIRE(editor.author(Move{vertex(editor,{40,60}),{40,-60}}));
    REQUIRE(editor.regionAt({40,-10}) == triangle && summarize(drawing(editor),triangle).material == 5);
    REQUIRE(drawing(editor).vertical->panels.at(1).back() == 5);
    REQUIRE(editor.author(SetSpace{triangle,{999900,1000000}}));
    REQUIRE(editor.space(triangle).clearance() == 100);
    editor.startAutomatic();
    const auto& level = editor.document();
    Preview3D preview;
    const auto draw = [&] { REQUIRE(preview.update(editor, renderer, 160, 120)); };
    draw();
    const auto background = preview.pixels;
    REQUIRE(editor.create({0,0},{256,0}));
    REQUIRE(editor.create({256,0},{256,192}));
    REQUIRE(editor.create({256,192},{0,192}));
    REQUIRE(editor.regionSet().size() == 0);
    REQUIRE(editor.create({0,192},{0,0}));
    REQUIRE(editor.regionSet().size() == 1 && level.regions.empty() && level.walls.empty());
    const auto a = editor.regionAt({64,96});
    const auto initial = drawing(editor).faces.at(a);
    REQUIRE(initial.floor.color.r == 94 && initial.floor.color.g == 103 && initial.floor.color.b == 111);
    REQUIRE(initial.ceiling.color.r == 62 && initial.ceiling.color.g == 77 && initial.ceiling.color.b == 95);
    editor.importTexture(dir / "pattern.png");
    editor.importTexture(dir / "mask.png");
    const auto imagePtr = level.materials.at(1).image;
    const auto layout = drawing(editor).network;
    const auto revision = editor.regionRevision();
    REQUIRE(editor.author(Paint{a,{1,{}},{1,{}}}));
    REQUIRE(layout == drawing(editor).network && editor.regionRevision() == revision);
    REQUIRE(editor.author(Add{{128,0},{128,64}}));
    REQUIRE(editor.regionAt({180,64}) == a && editor.regionSet().size() == 1);
    REQUIRE(editor.author(Add{{128,64},{128,192}}));
    const auto b = editor.regionAt({180,64});
    REQUIRE(b && b != a && editor.regionAt({64,64}) == a && editor.regionAt({128,64}) == a);
    const auto bottomDivider = edge(editor,{128,0},{128,64});
    const auto topology = drawing(editor).network;
    REQUIRE(editor.author(ErasePanel{bottomDivider}));
    REQUIRE(!drawing(editor).vertical->panels.count(bottomDivider) && drawing(editor).network == topology);
    editor.undo();
    REQUIRE(drawing(editor).vertical->panels.at(bottomDivider).active);
    REQUIRE(editor.author(PaintWalls{a,15}));
    REQUIRE(editor.author(PaintWalls{b,27}));
    REQUIRE(summarize(drawing(editor),a).material == 15 && summarize(drawing(editor),b).material == 27);
    REQUIRE(editor.author(PaintSide{bottomDivider,true,30}));
    REQUIRE(summarize(drawing(editor),b).mixed && summarize(drawing(editor),a).material == 15);
    REQUIRE(editor.author(PaintWalls{b,22}));
    REQUIRE(drawing(editor).network == topology && summarize(drawing(editor),b).material == 22);
    editor.undo();
    REQUIRE(summarize(drawing(editor),b).mixed);
    editor.redo();
    REQUIRE(summarize(drawing(editor),b).material == 22);
    for (int i=0;i<4;++i) editor.undo();
    REQUIRE(drawing(editor).faces.at(b).floor.material == 1 && drawing(editor).faces.at(b).ceiling.material == 1);
    REQUIRE(editor.author(Paint{b,{{},{2,176,3}},{{},{3,6,171}}}));
    const auto divider = edge(editor,{128,64},{128,192});
    REQUIRE(editor.author(OpenSpan{divider,{128,128},{128,64}}));
    const auto middle = edge(editor,{128,64},{128,128});
    const auto net = drawing(editor).network;
    REQUIRE(net->vertices.size() == 8 && net->edges.size() == 9 && editor.regionSet().size() == 2);
    const auto& panels = drawing(editor).vertical->panels;
    REQUIRE(std::count_if(panels.begin(), panels.end(), [](const auto& p) { return p.second.active; }) == 8);
    REQUIRE(!panels.at(middle).active);
    const auto wall = panels.at(middle).id;
    editor.undo();
    REQUIRE(drawing(editor).network->edges.size() == 8 && drawing(editor).vertical->panels.at(divider).active);
    editor.redo();
    REQUIRE(drawing(editor).network == net);
    preview.syncGeometry(editor);
    REQUIRE(preview.overlaps({128,40}) && !preview.overlaps({128,96}) && preview.overlaps({128,155}));
    REQUIRE(preview.place({96,96,0}));
    draw();
    const auto opening = preview.pixels;
    REQUIRE(opening[100*160+80] == 0x02b003ff && opening[19*160+80] == 0x0306abff);
    for (int i = 0; i < 12; ++i) preview.navigate(editor,1,0,.1);
    REQUIRE(preview.camera.x > 128);
    REQUIRE(editor.author(SetWall{middle,true,2}));
    REQUIRE(drawing(editor).network == net && drawing(editor).vertical->panels.at(middle).id == wall);
    preview.syncGeometry(editor);
    REQUIRE(preview.overlaps({128,96}) && preview.place({96,96,0}));
    draw();
    REQUIRE(preview.pixels != opening && !preview.buffers.depth.empty());
    std::size_t solid = 0, holes = 0;
    for (std::size_t i = 0; i < opening.size(); ++i) {
        if (preview.buffers.depth[i] == 32 && preview.pixels[i] != opening[i]) ++solid;
        if (preview.buffers.depth[i] > 32 && preview.pixels[i] == opening[i]) ++holes;
    }
    REQUIRE(solid && holes);
    for (int i = 0; i < 12; ++i) preview.navigate(editor,1,0,.1);
    REQUIRE(preview.camera.x < 121);
    REQUIRE(editor.author(SetWall{middle,false}));
    editor.markSaved();
    REQUIRE(editor.author(SetWall{middle,true}) && drawing(editor).vertical->panels.at(middle).material == 2);
    REQUIRE(editor.author(SetWall{middle,false}) && !editor.dirty());
    REQUIRE(editor.pick({Kind::Edge,middle}));
    const auto before = level.automatic;
    Issue issue;
    REQUIRE(!editor.author(Remove{middle}, &issue));
    REQUIRE(issue.reason == Error::Merge && issue.first == a && issue.second == b);
    REQUIRE(issue.floorConflict && issue.ceilingConflict && before == level.automatic && !editor.dirty());
    REQUIRE(editor.author(Remove{middle,b,a}));
    REQUIRE(editor.dirty() && drawing(editor).network->edges.size() == 8 && editor.regionSet().size() == 1);
    REQUIRE(editor.regionAt({180,96}) == a && drawing(editor).faces.at(a).floor.color.g == 176);
    REQUIRE(drawing(editor).faces.at(a).ceiling.material == 1 && editor.selection().kind == Kind::None);
    editor.undo();
    REQUIRE(level.automatic == before && !editor.dirty() && editor.canRedo());
    REQUIRE(editor.selection().kind == Kind::Edge && editor.selection().id == middle);
    const auto stamp = editor.revision(), regions = editor.regionRevision(), materials = editor.materialRevision();
    REQUIRE(!editor.author(Remove{middle}, &issue));
    REQUIRE(!editor.author(Add{{0,0},{1,1}}, &issue, 1) && issue.reason == Error::Preparation);
    REQUIRE(!editor.author(Move{vertex(editor,{0,0}),{256,0}}, &issue));
    REQUIRE(!editor.author(Paint{a,{501,{}},{}}, &issue) && issue.reason == Error::Material);
    REQUIRE(editor.author(Add{{256,192},{256,0}})); // Reversed duplicate.
    REQUIRE(editor.revision() == stamp && editor.regionRevision() == regions && editor.materialRevision() == materials);
    REQUIRE(level.automatic == before && !editor.dirty() && editor.canRedo());
    editor.redo();
    REQUIRE(editor.regionAt({180,96}) == a);
    editor.undo();
    preview.collision = false;
    REQUIRE(preview.place({244,96,0}));
    preview.navigate(editor,1,0,.1);
    preview.navigate(editor,1,0,.1);
    draw();
    REQUIRE(preview.camera.x > 256 && preview.pixels == background && !editor.regionAt({270,96}));
    REQUIRE(drawing(editor).network == net && imagePtr == level.materials.at(1).image && !editor.dirty());
    editor.importSprite(dir / "pattern.png");
    REQUIRE(editor.createSprite({85,96}));
    REQUIRE(preview.place({32,96,0}));
    draw();
    const auto withSprite = preview.pixels;
    editor.undo();
    draw();
    REQUIRE(preview.pixels != withSprite && drawing(editor).network == net);
    editor.undo();
    REQUIRE(!editor.dirty());
    editor.importTexture(dir / "mask.png", 1);
    draw();
    REQUIRE(drawing(editor).network == net && imagePtr != level.materials.at(1).image);
    editor.undo();
    REQUIRE(!editor.dirty() && imagePtr == level.materials.at(1).image);
    const auto file = dir / "roundtrip.velevel";
    editor.importSprite(dir / "pattern.png");
    REQUIRE(editor.createSprite({85,96}));
    draw();
    saveDocument(file, editor);
    WallEditor loaded;
    openDocument(file, loaded);
    REQUIRE(!loaded.dirty() && !loaded.canUndo() && drawing(loaded) == drawing(editor));
    REQUIRE(loaded.document().sprites == level.sprites && loaded.document().nextSprite == level.nextSprite);
    REQUIRE(loaded.document().next.wall == level.next.wall && loaded.document().next.face == level.next.face);
    Preview3D copy;
    copy.syncGeometry(loaded);
    REQUIRE(copy.place(preview.camera) && copy.update(loaded,renderer,160,120));
    REQUIRE(copy.pixels == preview.pixels && copy.buffers.depth == preview.buffers.depth);
    REQUIRE(!copy.overlaps({128,96}) && copy.overlaps({128,155}));
    auto json = nlohmann::json::parse(std::ifstream(file));
    REQUIRE(json.at("version") == 7 && !json.contains("regions") && !json.contains("walls"));
    std::reverse(json["edges"].begin(), json["edges"].end());
    std::reverse(json["faces"].begin(), json["faces"].end());
    std::ofstream(file) << json;
    REQUIRE(*readDocument(file).automatic == drawing(editor));
    REQUIRE(loaded.pick({Kind::Edge, middle}));
    REQUIRE(loaded.author(SetWall{middle,true}));
    loaded.undo();
    // Round trip asymmetric finishes, inactive panel overrides and solid geometry.
    REQUIRE(loaded.author(PaintSide{middle,true,12}));
    REQUIRE(loaded.author(SetSpace{b,{-20.125,81.25,true}}));
    REQUIRE(loaded.author(PaintTrim{b,Finish::Solid,8}));
    REQUIRE(loaded.author(PaintTrim{0,Finish::Lower,27,middle}));
    const auto elevated = dir / "elevated.velevel";
    saveDocument(elevated,loaded);
    REQUIRE(*readDocument(elevated).automatic == drawing(loaded));
    for (int i = 0; i < 4; ++i) loaded.undo();
    REQUIRE(!loaded.dirty());
    const auto original = loaded.document().automatic;
    const auto reject = [&](const auto& corrupt) {
        std::ofstream(file) << corrupt;
        bool failed = false;
        try { openDocument(file, loaded); } catch (const std::exception&) { failed = true; }
        REQUIRE(failed && loaded.document().automatic == original && !loaded.dirty());
        REQUIRE(loaded.canRedo() && loaded.selection().id == middle);
    };
    auto bad = json;
    bad["faces"][0]["floorHeight"] = 64;
    reject(bad);
    bad = json;
    bad["faces"][0]["solid"] = 1;
    reject(bad);
    bad = json;
    bad["edges"][0]["overrides"]["upper"] = -1;
    reject(bad);
    bad = json;
    bad["edges"][0]["a"] = "99999";
    reject(bad);
    bad = json;
    bad["faces"][0]["anchor"] = json["faces"][1]["anchor"];
    reject(bad);
    bad = json;
    bad["next"]["wall"] = "1";
    reject(bad);
    bad = json;
    bad["faces"].erase(0);
    reject(bad);
    bad = json;
    bad["vertices"][1]["xy"] = json["vertices"][0]["xy"];
    reject(bad);
    bad = json;
    bad["faces"][0]["floor"]["material"] = 600;
    reject(bad);
    auto old = json;
    old["version"] = 6;
    for (auto& e : old["edges"]) {
        e.erase("overrides");
        if (!e["wall"].is_null()) e["wall"].erase("right");
    }
    for (auto& face : old["faces"])
        for (auto key : {"solid","floorHeight","ceilingHeight","sides","lower","upper"}) face.erase(key);
    std::ofstream(file) << old;
    REQUIRE(*readDocument(file).automatic == drawing(editor));
    REQUIRE(editor.author(SetSpace{a,{-24,128,true}}));
    REQUIRE(editor.author(PaintSide{middle,true,401}));
    REQUIRE(editor.author(PaintTrim{a,Finish::Upper,2,middle}));
    saveDocument(file,editor);
    REQUIRE(*readDocument(file).automatic == drawing(editor));
    json["next"]["edge"] = "18446744073709551615";
    std::ofstream(file) << json;
    openDocument(file,loaded);
    REQUIRE(loaded.create({-2,-1},{-1,std::nextafter(-1.,0.)}));
    REQUIRE(!loaded.document().next.edge && !loaded.create({-10,0},{-9,0}));
    writeDocument(file, loaded.document());
    REQUIRE(*readDocument(file).automatic == drawing(loaded));
}

void migration(const path& dir) {
    LevelDocument legacy;
    legacy.walls[91] = {91,{5,0},{5,10},3};
    legacy.regions[70] = {{{0,0},{10,0},{10,10},{0,10}},{{},{123,12,43}},{{},{60,55,50}}};
    auto converted = migrateDocument(legacy);
    REQUIRE(converted.automatic->faces.size() == 2 && converted.automatic->faces.count(70));
    for (const auto& entry : converted.automatic->faces)
        REQUIRE(entry.second.floor == legacy.regions.at(70).floor);
    REQUIRE(converted.supports().at(91) == legacy.walls.at(91));
    REQUIRE(legacy.regions.size() == 1 && !legacy.automatic);
    const auto file = dir / "migrated.velevel";
    writeMigrationCopy(file,converted);
    REQUIRE(*readDocument(file).automatic == *converted.automatic);
    bool failed = false;
    try { writeMigrationCopy(file,converted); } catch (const std::exception&) { failed = true; }
    REQUIRE(failed);
    legacy.walls[92] = {92,{5,1},{5,9},2};
    failed = false;
    try { migrateDocument(legacy); } catch (const std::exception&) { failed = true; }
    REQUIRE(failed);

    WallEditor editor;
    editor.startAutomatic();
    REQUIRE(editor.create({0,0},{20,0}) && editor.author(Split{1,{10,0}}));
    REQUIRE(editor.author(Remove{1}));
    saveDocument(file,editor);
    const auto restored = readDocument(file);
    REQUIRE(restored.automatic->vertical->panels.at(2).support == 1 && restored.next.wall == 3);
    REQUIRE(*restored.automatic == drawing(editor));
}

void stairs(SDL_Renderer* renderer) {
    WallEditor editor;
    editor.startAutomatic();
    rectangle(editor,-128,-64,256,128);
    for (double x : {-64.,0.,64.}) REQUIRE(editor.author(Add{{x,-64},{x,64},std::nullopt}));
    const auto room = editor.regionAt({32,0});
    const auto end = editor.regionAt({96,0});
    editor.markSaved();
    REQUIRE(editor.previewSpace({room,{4,64}}));
    REQUIRE(editor.previewSpace({room,{17,80}}));
    editor.cancel();
    REQUIRE(!editor.dirty() && editor.space(room).floor == 0);
    REQUIRE(editor.previewSpace({room,{8,80}}));
    REQUIRE(editor.previewSpace({room,{16,80}}));
    editor.commit();
    REQUIRE(editor.dirty());
    editor.undo();
    REQUIRE(!editor.dirty());
    editor.redo();
    REQUIRE(editor.author(SetSpace{editor.regionAt({-32,0}),{8,72}}));
    REQUIRE(editor.author(SetSpace{end,{-24,48}}));
    Preview3D p;
    p.selectBackend(Backend::CPU);
    p.syncGeometry(editor);
    REQUIRE(p.place({-96,0,0}));
    for (int i=0;i<20;++i) p.navigate(editor,1,0,.1);
    REQUIRE(p.camera.x > 55 && p.camera.x < 56.01 && p.eyeZ() == 48);
    REQUIRE(p.update(editor,renderer,161,91));
    auto frame = p.pixels;
    REQUIRE(editor.author(SetSpace{room,{-48,-8}}));
    REQUIRE(p.update(editor,renderer,161,91) && p.eyeZ() == -16 && p.pixels != frame);
    REQUIRE(editor.author(SetSpace{room,{-48,-24}}));
    p.syncGeometry(editor);
    REQUIRE(p.eyeZ() < -24 && p.overlaps({32,0}) && !p.place({32,0,0}));
    REQUIRE(editor.author(SetSpace{room,{0,64,true}}));
    p.syncGeometry(editor);
    REQUIRE(!p.place({32,0,0}) && p.place({-32,0,0}));
    for (int i=0;i<10;++i) p.navigate(editor,1,0,.1);
    REQUIRE(p.camera.x < -8);
    p.collision = false;
    for (int i=0;i<10;++i) p.navigate(editor,1,0,.1);
    REQUIRE(p.camera.x > 64);
}

void topology() {
    WallEditor editor;
    editor.startAutomatic();
    for (const auto& stroke : std::vector<Add>{{{-10,-10},{10,-10}},{{10,-10},{10,0}},{{10,0},{0,0}},
                                             {{0,0},{0,10}},{{0,10},{-10,10}},{{-10,10},{-10,-10}}})
        REQUIRE(editor.author(stroke));
    REQUIRE(editor.regionAt({-5,5}) && !editor.regionAt({5,5}));
    rectangle(editor,-8,-8,3,3);
    rectangle(editor,-5,-5,2,2);
    REQUIRE(editor.regionSet().size() == 3 && editor.regionAt({-5,-5}) == 1);
    editor.startAutomatic();
    rectangle(editor,0,0,10,10);
    const auto outer = editor.regionAt({1,1});
    REQUIRE(editor.author(Paint{outer,{{},{50,70,90}},{{},{60,80,99}}}));
    rectangle(editor,3,3,4,4);
    const auto inner = editor.regionAt({5,5});
    REQUIRE(inner && inner != outer && editor.regionAt({3,5}) == outer);
    REQUIRE(drawing(editor).faces.at(inner).floor.color.g == 70);
    REQUIRE(editor.create({10,0},{20,0}) && editor.create({20,0},{20,10}) && editor.create({20,10},{10,10}));
    REQUIRE(editor.regionSet().size() == 3 && drawing(editor).network->edges.size() == 11);
    const auto joint = vertex(editor,{10,0});
    const auto right = editor.regionAt({15,5});
    REQUIRE(editor.pick({Kind::Vertex,joint}));
    editor.markSaved();
    REQUIRE(editor.author(Move{joint,{12,-1}}));
    REQUIRE(vertex(editor,{12,-1}) == joint && editor.dirty() && editor.regionAt({15,5}) == right);
    REQUIRE(editor.regionAt({10.5,3}) == outer && editor.regionAt({5,5}) == inner);
    Preview3D preview;
    preview.syncGeometry(editor);
    REQUIRE(preview.overlaps({12,-1}));
    int joined = 0;
    for (const auto& entry : editor.document().supports()) {
        const auto& wall = entry.second;
        if (wall.a.x == 12 || wall.b.x == 12) ++joined;
    }
    REQUIRE(joined == 3);
    editor.undo();
    REQUIRE(!editor.dirty() && editor.selection().id == joint);
    editor.redo();
    REQUIRE(editor.author(Move{joint,{10,0}}) && !editor.dirty());
    REQUIRE(editor.author(Remove{edge(editor,{10,0},{20,0})}));
    REQUIRE(!editor.regionAt({15,5}) && editor.regionAt({1,1}) == outer);
    editor.startAutomatic();
    for (const auto& line : std::vector<Add>{{{0,0},{0,10}},{{5,0},{5,10}},{{10,0},{10,10}},{{0,0},{10,0}}})
        REQUIRE(editor.author(line));
    REQUIRE(editor.regionSet().size() == 0);
    REQUIRE(editor.create({0,10},{10,10}) && editor.regionSet().size() == 2);
    editor.undo();
    REQUIRE(editor.regionSet().size() == 0);
    editor.redo();
    REQUIRE(editor.author(Remove{edge(editor,{5,0},{5,10})}) && editor.regionSet().size() == 1);

    editor.startAutomatic();
    REQUIRE(editor.create({0,0},{10,10}) && editor.create({0,10},{10,0}));
    REQUIRE(editor.create({5,-5},{5,15}));
    const auto& net = *drawing(editor).network;
    REQUIRE(net.vertices.size() == 7 && net.edges.size() == 6 && editor.regionSet().size() == 0);
    const auto center = vertex(editor,{5,5});
    for (auto e : net.edges) REQUIRE(e.a == center || e.b == center);
    REQUIRE(editor.document().supports().size() == 3);
    REQUIRE(editor.create({5,5},{15,15}) && drawing(editor).network->edges.size() == 7);
    Issue issue;
    REQUIRE(!editor.author(Add{{5,5},{10,10},3}, &issue) && issue.reason == Error::Coincidence);
    REQUIRE(!editor.author(Add{{0,0},{std::numeric_limits<double>::infinity(),1}}, &issue));
    REQUIRE(issue.reason == Error::Geometry);
    editor.startAutomatic();
    REQUIRE(editor.create({0,0},{10,0}));
    REQUIRE(editor.author(Add{{4,1},{4,5},0,1}));
    REQUIRE(drawing(editor).network->edges.size() == 3 && vertex(editor,{4,0}));
    editor.undo();
    REQUIRE(drawing(editor).network->edges.size() == 1);
    editor.redo();
    REQUIRE(editor.author(Split{edge(editor,{4,0},{10,0}),{7,2}}) && vertex(editor,{7,0}));
    editor.startAutomatic();
    REQUIRE(editor.create({0,0},{10,0}) && editor.create({10,0},{10,10}) && editor.create({10,10},{0,10}));
    REQUIRE(editor.author(Add{{0,10},{0,0},std::nullopt}));
    REQUIRE(editor.regionSet().size() == 1 && editor.document().supports().size() == 3);
    const auto gap = edge(editor,{0,0},{0,10});
    REQUIRE(editor.author(SetWall{gap,true}) && editor.document().supports().size() == 4);
    REQUIRE(!editor.createRegion({{0,0},{1,0},{0,1}}));
    REQUIRE(!editor.author(Move{vertex(editor,{10,10}),{5,-1}},&issue));
    REQUIRE(issue.reason == Error::Ambiguous && editor.regionSet().size() == 1);
    editor.startAutomatic();
    REQUIRE(editor.create({0,0},{12,0}) && editor.create({0,10},{12,10}));
    REQUIRE(editor.author(Add{{3,1},{5,9},0,1,2}));
    REQUIRE(vertex(editor,{3,0}) && vertex(editor,{5,10}) && drawing(editor).network->edges.size() == 5);
    editor.undo();
    REQUIRE(drawing(editor).network->edges.size() == 2);
    editor.redo();
    REQUIRE(drawing(editor).network->edges.size() == 5);
    editor.startAutomatic();
    rectangle(editor,0,0,256,192);
    REQUIRE(editor.author(Add{{128,0},{128,192}}));
    const auto full = edge(editor,{128,0},{128,192});
    const auto original = editor.document().automatic;
    REQUIRE(editor.author(OpenSpan{full,{128,64},{128,128}}));
    REQUIRE(drawing(editor).network->edges.size() == 9 && editor.regionSet().size() == 2);
    REQUIRE(drawing(editor).vertical->panels.at(full).active);
    const auto centerEdge = edge(editor,{128,64},{128,128});
    REQUIRE(!drawing(editor).vertical->panels.at(centerEdge).active);
    REQUIRE(drawing(editor).vertical->panels.at(edge(editor,{128,128},{128,192})).active);
    editor.undo();
    REQUIRE(editor.document().automatic == original);
    editor.redo();
    REQUIRE(editor.pick({Kind::Face,1}) && !editor.pick({Kind::Wall,9999}));
    REQUIRE(editor.selection().kind == Kind::Face && editor.selection().id == 1);

    editor.startAutomatic();
    REQUIRE(editor.create({-8,-2},{18,0}) && editor.create({18,0},{5,9}) && editor.create({5,9},{-8,-2}));
    REQUIRE(editor.author(Paint{1,{{},{50,10,5}},{{},{80,30,20}}}));
    REQUIRE(editor.author(Move{vertex(editor,{5,9}),{5,-10}}));
    REQUIRE(editor.regionAt({5,-5}) == 1 && drawing(editor).faces.at(1).floor.color.r == 50);
    editor.startAutomatic();
    for (int i = 0; i < 131; ++i) REQUIRE(editor.create({double(i),0},{double(i),1}));
    int undone = 0;
    while (editor.canUndo()) { editor.undo(); ++undone; }
    REQUIRE(undone == 128 && drawing(editor).network->edges.size() == 3 && editor.dirty());
    REQUIRE(editor.create({150,0},{150,1}) && drawing(editor).network->edges.back().id == 132);
}

void continuity(SDL_Renderer* renderer, const path& dir, bool masked) {
    WallEditor editor;
    editor.startAutomatic();
    editor.importTexture(dir / (masked ? "mask.png" : "pattern.png"));
    REQUIRE(editor.author(Add{{64,-96},{64,96},1}));
    Preview3D preview;
    preview.syncGeometry(editor);
    REQUIRE(preview.overlaps({64,0}) && editor.regionSet().size() == 0);
    const auto frame = [&](vortex::CameraPose pose) {
        REQUIRE(preview.place(pose) && preview.update(editor,renderer,160,120));
        return std::make_tuple(preview.pixels, preview.buffers.depth, preview.buffers.wallDepthColumns);
    };
    const vortex::CameraPose left{0,0,0}, right{128,0,vortex::math::pi};
    const auto before = frame(left), back = frame(right);
    REQUIRE(editor.author(Add{{64,8},{96,8},std::nullopt}));
    REQUIRE(editor.author(Add{{32,-16},{96,-16},std::nullopt}));
    REQUIRE(editor.document().supports().size() == 1 && drawing(editor).network->edges.size() == 6);
    REQUIRE(frame(left) == before && frame(right) == back);
    const auto part = edge(editor,{64,-16},{64,8});
    REQUIRE(editor.author(SetWall{part,false}));
    REQUIRE(editor.document().supports().size() == 2 && frame(left) != before);
    REQUIRE(!preview.overlaps({64,0}));
    REQUIRE(editor.author(SetWall{part,true}));
    REQUIRE(frame(left) == before && frame(right) == back);
    REQUIRE(editor.author(SetWall{part,true,0}) && editor.document().supports().size() == 3);
    editor.undo();
    REQUIRE(frame(left) == before);
}
} // namespace

void checkAuthoring(SDL_Renderer* renderer, const std::filesystem::path& dir) {
    image(dir / "pattern.png", false);
    image(dir / "mask.png", true);
    stairs(renderer);
    topology();
    migration(dir);
    acceptance(renderer, dir);
    continuity(renderer, dir, false);
    continuity(renderer, dir, true);
}
