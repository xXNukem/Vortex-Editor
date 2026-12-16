#include "document.h"
#include "viewport.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace {
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(\
    std::to_string(__LINE__) + " failed " #condition); } while (false)

void equal(Point2D a, Point2D b) { CHECK(a.x == b.x && a.y == b.y); }

void inference() {
    LevelDocument doc;
    CHECK(detectGrid(doc) == GridSettings{});
    auto data = std::make_shared<GameData>();
    doc.game = data;
    auto& source = data->source;
    source.presentation.wallHeight = 32;
    source.presentation.yDown = true;
    source.grid.width = source.grid.height = 3;
    source.grid.spacing = 12.5;
    source.grid.origin = {-3.0625,1.1875};
    auto g = detectGrid(doc);
    CHECK(g.width == 25 && g.height == 25 && g.relative && g.interval == 3.125);
    equal(g.origin,{-6.125,-2.375});
    equal(source.grid.origin,{-3.0625,1.1875});
    source.grid = {};
    for (int i = 0; i < 32; ++i)
        source.boundaries.push_back({{{i*.25+.03125,i*.125+.015625},{.03125,.015625}}});
    g = detectGrid(doc);
    CHECK(g.width == 4 && g.height == 2 && g.interval == .25 && g.relative);
    equal(g.origin,{.0625,-.03125});
    source.boundaries.clear();
    for (int i = 0; i < 36; ++i)
        source.boundaries.push_back({{{i*8.,(i%6)*8.},{.125,.125}}});
    const auto detailed = detectGrid(doc);
    CHECK(detailed.width == 64 && detailed.height == 64 && detailed.interval == .25);
    g.automatic = false;
    g.height = 101;
    CHECK(detectGrid(doc,g) == g);
}

void precision() {
    GridSettings g;
    g.origin = {.125,-.125};
    g.interval = .25;
    equal(g.placement({0,0}),{-.125,.125});
    equal(g.placement({-.49,.98}),{-.375,.875});
    const Point2D p{123456789.82532,-9712.10231};
    equal(g.movement(p,{}),p);
    equal(g.movement(p,{.56,0}),{123456790.375,p.y});
    g.relative = true;
    equal(g.movement(p,{.124,-.124}),p);
    equal(g.movement(p,{.125,-.125}),{p.x+.25,p.y-.25});
    for (int i = 0; i < 1000; ++i) {
        const auto d = i*.25;
        equal(g.movement(p,{d,-d}),{p.x+d,p.y-d});
    }
    g.snap = false;
    equal(g.movement(p,{.1234,0}),{p.x+.1234,p.y});
    equal(g.placement(p),p);
    g.divisions = 7;
    g.height = 21;
    for (double zoom : {.03125,.5,1.,2.,64.}) {
        const auto step = g.visualStep(zoom);
        CHECK(step.x*zoom >= 12 && step.y*zoom >= 12 && g.interval == .25);
    }
    g.width = std::numeric_limits<double>::infinity();
    CHECK(!g.valid());
    g.width = 32;
    g.radius = std::numeric_limits<double>::quiet_NaN();
    CHECK(!g.valid());
}

void targets() {
    WallTools t;
    auto& e = t.editor;
    CHECK(e.create({-100,0},{100,0}));
    CHECK(e.create({25,-80},{25,80}));
    auto& g = t.grid;
    auto resolve = [&](Point2D p) { return t.index.resolve(e,g,{p,g.placement(p),5}); };
    CHECK(resolve({-98,-1}).kind == Capture::Vertex);
    auto hit = resolve({23,2});
    CHECK(hit.kind == Capture::Intersection);
    equal(hit.display,{25,0});
    g.midpoints = true;
    hit = resolve({4,2});
    CHECK(hit.kind == Capture::Midpoint);
    equal(hit.display,{0,0});
    hit = resolve({50,-2});
    CHECK(hit.kind == Capture::Segment);
    equal(hit.display,{50,0});
    g.horizontal = g.vertical = true;
    hit = resolve({-99,79});
    CHECK(hit.kind == Capture::Aligned && hit.guideX && hit.guideY);
    equal(hit.display,{-100,80});
    CHECK(resolve({45,35}).kind == Capture::Lattice);
    g.absolute = false;
    CHECK(resolve({45,35}).kind == Capture::Free);
    CHECK(t.index.builds() == 1);
    e.undo();
    CHECK(resolve({25,48}).kind == Capture::Free && t.index.builds() == 2);
    e.startAutomatic();
    CHECK(e.author(authoring::Add{{-40,0},{40,0},0}));
    CHECK(e.author(authoring::Add{{0,-40},{0,40},0}));
    g.vertices = false;
    CHECK(resolve({1,1}).kind == Capture::Intersection);
    Viewport2D view;
    g.radius = 5;
    g.captureMoves = true;
    g.horizontal = g.vertical = false;
    const Point2D start{0,30};
    CHECK(t.motion(view,start,{20,-28}).kind == Capture::Midpoint);
    t.bypass = true;
    equal(t.motion(view,start,{20,-28}).display,{20,2});
}

void translate() {
    vortex::world::Level level;
    level.boundaries.push_back({{{.125,.25},{1.125,.25}}});
    level.boundaries.push_back({{{1.125,.25},{1.125,1.5}}});
    level.entities.push_back({"Marker",{.3,.4}});
    level.entities.push_back({"Marker",{.4,.4}});
    WallTools t;
    auto& e = t.editor;
    e.reset(importGameLevel("local",0,level));
    t.loadGrid();
    const auto drawing = e.document().automatic;
    const auto sprites = e.document().sprites;
    const auto& net = *drawing->network;
    const auto edge = net.edges.front();
    const auto p = net.vertices.at(edge.a), q = net.vertices.at(edge.b);
    t.selectGroup(edge.id,0,0,false,p);
    t.selectGroup(0,edge.a,0,false,p);
    CHECK(t.group.vertices.size() == 1);
    t.selectGroup(edge.id,0,0,false,p);
    t.selectGroup(0,0,sprites.begin()->first,true,p);
    CHECK(t.drag == WallTools::Part::Group && t.group.vertices.size() == 2);
    t.group.shift = {.125,-.375};
    CHECK(t.apply(t.group));
    const auto moved = e.document().automatic;
    const auto& points = moved->network->vertices;
    equal(points.at(edge.a),{p.x+.125,p.y-.375});
    equal(points.at(edge.b),{q.x+.125,q.y-.375});
    for (auto [id,point] : net.vertices)
        if (id != edge.a && id != edge.b) equal(points.at(id),point);
    const auto copy = e.document().sprites;
    CHECK(copy.begin()->second.position.x == sprites.begin()->second.position.x+.125);
    CHECK(copy.rbegin()->second == sprites.rbegin()->second);
    e.undo();
    CHECK(!e.canUndo() && !e.dirty() && e.document().sprites == sprites && *drawing == *e.document().automatic);
    e.redo();
    CHECK(e.document().sprites == copy && *moved == *e.document().automatic);
    e.undo();
    CHECK(!e.author(authoring::Translate{{edge.a},{sprites.begin()->first},{q.x-p.x,q.y-p.y}}));
    CHECK(!e.dirty() && e.document().sprites == sprites && *drawing == *e.document().automatic);
    CHECK(e.author(authoring::Translate{{},{sprites.begin()->first,sprites.rbegin()->first},{.25,-.25}}));
    CHECK(e.document().automatic == drawing && e.document().sprites.rbegin()->second.position.x ==
          sprites.rbegin()->second.position.x+.25);
    e.undo();
    CHECK(!e.dirty() && e.document().sprites == sprites);
}


void persistence() {
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path()/("vortex-grid-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(dir));
    const auto path = dir/"scratch.velevel";
    WallTools t;
    auto& e = t.editor;
    e.startAutomatic();
    t.loadGrid();
    CHECK(e.author(authoring::Add{{-.167890123456789,17.625},{100.0325,-10},0}));
    const auto drawing = e.document().automatic;
    const auto revision = e.revision();
    e.markSaved();
    auto g = t.grid;
    g.automatic = false;
    g.interval = .03125;
    g.width = .625;
    g.height = 9;
    g.origin = {-35.609,1.123456789012345};
    g.opacity = .7f;
    g.horizontal = g.vertical = g.midpoints = true;
    g.major = 3;
    g.captureMoves = true;
    g.axes = false;
    g.minorColor = {1,.75f,.5f,.2f};
    GridSettings parsed;
    CHECK(readGridPreference(gridPreference(g),parsed) && parsed == g);
    CHECK(!readGridPreference("{}",parsed) && parsed == g);
    t.changeGrid(g);
    CHECK(e.revision() == revision && e.dirty() && e.document().automatic == drawing);
    saveDocument(path,e);
    openDocument(path,e);
    t.loadGrid();
    CHECK(!e.dirty() && t.grid == g && t.initialGrid == GridSettings{} && *drawing == *e.document().automatic);
    const auto clean = e.document().automatic;
    auto json = nlohmann::json::parse(std::ifstream(path));
    json["editor"]["grid"]["interval"] = 0;
    std::ofstream(path) << json;
    bool rejected = false;
    try { openDocument(path,e); } catch (const std::exception&) { rejected = true; }
    CHECK(rejected && e.document().automatic == clean && !e.dirty());
    t.defaults = g;
    e.reset();
    t.loadGrid();
    CHECK(t.grid == g && !e.dirty() && e.document().grid);
    CHECK(e.create({.123456789,-.25},{34,-2}));
    saveDocument(path,e);
    const auto legacy = readDocument(path);
    CHECK(legacy.grid && legacy.grid->current == g && legacy.walls == e.walls());
    fs::remove(path);
    fs::remove(dir);
}
}

int main() try {
    inference();
    precision();
    targets();
    translate();
    persistence();
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
