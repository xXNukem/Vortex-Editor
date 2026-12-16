#include "document.h"
#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_internal.h>

#ifdef VORTEX_EDITOR_GPU
#include <vortex/gpu/presenter.h>
#endif

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "Line %d failed: %s\n", __LINE__, #condition); \
    std::exit(1); \
} } while (false)

namespace {
void room(WallEditor& editor) {
    // All coordinates negative. Mixed winding and material zero are valid.
    CHECK(editor.create({-256, -256}, {-128, -256}));
    CHECK(editor.create({-128, -128}, {-128, -256}));
    CHECK(editor.create({-128, -128}, {-256, -128}));
    CHECK(editor.create({-256, -256}, {-256, -128}));
}

void checkCamera() {
    Preview3D camera;
    WallEditor editor;
    camera.navigate(editor, 1, 0, 1);
    CHECK(std::abs(camera.camera.x - 9.6) < 1e-10); // Long frame is clamped.
    camera.navigate(editor, -1, 0, .1);
    camera.navigate(editor, 0, 1, .05);
    CHECK(camera.camera.x == 0 && camera.camera.y < 0);
    camera.navigate(editor, 0, -1, .05);
    CHECK(camera.camera.y == 0);
    camera.navigate(editor, 1, 1, .05);
    CHECK(std::abs(std::hypot(camera.camera.x, camera.camera.y) - 4.8) < 1e-10);
    camera.mouseDelta = 100;
    camera.navigate(editor, 0, 0, .01);
    CHECK(camera.camera.angle < 0 && camera.mouseDelta == 0);
    camera.mouseDelta = -1.e6;
    camera.navigate(editor, 0, 0, .02);
    CHECK(std::abs(camera.camera.angle) <= 3.142);
}

void checkNavigation() {
    WallEditor editor;
    room(editor);
    editor.markSaved();
    Preview3D preview;
    preview.syncGeometry(editor);
    CHECK(preview.collision && preview.slide.radius == 8);
    auto& pose = preview.camera;
    auto walk = [&](double forward, double right, int fps = 60) {
        for (int i = 0; i < fps; ++i) preview.navigate(editor, forward, right, 1. / fps);
    };
    for (int fps : {10, 30, 144}) {
        CHECK(preview.place({-192, -192, 0}));
        walk(1, 0, fps);
        CHECK(std::abs(pose.x + 136) < .02 && pose.x <= -136 && pose.y == -192);
        preview.navigate(editor, 1, 1, .1);
        CHECK(pose.x <= -136 && pose.y < -198);
        walk(1, 1, fps);
        CHECK(std::abs(pose.x + 136) < .02 && std::abs(pose.y + 248) < .02);
    }
    CHECK(!editor.dirty() && editor.selected()->id == 4 && !editor.canRedo());
    CHECK(!preview.place({-128, -192, 0}) && !preview.place({NAN, 1, 0}));
    CHECK(preview.place({-136, -192, 0}));
    preview.navigate(editor, 1, 0, .1);
    CHECK(pose.x == -136);
    preview.collision = false;
    preview.navigate(editor, 1, 0, .1);
    CHECK(pose.x > -128);
    preview.collision = true;
    const auto overlap = pose.x;
    preview.navigate(editor, -1, 0, .1);
    CHECK(pose.x == overlap);
    preview.navigate(editor, 1, 0, .1);
    CHECK(pose.x > -120);
    // A wall edited exactly through the center has no unambiguous exit side.
    CHECK(editor.create({pose.x, -220}, {pose.x, -160}));
    const auto stuck = pose.x;
    preview.navigate(editor, 1, 0, .1);
    CHECK(pose.x == stuck && preview.overlaps({pose.x, pose.y}));
    editor.eraseSelected();
    preview.navigate(editor, 1, 0, .1);
    CHECK(pose.x > stuck);

    editor.reset();
    preview.syncGeometry(editor);
    preview.slide.radius = 4;
    CHECK(preview.place({-5, 0, 0}));
    CHECK(editor.create({0, -20}, {0, 20}));
    auto step = [&] {
        pose = {-5, 0, 0};
        preview.navigate(editor, 1, 0, .1); // One step crosses both sides of the diameter.
        return pose.x;
    };
    CHECK(step() <= -4);
    CHECK(editor.preview({20, -20}, {20, 20}));
    editor.commit();
    CHECK(step() > 0);
    editor.undo();
    CHECK(step() <= -4);
    editor.redo();
    CHECK(step() > 0);
    CHECK(editor.preview({-20, -20}, {20, 20}));
    editor.commit();
    pose = {-12, 0, 0};
    preview.navigate(editor, 1, 0, .1);
    CHECK(pose.y > 0 && pose.x < 0); // Slide along the diagonal.
    CHECK(editor.preview({0, 0}, {0, 20}));
    editor.commit();
    pose = {-6, -6, vortex::math::pi / 4};
    preview.navigate(editor, 1, 0, .1);
    CHECK(pose.x < 0 && pose.y < 0 && std::abs(std::hypot(pose.x, pose.y) - 4) < .02);
    editor.reset();
    preview.syncGeometry(editor);
    CHECK(preview.place({-5, 0, 0}));
    CHECK(step() > 0);
}

void checkRender(SDL_Renderer* renderer) {
    Preview3D preview;
    WallEditor editor;
    CHECK(!preview.update(editor, renderer, 0, 100));
    auto render = [&] { CHECK(preview.update(editor, renderer, 161, 121)); };
    auto center = [&] { return preview.pixels[60 * 161 + 80]; };
    render();
    const auto empty = preview.pixels;
    CHECK(empty.size() == 161 * 121 && empty.front() != empty.back());
    CHECK(preview.scene.walls.empty());
    room(editor);
    render();
    CHECK(preview.camera.x == -192 && preview.camera.y == -192);
    CHECK(preview.scene.walls.size() == 4 && preview.scene.dynamicSurfaces.empty());
    CHECK(preview.scene.walls.front().delta.x == -64);
    preview.camera.angle = 0;
    render();
    const auto blue = center();
    CHECK(blue != empty.front() && blue != empty.back() && (blue >> 24) < ((blue >> 8) & 255));
    CHECK(preview.pixels.front() == empty.front() && preview.pixels.back() == empty.back());
    auto* storage = preview.pixels.data();
    auto* texture = preview.texture.get();
    auto* surfaces = preview.scene.walls.data();
    editor.select(2);
    auto wall = *editor.selected();
    CHECK(editor.preview(wall.a, wall.b, 1));
    editor.commit();
    render();
    const auto red = center();
    CHECK(preview.scene.walls[1].material == 1 && (red >> 24) > ((red >> 8) & 255));
    editor.undo();
    render();
    CHECK(center() == blue);
    editor.redo();
    render();
    CHECK(center() == red);
    CHECK(editor.preview({-160, -128}, {-160, -256}));
    editor.commit();
    render();
    CHECK(center() != red && preview.scene.walls[1].delta.x == 32);
    CHECK(editor.preview({-160, -200}, {-160, -256}));
    editor.commit();
    render();
    CHECK(center() == empty[60 * 161 + 80]);
    editor.undo();
    render();
    preview.camera.x += 8;
    render();
    CHECK(preview.scene.walls[1].delta.x == 24);
    editor.eraseSelected();
    render();
    CHECK(preview.scene.walls.size() == 3 && center() == empty[60 * 161 + 80]);
    CHECK(preview.texture.get() == texture && preview.pixels.data() == storage &&
          preview.scene.walls.data() == surfaces);
    CHECK(preview.update(editor, renderer, 300, 240));
    CHECK(preview.pixels.size() == 300 * 240 && preview.texture->w == 300 && preview.texture->h == 240);
    CHECK(preview.camera.x == -184);
    editor.reset();
    render();
    CHECK(preview.pixels == empty && preview.camera.x == 0);
}

void checkWorkspace(SDL_Window* window, SDL_Renderer* renderer) {
    Workspace workspace;
    CHECK(initUI(window, renderer, workspace, nullptr));
    auto& io = ImGui::GetIO();
    auto& preview = workspace.preview;
    auto& editor = workspace.tools.editor;
    auto frame = [&] {
        beginFrame(window, workspace);
        CHECK(drawWorkspace(workspace));
        renderFrame(renderer);
        CHECK(SDL_RenderPresent(renderer));
    };
    editor.reset(); // Historical wall selection fixture.
    workspace.tools.setTool(WallTools::Tool::Select);
    room(editor);
    editor.markSaved();
    editor.eraseSelected();
    editor.undo();
    const auto selected = editor.selected()->id;
    const auto saved = editor.walls();
    frame();
    frame();
    const auto* panel = ImGui::FindWindowByName("Viewport");
    const auto dock = panel->DockId;
    auto click = [&](int x) {
        const auto top = panel->InnerRect.Min;
        const float ui = ImGui::GetStyle().FontScaleMain;
        io.AddMousePosEvent(top.x + x * ui, top.y + 16 * ui);
        frame();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        frame();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        frame();
        frame();
    };
    workspace.view.center = {100, 50};
    click(72);
    CHECK(workspace.author.active && !preview.active && !editor.dirty());
    click(23);
    CHECK(!workspace.author.active);
    preview.active=true; frame();
    CHECK(preview.active && preview.texture && !editor.dirty());
    CHECK(editor.canUndo() && editor.canRedo() && editor.selected()->id == selected);
    CHECK(preview.texture->w == std::round(panel->InnerRect.GetWidth() * io.DisplayFramebufferScale.x));
    const auto oldWidth = preview.texture->w;
    // Inspect the submitted SDL image as well as Vortex's CPU buffer.
    beginFrame(window, workspace);
    CHECK(drawWorkspace(workspace));
    renderFrame(renderer);
    SDL_Surface* image = SDL_RenderReadPixels(renderer, nullptr);
    CHECK(image);
    const auto middle = panel->InnerRect.GetCenter();
    Uint8 r, g, b, a;
    CHECK(SDL_ReadSurfacePixel(image, int(middle.x * io.DisplayFramebufferScale.x),
                               int(middle.y * io.DisplayFramebufferScale.y), &r, &g, &b, &a));
    CHECK(b > g && g > r && b > 100 && a == 255);
    SDL_DestroySurface(image);
    CHECK(SDL_RenderPresent(renderer));
    io.AddKeyEvent(ImGuiKey_W, true);
    io.AddKeyEvent(ImGuiKey_Delete, true);
    frame();
    io.AddKeyEvent(ImGuiKey_W, false);
    io.AddKeyEvent(ImGuiKey_Delete, false);
    frame();
    CHECK(workspace.tools.tool == WallTools::Tool::Select && editor.walls() == saved && preview.camera.x == -192);
    preview.camera.x += 7;
    frame();
    click(145);
    CHECK(preview.camera.x == -192);
    click(23);
    CHECK(!preview.active && workspace.view.center.x == 100 && workspace.view.center.y == 50);
    CHECK(editor.canRedo() && !editor.dirty() && panel->DockId == dock);
    editor.eraseSelected();
    preview.active=true; frame();
    CHECK(preview.active && preview.scene.walls.size() == 3);
    CHECK(SDL_SetWindowSize(window, 1100, 660) && SDL_SyncWindow(window));
    frame();
    frame();
    CHECK(preview.texture->w != oldWidth);
    const auto height = preview.texture->h;
    workspace.zoomPercent = 150;
    frame();
    frame();
    CHECK(preview.texture->h < height && panel->DockId == dock);

    const auto dir = std::filesystem::temp_directory_path() / ("vortex-preview-" + std::to_string(SDL_GetTicksNS()));
    CHECK(std::filesystem::create_directory(dir));
    const auto path = dir / "other.velevel";
    WallEditor other;
    CHECK(other.create({100, 0}, {100, 128}));
    writeDocument(path, other.document());
    workspace.files.request(FileAction::Open, workspace.tools);
    workspace.files.respond(FileChoice::Discard, workspace.tools);
    workspace.files.fileChosen(path, workspace.tools);
    frame();
    CHECK(!editor.dirty() && preview.scene.walls.size() == 1 && preview.camera.x > 0);
    CHECK(preview.overlaps({100, 64}) && !preview.overlaps({-128, -192}));
    workspace.files.request(FileAction::New, workspace.tools);
    frame();
    CHECK(preview.scene.walls.empty() && preview.camera.x == 0 && !editor.dirty());
    CHECK(!preview.overlaps({100, 64}));
    workspace.zoomPercent = 0;
    frame();
    frame();
    click(23);
    CHECK(!preview.active);
    editor.reset(); // Historical wall selection fixture.
    workspace.tools.setTool(WallTools::Tool::Select);
    room(editor);
    editor.markSaved();
    editor.eraseSelected();
    editor.undo();
    auto& view = workspace.view;
    view.center = {-192, -192};
    frame();
    view.zoomAt(view.worldToScreen(view.center), 6);
    view.pan({12, -6});
    const auto mapCenter = view.center;
    frame();

    auto key = [&](ImGuiKey code) {
        io.AddKeyEvent(code, true);
        frame();
        io.AddKeyEvent(code, false);
        frame();
    };
    auto move = [&](Point2D point) {
        const auto p = view.worldToScreen(point);
        io.AddMousePosEvent(std::round(p.x), std::round(p.y));
        frame();
        return view.screenToWorld({io.MousePos.x, io.MousePos.y});
    };
    auto button = [&](bool down) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        frame();
    };
    key(ImGuiKey_C);
    CHECK(workspace.tools.tool == WallTools::Tool::Camera);
    const auto& camera = preview.camera;
    const auto initialAngle = camera.angle;
    const auto start = move({-211, -207});
    button(true);
    button(false);
    CHECK(camera.x == start.x && camera.y == start.y && camera.angle == initialAngle);
    move({-128, -192});
    button(true);
    button(false);
    CHECK(camera.x == start.x && camera.y == start.y);
    move({-184, -178});
    button(true);
    move({-220, -158});
    key(ImGuiKey_Escape);
    button(false);
    CHECK(camera.x == start.x && camera.y == start.y && camera.angle == initialAngle);
    const auto placed = move({-184, -178});
    button(true);
    const auto target = move({-211, -157});
    CHECK(camera.x == start.x && camera.y == start.y);
    button(false);
    CHECK(camera.x == placed.x && camera.y == placed.y);
    CHECK(std::abs(camera.angle - std::atan2(target.y - placed.y, target.x - placed.x)) < 1e-10);
    move(placed);
    button(true);
    move({placed.x + 40, placed.y});
    button(false);
    CHECK(camera.x == placed.x && camera.y == placed.y && camera.angle == 0);
    preview.active=true; frame();
    CHECK(preview.active && camera.x == placed.x && camera.y == placed.y && camera.angle == 0);
    CHECK(preview.scene.walls.front().delta.x == -256 - placed.x);
    click(249);
    CHECK(!preview.collision);
    click(249);
    CHECK(preview.collision);
    preview.navigate(editor, 1, 0, .1);
    const auto moved = camera;
    click(23);
    CHECK(!preview.active && camera.x == moved.x && camera.y == moved.y && moved.x > placed.x);
    CHECK(view.center.x == mapCenter.x && view.center.y == mapCenter.y && view.zoom() == 2);
    CHECK(editor.walls() == saved && editor.selected()->id == selected);
    CHECK(!editor.dirty() && editor.canUndo() && editor.canRedo());
    key(ImGuiKey_V);
    CHECK(workspace.tools.tool == WallTools::Tool::Select);
    // The camera is facing +X. Its cyan arrow stays the same UI size at
    // different camera zooms, UI scales and framebuffer densities.
    for (int scale : {100, 150}) {
        workspace.zoomPercent = scale;
        view.zoomAt(view.worldToScreen(view.center), -6);
        frame();
        frame();
        beginFrame(window, workspace);
        CHECK(drawWorkspace(workspace));
        renderFrame(renderer);
        image = SDL_RenderReadPixels(renderer, nullptr);
        CHECK(image);
        const auto marker = view.worldToScreen({moved.x, moved.y});
        const double tip = marker.x + 13 * ImGui::GetStyle().FontScaleMain;
        CHECK(SDL_ReadSurfacePixel(image, int(tip * io.DisplayFramebufferScale.x),
                                   int(marker.y * io.DisplayFramebufferScale.y), &r, &g, &b, &a));
        CHECK(b > 220 && g > 180 && r < 140);
        SDL_DestroySurface(image);
        CHECK(SDL_RenderPresent(renderer));
        CHECK(camera.x == moved.x && camera.y == moved.y && camera.angle == moved.angle);
    }
    CHECK(std::filesystem::remove(path) && std::filesystem::remove(dir));
    shutdownUI(workspace);
    CHECK(!preview.texture && preview.pixels.empty() && !preview.captured);
}
#ifdef VORTEX_EDITOR_GPU
int gpuPreview() {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    CHECK(createEditorWindow(&window, &renderer));
    const auto* api = vortex::gpu::presenterApi(renderer);
    Workspace workspace;
    CHECK(initUI(window, renderer, workspace, nullptr));
    auto& preview = workspace.preview;
    auto& editor = workspace.tools.editor;
    room(editor);
    editor.markSaved();
    const auto drawing = editor.document().automatic;
    const auto revision = editor.regionRevision();
    CHECK(preview.place({-192,-192,0}));
    CHECK(preview.update(editor, renderer, 160, 120));
    if (api) {
        CHECK(preview.usingGpu && preview.gpuError.empty() && preview.pixels.empty());
        CHECK(SDL_GetPointerProperty(SDL_GetTextureProperties(preview.texture.get()),
                                     SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
        const auto sample = [&] {
            const SDL_FRect dst{0,0,160,120};
            CHECK(SDL_RenderTexture(renderer, preview.texture.get(), nullptr, &dst));
            const SDL_Rect region{80,110,1,1};
            auto* image = SDL_RenderReadPixels(renderer, &region);
            Uint8 r, g, b, a;
            CHECK(image && SDL_ReadSurfacePixel(image, 0, 0, &r, &g, &b, &a));
            SDL_DestroySurface(image);
            CHECK(SDL_RenderPresent(renderer));
            return vortex::packOpaqueRgb(r,g,b);
        };
        const auto gpu = sample();
        CHECK(gpu == 0x5e676fff);
        preview.selectBackend(Backend::CPU);
        CHECK(preview.update(editor, renderer, 160, 120) && !preview.usingGpu);
        CHECK(sample() == gpu && preview.pixels[110*160+80] == gpu);
        preview.selectBackend(Backend::GPU);
        for (int w : {161,300,511,128,160}) {
            CHECK(preview.update(editor, renderer, w, 120) && preview.usingGpu);
            CHECK(preview.pixels.size() == 160*120);
        }
        CHECK(sample() == gpu);
        CHECK(editor.regionRevision() == revision && editor.document().automatic == drawing);
        CHECK(!editor.dirty() && editor.canUndo() && !editor.canRedo() && preview.camera.x == -192);
        const auto dir = std::filesystem::temp_directory_path() / ("vortex-gpu-" + std::to_string(SDL_GetTicksNS()));
        CHECK(std::filesystem::create_directory(dir));
        const auto file = dir / "tile.bmp";
        auto* tile = SDL_CreateSurface(13, 11, SDL_PIXELFORMAT_RGB24);
        CHECK(tile);
        const auto replace = [&](Uint8 red, Uint8 blue) {
            CHECK(SDL_FillSurfaceRect(tile, nullptr, SDL_MapSurfaceRGB(tile, red, 0, blue)));
            CHECK(SDL_SaveBMP(tile, file.u8string().c_str()));
            editor.importTexture(file, editor.activeMaterial);
        };
        replace(255, 0);
        const auto id = editor.regionAt({-192,-192});
        CHECK(editor.author(authoring::Paint{id,{1,{}},{1,{}}}));
        CHECK(preview.update(editor, renderer, 160, 120) && preview.usingGpu && sample() == 0xff0000ff);
        replace(0, 255);
        CHECK(preview.update(editor, renderer, 160, 120) && preview.usingGpu && sample() == 0x0000ffff);
        editor.undo();
        CHECK(preview.update(editor, renderer, 160, 120) && preview.usingGpu && sample() == 0xff0000ff);
        CHECK(editor.regionRevision() == revision && editor.canRedo());
        preview.selectBackend(Backend::Automatic);
        CHECK(preview.update(editor, renderer, 160, 120) && preview.usingGpu && editor.canRedo());
        SDL_DestroySurface(tile);
        CHECK(std::filesystem::remove(file) && std::filesystem::remove(dir));
        editor.startAutomatic();
        preview.retireDocument(editor);
        CHECK(!preview.texture && !preview.usingGpu);
        CHECK(preview.update(editor, renderer, 160, 120) && preview.usingGpu && sample() != gpu);
    } else {
        CHECK(!preview.usingGpu && !preview.gpuError.empty());
        preview.selectBackend(Backend::GPU);
        CHECK(preview.update(editor, renderer, 160, 120) && !preview.usingGpu && !preview.gpuError.empty());
    }
    const int result = api ? 0 : 77;
    shutdownUI(workspace);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
#endif
} // namespace

int main(int argc, char** argv) {
    CHECK(SDL_Init(SDL_INIT_VIDEO));
#ifdef VORTEX_EDITOR_GPU
    if (argc == 2 && std::string(argv[1]) == "--gpu") return gpuPreview();
#else
    (void)argc;
    (void)argv;
#endif
    SDL_Window* window;
    SDL_Renderer* renderer;
    CHECK(SDL_CreateWindowAndRenderer("Preview tests", 960, 600,
          SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer));
    checkCamera();
    checkNavigation();
    checkRender(renderer);
    checkWorkspace(window, renderer);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
