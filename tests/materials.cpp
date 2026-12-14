#include "document.h"
#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <png.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <random>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;
#define CHECK(test) do { if (!(test)) throw std::runtime_error( \
    "Line " + std::to_string(__LINE__) + " failed: " #test); } while (false)

namespace {
struct TempDirectory {
    fs::path path = fs::temp_directory_path() / ("ve-images-" + std::to_string(std::random_device{}()));
    TempDirectory() { CHECK(fs::create_directory(path)); }
    ~TempDirectory() { std::error_code ec; fs::remove_all(path, ec); }
};

template<typename Operation>
void rejects(Operation operation) {
    try { operation(); }
    catch (const std::exception& e) { CHECK(*e.what()); return; }
    throw std::runtime_error("Expected failure");
}

void writePNG(png_image& image, const void* pixels, const fs::path& path) {
    png_alloc_size_t size = 0;
    CHECK(png_image_write_to_memory(&image, nullptr, &size, 0, pixels, 0, nullptr));
    std::vector<char> bytes(size);
    CHECK(png_image_write_to_memory(&image, bytes.data(), &size, 0, pixels, 0, nullptr));
    CHECK(std::ofstream(path, std::ios::binary).write(bytes.data(), size));
}

void png(const fs::path& path, unsigned width = 3) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = width;
    image.height = 2;
    image.format = PNG_FORMAT_RGB;
    std::vector<vortex::Rgb> pixels(width * 2);
    pixels[0] = {255, 0, 0};
    pixels[2] = {0, 255, 0};
    pixels[3] = {0, 0, 255};
    pixels[5] = {255, 255, 0};
    writePNG(image, pixels.data(), path);
}

void assign(WallEditor& editor, std::uint16_t material) {
    const auto wall = *editor.selected();
    CHECK(editor.preview(wall.a, wall.b, material));
    editor.commit();
}

LevelPlanes globalPlanes() {
    LevelPlanes planes;
    planes.mode = SurfaceMode::Global;
    return planes;
}

void files(const fs::path& dir, const fs::path& pattern, const fs::path& plain) {
    WallTools tools;
    auto& editor = tools.editor;
    DocumentUI ui;
    const auto path = dir / "room.velevel";
    const std::string legacy = R"({"format":"Vortex Editor Level","version":1,"walls":[)"
        R"({"id":"18446744073709551615","a":[-25.125,-30],"b":[0,0],"material":1}]})";
    std::ofstream(path, std::ios::binary) << legacy;
    ui.request(FileAction::Open, tools);
    ui.fileChosen(path, tools);
    CHECK(!editor.dirty() && editor.document().materials.empty() && editor.document().planes == globalPlanes());
    CHECK(editor.walls().at(UINT64_MAX).material == 1 && editor.walls().at(UINT64_MAX).a.x == -25.125);
    editor.select(UINT64_MAX);
    ui.importTexture();
    ui.fileChosen({}, tools);
    CHECK(!editor.canUndo() && ui.stage() == FileStage::Idle);
    ui.importTexture();
    ui.fileChosen(dir / "missing.png", tools);
    CHECK(ui.stage() == FileStage::Error && !editor.dirty() && !editor.canUndo());
    ui.respond(FileChoice::Cancel, tools);
    ui.importTexture();
    ui.fileChosen(pattern, tools);
    CHECK(editor.dirty() && editor.activeMaterial == 2 && editor.selected()->material == 1);
    editor.undo();
    CHECK(!editor.dirty() && editor.document().materials.empty());
    editor.redo();
    editor.importTexture(plain);
    assign(editor, 2);
    assign(editor, 3);
    editor.undo();
    CHECK(editor.selected()->material == 2);
    editor.redo();
    CHECK(editor.selected()->material == 3 && fs::file_size(path) == legacy.size());
    ui.request(FileAction::Save, tools);
    CHECK(ui.stage() == FileStage::Upgrade && editor.dirty());
    ui.respond(FileChoice::Save, tools);
    CHECK(!editor.dirty() && ui.stage() == FileStage::Idle);
    editor.undo();
    CHECK(editor.dirty());
    editor.redo();
    CHECK(!editor.dirty());

    auto loaded = readDocument(path);
    CHECK(loaded.walls == editor.walls() && loaded.materials == editor.document().materials);
    const auto ref = loaded.materials.at(2).reference;
    CHECK(fs::path(ref).is_relative() && loaded.materials.at(2).image->texture.width == 3);
    const auto original = loaded.materials.at(2).image->bytes;
    CHECK(loaded.materials.at(3).image->texture.pixels.front().b == 255);
    fs::create_directory(dir / "other");
    writeDocument(dir / "other/copy.velevel", loaded);
    fs::rename(dir / "other", dir / "moved");
    CHECK(readDocument(dir / "moved/copy.velevel").materials.at(2).image->bytes == original);
    const auto old = dir / "moved/v2.velevel";
    std::ofstream(old) << R"({"format":"Vortex Editor Level","version":2,"materials":[)"
                      << R"({"id":0,"name":"Pattern","fallback":[1,2,3],"texture":")" << ref
                      << R"("}],"walls":[{"id":"7","a":[-1,2],"b":[0,0],"material":0}]})";
    auto upgraded = readDocument(old);
    CHECK(upgraded.planes == globalPlanes() && upgraded.materials.at(0).image->bytes == original);
    upgraded.planes.floor.material = 0;
    writeDocument(old, upgraded);
    const auto reopened = readDocument(old);
    CHECK(reopened.planes.floor.material == 0 && !reopened.planes.ceiling.material);
    CHECK(reopened.walls == upgraded.walls && reopened.materials.at(0).image->bytes == original);
    CHECK(fs::remove(dir / ref));
    auto missing = readDocument(path);
    CHECK(!missing.materials.at(2).image && missing.materials == loaded.materials && missing.walls == loaded.walls);
    writeDocument(path, loaded);
    CHECK(readDocument(path).materials.at(2).image->bytes == original);

    // Refuse to overwrite a changed resource, even after an earlier copy succeeded.
    fs::remove(dir / ref);
    const auto conflict = dir / loaded.materials.at(3).reference;
    std::ofstream(conflict) << "changed";
    loaded.walls.clear();
    rejects([&] { writeDocument(path, loaded); });
    CHECK(!fs::exists(dir / ref) && fs::file_size(conflict) == 7 && readDocument(path).walls == editor.walls());
    CHECK(loadImage(pattern)->bytes == original);

    const auto bad = dir / "invalid.velevel";
    const std::string item = R"({"id":65535,"name":"Red","fallback":[255,0,0],"texture":")" + ref + "\"}";
    auto parse = [&](const std::string& items) {
        std::ofstream(bad) << R"({"format":"Vortex Editor Level","version":2,"walls":[],"materials":[)"
                           << items << "]}";
        return readDocument(bad);
    };
    auto v2 = parse(item);
    CHECK(v2.materials.at(65535).fallback.r == 255 && v2.planes == globalPlanes());
    v2.planes.ceiling.material = 65535;
    writeDocument(bad, v2);
    CHECK(readDocument(bad).planes == v2.planes);
    rejects([&] { parse(item + "," + item); });
    rejects([&] { parse(std::string(item).replace(item.find("65535"), 5, "65536")); });
    rejects([&] { parse(std::string(item).replace(item.find("255"), 3, "256")); });
    for (auto reference : {"../bad.png", "/bad.png", "textures/../../bad.png", "C:\\\\bad.png"})
        rejects([&] { parse(std::string(item).replace(item.find(ref), ref.size(), reference)); });
}

void checkGrille(SDL_Renderer* renderer, const fs::path& dir) {
    using Color = std::array<std::uint8_t, 4>;
    auto make = [&](const char* name, Color color, bool grille = false) {
        const auto path = dir / name;
        std::array<Color, 64> data;
        data.fill(color);
        if (grille) {
            for (int y = 1; y < 8; y += 2)
                for (int x = 1; x < 8; x += 2) data[y * 8 + x][3] = 0;
            data[1][3] = 128;
            data[9][3] = 127;
        }
        png_image image{};
        image.version = PNG_IMAGE_VERSION;
        image.width = image.height = 8;
        image.format = PNG_FORMAT_RGBA;
        writePNG(image, data.data(), path);
        return path;
    };
    const auto solid = make("solid.png", {250, 30, 40, 255});
    const auto grid = make("grid.png", {250, 30, 40, 255}, true);
    WallEditor editor;
    editor.importTexture(grid);
    editor.importTexture(solid);
    editor.importTexture(make("rear.png", {11, 218, 38, 255}));
    editor.importTexture(make("floor.png", {213, 160, 40, 255}));
    editor.importTexture(make("sky.png", {89, 128, 255, 255}));
    CHECK(editor.setPlanes({{4, {}}, {5, {}}, 64, SurfaceMode::Global}));
    editor.importSprite(make("sprite.png", {11, 22, 252, 255}));
    auto add = [&](Point2D a, Point2D b, unsigned id) {
        CHECK(editor.create(a, b));
        assign(editor, id);
    };
    add({128, 128}, {128, -128}, 3);
    add({48, 48}, {48, 36}, 3); // Opaque control across the first 20 columns.
    CHECK(editor.createSprite({96, 0}));
    auto sprite = *editor.selectedSprite();
    sprite.height = 48;
    sprite.z = 8;
    CHECK(editor.previewSprite(sprite));
    editor.commit();

    struct Frame {
        std::vector<std::uint32_t> pixels;
        std::vector<double> depth;
    };
    Preview3D preview;
    auto capture = [&] {
        preview.syncGeometry(editor);
        CHECK(preview.place({0, 0, 0}));
        CHECK(preview.update(editor, renderer, 160, 120));
        return Frame{preview.pixels, preview.buffers.depth};
    };
    const auto back = capture();
    add({64, 64}, {64, -64}, 2);
    const auto opaque = capture();
    assign(editor, 1);
    const auto masked = capture();
    int holes = 0, sprites = 0, walls = 0, planes = 0;
    for (int y = 0; y < 120; ++y) {
        for (int x = 0; x < 160; ++x) {
            const int i = y * 160 + x;
            // Each texel covers 20 by 10 pixels. Opaque walls alone extend
            // their sprite depth limit above and below their projection.
            const bool face = x >= 20 && y >= 20 && y < 100;
            const bool hole = face && (x / 20) % 2 && ((y - 20) / 10) % 2;
            CHECK(masked.pixels[i] == (hole ? back : opaque).pixels[i]);
            CHECK(masked.depth[i] == (face && !hole ? opaque : back).depth[i]);
            if (hole) {
                ++holes;
                sprites += back.depth[i] == 96;
                walls += back.depth[i] == 128 && y >= 40 && y < 80;
                planes += back.pixels[i] == vortex::packOpaqueRgb(213, 160, 40) ||
                          back.pixels[i] == vortex::packOpaqueRgb(89, 128, 255);
            }
        }
    }
    CHECK(holes == 3200 && sprites == 400 && walls == 1200 && planes == 1600);
    CHECK(preview.overlaps({64, 0}));
    for (int i = 0; i < 12; ++i) preview.navigate(editor, 1, 0, .1);
    CHECK(preview.camera.x <= 56.01);
    editor.markSaved();
    editor.importTexture(solid, 1);
    CHECK(editor.dirty() && capture().pixels == opaque.pixels);
    editor.undo();
    CHECK(!editor.dirty() && capture().pixels == masked.pixels);
    editor.redo();
    CHECK(capture().pixels == opaque.pixels);
    editor.undo();
    const auto path = dir / "masked.velevel";
    writeDocument(path, editor.document());
    editor.reset(readDocument(path));
    CHECK(capture().pixels == masked.pixels);
    CHECK(editor.setPlanes({{4, {}}, {4, {}}, 64, SurfaceMode::Global}));
    const auto shared = capture();
    CHECK(shared.pixels[25 * 160 + 65] == opaque.pixels[25 * 160 + 65]);
    CHECK(shared.pixels[35 * 160 + 65] == vortex::packOpaqueRgb(213, 160, 40));
    CHECK(shared.pixels[55 * 160 + 65] == vortex::packOpaqueRgb(11, 22, 252));
    CHECK(shared.pixels[45 * 160 + 65] == opaque.pixels[45 * 160 + 65]);

    // The same image can keep its old black plane composite while supplying
    // an unassociated wall color and mask during the second plane pass.
    CHECK(editor.setPlanes({{1, {}}, {1, {}}, 64, SurfaceMode::Global}));
    const auto both = capture();
    CHECK(both.pixels[25 * 160 + 25] == opaque.pixels[25 * 160 + 25]);
    CHECK(both.pixels[55 * 160 + 65] == vortex::packOpaqueRgb(11, 22, 252));
    const auto& image = *editor.document().materials.at(1).image;
    CHECK(image.indices[1] && !image.indices[9]);
    CHECK(image.wallTexture().pixels[1].r == 250 && image.texture.pixels[1].r < 250);
    CHECK(image.texture.pixels[27].r == 0);
    CHECK(editor.document().materials.at(2).image->indices.empty());

    // One regional draw must match the global staged draw, holes and sprite depth included.
    CHECK(editor.createRegion({{-256, -256}, {256, -256}, {256, 256}, {-256, 256}}));
    auto region = editor.document().regions.at(editor.selectedRegion());
    auto settings = editor.document().planes;
    settings.mode = SurfaceMode::Regions;
    CHECK(editor.setPlanes(settings));
    const auto revision = editor.regionRevision();
    auto compare = [&](unsigned floor, unsigned ceiling, const Frame& reference) {
        region.floor.material = floor;
        region.ceiling.material = ceiling;
        CHECK(editor.editRegion(region));
        const auto frame = capture();
        CHECK(frame.pixels == reference.pixels && frame.depth == reference.depth);
        CHECK(preview.overlaps({64, 0}) && editor.regionRevision() == revision);
    };
    compare(1, 1, both);
    compare(4, 4, shared);
    compare(4, 5, masked);
    editor.importTexture(solid, 1);
    CHECK(capture().pixels == opaque.pixels && editor.regionRevision() == revision);
    editor.undo();
    CHECK(capture().pixels == masked.pixels);
}

void checkPlanes(SDL_Renderer* renderer, const fs::path& pattern, const fs::path& plain) {
    Preview3D preview;
    WallEditor editor;
    editor.importTexture(pattern);
    editor.importTexture(plain);
    CHECK(editor.create({-160, -310}, {-160, -182}));
    assign(editor, 1);
    editor.markSaved();
    preview.syncGeometry(editor);
    CHECK(preview.place({-234, -246, 0}));
    auto draw = [&] { CHECK(preview.update(editor, renderer, 160, 120)); };
    auto floor = [&] { return preview.pixels[107 * 160 + 80]; };
    auto ceiling = [&] { return preview.pixels[12 * 160 + 80]; };
    const auto red = vortex::packOpaqueRgb(255, 0, 0);
    const auto blue = vortex::packOpaqueRgb(0, 0, 255);
    const auto yellow = vortex::packOpaqueRgb(255, 255, 0);
    draw();
    const auto original = preview.pixels;
    const auto revision = editor.revision();
    const auto* pixels = editor.document().materials.at(1).image->texture.pixels.data();
    CHECK(floor() == vortex::packOpaqueRgb(69, 74, 79) && ceiling() == vortex::packOpaqueRgb(41, 52, 69));

    // The sample ray hits the planes near (-180, -246), red at 64 units and yellow at 16.
    auto planes = globalPlanes();
    planes.floor.material = 1;
    CHECK(editor.setPlanes(planes) && editor.dirty());
    draw();
    CHECK(floor() == red && ceiling() == original[12 * 160 + 80]);
    editor.undo();
    draw();
    CHECK(!editor.dirty() && preview.pixels == original);
    editor.redo();
    planes.ceiling.material = 2;
    CHECK(editor.setPlanes(planes));
    draw();
    CHECK(floor() == red && ceiling() == blue);
    const auto distinct = preview.pixels;
    planes.ceiling.material = 1;
    CHECK(editor.setPlanes(planes));
    draw();
    CHECK(floor() == red && ceiling() == red);
    CHECK(preview.pixels[46 * 160 + 35] == original[46 * 160 + 35]);
    CHECK(editor.document().materials.at(1).image->texture.pixels.data() == pixels);
    editor.markSaved();
    const auto shared = preview.pixels;
    editor.undo();
    draw();
    CHECK(editor.dirty() && preview.pixels == distinct);
    editor.redo();
    CHECK(!editor.dirty());
    planes.repeat = 16;
    CHECK(editor.setPlanes(planes) && editor.revision() == revision);
    draw();
    CHECK(floor() == yellow && ceiling() == yellow);
    editor.undo();
    draw();
    CHECK(preview.pixels == shared && !editor.dirty());
    editor.redo();
    editor.importTexture(plain, 1);
    draw();
    CHECK(floor() == blue && ceiling() == blue && editor.revision() == revision);
    editor.undo();
    draw();
    CHECK(floor() == yellow && ceiling() == yellow);
    CHECK(preview.place({-298, -246, 0}));
    draw();
    CHECK(floor() == yellow && ceiling() == yellow);
    CHECK(preview.update(editor, renderer, 320, 240));
    CHECK(preview.pixels[215 * 320 + 160] == yellow);
    CHECK(editor.preview({-190, -310}, {-130, -182}));
    editor.commit();
    draw();
    CHECK(floor() == yellow && ceiling() == yellow);
    editor.undo();

    const auto file = pattern.parent_path() / "planes.velevel";
    writeDocument(file, editor.document());
    auto loaded = readDocument(file);
    CHECK(loaded.planes == planes && loaded.materials == editor.document().materials);
    CHECK(loaded.walls == editor.walls());
    editor.reset();
    draw();
    CHECK(floor() == vortex::packOpaqueRgb(69, 74, 79));
    editor.reset(std::move(loaded));
    preview.syncGeometry(editor);
    CHECK(preview.place({-234, -246, 0}));
    draw();
    CHECK(floor() == yellow && ceiling() == yellow && !editor.canUndo() && !editor.dirty());
    CHECK(fs::remove(file.parent_path() / editor.document().materials.at(1).reference));
    editor.reset(readDocument(file));
    draw();
    const auto fallback = materialColor(1);
    CHECK(floor() == vortex::packOpaqueRgb(fallback.r, fallback.g, fallback.b) && floor() == ceiling());
    planes.floor.material.reset();
    planes.floor.color = {21, 95, 220};
    planes.ceiling.material = 2;
    CHECK(editor.setPlanes(planes));
    draw();
    CHECK(floor() == vortex::packOpaqueRgb(21, 95, 220) && ceiling() == blue);
}

void render(SDL_Window* window, SDL_Renderer* renderer, const fs::path& pattern, const fs::path& plain) {
    Workspace workspace;
    CHECK(initUI(window, renderer, workspace, nullptr));
    auto& editor = workspace.tools.editor;
    auto& preview = workspace.preview;
    auto frame = [&] {
        beginFrame(window, workspace);
        CHECK(drawWorkspace(workspace));
        renderFrame(renderer);
        CHECK(SDL_RenderPresent(renderer));
    };
    editor.reset(); // Historical global-plane fixture.
    CHECK(editor.setPlanes(globalPlanes()));
    editor.importTexture(pattern);
    // Look along +X, +Y and the diagonal, with both endpoint orders.
    for (double angle : {0., vortex::math::pi / 2, vortex::math::pi / 4}) {
        const double x = std::cos(angle), y = std::sin(angle);
        const Point2D a{-200 + 64*x - 64*y, -200 + 64*y + 64*x};
        const Point2D b{-200 + 64*x + 64*y, -200 + 64*y - 64*x};
        if (!editor.selected()) CHECK(editor.create(a, b));
        for (bool reverse : {false, true}) {
            CHECK(editor.preview(reverse ? b : a, reverse ? a : b, 1));
            editor.commit();
            preview.syncGeometry(editor);
            CHECK(preview.place({-200, -200, angle}));
            CHECK(preview.update(editor, renderer, 161, 121));
            auto pixel = [&](int u, int v) { return preview.pixels[v * 161 + u] & 0xFFFFFF00u; };
            const auto red = pixel(30, 40);
            CHECK(red > 0 && (red & 0x00FFFFFFu) == 0);
            CHECK(pixel(130, 40) == (red >> 8));
            CHECK(pixel(30, 80) == (red >> 16));
            CHECK(pixel(130, 80) == (red | (red >> 8)));
        }
    }
    const auto textured = preview.pixels;
    editor.markSaved();
    const auto revision = editor.revision();
    editor.importTexture(plain, 1);
    CHECK(editor.dirty() && editor.revision() == revision);
    CHECK(preview.update(editor, renderer, 161, 121) && preview.pixels != textured);
    editor.undo();
    CHECK(!editor.dirty() && preview.update(editor, renderer, 161, 121) && preview.pixels == textured);
    editor.redo();
    CHECK(preview.update(editor, renderer, 161, 121) && preview.pixels != textured);
    frame();
    frame();
    auto* cached = workspace.thumbnails.at(1).texture.get();
    CHECK(cached);
    frame();
    CHECK(workspace.thumbnails.at(1).texture.get() == cached);
    editor.undo();
    frame();
    CHECK(workspace.thumbnails.at(1).texture->w == 3);
    // Assign through the live Inspector while in 3D. Keep the other thumbnail.
    auto* first = workspace.thumbnails.at(1).texture.get();
    editor.importTexture(plain);
    editor.markSaved();
    preview.active = true;
    frame();
    frame();
    const auto before = preview.pixels;
    auto click = [&](float x, float y) {
        auto& io = ImGui::GetIO();
        io.AddMousePosEvent(x, y);
        frame();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        frame();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        frame();
        frame();
    };
    const auto top = ImGui::FindWindowByName("Inspector")->InnerRect.Min;
    const auto scale = ImGui::GetStyle().FontScaleMain;
    click(top.x + 82 * scale, top.y + 330 * scale);
    auto* popup = ImGui::FindWindowByName("##Combo_00");
    CHECK(popup && popup->Active);
    const auto box = popup->InnerRect;
    click(box.GetCenter().x, box.Min.y + box.GetHeight() * .75f);
    CHECK(editor.dirty() && editor.selected()->material == 2 && preview.pixels != before);
    CHECK(workspace.thumbnails.at(1).texture.get() == first);
    editor.undo();
    frame();
    CHECK(!editor.dirty() && preview.pixels == before);
    editor.undo();

    editor.select(0);
    frame();
    auto chooseFirst = [&](float offset) {
        click(top.x + 82 * scale, top.y + offset * scale);
        CHECK(popup->Active);
        const auto bounds = popup->InnerRect;
        click(bounds.GetCenter().x, bounds.Min.y + bounds.GetHeight() * .7f);
    };
    chooseFirst(80);
    CHECK(editor.document().planes.floor.material == 1);
    chooseFirst(176);
    CHECK(editor.document().planes.ceiling.material == 1);
    editor.markSaved();
    click(top.x + 50 * scale, top.y + 247 * scale);
    auto& io = ImGui::GetIO();
    io.AddInputCharactersUTF8("3");
    frame();
    io.AddInputCharactersUTF8("2");
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    frame();
    CHECK(editor.document().planes.repeat == 32 && editor.dirty());
    editor.undo();
    CHECK(!editor.dirty() && editor.document().planes.repeat == 64);
    editor.redo();
    frame();
    const auto* inspector = ImGui::FindWindowByName("Inspector");
    click(top.x + 80 * scale, inspector->DC.CursorMaxPos.y - ImGui::GetFrameHeight() * .5f);
    CHECK(editor.document().planes == globalPlanes());
    click(top.x + 25 * scale, top.y + 113 * scale);
    io.AddInputCharactersUTF8("127");
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    frame();
    CHECK(editor.document().planes.floor.color.r == 127);
    editor.undo();
    CHECK(editor.document().planes == globalPlanes());
    editor.undo();
    CHECK(editor.document().planes.repeat == 32 && editor.document().planes.floor.material == 1);
    CHECK(editor.setPlanes(globalPlanes()));
    preview.active = false;
    auto missing = editor.document();
    missing.materials.at(1).image.reset();
    missing.materials.at(1).fallback = {255, 0, 0};
    editor.reset(std::move(missing));
    frame();
    CHECK(workspace.thumbnails.empty());
    CHECK(preview.place({-200, -200, vortex::math::pi / 4}));
    CHECK(preview.update(editor, renderer, 161, 121));
    CHECK((preview.pixels[60*161 + 80] & 0x00FFFFFFu) == 255);
    shutdownUI(workspace);
}
} // namespace

int main(int, char**) try {
    TempDirectory dir;
    const auto pattern = dir.path / "pattern.png", plain = dir.path / "blue.bmp";
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    png(pattern);
    png(dir.path / "large.png", 4097);
    rejects([&] { loadImage(dir.path / "large.png"); });
    for (auto ext : {"bad.png", "bad.bmp", "bad.jpg"}) {
        std::ofstream(dir.path / ext) << "broken";
        rejects([&] { loadImage(dir.path / ext); });
    }
    auto* surface = SDL_CreateSurface(160, 32, SDL_PIXELFORMAT_RGB24);
    CHECK(surface && SDL_FillSurfaceRect(surface, nullptr, SDL_MapSurfaceRGB(surface, 0, 0, 255)));
    CHECK(SDL_SaveBMP(surface, plain.u8string().c_str()));
    SDL_DestroySurface(surface);
    files(dir.path, pattern, plain);
    SDL_Window* window;
    SDL_Renderer* renderer;
    CHECK(SDL_CreateWindowAndRenderer("Material tests", 1024, 640,
          SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer));
    checkGrille(renderer, dir.path);
    checkPlanes(renderer, pattern, plain);
    render(window, renderer, pattern, plain);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
