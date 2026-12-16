#include "appearance.h"
#include "document.h"
#include "ui.h"
#include "workspace.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_sdl3.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <string>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "Line %d failed: %s\n", __LINE__, #condition); \
    std::exit(1); \
} } while (false)

static void checkPoint(Viewport2D::Point actual, Viewport2D::Point expected) {
    CHECK(std::abs(actual.x - expected.x) < 1e-8);
    CHECK(std::abs(actual.y - expected.y) < 1e-8);
}

#if SDL_VERSION_ATLEAST(3, 4, 0)
static void checkQueuedPinch(SDL_Window* window, Workspace& workspace,
                            const std::function<void()>& frame, Viewport2D::Point cursor) {
    auto& view = workspace.view;
    const auto saved = view;
    const auto id = SDL_GetWindowID(window);
    const auto pump = [&] {
        pollEvents(window,workspace);
        frame();
    };
    const auto focus = [&](SDL_EventType type) {
        SDL_Event event{};
        event.type = type;
        event.window.windowID = id;
        CHECK(SDL_PushEvent(&event));
        pump();
    };
    const auto point = [&](double x, double y) {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.windowID = id;
        event.motion.x = float(x);
        event.motion.y = float(y);
        CHECK(SDL_PushEvent(&event));
        pump();
    };
    const auto pinch = [](SDL_EventType type, float scale = 0, SDL_WindowID target = 0) {
        SDL_Event event{};
        event.type = type;
        event.pinch.windowID = target;
        event.pinch.scale = scale;
        CHECK(SDL_PushEvent(&event));
    };
    const auto burst = [&](SDL_WindowID target, float factor) {
        pinch(SDL_EVENT_PINCH_BEGIN,0,target);
        pinch(SDL_EVENT_PINCH_UPDATE,factor,target);
        pinch(SDL_EVENT_PINCH_END,0,target);
        pump();
    };
    focus(SDL_EVENT_WINDOW_FOCUS_GAINED);
    point(cursor.x,cursor.y);
    const auto anchor = view.screenToWorld(cursor);
    const auto expect = [&](double zoom) {
        CHECK(std::abs(view.zoom()-zoom) < 1e-10);
        checkPoint(view.worldToScreen(anchor),cursor);
    };

    // Cocoa sends window ID zero and magnification + 1 for each update.
    // Send 153 updates through the real queue, including the last batch with END.
    constexpr float scales[] = {1.024307f,1.035477f,1.052536f,1.067764f,1.081711f,
                                1.098206f,1.102768f,.966675f,.968216f,.978012f,.972183f};
    for (auto profile : {InputProfile::Automatic,InputProfile::Trackpad}) {
        view = saved;
        view.navigation.profile = profile;
        double expected = saved.zoom();
        pinch(SDL_EVENT_PINCH_BEGIN);
        pump();
        for (int i = 0; i < 153; ++i) {
            const auto index = i % std::size(scales);
            const float scale = scales[index];
            expected *= scale;
            pinch(SDL_EVENT_PINCH_UPDATE,scale);
            if (index == 6 || index+1 == std::size(scales)) {
                pump();
                expect(expected);
            }
        }
        pinch(SDL_EVENT_PINCH_END);
        pump();
        expect(expected);
        pump();
        expect(expected);
    }

    view = saved;
    burst(id+1,2);
    expect(saved.zoom());
    // A neutral pinch still owns this frame, including a coincident wheel event.
    pinch(SDL_EVENT_PINCH_BEGIN);
    for (float scale : {2.f,0.f,-1.f,std::numeric_limits<float>::quiet_NaN(),.5f})
        pinch(SDL_EVENT_PINCH_UPDATE,scale);
    pinch(SDL_EVENT_PINCH_END);
    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.windowID = id;
    wheel.wheel.y = 3;
    CHECK(SDL_PushEvent(&wheel));
    pump();
    expect(saved.zoom());
    burst(id,1.25f);
    expect(saved.zoom()*1.25);
    view.navigation.zoom = 2;
    burst(0,.5f);
    expect(saved.zoom()*1.25*.25);
    view.navigation.invertZoom = true;
    burst(0,.5f);
    expect(saved.zoom()*1.25);
    burst(0,.001f);
    expect(256);
    burst(0,1000);
    expect(1./64);
    view = saved;
    for (const char* name : {"Resources","Inspector"}) {
        const auto center = ImGui::FindWindowByName(name)->InnerRect.GetCenter();
        point(center.x,center.y);
        pinch(SDL_EVENT_PINCH_BEGIN);
        pinch(SDL_EVENT_PINCH_UPDATE,2);
        pump();
        point(cursor.x,cursor.y);
        pinch(SDL_EVENT_PINCH_UPDATE,2);
        pinch(SDL_EVENT_PINCH_END);
        pump();
        expect(saved.zoom());
    }
    pinch(SDL_EVENT_PINCH_BEGIN);
    pinch(SDL_EVENT_PINCH_UPDATE,2);
    focus(SDL_EVENT_WINDOW_FOCUS_LOST);
    burst(0,2);
    expect(saved.zoom());
    focus(SDL_EVENT_WINDOW_FOCUS_GAINED);
    point(cursor.x,cursor.y);
    pinch(SDL_EVENT_PINCH_UPDATE,2);
    pinch(SDL_EVENT_PINCH_END);
    pump();
    expect(saved.zoom());
    workspace.preview.active = true;
    burst(0,2);
    workspace.preview.active = false;
    pump();
    expect(saved.zoom());
    view = saved;
}
#endif

static void checkCamera() {
    for (double scale : {1., 1.5, 2.}) {
        Viewport2D map;
        map.setCanvas({200,100},scale);
        auto& n = map.navigation;
        n.profile = InputProfile::Trackpad;
        for (int i = 0; i < 100; ++i) n.wheel(map,30,40,.01,-.025,false,false);
        checkPoint(map.center,{-10,-25});
        n.wheel(map,30,40,0,1,false,false);
        n.wheel(map,30,40,1,0,false,false);
        checkPoint(map.center,{-20,-15});
        CHECK(map.zoom() == 1);
        auto anchor = map.screenToWorld({30,40});
        n.wheel(map,30,40,0,6,false,true);
        n.wheel(map,30,40,0,0,false,false,-3);
        checkPoint(map.worldToScreen(anchor),{30,40});
        CHECK(map.zoom() == std::exp2(.5));
        n.profile = InputProfile::Mouse;
        const auto initial = map.center;
        n.wheel(map,30,40,0,1,true,false);
        CHECK(map.center.x < initial.x && map.center.y == initial.y);
        n.wheel(map,30,40,-1,0,false,false);
        checkPoint(map.center,initial);
    }
    Viewport2D view;
    view.setCanvas({400, 300}, 1);
    checkPoint(view.worldToScreen({-23.5, -12}), {376.5, 312});
    view.center = {-1.0e10, 2.0e10};
    const Viewport2D::Point far{-1.0e10 + 0.125, 2.0e10 - 0.25};
    checkPoint(view.screenToWorld(view.worldToScreen(far)), far);
    checkPoint(view.worldToScreen(far), {400.125, 300.25});

    view.center = {-50, 25};
    const Viewport2D::Point cursor{233.25, 490.5};
    const auto anchor = view.screenToWorld(cursor);
    for (int i = 0; i < 1000; ++i) {
        view.zoomAt(cursor, 1.25);
        checkPoint(view.worldToScreen(anchor), cursor);
        view.zoomAt(cursor, -1.25);
    }
    checkPoint(view.center, {-50, 25});
    view.zoomAt(cursor, 1e6);
    CHECK(view.zoom() == 256);
    checkPoint(view.screenToWorld(cursor), anchor);
    view.zoomAt(cursor, -1e6);
    CHECK(view.zoom() == 1.0 / 64);
    checkPoint(view.screenToWorld(cursor), anchor);
    for (int i = 0; i < 84; ++i) {
        GridSettings grid;
        grid.width = grid.height = .03125;
        const double spacing = grid.visualStep(view.zoom()).x * view.zoom();
        CHECK(spacing >= 12 && spacing < 24);
        view.zoomAt(cursor, 1);
    }
}

static void checkHistory() {
    WallTools tools;
    Viewport2D map;
    for (int step : {1,2,4,8,16,32,64,128}) {
        tools.grid.width = tools.grid.height = tools.grid.interval = step;
        checkPoint(tools.snapped({-.5*step,.5*step}),{-double(step),double(step)});
        for (double zoom : {-36.,84.}) {
            map.zoomAt({},zoom);
            CHECK(std::fmod(tools.grid.visualStep(map.zoom()).x, step) == 0);
        }
    }
    tools.bypass = true;
    checkPoint(tools.snapped({1.25,-2.5}),{1.25,-2.5});
    WallEditor editor;
    CHECK(!editor.create({1, 2}, {1, 2}));
    CHECK(!editor.create({0, 0}, {INFINITY, 0}));
    CHECK(!editor.canUndo());
    CHECK(editor.create({-3, 0}, {0, 4}));
    const auto id = editor.selected()->id;
    CHECK(editor.selected()->length() == 5 && editor.selected()->material == 0);
    CHECK(!editor.preview({0, 4}, {0, 4}));
    editor.commit();
    editor.eraseSelected();
    CHECK(editor.walls().empty());
    editor.undo();
    CHECK(editor.selected()->id == id);
    editor.redo();
    CHECK(editor.walls().empty());
    editor.undo();
    CHECK(editor.selected()->id == id);
    editor.undo();
    CHECK(editor.walls().empty());
    editor.redo();
    CHECK(editor.selected()->id == id);
    CHECK(editor.create({0, 0}, {1, 1}));
    const auto discarded = editor.selected()->id;
    editor.undo();
    CHECK(editor.create({1, 1}, {2, 2}));
    CHECK(editor.selected()->id > discarded && !editor.canRedo());
    for (int i = 0; i < 140; ++i) CHECK(editor.create({0, 0}, {1, double(i)}));
    int count = 0;
    while (editor.canUndo()) {
        editor.undo();
        ++count;
    }
    CHECK(count == 128 && editor.walls().size() == 14);
}

static void checkEditing(Workspace& workspace, const std::function<void()>& frame) {
    auto& tools = workspace.tools;
    auto& editor = tools.editor;
    auto& view = workspace.view;
    auto& io = ImGui::GetIO();
    auto key = [&](ImGuiKey code) {
        io.AddKeyEvent(code, true);
        frame();
        io.AddKeyEvent(code, false);
        frame();
    };
    auto history = [&](bool redo) {
        const auto mod = io.ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
        io.AddKeyEvent(mod, true);
        if (redo) io.AddKeyEvent(ImGuiMod_Shift, true);
        key(ImGuiKey_Z);
        if (redo) io.AddKeyEvent(ImGuiMod_Shift, false);
        io.AddKeyEvent(mod, false);
        frame();
    };
    auto button = [&](bool down) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        frame();
    };
    auto move = [&](double x, double y) {
        const auto p = view.worldToScreen({x, y});
        io.AddMousePosEvent(std::round(p.x), std::round(p.y));
        frame();
    };
    auto click = [&](double x, double y) {
        move(x, y);
        button(true);
        button(false);
    };

    // The Door tool follows the same input and quantization path as Wall.
    editor.startAutomatic();
    frame();
    key(ImGuiKey_D);
    CHECK(tools.tool == WallTools::Tool::Door);
    click(-64,-32);
    key(ImGuiKey_Escape);
    CHECK(!tools.first && editor.document().automatic->doors.empty());
    click(-64,-32);
    click(64,32);
    CHECK(editor.document().automatic->doors.size() == 1 && !tools.first);
    const auto drawn = editor.document().automatic;
    key(ImGuiKey_V);
    move(0,0);
    button(true);
    move(32,32);
    key(ImGuiKey_Escape);
    button(false);
    CHECK(editor.document().automatic == drawn);
    move(0,0);
    button(true);
    move(32,32);
    button(false);
    CHECK(editor.selection().kind == authoring::Kind::Door);
    const auto& spec = editor.document().automatic->doors.begin()->second.spec;
    checkPoint(spec.frame.a,{-32,0});
    checkPoint(spec.frame.b,{96,64});
    history(false);
    CHECK(editor.document().automatic == drawn);
    key(ImGuiKey_Delete);
    CHECK(editor.document().automatic->doors.empty());
    history(false);
    CHECK(editor.document().automatic == drawn);

    // Use real ImGui input with the cursor offset from the acquired handle.
    vortex::world::Level level;
    level.presentation.wallHeight = 64;
    level.boundaries.push_back({{{-64.125,-32.25},{64.875,-32.25}}});
    level.entities.push_back({"Marker",{.5,50.75}});
    const auto camera = view;
    editor.reset(importGameLevel("local",0,level));
    frame();
    view = camera;
    frame();
    auto preset = tools.grid;
    CHECK(preset.relative);
    preset.interval = 8;
    tools.changeGrid(preset);
    editor.markSaved();
    const auto prior = editor.document().automatic;
    const auto& net = *prior->network;
    const auto vertex = net.vertices.begin()->first;
    const auto a = net.vertices.at(vertex);
    const auto point = [&] { return editor.document().automatic->network->vertices.at(vertex); };
    const auto objects = editor.document().sprites;
    click(a.x+2,a.y+2);
    CHECK(!editor.dirty() && !editor.canUndo() && editor.document().automatic == prior);
    button(true);
    CHECK(tools.drag == WallTools::Part::Shared);
    move(a.x+3,a.y+2);
    checkPoint(tools.moving,a);
    move(a.x+18,a.y+2);
    checkPoint(tools.moving,{a.x+16,a.y});
    key(ImGuiKey_Escape);
    button(false);
    CHECK(!editor.dirty() && !editor.canUndo() && editor.document().automatic == prior);
    move(a.x+2,a.y+2);
    button(true);
    io.AddKeyEvent(ImGuiKey_X,true);
    frame();
    move(a.x+15,a.y+2);
    CHECK(tools.bypass && tools.feedback.kind == Capture::Free);
    const auto freePoint = tools.moving;
    button(false);
    CHECK(point().x == freePoint.x && point().y == a.y && editor.dirty());
    io.AddKeyEvent(ImGuiKey_X,false);
    frame();
    history(false);
    CHECK(editor.document().automatic == prior && !editor.dirty());
    click(a.x+2,a.y+2);
    const auto control = io.ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
    io.AddKeyEvent(control,true);
    frame();
    click(.5,50.75);
    io.AddKeyEvent(control,false);
    frame();
    CHECK(tools.group.vertices.size() == 1 && tools.group.sprites.size() == 1);
    move(2,51);
    button(true);
    CHECK(tools.drag == WallTools::Part::Group);
    move(19,59);
    checkPoint(tools.group.shift,{16,8});
    button(false);
    checkPoint(point(),{a.x+16,a.y+8});
    checkPoint(editor.document().sprites.begin()->second.position,{16.5,58.75});
    history(false);
    CHECK(editor.document().automatic == prior && editor.document().sprites == objects && !editor.canUndo());
    history(true);
    checkPoint(point(),{a.x+16,a.y+8});
    history(false);
    editor.reset();
    frame();
    frame();

    key(ImGuiKey_W);
    CHECK(tools.tool == WallTools::Tool::Wall);
    click(-61, -30);
    click(-60, -29);
    CHECK(editor.walls().empty() && tools.first);
    click(63, -32);
    CHECK(editor.walls().size() == 1 && !tools.first);
    const auto id = editor.selected()->id;
    checkPoint(editor.selected()->a, {-64, -32});
    checkPoint(editor.selected()->b, {64, -32});
    click(0, 32);
    key(ImGuiKey_Escape);
    CHECK(!tools.first && editor.walls().size() == 1);
    key(ImGuiKey_V);
    click(0, 64);
    CHECK(!editor.selected());

    move(0, -30);
    button(true);
    move(16, 0);
    move(32, 32);
    CHECK(editor.selected() && editor.selected()->id == id);
    checkPoint(editor.current()->a, {-32, 32});
    checkPoint(editor.selected()->a, {-64, -32});
    button(false);
    checkPoint(editor.selected()->b, {96, 32});
    history(false);
    checkPoint(editor.selected()->a, {-64, -32});
    history(true);
    checkPoint(editor.selected()->a, {-32, 32});

    // An endpoint takes priority over a body at the same screen position.
    CHECK(editor.create({-32, -64}, {-32, 96}));
    move(-32, 32);
    button(true);
    CHECK(tools.drag == WallTools::Part::A && editor.selected()->id == id);
    move(-67, 63);
    button(false);
    checkPoint(editor.selected()->a, {-64, 64});
    checkPoint(editor.selected()->b, {96, 32});
    history(false);
    checkPoint(editor.selected()->a, {-32, 32});
    history(true);
    move(-64, 64);
    button(true);
    move(0, 0);
    key(ImGuiKey_Escape);
    button(false);
    checkPoint(editor.selected()->a, {-64, 64});

    // Direct input keeps exact values and groups the entire field edit.
    const auto top = ImGui::FindWindowByName("Inspector")->InnerRect.Min;
    const float ui = ImGui::GetStyle().FontScaleMain;
    io.AddMousePosEvent(top.x + 36 * ui, top.y + 79 * ui);
    frame();
    button(true);
    button(false);
    io.AddInputCharactersUTF8("-72");
    frame();
    io.AddInputCharactersUTF8(".25");
    frame();
    checkPoint(editor.current()->a, {-72.25, 64});
    key(ImGuiKey_Backspace);
    CHECK(editor.walls().size() == 2);
    io.AddInputCharactersUTF8("5");
    frame();
    key(ImGuiKey_Enter);
    frame();
    checkPoint(editor.selected()->a, {-72.25, 64});
    history(false);
    checkPoint(editor.selected()->a, {-64, 64});
    history(true);
    checkPoint(editor.selected()->a, {-72.25, 64});

    io.AddMousePosEvent(top.x + 36 * ui, top.y + 294 * ui);
    frame();
    button(true);
    button(false);
    io.AddInputCharactersUTF8("2345");
    frame();
    CHECK(editor.current()->material == 2345);
    const auto mod = io.ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
    io.AddKeyEvent(mod, true);
    key(ImGuiKey_N);
    io.AddKeyEvent(mod, false);
    frame();
    CHECK(workspace.files.stage() == FileStage::Idle);
    key(ImGuiKey_Enter);
    frame();
    CHECK(editor.selected()->material == 2345);
    history(false);
    CHECK(editor.selected()->material == 0);
    history(true);
    CHECK(editor.selected()->material == 2345);
    key(ImGuiKey_Backspace);
    CHECK(editor.walls().size() == 1 && !editor.selected());
    history(false);
    CHECK(editor.selected()->id == id);
    key(ImGuiKey_Delete);
    CHECK(!editor.selected() && !editor.canRedo());

    key(ImGuiKey_G);
    CHECK(!tools.grid.snap);
    checkPoint(tools.snapped({-5.5, 6.25}), {-5.5, 6.25});
    tools.grid.interval = 8;
    key(ImGuiKey_G);
    checkPoint(tools.snapped({-12, 12}), {-16, 16});
    workspace.zoomPercent = 150;
    frame();
    frame();
    // Offset the click by a fixed screen distance at different camera zooms.
    for (double wheel : {-6.0, 12.0}) {
        view.zoomAt(view.worldToScreen(view.center), wheel);
        frame();
        const auto p = view.worldToScreen({-32, 0});
        io.AddMousePosEvent(std::round(p.x) + 4 * ImGui::GetStyle().FontScaleMain, std::round(p.y));
        frame();
        button(true);
        CHECK(tools.drag == WallTools::Part::Body);
        button(false);
        click(0, 0);
        CHECK(!editor.selected());
    }
}

static void checkLayout() {
    auto* left = ImGui::FindWindowByName("Resources");
    auto* center = ImGui::FindWindowByName("Viewport");
    auto* right = ImGui::FindWindowByName("Inspector");
    CHECK(left && center && right);
    CHECK(left->DockId && center->DockId && right->DockId);
    CHECK(left->Pos.x < center->Pos.x && center->Pos.x < right->Pos.x);
    CHECK(center->Size.x > left->Size.x && center->Size.x > right->Size.x);
}

int main(int, char**) {
    checkCamera();
    checkHistory();
    CHECK(uiScale(1, 1, 0) == 1);
    CHECK(uiScale(2, 2, 0) == 1);
    CHECK(uiScale(1.5f, 1, 0) == 1.5f);
    CHECK(uiScale(1.5f, 1, 125) == 1.875f);
    CHECK(uiScale(2, 2, 125) == 1.25f);
    CHECK(uiScale(0, 0, 0) == 1);

    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* window;
    SDL_Renderer* renderer;
    CHECK(SDL_CreateWindowAndRenderer("Editor tests", 960, 600,
        SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer));

    const auto directory = std::filesystem::temp_directory_path() /
                           ("vortex-test-" + std::to_string(SDL_GetTicksNS()));
    CHECK(std::filesystem::create_directory(directory));
    const auto level = directory / "test.velevel";
    const auto filename = (directory / "workspace.ini").u8string();
    const char* ini = filename.c_str();
    CHECK(SDL_SaveFile(ini, "\n", 1)); // Ignore any legacy working-directory settings.
    Workspace workspace;
    CHECK(initUI(window, renderer, workspace, ini));
    auto frame = [&] {
        beginFrame(window, workspace);
        CHECK(drawWorkspace(workspace));
        renderFrame(renderer);
        CHECK(SDL_RenderPresent(renderer));
    };
    frame();
    frame();
    checkLayout();

    auto& view = workspace.view;
    view.navigation.profile = InputProfile::Mouse;
    auto& input = ImGui::GetIO();
    const auto midpoint = view.worldToScreen(view.center);
    const Viewport2D::Point cursor{std::floor(midpoint.x) - 80, std::floor(midpoint.y) + 32};
    input.AddMousePosEvent(cursor.x, cursor.y);
    frame();
#if SDL_VERSION_ATLEAST(3, 4, 0)
    checkQueuedPinch(window,workspace,frame,cursor);
#endif
    // Pass the same events through SDL's backend and the viewport observer.
    const auto savedView = view;
    auto& nav = view.navigation;
    nav.profile = InputProfile::Trackpad;
    const auto windowId = SDL_GetWindowID(window);
    const auto wheel = [&] {
        SDL_Event value{};
        value.type = SDL_EVENT_MOUSE_WHEEL;
        value.wheel.windowID = windowId;
        value.wheel.x = .25f;
        value.wheel.y = .125f;
        value.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
        nav.observe(value,windowId);
        CHECK(ImGui_ImplSDL3_ProcessEvent(&value));
    };
    wheel();
    wheel();
    frame();
    checkPoint(view.center,{5,2.5});
    CHECK(view.zoom() == 1);
#if SDL_VERSION_ATLEAST(3,4,0)
    const auto pinch = [&](SDL_EventType type, float scale) {
        SDL_Event event{};
        event.type = type;
        event.pinch.windowID = windowId;
        event.pinch.scale = scale;
        nav.observe(event,windowId);
    };
    const auto beforePinch = view.screenToWorld(cursor);
    pinch(SDL_EVENT_PINCH_BEGIN,1);
    pinch(SDL_EVENT_PINCH_UPDATE,1.25f);
    wheel();
    frame();
    CHECK(std::abs(view.zoom()-1.25) < 1e-8);
    checkPoint(view.worldToScreen(beforePinch),cursor);
    pinch(SDL_EVENT_PINCH_END,1);
#endif
    const auto held = view;
    for (const auto* panel : {"Inspector","Resources"}) {
        const auto center = ImGui::FindWindowByName(panel)->InnerRect.GetCenter();
        input.AddMousePosEvent(center.x,center.y);
        frame();
        wheel();
        frame();
        input.AddMousePosEvent(cursor.x,cursor.y);
        frame();
        wheel();
        frame();
        checkPoint(view.center,held.center);
        CHECK(view.zoom() == held.zoom());
    }
    input.AddMouseButtonEvent(ImGuiMouseButton_Middle,true);
    frame();
    SDL_Event lost{};
    lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    lost.window.windowID = windowId;
    CHECK(SDL_PushEvent(&lost));
    pollEvents(window,workspace);
    frame();
    input.AddFocusEvent(true);
    input.AddMousePosEvent(cursor.x+18,cursor.y+18);
    frame();
    input.AddMouseButtonEvent(ImGuiMouseButton_Middle,false);
    frame();
    checkPoint(view.center,held.center);
    workspace.preview.active = true;
    wheel();
    frame();
    workspace.preview.active = false;
    frame();
    checkPoint(view.center,held.center);
    CHECK(view.zoom() == held.zoom());
    input.AddKeyEvent(ImGuiKey_Space,true);
    frame();
    input.AddMouseButtonEvent(ImGuiMouseButton_Left,true);
    frame();
    input.AddMousePosEvent(cursor.x+46,cursor.y+29);
    frame();
    input.AddMouseButtonEvent(ImGuiMouseButton_Left,false);
    frame();
    input.AddKeyEvent(ImGuiKey_Space,false);
    frame();
    CHECK(view.center.x != held.center.x && view.center.y != held.center.y);
    CHECK(view.zoom() == held.zoom() && !workspace.tools.first && !workspace.tools.editor.dirty());
    view = savedView;
    input.AddMousePosEvent(cursor.x,cursor.y);
    frame();
    const auto anchor = view.screenToWorld(cursor);
    input.AddMouseWheelEvent(0, 6);
    frame();
    CHECK(view.zoom() == 2);
    checkPoint(view.worldToScreen(anchor), cursor);
    input.AddMouseButtonEvent(ImGuiMouseButton_Middle, true);
    frame();
    input.AddMousePosEvent(cursor.x + 42, cursor.y - 20);
    frame();
    checkPoint(view.worldToScreen(anchor), {cursor.x + 42, cursor.y - 20});
    const auto beforeExit = view.center;
    input.AddMousePosEvent(50, 180); // Resources
    frame();
    const auto panned = view.center;
    CHECK(panned.x != beforeExit.x);
    input.AddMouseButtonEvent(ImGuiMouseButton_Middle, false);
    frame();
    input.AddMouseWheelEvent(0, -6);
    frame();
    checkPoint(view.center, panned);
    CHECK(view.zoom() == 2);

    // Resize the docked area, then verify that UI scaling keeps the camera intact.
    CHECK(SDL_SetWindowSize(window, 1080, 680));
    CHECK(SDL_SyncWindow(window));
    frame();
    frame();
    const auto resized = view.worldToScreen(view.center);
    CHECK(resized.x != midpoint.x && resized.y != midpoint.y);
    checkPoint(view.center, panned);
    CHECK(view.zoom() == 2);
    CHECK(SDL_SetWindowSize(window, 960, 600));
    CHECK(SDL_SyncWindow(window));
    frame();
    frame();
    const auto original = ImGui::GetStyle();
    auto* font = ImGui::GetIO().Fonts->Fonts[0];
    for (int zoom : {150, 200, 125, 0, 150, 0}) {
        workspace.zoomPercent = zoom;
        frame();
        checkPoint(view.center, panned);
        CHECK(view.zoom() == 2);
        const auto middle = view.worldToScreen(view.center);
        const auto unit = view.worldToScreen({view.center.x + 1, view.center.y});
        CHECK(std::abs(unit.x - middle.x - 2 * ImGui::GetStyle().FontScaleMain) < 1e-6);
    }
    const auto& style = ImGui::GetStyle();
    CHECK(style.FontScaleMain == original.FontScaleMain);
    CHECK(style.FramePadding.x == original.FramePadding.x);
    CHECK(style.DockingSeparatorSize == original.DockingSeparatorSize);
    CHECK(ImGui::GetIO().Fonts->Fonts[0] == font);

    const auto corner = ImGui::FindWindowByName("Viewport")->InnerRect.Max;
    input.AddMousePosEvent(corner.x - 32 * style.FontScaleMain, corner.y - 16 * style.FontScaleMain);
    frame();
    input.AddMouseWheelEvent(0, 3);
    frame();
    CHECK(view.zoom() == 2); // Status bar does not own zoom.
    input.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    frame();
    input.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    frame();
    checkPoint(view.center, {0, 0});
    CHECK(view.zoom() == 2);

    int w, h, pw, ph;
    CHECK(SDL_GetWindowSize(window, &w, &h));
    CHECK(SDL_GetWindowSizeInPixels(window, &pw, &ph));
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = SDL_GetWindowID(window);
    event.motion.x = w - 24;
    event.motion.y = h - 24;
    CHECK(ImGui_ImplSDL3_ProcessEvent(&event));
    beginFrame(window, workspace);
    const auto& io = ImGui::GetIO();
    CHECK(io.DisplaySize.x == w && io.DisplaySize.y == h);
    CHECK(std::abs(io.DisplayFramebufferScale.x * w - pw) < 1);
    CHECK(std::abs(io.DisplayFramebufferScale.y * h - ph) < 1);
    CHECK(io.MousePos.x == event.motion.x && io.MousePos.y == event.motion.y);
    CHECK(ImGui::GetFontBaked()->RasterizerDensity == io.DisplayFramebufferScale.x);
    CHECK(drawWorkspace(workspace));
    ImGui::GetForegroundDrawList()->AddRectFilled({io.MousePos.x - 4, io.MousePos.y - 4},
        {io.MousePos.x + 4, io.MousePos.y + 4}, IM_COL32(255, 0, 0, 255));
    renderFrame(renderer);
    SDL_Surface* pixels = SDL_RenderReadPixels(renderer, nullptr);
    CHECK(pixels && pixels->w == pw && pixels->h == ph);
    Uint8 r, g, b, a;
    CHECK(SDL_ReadSurfacePixel(pixels, (w - 24) * pw / w, (h - 24) * ph / h, &r, &g, &b, &a));
    CHECK(r == 255 && g == 0 && b == 0);
    // Sample the axes away from their intersection, in framebuffer pixels.
    const auto origin = view.worldToScreen({0, 0});
    CHECK(SDL_ReadSurfacePixel(pixels, int((origin.x - 48) * pw / w), int(origin.y * ph / h), &r, &g, &b, &a));
    CHECK(r > g && r > b);
    CHECK(SDL_ReadSurfacePixel(pixels, int(origin.x * pw / w), int((origin.y + 48) * ph / h), &r, &g, &b, &a));
    CHECK(g > r && g > b);
    SDL_DestroySurface(pixels);
    CHECK(SDL_RenderPresent(renderer));
    std::printf("SDL %d (%s), ImGui %s, window %dx%d, pixels %dx%d\n",
                SDL_GetVersion(), SDL_GetRendererName(renderer), IMGUI_VERSION, w, h, pw, ph);

    // Combine two tabs, hide a panel, then restart ImGui with the same settings.
    ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(), ImGui::FindWindowByName("Inspector"));
    frame();
    CHECK(ImGui::FindWindowByName("Inspector")->DockId == 0);
    ImGui::DockBuilderDockWindow("Inspector", ImGui::FindWindowByName("Viewport")->DockId);
    workspace.resources = false;
    workspace.zoomPercent = 125;
    view.navigation.read("Navigation=2,1.25,2.25,1,0,1");
    frame();
    frame();
    shutdownUI(workspace);

    workspace = {};
    CHECK(initUI(window, renderer, workspace, ini));
    CHECK(workspace.view.zoom() == 1);
    frame();
    frame();
    CHECK(!workspace.resources && !ImGui::FindWindowByName("Resources"));
    CHECK(workspace.zoomPercent == 125);
    CHECK(view.navigation.profile == InputProfile::Trackpad && view.navigation.zoom == 1.25f &&
          view.navigation.scroll == 2.25f && view.navigation.invertX && view.navigation.invertZoom);
    CHECK(ImGui::GetStyle().FontScaleMain == original.FontScaleMain * 1.25f);
    auto* inspector = ImGui::FindWindowByName("Inspector");
    auto* viewport = ImGui::FindWindowByName("Viewport");
    CHECK(inspector && viewport && viewport->DockId && inspector->DockId == viewport->DockId);
    workspace.resources = true;
    frame();
    CHECK(ImGui::FindWindowByName("Resources")->DockId != 0);
    workspace.inspector = false;
    frame();
    workspace.resetLayout = true;
    frame();
    frame();
    checkLayout();
    CHECK(workspace.inspector && workspace.zoomPercent == 125);
    workspace.zoomPercent = 0;
    frame();
    frame();
    workspace.tools.editor.reset(); // Exercise legacy endpoint editing and the v5 workflow.
    workspace.tools.setTool(WallTools::Tool::Select);
    checkEditing(workspace, frame);

    // Inject only the chosen path. Save again by shortcut, then restart the UI.
    const auto center = workspace.view.center;
    const auto zoom = workspace.view.zoom();
    auto& tools = workspace.tools;
    auto& files = workspace.files;
    auto& editor = tools.editor;
    files.request(FileAction::SaveAs, tools);
    files.fileChosen(level, tools);
    CHECK(!editor.dirty() && editor.canUndo());
    CHECK(editor.create({-0.12345678901234567, 1}, {20, 32}));
    const auto wall = *editor.selected();
    CHECK(editor.preview(wall.a, wall.b, 4567));
    editor.commit();
    auto& saveKeys = ImGui::GetIO();
    const auto saveMod = saveKeys.ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
    saveKeys.AddKeyEvent(saveMod, true);
    saveKeys.AddKeyEvent(ImGuiKey_S, true);
    frame();
    saveKeys.AddKeyEvent(ImGuiKey_S, false);
    saveKeys.AddKeyEvent(saveMod, false);
    frame();
    CHECK(!editor.dirty() && editor.canUndo() && editor.selected()->material == 4567);
    CHECK(workspace.view.zoom() == zoom);
    checkPoint(workspace.view.center, center);
    const auto saved = editor.walls();
    CHECK(saved == readDocument(level).walls);
    shutdownUI(workspace);
    workspace = {};
    CHECK(initUI(window, renderer, workspace, ini));
    files.request(FileAction::Open, tools);
    files.fileChosen(level, tools);
    frame();
    frame();
    CHECK(editor.walls() == saved && !editor.dirty() && !editor.canUndo() && !editor.selected());
    CHECK(std::string(SDL_GetWindowTitle(window)) == "test.velevel - Vortex Editor");
    editor.select(wall.id);
    editor.eraseSelected();
    editor.undo();
    CHECK(!editor.dirty() && editor.walls() == saved);
    editor.redo();
    CHECK(editor.dirty());
    SDL_Event close{};
    close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    close.window.windowID = SDL_GetWindowID(window);
    CHECK(SDL_PushEvent(&close));
    pollEvents(window, workspace);
    CHECK(editor.dirty() && files.stage() == FileStage::Confirm);
    frame();
    frame();
    CHECK(std::string(SDL_GetWindowTitle(window)).find("test.velevel *") != std::string::npos);
    auto& keys = ImGui::GetIO();
    auto key = [&](ImGuiKey code) {
        keys.AddKeyEvent(code, true);
        frame();
        keys.AddKeyEvent(code, false);
        frame();
    };
    key(ImGuiKey_Delete);
    CHECK(editor.walls().size() == 1);
    key(ImGuiKey_Escape);
    CHECK(files.stage() == FileStage::Idle && editor.dirty());
    const auto mod = keys.ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
    keys.AddKeyEvent(mod, true);
    key(ImGuiKey_N);
    keys.AddKeyEvent(mod, false);
    frame();
    CHECK(files.stage() == FileStage::Confirm);
    key(ImGuiKey_Escape);
    CHECK(files.stage() == FileStage::Idle && editor.dirty());
    close.type = SDL_EVENT_QUIT;
    CHECK(SDL_PushEvent(&close));
    pollEvents(window, workspace);
    CHECK(files.stage() == FileStage::Confirm);
    files.respond(FileChoice::Discard, workspace.tools);
    CHECK(files.stage() == FileStage::Exit);
    shutdownUI(workspace);
    CHECK(SDL_RemovePath(ini));
    CHECK(std::filesystem::remove(level));
    CHECK(std::filesystem::remove(directory));
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
