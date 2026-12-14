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

bool shortcutsEnabled() {
    return !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
}

FileAction fileMenu() {
    const bool mac = ImGui::GetIO().ConfigMacOSXBehaviors;
    FileAction action = FileAction::None;
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New", mac ? "Cmd+N" : "Ctrl+N")) action = FileAction::New;
        if (ImGui::MenuItem("Open...", mac ? "Cmd+O" : "Ctrl+O")) action = FileAction::Open;
        ImGui::Separator();
        if (ImGui::MenuItem("Save", mac ? "Cmd+S" : "Ctrl+S")) action = FileAction::Save;
        if (ImGui::MenuItem("Save As...", mac ? "Cmd+Shift+S" : "Ctrl+Shift+S")) action = FileAction::SaveAs;
        ImGui::Separator();
        if (ImGui::MenuItem("Exit")) action = FileAction::Exit;
        ImGui::EndMenu();
    }
    if (shortcutsEnabled() && !ImGui::IsAnyItemActive()) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N)) action = FileAction::New;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) action = FileAction::Open;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) action = FileAction::Save;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) action = FileAction::SaveAs;
    }
    return action;
}

void editMenu(WallTools& tools, bool idle, bool editing) {
    using Tool = WallTools::Tool;
    auto& editor = tools.editor;
    const auto& io = ImGui::GetIO();
    const bool mac = io.ConfigMacOSXBehaviors;
    const bool canDelete = editing && tools.tool != Tool::Camera && editor.selected();
    bool undo = false, redo = false, erase = false;
    if (ImGui::BeginMenu("Edit")) {
        undo = ImGui::MenuItem("Undo", mac ? "Cmd+Z" : "Ctrl+Z", false, editor.canUndo());
        redo = ImGui::MenuItem("Redo", mac ? "Cmd+Shift+Z" : "Ctrl+Shift+Z", false, editor.canRedo());
        ImGui::Separator();
        erase = ImGui::MenuItem("Delete Wall", "Delete", false, canDelete);
        ImGui::EndMenu();
    }
    if (idle && shortcutsEnabled()) {
        if (editing && (tools.drag != WallTools::Part::None || tools.first) && ImGui::IsKeyPressed(ImGuiKey_Escape))
            tools.cancel();
        if (!ImGui::IsAnyItemActive()) {
            // ImGui maps the logical Ctrl modifier to Command on macOS.
            undo |= ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z);
            redo |= ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z);
        }
        if (editing && !ImGui::IsAnyItemActive()) {
            if (canDelete)
                erase |= ImGui::IsKeyChordPressed(ImGuiKey_Delete) || ImGui::IsKeyChordPressed(ImGuiKey_Backspace);
            if (ImGui::IsKeyChordPressed(ImGuiKey_V)) tools.setTool(Tool::Select);
            if (ImGui::IsKeyChordPressed(ImGuiKey_W)) tools.setTool(Tool::Wall);
            if (ImGui::IsKeyChordPressed(ImGuiKey_C)) tools.setTool(Tool::Camera);
            if (ImGui::IsKeyChordPressed(ImGuiKey_G)) tools.snap = !tools.snap;
        }
    }
    if (undo || redo || erase) tools.cancel();
    if (undo) editor.undo();
    else if (redo) editor.redo();
    else if (erase) editor.eraseSelected();
}

void finishField(WallEditor& editor) {
    if (!ImGui::IsItemDeactivated()) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) editor.cancel();
    else editor.commit();
}

SDL_Texture* thumbnail(Workspace& workspace, std::uint16_t id, const Material& material) {
    auto [item, first] = workspace.thumbnails.try_emplace(id);
    auto& cached = item->second;
    if (first) {
        cached.source = material.image;
        const auto& texture = material.image->texture;
        using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
        // SDL borrows RGB storage only during the scaled copy.
        Surface source(SDL_CreateSurfaceFrom(texture.width, texture.height, SDL_PIXELFORMAT_RGB24,
                       const_cast<vortex::Rgb*>(texture.pixels.data()), texture.width * 3), SDL_DestroySurface);
        const int longest = std::max(texture.width, texture.height);
        Surface small(nullptr, SDL_DestroySurface);
        if (source && longest > 128)
            small.reset(SDL_ScaleSurface(source.get(), std::max(1, texture.width * 128 / longest),
                                         std::max(1, texture.height * 128 / longest), SDL_SCALEMODE_LINEAR));
        if (auto* surface = longest > 128 ? small.get() : source.get())
            cached.texture.reset(SDL_CreateTextureFromSurface(SDL_GetRenderer(workspace.window), surface));
        if (!cached.texture) SDL_Log("Thumbnail failed: %s", SDL_GetError());
    }
    return cached.texture.get();
}

void swatch(Workspace& workspace, std::uint16_t id, const Material* material, ImVec2 pos, float size,
            const vortex::Rgb* solid = nullptr) {
    auto* list = ImGui::GetWindowDrawList();
    if (material && material->image) {
        if (auto* image = thumbnail(workspace, id, *material)) {
            const float scale = size / std::max(image->w, image->h);
            const float x = (size - scale * image->w) / 2, y = (size - scale * image->h) / 2;
            list->AddImage(reinterpret_cast<ImTextureID>(image), {pos.x + x, pos.y + y},
                           {pos.x + size - x, pos.y + size - y});
            return;
        }
    }
    const auto rgb = material ? material->fallback : solid ? *solid : materialColor(id);
    list->AddRectFilled(pos, {pos.x + size, pos.y + size}, IM_COL32(rgb.r, rgb.g, rgb.b, 255), size * .1f);
}

bool materialRow(Workspace& workspace, std::uint16_t id, const Material& material, bool selected) {
    const auto pos = ImGui::GetCursorScreenPos();
    const float line = ImGui::GetTextLineHeightWithSpacing();
    ImGui::PushID(id);
    const bool clicked = ImGui::Selectable("##item", selected, 0, {0, 2 * line});
    ImGui::PopID();
    if (ImGui::IsItemVisible()) {
        swatch(workspace, id, &material, pos, 2 * line);
        char label[280], details[32];
        std::snprintf(label, sizeof(label), "#%u  %s", unsigned(id), material.name.c_str());
        if (material.image) {
            const auto& texture = material.image->texture;
            std::snprintf(details, sizeof(details), "%d x %d", texture.width, texture.height);
        } else std::snprintf(details, sizeof(details), "Missing");
        const float x = pos.x + 2 * line + ImGui::GetStyle().ItemSpacing.x;
        auto* list = ImGui::GetWindowDrawList();
        list->AddText({x, pos.y}, ImGui::GetColorU32(selected ? ImGuiCol_CheckMark : ImGuiCol_Text), label);
        list->AddText({x, pos.y + line}, material.image ? ImGui::GetColorU32(ImGuiCol_TextDisabled)
                      : IM_COL32(241, 161, 98, 255), details);
        ImGui::SetItemTooltip("%s\n%s\n%s", label, details, material.reference.c_str());
    }
    return clicked;
}

void resources(Workspace& workspace) {
    auto& editor = workspace.tools.editor;
    const auto& materials = editor.document().materials;
    // Discard stale handles before ImGui borrows any textures for this frame.
    if (workspace.thumbnailRevision != editor.materialRevision()) {
        auto& cache = workspace.thumbnails;
        for (auto it = cache.begin(); it != cache.end();) {
            const auto item = materials.find(it->first);
            if (item == materials.end() || !item->second.image || it->second.source.lock() != item->second.image)
                it = cache.erase(it);
            else ++it;
        }
        workspace.thumbnailRevision = editor.materialRevision();
    }
    if (!workspace.resources) return;
    if (ImGui::Begin("Resources", &workspace.resources)) {
        const bool narrow = ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize("Import Texture...").x +
                            2 * ImGui::GetStyle().FramePadding.x;
        if (ImGui::Button(narrow ? "Import..." : "Import Texture...", {-1, 0}))
            workspace.files.importTexture();
        ImGui::SetItemTooltip("Create a material from a PNG or BMP image");
        ImGui::BeginDisabled(!editor.activeMaterial);
        if (ImGui::Button(narrow ? "Replace..." : "Replace Image...", {-1, 0}))
            workspace.files.importTexture(editor.activeMaterial);
        ImGui::SetItemTooltip("Change the active material on all surfaces using its ID");
        ImGui::EndDisabled();
        ImGui::SeparatorText("Materials");
        if (materials.empty()) ImGui::TextWrapped("Import a PNG or BMP to create a material.");
        for (const auto& [id, material] : materials)
            if (materialRow(workspace, id, material, editor.activeMaterial == id)) editor.activeMaterial = id;
    }
    ImGui::End();
}

bool materialPicker(Workspace& workspace, std::optional<std::uint16_t>& selected,
                    const vortex::Rgb* solid = nullptr) {
    auto& editor = workspace.tools.editor;
    const auto& materials = editor.document().materials;
    const auto item = selected ? materials.find(*selected) : materials.end();
    const auto* assigned = item == materials.end() ? nullptr : &item->second;
    const float size = ImGui::GetFrameHeight();
    swatch(workspace, selected.value_or(0), assigned, ImGui::GetCursorScreenPos(), size, solid);
    ImGui::Dummy({size, size});
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::BeginDisabled(materials.empty());
    ImGui::SetNextWindowSizeConstraints({16 * ImGui::GetFontSize(), 0}, {FLT_MAX, 12 * size});
    const auto previous = selected;
    const char* empty = solid ? "Solid" : "Palette color";
    if (ImGui::BeginCombo("##choose", assigned ? assigned->name.c_str() : empty)) {
        if (solid && ImGui::Selectable(empty, !selected)) selected.reset();
        for (const auto& [id, material] : materials) {
            if (materialRow(workspace, id, material, id == selected)) {
                selected = id;
                editor.activeMaterial = id;
            }
            if (id == selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (assigned && !assigned->image) ImGui::TextWrapped("Missing image. Replace it in Resources.");
    return selected != previous;
}

void levelInspector(Workspace& workspace) {
    auto& editor = workspace.tools.editor;
    auto planes = editor.document().planes;
    auto surface = [&](const char* name, PlaneSurface& plane) {
        ImGui::PushID(name);
        ImGui::SeparatorText(name);
        if (materialPicker(workspace, plane.material, &plane.color)) editor.setPlanes(planes);
        if (plane.material) {
            ImGui::TextDisabled("Material #%u", unsigned(*plane.material));
        } else {
            auto& rgb = plane.color;
            std::uint8_t channels[]{rgb.r, rgb.g, rgb.b};
            ImGui::SetNextItemWidth(-3 * ImGui::GetFontSize());
            if (ImGui::InputScalarN("RGB", ImGuiDataType_U8, channels, 3)) {
                rgb = {channels[0], channels[1], channels[2]};
                editor.setPlanes(planes);
            }
        }
        ImGui::PopID();
    };
    surface("Floor", planes.floor);
    surface("Ceiling", planes.ceiling);
    ImGui::SeparatorText("Repeat");
    ImGui::SetNextItemWidth(-1);
    // ImGui validates scalar inputs on Enter or focus loss, once per edit.
    if (ImGui::InputDouble("##repeat", &planes.repeat, 0, 0, "%.17g") && !editor.setPlanes(planes))
        ImGui::SetTooltip("Use a positive finite period");
    ImGui::TextWrapped("World units per tile on both surfaces.");
    if (ImGui::Button("Reset surfaces", {-1, 0})) editor.setPlanes({});
}

void wallInspector(Workspace& workspace) {
    auto& editor = workspace.tools.editor;
    const auto* wall = editor.current();
    ImGui::PushID(std::to_string(wall->id).c_str());
    ImGui::Text("Wall #%llu", static_cast<unsigned long long>(wall->id));
    ImGui::PushItemFlag(ImGuiItemFlags_LiveEditOnInputScalar, true);
    ImGui::BeginDisabled(workspace.preview.active);
    for (int end = 0; end < 2; ++end) {
        ImGui::PushID(end);
        ImGui::SeparatorText(end == 0 ? "Start" : "End");
        for (int axis = 0; axis < 2; ++axis) {
            Wall next = *editor.current();
            auto& point = end == 0 ? next.a : next.b;
            auto& value = axis == 0 ? point.x : point.y;
            ImGui::SetNextItemWidth(-2 * ImGui::GetFontSize());
            if (ImGui::InputDouble(axis == 0 ? "X" : "Y", &value, 0, 0, "%.17g")) {
                if (!editor.preview(next.a, next.b))
                    ImGui::SetTooltip("Use distinct, finite endpoints");
            }
            finishField(editor);
        }
        ImGui::PopID();
    }
    wall = editor.current();
    ImGui::Separator();
    ImGui::TextWrapped("Length  %.6g", wall->length());
    ImGui::EndDisabled();
    ImGui::TextUnformatted("Material ID");
    ImGui::SetNextItemWidth(-1);
    int material = wall->material;
    if (ImGui::InputInt("##material", &material, 0, 0)) {
        if (material >= 0 && material <= UINT16_MAX)
            editor.preview(wall->a, wall->b, static_cast<std::uint16_t>(material));
        else {
            editor.cancel();
            ImGui::SetTooltip("Use an ID from 0 to 65535");
        }
    }
    finishField(editor);
    ImGui::PopItemFlag();
    const Wall current = *editor.current();
    std::optional<std::uint16_t> selected = current.material;
    if (materialPicker(workspace, selected)) {
        editor.preview(current.a, current.b, selected);
        editor.commit();
    }
    ImGui::PopID();
}

FileAction menuBar(Workspace& workspace) {
    FileAction action = FileAction::None;
    if (ImGui::BeginMainMenuBar()) {
        const bool idle = workspace.files.stage() == FileStage::Idle;
        ImGui::BeginDisabled(!idle);
        action = fileMenu();
        editMenu(workspace.tools, idle, !workspace.preview.active);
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
        ImGui::EndDisabled();
        ImGui::EndMainMenuBar();
    }
    return action;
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
    const auto action = menuBar(workspace);
    if (workspace.resetLayout) buildLayout(workspace);
    ImGui::DockSpaceOverViewport(dockspace);

    resources(workspace);
    bool visible = false;
    if (workspace.viewport) {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_DockingEmptyBg));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        visible = ImGui::Begin("Viewport", &workspace.viewport,
                               ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (visible && workspace.viewport)
            drawViewport(workspace.view, workspace.tools, workspace.preview, workspace.window,
                         workspace.files.stage() == FileStage::Idle && action == FileAction::None);
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    if (!visible || !workspace.viewport) {
        workspace.preview.release(workspace.window);
        if (workspace.tools.tool == WallTools::Tool::Camera) workspace.tools.first.reset();
    }
    if (workspace.inspector) {
        if (ImGui::Begin("Inspector", &workspace.inspector)) {
            if (workspace.tools.editor.selected()) {
                wallInspector(workspace);
                if (ImGui::CollapsingHeader("Level surfaces")) levelInspector(workspace);
            } else {
                ImGui::TextUnformatted("Level surfaces");
                levelInspector(workspace);
            }
        }
        ImGui::End();
    }
    if (previous != preferences()) ImGui::MarkIniSettingsDirty();
    workspace.files.request(action, workspace.tools);
    workspace.files.draw(workspace.window, workspace.tools);
    return workspace.files.stage() != FileStage::Exit;
}
