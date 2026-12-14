#include "document.h"
#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <png.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <stdexcept>

namespace fs = std::filesystem;
#define CHECK(test) do { if (!(test)) throw std::runtime_error( \
    "Line " + std::to_string(__LINE__) + " failed: " #test); } while (false)

namespace {
struct TempDirectory {
    fs::path path = fs::temp_directory_path() / ("ve-sprites-" + std::to_string(std::random_device{}()));
    TempDirectory() { CHECK(fs::create_directory(path)); }
    ~TempDirectory() { std::error_code ec; fs::remove_all(path, ec); }
};

template<typename Operation>
void rejects(Operation operation) {
    try { operation(); }
    catch (const std::exception& e) { CHECK(*e.what()); return; }
    throw std::runtime_error("Expected failure");
}

void png(const fs::path& path, bool solid) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = image.height = 2;
    image.format = PNG_FORMAT_RGBA;
    std::uint8_t pixels[]{0,0,0,255, 255,0,0,0, 0,255,0,128, 255,255,255,127};
    if (solid)
        for (int i = 0; i < 16; i += 4) {
            pixels[i] = pixels[i + 1] = 0;
            pixels[i + 2] = pixels[i + 3] = 255;
        }
    CHECK(png_image_write_to_file(&image, path.string().c_str(), 0, pixels, 0, nullptr));
}

void files(const fs::path& dir, const fs::path& mask, const fs::path& blue) {
    WallEditor editor;
    CHECK(!editor.createSprite({0, 0}));
    const auto invalid = dir / "bad.png";
    std::ofstream(invalid) << "not a PNG";
    rejects([&] { editor.importSprite(invalid); });
    CHECK(!editor.dirty());
    editor.importSprite(mask);
    const auto& level = editor.document();
    const auto image = level.spriteResources.at(1).image;
    CHECK(image && image->indices == std::vector<std::uint8_t>({1, 0, 1, 0}));
    CHECK(image->texture.pixels[0].r == 0 && image->texture.pixels[1].r == 255);
    CHECK(level.materials.empty() && editor.dirty());
    editor.undo();
    CHECK(level.spriteResources.empty() && !editor.dirty());
    editor.redo();
    CHECK(editor.createSprite({-10.123456789012345, -25}));
    auto first = *editor.selectedSprite();
    first.height = 0;
    CHECK(!editor.previewSprite(first));
    first.height = 45.123456789012345;
    first.z = INFINITY;
    CHECK(!editor.previewSprite(first));
    first.z = -4.25;
    first.flipX = first.flipY = true;
    CHECK(editor.previewSprite(first));
    editor.commit();
    CHECK(editor.createSprite({-12, 1}));
    const auto second = *editor.selectedSprite();
    CHECK(first.id != second.id && first.resource == second.resource);
    editor.markSaved();
    editor.importSprite(blue);
    auto next = second;
    next.resource = 2;
    CHECK(editor.previewSprite(next));
    editor.commit();
    editor.undo();
    CHECK(*editor.selectedSprite() == second && editor.dirty());
    editor.undo();
    CHECK(!editor.dirty());
    editor.redo();
    editor.redo();
    CHECK(*editor.selectedSprite() == next && editor.dirty());

    editor.importTexture(blue);
    CHECK(editor.create({2, 1}, {2, -1}));
    CHECK(editor.setPlanes({{1, {}}, {1, {}}, 17.5, SurfaceMode::Global}));
    const auto path = dir / "room.velevel";
    writeDocument(path, level);
    editor.markSaved();
    const auto copy = dir / "copy";
    fs::create_directory(copy);
    writeDocument(copy / "room.velevel", level);
    auto loaded = readDocument(copy / "room.velevel");
    CHECK(loaded.sprites == level.sprites && loaded.spriteResources == level.spriteResources);
    CHECK(loaded.planes == level.planes && loaded.walls == level.walls && loaded.materials == level.materials);
    CHECK(loaded.spriteResources.at(1).image->indices == image->indices);
    const auto file = copy / loaded.spriteResources.at(1).reference;
    std::ofstream(file) << "conflict";
    rejects([&] { writeDocument(copy / "room.velevel", level); });
    CHECK(readDocument(copy / "room.velevel").sprites == level.sprites);
    fs::remove(file);
    editor.reset(readDocument(copy / "room.velevel"));
    writeDocument(copy / "missing.velevel", level);
    CHECK(readDocument(copy / "missing.velevel").sprites == loaded.sprites);
    CHECK(!editor.canUndo() && !editor.dirty() && !editor.selectedSprite());
    CHECK(!level.spriteResources.at(1).image && level.sprites.at(first.id) == first);
    editor.importSprite(blue, 1);
    CHECK(editor.dirty() && level.spriteResources.at(1).image && level.sprites == loaded.sprites);
    editor.undo();
    CHECK(!editor.dirty() && !level.spriteResources.at(1).image);

    using Json = nlohmann::json;
    auto root = Json::parse(std::ifstream(path));
    CHECK(root["version"] == 5);
    const auto test = dir / "test.velevel";
    auto bad = [&](const Json& j) {
        std::ofstream(test) << j;
        rejects([&] { readDocument(test); });
    };
    for (auto key : {"sprites", "spriteResources"}) {
        auto j = root;
        j[key].push_back(j[key].at(0));
        bad(j);
        j.erase(key);
        bad(j);
    }
    for (auto key : {"height", "resource", "flipX", "id"}) {
        auto j = root;
        j["sprites"][0][key] = 0;
        bad(j);
    }
    auto j = root;
    j["spriteResources"][0]["texture"] = "../sprite.png";
    bad(j);
    j = root;
    j["sprites"][0]["id"] = "18446744073709551615";
    std::ofstream(test) << j;
    editor.reset(readDocument(test));
    CHECK(level.sprites.count(UINT64_MAX) && editor.createSprite({0, 0}) && editor.selectedSprite()->id == 1);
    root.erase("regions");
    root.erase("surfaceMode");
    root["version"] = 4;
    std::ofstream(test) << root;
    const auto v4 = readDocument(test);
    CHECK(v4.sprites == loaded.sprites && v4.spriteResources == loaded.spriteResources);
    CHECK(v4.planes == loaded.planes && v4.regions.empty() && v4.planes.mode == SurfaceMode::Global);
    root.erase("sprites");
    root.erase("spriteResources");
    for (int v : {3, 2, 1}) {
        root["version"] = v;
        if (v == 2) root.erase("planes");
        if (v == 1) root.erase("materials");
        std::ofstream(test) << root;
        const auto old = readDocument(test);
        CHECK(old.regions.empty() && old.planes.mode == SurfaceMode::Global);
        CHECK(old.sprites.empty() && old.spriteResources.empty() && old.walls == loaded.walls);
        if (v == 3) CHECK(old.planes == loaded.planes);
    }
}

void render(SDL_Renderer* renderer, const fs::path& mask, const fs::path& blue) {
    WallEditor editor;
    Preview3D preview;
    editor.importTexture(blue);
    editor.importTexture(blue);
    CHECK(editor.setPlanes({{1, {}}, {2, {}}, 64, SurfaceMode::Global}));
    editor.importSprite(mask);
    CHECK(preview.place({-128, -128, 0}));
    auto draw = [&] { CHECK(preview.update(editor, renderer, 160, 120)); };
    auto pixel = [&](int x, int y) { return preview.pixels[y * 160 + x]; };
    const auto black = vortex::packOpaqueRgb(0, 0, 0);
    const auto green = vortex::packOpaqueRgb(0, 255, 0);
    const auto background = vortex::packOpaqueRgb(0, 0, 255);
    draw();
    const auto empty = preview.pixels;
    CHECK(editor.createSprite({-64, -128}));
    auto sprite = *editor.selectedSprite();
    auto change = [&] {
        CHECK(editor.previewSprite(sprite));
        editor.commit();
        draw();
    };
    sprite.height = 64;
    change();
    CHECK(pixel(60, 40) == black && pixel(60, 80) == green);
    CHECK(pixel(100, 40) == background && pixel(100, 80) == background);
    const auto original = preview.pixels;
    sprite.flipX = true;
    change();
    CHECK(pixel(60, 40) == background && pixel(100, 40) == black);
    sprite.flipY = true;
    change();
    CHECK(pixel(100, 40) == green && pixel(100, 80) == black);
    sprite.z = 16;
    change();
    CHECK(pixel(100, 50) == black && pixel(100, 90) == background);
    sprite.flipX = sprite.flipY = false;
    sprite.z = 0;
    change();
    CHECK(preview.pixels == original);
    // The shared ceiling's extra pass must not paint over the upper sprite.
    CHECK(editor.setPlanes({{1, {}}, {1, {}}, 64, SurfaceMode::Global}));
    draw();
    CHECK(preview.pixels == original);
    editor.undo();
    editor.importSprite(blue, 1);
    draw();
    CHECK(preview.pixels == empty);
    editor.undo();
    draw();
    CHECK(preview.pixels == original);
    editor.importSprite(blue);
    CHECK(editor.createSprite({-32, -128}));
    auto far = *editor.selectedSprite();
    far.height = 64;
    CHECK(editor.previewSprite(far));
    editor.commit();
    CHECK(editor.setPlanes({}));
    draw();
    CHECK(pixel(60, 40) == black && pixel(100, 40) == background);
    CHECK(editor.create({-96, -200}, {-96, -60}));
    draw();
    const auto hidden = preview.pixels;
    CHECK(pixel(60, 40) != black && pixel(100, 40) != background);
    editor.selectSprite(far.id);
    editor.eraseSelected();
    editor.selectSprite(sprite.id);
    editor.eraseSelected();
    draw();
    CHECK(preview.pixels == hidden);
    editor.undo();
    editor.undo();
    editor.undo();
    draw();
    CHECK(pixel(60, 40) == black && pixel(100, 40) == background);
    CHECK(preview.update(editor, renderer, 800, 600));
    CHECK(preview.pixels[200 * 800 + 300] == black);
    auto missing = editor.document();
    missing.spriteResources.at(1).image.reset();
    editor.reset(missing);
    preview.syncGeometry(editor);
    CHECK(preview.place({-128, -128, 0}));
    draw();
    CHECK(pixel(60, 40) == background);
    editor.reset();
    draw();
    CHECK(pixel(60, 40) != background && pixel(60, 40) != black);
}

void edit(SDL_Window* window, SDL_Renderer* renderer, const fs::path& mask, const fs::path& blue) {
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
    auto click = [&] { button(true); button(false); frame(); };
    editor.reset(); // Historical endpoint vs sprite selection.
    workspace.files.importSprite();
    workspace.files.fileChosen({}, tools);
    CHECK(!editor.dirty());
    workspace.files.importSprite();
    workspace.files.fileChosen(blue, tools);
    workspace.files.importSprite();
    workspace.files.fileChosen(mask, tools);
    CHECK(editor.activeSprite == 2);
    CHECK(editor.create({-64, -32}, {64, -32}));
    frame();
    frame();
    key(ImGuiKey_S);
    CHECK(tools.tool == WallTools::Tool::Sprite);
    move(-63, -30);
    click();
    move(1, -30);
    click();
    CHECK(editor.document().sprites.size() == 2);
    key(ImGuiKey_Escape);
    CHECK(tools.tool == WallTools::Tool::Select);
    move(-64, -32);
    click();
    CHECK(editor.selected() && !editor.selectedSprite());
    move(0, -32);
    button(true);
    CHECK(editor.selectedSprite() && !editor.selected());
    editor.markSaved();
    move(-32, 0);
    move(-63, 63);
    CHECK(editor.currentSprite()->position.x == -64 && !editor.dirty());
    button(false);
    CHECK(editor.dirty() && editor.selectedSprite()->position.y == 64);
    editor.undo();
    CHECK(!editor.dirty() && editor.selectedSprite()->position.y == -32);
    editor.redo();
    frame();
    const auto top = ImGui::FindWindowByName("Inspector")->InnerRect.Min;
    auto inspector = [&](float x, float y) {
        const auto scale = ImGui::GetStyle().FontScaleMain;
        io.AddMousePosEvent(top.x + x * scale, top.y + y * scale);
        frame();
        click();
    };
    inspector(80, 48);
    const auto* popup = ImGui::FindWindowByName("##Combo_00");
    CHECK(popup && popup->Active);
    const auto bounds = popup->InnerRect;
    io.AddMousePosEvent(bounds.GetCenter().x, bounds.Min.y + bounds.GetHeight() * .25f);
    frame();
    click();
    CHECK(editor.selectedSprite()->resource == 1);
    workspace.preview.active = true;
    frame();
    inspector(55, 207);
    io.AddInputCharactersUTF8("48");
    frame();
    key(ImGuiKey_Enter);
    CHECK(editor.selectedSprite()->height == 48);
    inspector(24, 242);
    CHECK(editor.selectedSprite()->flipX);
    editor.undo();
    CHECK(!editor.selectedSprite()->flipX);
    editor.undo();
    CHECK(editor.selectedSprite()->height == 32);
    workspace.preview.active = false;
    workspace.zoomPercent = 125;
    frame();
    frame();
    move(70, 64);
    click();
    CHECK(!editor.selectedSprite());
    move(-64, 64);
    click();
    CHECK(editor.selectedSprite() && editor.selectedSprite()->id == 2);
    key(ImGuiKey_Backspace);
    CHECK(editor.document().sprites.size() == 1 && !editor.selectedSprite());
    editor.undo();
    CHECK(editor.selectedSprite()->id == 2);
    shutdownUI(workspace);
    CHECK(workspace.spriteThumbnails.empty());
}
} // namespace

int main(int, char**) try {
    TempDirectory dir;
    const auto mask = dir.path / "mask.png", blue = dir.path / "blue.png";
    png(mask, false);
    png(blue, true);
    files(dir.path, mask, blue);
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* window;
    SDL_Renderer* renderer;
    CHECK(SDL_CreateWindowAndRenderer("Sprite tests", 1024, 640,
          SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer));
    render(renderer, mask, blue);
    edit(window, renderer, mask, blue);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
