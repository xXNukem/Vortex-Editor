#include "document.h"
#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#include <png.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <stdexcept>

namespace fs = std::filesystem;
using Json = nlohmann::json;
#define CHECK(test) do { if (!(test)) throw std::runtime_error( \
    "Line " + std::to_string(__LINE__) + " failed: " #test); } while (false)

namespace {
struct TempDirectory {
    fs::path path = fs::temp_directory_path() / ("ve-regions-" + std::to_string(std::random_device{}()));
    TempDirectory() { CHECK(fs::create_directory(path)); }
    ~TempDirectory() { std::error_code ec; fs::remove_all(path, ec); }
};

void editing(const fs::path& dir) {
    WallEditor editor;
    const auto& level = editor.document();
    CHECK(editor.createRegion({{-64, -32}, {0, -32}, {0, 32}, {-64, 32}}));
    const auto left = editor.selectedRegion();
    CHECK(editor.createRegion({{0, -32}, {64, -32}, {64, 0}, {32, 0}, {32, 32}, {0, 32}}));
    const auto right = editor.selectedRegion();
    CHECK(editor.regionAt({0, 20}) == left && editor.regionAt({16, 20}) == right);
    CHECK(editor.regionAt({48, 20}) == 0 && level.walls.empty());
    const auto original = level.regions;
    editor.markSaved();
    editor.selectRegion(left);
    CHECK(editor.splitEdge(1) && editor.selectedRegion() == left);
    CHECK(level.regions.at(left).contour.size() == 5 && level.regions.at(right).contour.size() == 7);
    CHECK(!editor.removeVertex(2) && !editor.regionError().empty());
    editor.undo();
    CHECK(!editor.dirty() && level.regions == original);
    const auto revision = editor.regionRevision();
    CHECK(!editor.createRegion({{0, 0}, {2, 1}, {-3, 10}}));
    CHECK(!editor.createRegion({{0, 0}, {2, 2}, {0, 2}, {2, 0}}));
    CHECK(!editor.createRegion({{0, 0}, {1, 0}}));
    CHECK(!editor.createRegion(original.at(left).contour));
    auto bad = original.at(left);
    bad.contour[1].x = 16;
    CHECK(!editor.editRegion(bad));
    bad = original.at(left);
    bad.ceiling.material = 77;
    CHECK(!editor.editRegion(bad));
    CHECK(editor.regionRevision() == revision && editor.regionAt({0, 0}) == left);
    CHECK(editor.canRedo() && !editor.dirty() && level.regions == original);
    editor.redo();
    CHECK(editor.dirty() && level.regions.at(right).contour.size() == 7);
    editor.undo();
    CHECK(editor.splitEdge(3) && editor.removeVertex(4) && !editor.dirty());
    auto region = original.at(left);
    region.contour[0].x = std::nextafter(-64., -65.);
    CHECK(editor.editRegion(region));
    region.floor.color = {11, 22, 33};
    CHECK(editor.editRegion(region));
    editor.undo();
    CHECK(level.regions.at(left).floor == original.at(left).floor);
    editor.undo();
    CHECK(!editor.dirty());
    editor.redo();
    editor.redo();
    auto planes = level.planes;
    planes.mode = SurfaceMode::Regions;
    CHECK(editor.setPlanes(planes));
    const auto file = dir / "level.velevel";
    saveDocument(file, editor);
    auto root = Json::parse(std::ifstream(file));
    CHECK(root["version"] == 5 && root["surfaceMode"] == "regions");
    auto& entries = root["regions"];
    entries[1]["id"] = "18446744073709551615";
    std::swap(entries[0], entries[1]);
    std::ofstream(file) << root;
    openDocument(file, editor);
    CHECK(!editor.dirty() && !editor.canUndo() && !editor.selectedRegion());
    CHECK(level.planes == planes && level.regions.at(left) == region);
    CHECK(editor.regionAt({0, 0}) == left && editor.regionAt({1, 0}) == UINT64_MAX);
    CHECK(editor.createRegion({{100, 100}, {200, 150}, {150, 100}}));
    CHECK(editor.selectedRegion() == 2);
    editor.eraseSelected();
    CHECK(!editor.dirty());
    editor.undo();
    CHECK(editor.selectedRegion() == 2 && editor.dirty());
    const auto saved = level.regions;
    auto reject = [&](const Json& data) {
        std::ofstream(file) << data;
        try { openDocument(file, editor); }
        catch (const std::exception& e) {
            CHECK(*e.what() && level.regions == saved && editor.selectedRegion() == 2);
            CHECK(editor.regionAt({1, 0}) == UINT64_MAX && editor.canRedo());
            return;
        }
        throw std::runtime_error("Invalid region file accepted");
    };
    auto invalid = root;
    invalid["surfaceMode"] = "auto";
    reject(invalid);
    invalid = root;
    invalid["regions"][1]["floor"]["material"] = 1;
    reject(invalid);
    invalid = root;
    invalid["regions"][1]["id"] = entries[0]["id"];
    reject(invalid);
    invalid = root;
    invalid["surfaceMode"] = "global";
    invalid["regions"][1]["contour"] = entries[0]["contour"];
    reject(invalid);
    editor.redo();
    CHECK(!editor.dirty());
}

void rendering(SDL_Renderer* renderer, const fs::path& dir) {
    WallEditor editor;
    Preview3D preview;
    auto draw = [&] { CHECK(preview.update(editor, renderer, 160, 120)); };
    draw();
    const auto background = preview.pixels;
    const auto path = dir / "tile.png";
    png_image tile{};
    tile.version = PNG_IMAGE_VERSION;
    tile.width = tile.height = 2;
    tile.format = PNG_FORMAT_RGB;
    const std::uint8_t rgb[]{220, 0, 0, 220, 0, 0, 220, 0, 0, 220, 0, 0};
    CHECK(png_image_write_to_file(&tile, path.string().c_str(), 0, rgb, 0, nullptr));
    editor.importTexture(path);
    auto planes = editor.document().planes;
    planes.mode = SurfaceMode::Global; // Explicit historical path for the comparison below.
    planes.floor.material = planes.ceiling.material = 1;
    CHECK(editor.setPlanes(planes));
    draw();
    const auto global = preview.pixels;
    CHECK(global != background);
    editor.markSaved();
    planes.mode = SurfaceMode::Regions;
    CHECK(editor.setPlanes(planes));
    draw();
    CHECK(preview.pixels == background && editor.dirty());
    editor.undo();
    draw();
    CHECK(preview.pixels == global && !editor.dirty());
    editor.redo();
    CHECK(editor.createRegion({{48, 0}, {96, 0}, {96, 64}, {48, 64}}));
    const auto& level = editor.document();
    auto region = level.regions.at(editor.selectedRegion());
    region.floor.material = region.ceiling.material = 1;
    CHECK(editor.editRegion(region));
    CHECK(editor.createRegion({{48, -64}, {96, -64}, {96, 0}, {48, 0}}));
    auto other = level.regions.at(editor.selectedRegion());
    other.floor.color = {0, 199, 0};
    other.ceiling.color = {0, 0, 177};
    CHECK(editor.editRegion(other));
    const auto revision = editor.regionRevision();
    const auto* image = level.materials.at(1).image->texture.pixels.data();
    draw();
    auto pixel = [&](int x, int y) { return preview.pixels[y * 160 + x]; };
    // Looking along +X from outside. Both rows are about 64 units ahead.
    CHECK(pixel(40, 100) == vortex::packOpaqueRgb(220, 0, 0));
    CHECK(pixel(40, 19) == pixel(40, 100));
    CHECK(pixel(120, 100) == vortex::packOpaqueRgb(0, 199, 0));
    CHECK(pixel(120, 19) == vortex::packOpaqueRgb(0, 0, 177));
    CHECK(pixel(40, 70) == background[70 * 160 + 40] && pixel(40, 119) == background.back());
    const auto both = preview.pixels;
    // Both sides of the shared edge meet. No background column may leak through.
    for (int x = 0; x < 160; ++x)
        CHECK(pixel(x, 100) == (x < 80 ? vortex::packOpaqueRgb(220, 0, 0) : vortex::packOpaqueRgb(0, 199, 0)));
    other.floor.material = 1;
    CHECK(editor.editRegion(other));
    draw();
    CHECK(pixel(120, 100) == pixel(40, 100));
    editor.undo();
    draw();
    CHECK(preview.pixels == both);
    preview.navigate(editor, 1, 0, .1);
    CHECK(preview.update(editor, renderer, 321, 241));
    CHECK(preview.pixels.size() == 321 * 241 && editor.regionRevision() == revision);
    CHECK(image == level.materials.at(1).image->texture.pixels.data());
    planes.mode = SurfaceMode::Global;
    CHECK(editor.setPlanes(planes));
    CHECK(preview.place({0, 0, 0}));
    draw();
    CHECK(preview.pixels == global && level.regions.size() == 2);
    const auto file = dir / "shared.velevel";
    saveDocument(file, editor);
    openDocument(file, editor);
    CHECK(level.planes == planes && level.regions.size() == 2);
    planes.mode = SurfaceMode::Regions;
    CHECK(editor.setPlanes(planes));
    draw();
    CHECK(preview.pixels == both);

    // Cross the last wall. Only movement changes when collision is toggled.
    CHECK(editor.create({96, -64}, {96, 64}));
    editor.markSaved();
    const auto prepared = editor.regionRevision();
    preview.syncGeometry(editor);
    CHECK(preview.place({0, 0, 0}));
    draw();
    const auto wall = preview.pixels;
    preview.collision = false;
    draw();
    CHECK(preview.pixels == wall);
    preview.collision = true;
    for (int i = 0; i < 15; ++i) preview.navigate(editor, 1, 0, .1);
    CHECK(preview.camera.x < 96);
    preview.collision = false;
    for (int i = 0; i < 5; ++i) preview.navigate(editor, 1, 0, .1);
    draw();
    CHECK(preview.camera.x > 96 && preview.pixels == background);
    CHECK(!editor.dirty() && editor.regionRevision() == prepared);
    CHECK(level.planes.mode == SurfaceMode::Regions && level.regions.size() == 2);
    preview.collision = true;
    CHECK(preview.place({0, 0, 0}));
    fs::remove(dir / level.materials.at(1).reference);
    openDocument(file, editor);
    CHECK(editor.setPlanes(planes));
    draw();
    const auto color = level.materials.at(1).fallback;
    CHECK(pixel(40, 100) == vortex::packOpaqueRgb(color.r, color.g, color.b));
}

void interaction(SDL_Window* window, SDL_Renderer* renderer) {
    Workspace workspace;
    CHECK(initUI(window, renderer, workspace, nullptr));
    auto& tools = workspace.tools;
    auto& editor = tools.editor;
    auto& io = ImGui::GetIO();
    auto frame = [&] {
        beginFrame(window, workspace);
        CHECK(drawWorkspace(workspace));
        renderFrame(renderer);
        CHECK(SDL_RenderPresent(renderer));
    };
    auto key = [&](ImGuiKey code) {
        io.AddKeyEvent(code, true);
        frame();
        io.AddKeyEvent(code, false);
        frame();
    };
    auto move = [&](double x, double y) {
        const auto p = workspace.view.worldToScreen({x, y});
        io.AddMousePosEvent(std::round(p.x), std::round(p.y));
        frame();
    };
    auto button = [&](bool down) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        frame();
    };
    auto click = [&](double x, double y) { move(x, y); button(true); button(false); };
    frame();
    frame();
    // Exercise the real startup and File > New paths without clicking Regions.
    auto& preview = workspace.preview;
    auto& files = workspace.files;
    const auto& level = editor.document();
    CHECK(level.planes.mode == SurfaceMode::Regions && !editor.dirty());
    auto legacy = level.planes;
    legacy.mode = SurfaceMode::Global;
    CHECK(level.automatic && !editor.setPlanes(legacy));
    CHECK(editor.create({1,1},{5,1}));
    files.request(FileAction::New, tools);
    CHECK(files.stage() == FileStage::Confirm);
    files.respond(FileChoice::Discard, tools);
    CHECK(level.planes.mode == SurfaceMode::Regions && !editor.dirty() && !editor.canUndo());
    preview.active = true;
    frame();
    CHECK(preview.texture && preview.buffers.wallCoverage.size() == std::size_t(preview.texture->w));
    const auto empty = preview.pixels;
    preview.active = false;
    frame();
    CHECK(level.automatic && tools.tool == WallTools::Tool::Wall);
    key(ImGuiKey_R);
    CHECK(tools.tool == WallTools::Tool::Region);
    click(-32,-32); click(32,-32); click(32,32); click(-32,32); click(-32,-32);
    CHECK(editor.regionSet().size() == 1 && level.supports().empty() && !tools.first);
    editor.startAutomatic();
    key(ImGuiKey_W);
    CHECK(tools.tool == WallTools::Tool::Wall);
    click(-64,-64); click(64,-64);
    click(64,-64); click(64,64);
    click(64,64); click(-64,64);
    CHECK(!editor.regionSet().size());
    click(-64,64); click(-64,-64);
    CHECK(editor.regionSet().size() == 1 && editor.regionAt({0,0}));
    click(0,-64); click(0,64);
    CHECK(editor.regionSet().size() == 2 && level.automatic->network->vertices.size() == 6);
    key(ImGuiKey_V);
    click(-32,32);
    CHECK(editor.selection().kind == authoring::Kind::Face);
    const auto face = editor.selection().id;
    const auto savedScale = workspace.zoomPercent;
    workspace.zoomPercent = 100;
    editor.markSaved();
    preview.active = true;
    frame();
    frame();
    const auto original = preview.pixels;
    const auto heightOrigin = ImGui::FindWindowByName("Inspector")->InnerRect.Min;
    const auto scale = ImGui::GetStyle().FontScaleMain;
    const auto heightPointer = [&](float dx) {
        io.AddMousePosEvent(heightOrigin.x + (28 + dx) * scale, heightOrigin.y + 102 * scale);
        frame();
    };
    heightPointer(0);
    button(true);
    heightPointer(24);
    heightPointer(36);
    frame();
    CHECK(editor.space(face).floor > 0 && !editor.dirty() && preview.pixels != original);
    key(ImGuiKey_Escape);
    button(false);
    CHECK(editor.space(face).floor == 0 && !editor.dirty());
    heightPointer(42);
    button(true);
    heightPointer(58);
    heightPointer(74);
    button(false);
    CHECK(editor.space(face).floor > 0 && editor.dirty());
    editor.undo();
    CHECK(editor.space(face).floor == 0 && !editor.dirty());
    preview.active = false;
    frame();
    workspace.zoomPercent = savedScale;
    frame();
    click(0,32);
    click(0,32);
    CHECK(editor.selection().kind == authoring::Kind::Vertex);
    CHECK(level.automatic->network->vertices.size() == 7);
    key(ImGuiKey_Backspace);
    CHECK(level.automatic->network->vertices.size() == 6);
    editor.undo();
    editor.undo();
    CHECK(!editor.dirty());
    click(0,32);
    CHECK(editor.selection().kind == authoring::Kind::Wall);
    const auto selectedEdge = tools.selectedEdge();
    CHECK(selectedEdge);
    move(0,64); button(true); move(32,64); button(false);
    CHECK(editor.selection().kind == authoring::Kind::Vertex);
    CHECK(level.automatic->network->vertices.at(editor.selection().id).x == 32);
    editor.undo();
    CHECK(level.automatic->network->vertices.at(editor.selection().id).x == 0);
    CHECK(tools.apply(authoring::SetWall{selectedEdge,false}));
    frame();
    CHECK(!preview.overlaps({0,32}) && editor.regionSet().size() == 2);
    editor.reset(); // The remaining gestures exercise manual v5 contours.
    frame();
    key(ImGuiKey_R);
    click(-65, -62);
    click(64, -64);
    key(ImGuiKey_Enter);
    CHECK(!editor.dirty() && !editor.regionError().empty() && tools.outline.size() == 2);
    click(64, 64);
    click(-64, 64);
    click(-64, -64);
    CHECK(editor.selectedRegion() == 1 && editor.walls().empty() && tools.outline.empty());
    const auto ring = [&]() -> const auto& { return editor.document().regions.at(1).contour; };
    CHECK(ring().size() == 4 && ring()[0].x == -64);
    // A region edit alone must refresh a cached wall-free preview.
    const auto revision = editor.regionRevision();
    preview.active = true;
    frame();
    const auto inside = preview.pixels;
    CHECK(inside != empty && editor.regionAt({preview.camera.x, preview.camera.y}) == 1);
    CHECK(inside.front() == vortex::packOpaqueRgb(62, 77, 95));
    CHECK(inside.back() == vortex::packOpaqueRgb(94, 103, 111));
    preview.collision = false;
    frame();
    CHECK(preview.pixels == inside);
    CHECK(preview.place({128, 0, 0}));
    frame();
    CHECK(preview.pixels == empty);
    preview.collision = true;
    CHECK(preview.place({0, 0, 0}));
    frame();
    CHECK(preview.pixels == inside && editor.regionRevision() == revision);
    editor.undo();
    frame();
    CHECK(preview.pixels == empty && !editor.dirty());
    editor.redo();
    frame();
    CHECK(preview.pixels == inside);
    preview.active = false;
    frame();
    editor.markSaved();
    workspace.zoomPercent = 125;
    frame();
    frame();
    move(0, 0);
    button(true);
    move(16, 0);
    move(32, 0);
    button(false);
    CHECK(editor.dirty() && ring()[0].x == -32);
    editor.undo();
    CHECK(!editor.dirty() && ring()[0].x == -64);
    move(-64, -64);
    button(true);
    move(64, 64);
    button(false);
    CHECK(!editor.dirty() && editor.canRedo() && !editor.regionError().empty());
    move(-64, -64);
    button(true);
    move(-96, -64);
    button(false);
    CHECK(ring()[0].x == -96 && !editor.canRedo());
    key(ImGuiKey_R);
    click(96, 0);
    key(ImGuiKey_Escape);
    CHECK(tools.outline.empty() && tools.tool == WallTools::Tool::Select);
    click(16, 0);
    CHECK(editor.selectedRegion() == 1);
    key(ImGuiKey_Delete);
    CHECK(editor.document().regions.empty() && !editor.regionAt({16, 0}));
    editor.undo();
    CHECK(editor.regionAt({16, 0}) == 1);
    workspace.zoomPercent = 100;
    frame();
    frame();
    const auto top = ImGui::FindWindowByName("Inspector")->InnerRect.Min;
    auto inspector = [&](float x, float y) {
        const auto scale = ImGui::GetStyle().FontScaleMain;
        io.AddMousePosEvent(top.x + x * scale, top.y + y * scale);
        frame();
        button(true);
        button(false);
        frame();
    };
    inspector(35, 17);
    CHECK(level.planes.mode == SurfaceMode::Global);
    editor.markSaved();
    inspector(121, 17);
    CHECK(editor.document().planes.mode == SurfaceMode::Regions && editor.dirty());
    editor.undo();
    CHECK(!editor.dirty());
    editor.redo();
    frame();
    editor.markSaved();
    inspector(25, 137);
    io.AddInputCharactersUTF8("127");
    frame();
    key(ImGuiKey_Enter);
    CHECK(editor.document().regions.at(1).floor.color.r == 127);
    editor.undo();
    CHECK(!editor.dirty());
    frame();
    inspector(55, 330);
    io.AddInputCharactersUTF8("-128");
    frame();
    key(ImGuiKey_Enter);
    CHECK(ring().front().x == -128);
    editor.undo();
    CHECK(!editor.dirty() && ring().front().x == -96);
    CHECK(editor.create({-96, -64}, {64, -64}));
    click(0, -64);
    CHECK(editor.selected());
    io.AddKeyEvent(ImGuiMod_Shift, true);
    frame();
    click(0, -64);
    io.AddKeyEvent(ImGuiMod_Shift, false);
    frame();
    CHECK(editor.selectedRegion() == 1 && !editor.selected());
    shutdownUI(workspace);
}
} // namespace

void checkAuthoring(SDL_Renderer* renderer, const fs::path& dir);

int main(int, char**) try {
    TempDirectory dir;
    editing(dir.path);
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* window;
    SDL_Renderer* renderer;
    CHECK(SDL_CreateWindowAndRenderer("Region tests", 1024, 640,
          SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer));
    rendering(renderer, dir.path);
    checkAuthoring(renderer, dir.path);
    interaction(window, renderer);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
