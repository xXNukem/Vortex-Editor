#include "workspace.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <tuple>

namespace {
// Keep the prototype's DockSpaceOverViewport ID so existing dock assignments survive.
constexpr ImGuiID dockspace = 0x08BD597D;
constexpr int zoomLevels[] = {90, 100, 125, 150, 175, 200};

void buildLayout(Workspace& workspace) {
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, ImGui::GetMainViewport()->WorkSize);
    ImGuiID center = dockspace;
    const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.20f, nullptr, &center);
    const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.25f, nullptr, &center);
    ImGui::DockBuilderDockWindow("Resources", left);
    ImGui::DockBuilderDockWindow("Viewport", center);
    ImGui::DockBuilderDockWindow("Inspector", right);
    ImGui::DockBuilderFinish(dockspace);
    workspace.resources = workspace.viewport = workspace.inspector = true;
    workspace.resetLayout = false;
    ImGui::MarkIniSettingsDirty();
}

void scaleMenu(int& zoom) {
    if (!ImGui::BeginMenu("UI Scale")) return;
    if (ImGui::MenuItem("Auto", nullptr, zoom == 0)) zoom = 0;
    ImGui::SeparatorText("Manual");
    for (int level : zoomLevels) {
        char label[8];
        std::snprintf(label, sizeof(label), "%d%%", level);
        if (ImGui::MenuItem(label, nullptr, zoom == level)) zoom = level;
    }
    ImGui::EndMenu();
}

void editMenu(WallTools& tools) {
    auto& editor = tools.editor;
    const auto& io = ImGui::GetIO();
    const bool mac = io.ConfigMacOSXBehaviors;
    bool undo = false, redo = false, erase = false;
    if (ImGui::BeginMenu("Edit")) {
        undo = ImGui::MenuItem("Undo", mac ? "Cmd+Z" : "Ctrl+Z", false, editor.canUndo());
        redo = ImGui::MenuItem("Redo", mac ? "Cmd+Shift+Z" : "Ctrl+Shift+Z", false, editor.canRedo());
        ImGui::Separator();
        erase = ImGui::MenuItem("Delete Wall", "Delete", false, editor.selected() != nullptr);
        ImGui::EndMenu();
    }
    if (!io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
        if (tools.drag != WallTools::Part::None && ImGui::IsKeyPressed(ImGuiKey_Escape))
            tools.cancel();
        if (!ImGui::IsAnyItemActive()) {
            // ImGui maps the logical Ctrl modifier to Command on macOS.
            undo |= ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z);
            redo |= ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z);
            erase |= ImGui::IsKeyChordPressed(ImGuiKey_Delete) || ImGui::IsKeyChordPressed(ImGuiKey_Backspace);
            if (ImGui::IsKeyChordPressed(ImGuiKey_V)) tools.setDrawing(false);
            if (ImGui::IsKeyChordPressed(ImGuiKey_W)) tools.setDrawing(true);
            if (ImGui::IsKeyChordPressed(ImGuiKey_G)) tools.snap = !tools.snap;
            if (ImGui::IsKeyChordPressed(ImGuiKey_Escape)) tools.cancel();
        }
    }
    if (undo || redo || erase) tools.cancel();
    if (undo) editor.undo();
    else if (redo) editor.redo();
    else if (erase) editor.eraseSelected();
}

void wallInspector(WallEditor& editor) {
    const auto* wall = editor.current();
    ImGui::PushID(static_cast<int>(wall->id));
    ImGui::Text("Wall #%llu", static_cast<unsigned long long>(wall->id));
    ImGui::PushItemFlag(ImGuiItemFlags_LiveEditOnInputScalar, true);
    for (int end = 0; end < 2; ++end) {
        ImGui::PushID(end);
        ImGui::SeparatorText(end == 0 ? "Start" : "End");
        for (int axis = 0; axis < 2; ++axis) {
            Wall next = *editor.current();
            auto& point = end == 0 ? next.a : next.b;
            auto& value = axis == 0 ? point.x : point.y;
            ImGui::SetNextItemWidth(-2 * ImGui::GetFontSize());
            if (ImGui::InputDouble(axis == 0 ? "X" : "Y", &value, 0, 0, "%.15g")) {
                if (!editor.preview(next.a, next.b))
                    ImGui::SetTooltip("Use distinct, finite endpoints");
            }
            if (ImGui::IsItemDeactivated()) {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape)) editor.cancel();
                else editor.commit();
            }
        }
        ImGui::PopID();
    }
    ImGui::PopItemFlag();
    wall = editor.current();
    ImGui::Separator();
    ImGui::TextWrapped("Length  %.6g", wall->length());
    ImGui::TextWrapped("Material ID  %u", static_cast<unsigned>(wall->material));
    ImGui::PopID();
}

bool menuBar(Workspace& workspace) {
    bool running = true;
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Exit")) running = false;
            ImGui::EndMenu();
        }
        editMenu(workspace.tools);
        if (ImGui::BeginMenu("View")) {
            ImGui::MenuItem("Resources", nullptr, &workspace.resources);
            ImGui::MenuItem("Viewport", nullptr, &workspace.viewport);
            ImGui::MenuItem("Inspector", nullptr, &workspace.inspector);
            ImGui::Separator();
            scaleMenu(workspace.zoomPercent);
            if (ImGui::MenuItem("Restore Default Layout")) workspace.resetLayout = true;
            ImGui::EndMenu();
        }
        ImGui::BeginMenu("Tools", false);
        ImGui::BeginMenu("Help", false);
        ImGui::EndMainMenuBar();
    }
    return running;
}

void panel(const char* name, bool& open, const char* message) {
    if (!open) return;
    if (ImGui::Begin(name, &open)) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", message);
        ImGui::PopStyleColor();
    }
    ImGui::End();
}

bool importPrototypeLayout() {
    auto* data = static_cast<char*>(SDL_LoadFile("imgui.ini", nullptr));
    if (!data) return false;
    const bool editor = std::strstr(data, "[Window][Resources]") &&
                        std::strstr(data, "[Window][Inspector]") &&
                        std::strstr(data, "[Window][Viewport]");
    if (editor) ImGui::LoadIniSettingsFromMemory(data);
    SDL_free(data);
    if (!editor) return false;

    // The prototype initially placed all three floating windows on top of each other.
    // Keep docks and user-positioned floating windows, even without a dockspace.
    const auto* center = ImGui::FindWindowSettingsByID(ImHashStr("Viewport"));
    if (!center) return false;
    for (const char* name : {"Resources", "Inspector"}) {
        const auto* side = ImGui::FindWindowSettingsByID(ImHashStr(name));
        if (side && (side->DockId || side->Pos.x != center->Pos.x || side->Pos.y != center->Pos.y))
            return true;
    }
    return center->DockId != 0;
}
} // namespace

void loadWorkspace(Workspace& workspace) {
    ImGuiSettingsHandler handler;
    handler.TypeName = "Vortex";
    handler.TypeHash = ImHashStr(handler.TypeName);
    handler.UserData = &workspace;
    handler.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler* h, const char* name) -> void* {
        return std::strcmp(name, "Workspace") == 0 ? h->UserData : nullptr;
    };
    handler.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler*, void* entry, const char* line) {
        auto& w = *static_cast<Workspace*>(entry);
        int zoom, resources, viewport, inspector;
        if (std::sscanf(line, "Zoom=%d", &zoom) == 1 &&
            std::find(std::begin(zoomLevels), std::end(zoomLevels), zoom) != std::end(zoomLevels))
            w.zoomPercent = zoom;
        if (std::sscanf(line, "Panels=%d,%d,%d", &resources, &viewport, &inspector) == 3) {
            w.resources = resources != 0;
            w.viewport = viewport != 0;
            w.inspector = inspector != 0;
            w.resetLayout = false; // Even a fully undocked workspace is intentional.
        }
    };
    handler.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler* h, ImGuiTextBuffer* out) {
        const auto& w = *static_cast<Workspace*>(h->UserData);
        out->appendf("[Vortex][Workspace]\nZoom=%d\nPanels=%d,%d,%d\n\n",
                     w.zoomPercent, w.resources, w.viewport, w.inspector);
    };
    ImGui::AddSettingsHandler(&handler);

    const char* path = ImGui::GetIO().IniFilename;
    if (!path) return;
    if (SDL_GetPathInfo(path, nullptr)) {
        ImGui::LoadIniSettingsFromDisk(path);
        if (ImGui::DockBuilderGetNode(dockspace)) workspace.resetLayout = false;
    } else if (importPrototypeLayout()) {
        workspace.resetLayout = false;
    }
}

bool drawWorkspace(Workspace& workspace) {
    auto preferences = [&] {
        return std::make_tuple(workspace.zoomPercent, workspace.resources, workspace.viewport, workspace.inspector);
    };
    const auto previous = preferences();
    const bool running = menuBar(workspace);
    if (workspace.resetLayout) buildLayout(workspace);
    ImGui::DockSpaceOverViewport(dockspace);

    panel("Resources", workspace.resources, "No project loaded");
    if (workspace.viewport) {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_DockingEmptyBg));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        if (ImGui::Begin("Viewport", &workspace.viewport,
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
            drawViewport(workspace.view, workspace.tools);
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    auto& editor = workspace.tools.editor;
    if (!editor.selected()) {
        panel("Inspector", workspace.inspector, "Nothing selected");
    } else if (workspace.inspector) {
        if (ImGui::Begin("Inspector", &workspace.inspector)) wallInspector(editor);
        ImGui::End();
    }
    if (previous != preferences()) ImGui::MarkIniSettingsDirty();
    return running;
}
