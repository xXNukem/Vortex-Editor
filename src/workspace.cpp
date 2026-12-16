#include "workspace.h"
#include "door_ui.h"
#include "region_inspector.h"
#include "game_ui.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <imgui_internal.h>
#include <vortex/core/geometry/segment.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <tuple>
#include <type_traits>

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

FileAction fileMenu(bool legacy) {
    const bool mac = ImGui::GetIO().ConfigMacOSXBehaviors;
    FileAction action = FileAction::None;
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New", mac ? "Cmd+N" : "Ctrl+N")) action = FileAction::New;
        if (ImGui::MenuItem("Open...", mac ? "Cmd+O" : "Ctrl+O")) action = FileAction::Open;
        if (ImGui::MenuItem("Open Game Level...")) action = FileAction::Game;
        ImGui::Separator();
        if (ImGui::MenuItem("Save", mac ? "Cmd+S" : "Ctrl+S")) action = FileAction::Save;
        if (ImGui::MenuItem("Save As...", mac ? "Cmd+Shift+S" : "Ctrl+Shift+S")) action = FileAction::SaveAs;
        ImGui::Separator();
        if (legacy && ImGui::MenuItem("Migrate to automatic copy...")) action = FileAction::Migrate;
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
    const auto edge = tools.selectedEdge();
    const bool physical = editor.selection().kind == authoring::Kind::Wall;
    const bool vertex = editor.selection().kind == authoring::Kind::Vertex;
    const bool door = editor.selection().kind == authoring::Kind::Door;
    const bool canDelete = editing && tools.tool != Tool::Camera && tools.tool != Tool::Region &&
                           (door || vertex || edge || editor.selected() || editor.selectedSprite() || editor.selectedRegion());
    bool undo = false, redo = false, erase = false;
    if (ImGui::BeginMenu("Edit")) {
        undo = ImGui::MenuItem("Undo", mac ? "Cmd+Z" : "Ctrl+Z", false, editor.canUndo());
        redo = ImGui::MenuItem("Redo", mac ? "Cmd+Shift+Z" : "Ctrl+Shift+Z", false, editor.canRedo());
        ImGui::Separator();
        erase = ImGui::MenuItem(door ? "Delete Door" : vertex ? "Delete Vertex" : physical ? "Delete Physical Wall" : edge ? "Remove Boundary" : editor.selectedRegion() ? "Delete Region" :
                                editor.selectedSprite() ? "Delete Sprite" : "Delete Wall", "Delete", false, canDelete);
        ImGui::EndMenu();
    }
    if (idle && shortcutsEnabled()) {
        if (editing && (tools.drag != WallTools::Part::None || tools.first || tools.multiSelect || tools.issue.reason != authoring::Error::None) &&
            ImGui::IsKeyPressed(ImGuiKey_Escape))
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
            if (editor.document().automatic && ImGui::IsKeyChordPressed(ImGuiKey_D)) tools.setTool(Tool::Door);
            if (ImGui::IsKeyChordPressed(ImGuiKey_W)) tools.setTool(Tool::Wall);
            if (ImGui::IsKeyChordPressed(ImGuiKey_C)) tools.setTool(Tool::Camera);
            if (ImGui::IsKeyChordPressed(ImGuiKey_S)) tools.setTool(Tool::Sprite);
            if (ImGui::IsKeyChordPressed(ImGuiKey_R)) tools.setTool(Tool::Region);
            if (tools.tool == Tool::Region) {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape)) tools.setTool(Tool::Select);
                else if (editor.document().automatic) {
                    if (ImGui::IsKeyChordPressed(ImGuiKey_Enter)) tools.cancel();
                } else if (ImGui::IsKeyChordPressed(ImGuiKey_Enter)) tools.finishRegion();
                else if (!tools.outline.empty() && ImGui::IsKeyPressed(ImGuiKey_Backspace)) {
                    tools.outline.pop_back();
                    editor.clearRegionError();
                }
            }
            if (tools.tool == Tool::Sprite && ImGui::IsKeyPressed(ImGuiKey_Escape)) tools.setTool(Tool::Select);
            if (ImGui::IsKeyChordPressed(ImGuiKey_G)) {
                auto grid = tools.grid;
                grid.snap = !grid.snap;
                tools.changeGrid(grid);
            }
        }
    }
    if (undo || redo || erase) tools.cancel();
    if (undo) editor.undo();
    else if (redo) editor.redo();
    else if (erase && door) tools.apply(authoring::EditDoor{editor.selection().id,std::nullopt});
    else if (erase && vertex) tools.apply(authoring::Join{editor.selection().id});
    else if (erase && physical) {
        if (tools.apply(authoring::ErasePanel{edge})) editor.pick({authoring::Kind::Edge,edge});
    } else if (erase && edge) tools.apply(authoring::Remove{edge});
    else if (erase) editor.eraseSelected();
}

void finishField(WallEditor& editor) {
    if (!ImGui::IsItemDeactivated()) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) editor.cancel();
    else editor.commit();
}

SDL_Texture* thumbnail(Workspace& workspace, Thumbnails& cache, std::uint16_t id,
                       const std::shared_ptr<const TextureImage>& image) {
    auto [item, first] = cache.try_emplace(id);
    auto& cached = item->second;
    if (first) {
        cached.source = image;
        const auto& texture = image->wallTexture();
        using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
        const bool masked = !image->indices.empty();
        Surface source(nullptr, SDL_DestroySurface);
        if (masked) {
            source.reset(SDL_CreateSurface(texture.width, texture.height, SDL_PIXELFORMAT_RGBA32));
            if (source) {
                for (int y = 0; y < texture.height; ++y) {
                    auto* row = static_cast<Uint8*>(source->pixels) + y * source->pitch;
                    for (int x = 0; x < texture.width; ++x) {
                        const auto i = y * texture.width + x;
                        const auto rgb = texture.pixels[i];
                        *row++ = rgb.r;
                        *row++ = rgb.g;
                        *row++ = rgb.b;
                        *row++ = image->indices[i] ? 255 : 0;
                    }
                }
            }
        } else {
            source.reset(SDL_CreateSurfaceFrom(texture.width, texture.height, SDL_PIXELFORMAT_RGB24,
                         const_cast<vortex::Rgb*>(texture.pixels.data()), texture.width * 3));
        }
        const int longest = std::max(texture.width, texture.height);
        Surface small(nullptr, SDL_DestroySurface);
        if (source && longest > 128)
            small.reset(SDL_ScaleSurface(source.get(), std::max(1, texture.width * 128 / longest),
                                         std::max(1, texture.height * 128 / longest),
                                         masked ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR));
        if (auto* surface = longest > 128 ? small.get() : source.get())
            cached.texture.reset(SDL_CreateTextureFromSurface(SDL_GetRenderer(workspace.window), surface));
        if (cached.texture && masked) SDL_SetTextureScaleMode(cached.texture.get(), SDL_SCALEMODE_NEAREST);
        if (!cached.texture) SDL_Log("Thumbnail failed: %s", SDL_GetError());
    }
    return cached.texture.get();
}

void drawIcon(SDL_Texture* image, ImVec2 pos, float size) {
    auto* list = ImGui::GetWindowDrawList();
    if (!image) {
        list->AddRect(pos, {pos.x + size, pos.y + size}, IM_COL32(241, 161, 98, 255));
        list->AddText(pos, IM_COL32(241, 161, 98, 255), "?");
        return;
    }
    const float scale = size / std::max(image->w, image->h);
    const float x = (size - scale * image->w) / 2, y = (size - scale * image->h) / 2;
    list->AddImage(reinterpret_cast<ImTextureID>(image), {pos.x + x, pos.y + y}, {pos.x + size - x, pos.y + size - y});
}

void swatch(Workspace& workspace, std::uint16_t id, const Material* material, ImVec2 pos, float size,
            const vortex::Rgb* solid = nullptr) {
    auto* list = ImGui::GetWindowDrawList();
    if (material && material->image) {
        if (auto* image = thumbnail(workspace, workspace.thumbnails, id, material->image))
            return drawIcon(image, pos, size);
    }
    const auto rgb = material ? material->fallback : solid ? *solid : materialColor(id);
    list->AddRectFilled(pos, {pos.x + size, pos.y + size}, IM_COL32(rgb.r, rgb.g, rgb.b, 255), size * .1f);
}

template<class Resource>
bool resourceRow(Workspace& workspace, std::uint16_t id, const Resource& resource, bool selected) {
    const auto pos = ImGui::GetCursorScreenPos();
    const float line = ImGui::GetTextLineHeightWithSpacing();
    ImGui::PushID(id);
    const bool clicked = ImGui::Selectable("##item", selected, 0, {0, 2 * line});
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(std::is_same_v<Resource, Material>?"LEVEL_MATERIAL":"LEVEL_OBJECT",&id,sizeof(id));
        ImGui::TextUnformatted(resource.name.c_str());
        ImGui::EndDragDropSource();
    }
    ImGui::PopID();
    if (ImGui::IsItemVisible()) {
        if constexpr (std::is_same_v<Resource, Material>) swatch(workspace, id, &resource, pos, 2 * line);
        else drawIcon(workspace.spriteThumbnails[id].texture.get(), pos, 2 * line);
        char label[280], details[32];
        std::snprintf(label, sizeof(label), "#%u  %s", unsigned(id), resource.name.c_str());
        if (resource.image) {
            const auto& texture = resource.image->texture;
            std::snprintf(details, sizeof(details), "%d x %d", texture.width, texture.height);
        } else std::snprintf(details, sizeof(details), "Missing");
        const float x = pos.x + 2 * line + ImGui::GetStyle().ItemSpacing.x;
        auto* list = ImGui::GetWindowDrawList();
        list->AddText({x, pos.y}, ImGui::GetColorU32(selected ? ImGuiCol_CheckMark : ImGuiCol_Text), label);
        list->AddText({x, pos.y + line}, resource.image ? ImGui::GetColorU32(ImGuiCol_TextDisabled)
                      : IM_COL32(241, 161, 98, 255), details);
        ImGui::SetItemTooltip("%s\n%s\n%s", label, details, resource.reference.c_str());
    }
    return clicked;
}

void spriteResources(Workspace& workspace, bool narrow) {
    auto& editor = workspace.tools.editor;
    ImGui::PushID("sprites");
    ImGui::SeparatorText("Sprites");
    if (ImGui::Button(narrow ? "Import PNG..." : "Import Sprite...", {-1, 0})) workspace.files.importSprite();
    ImGui::SetItemTooltip("Import a PNG, then place it with Sprite (S)");
    ImGui::BeginDisabled(!editor.activeSprite);
    if (ImGui::Button(narrow ? "Replace..." : "Replace PNG...", {-1, 0})) workspace.files.importSprite(editor.activeSprite);
    ImGui::EndDisabled();
    for (const auto& [id, resource] : editor.document().spriteResources)
        if ((workspace.resourceFilter.empty() || ImStristr(resource.name.c_str(),nullptr,workspace.resourceFilter.c_str(),nullptr)) &&
            resourceRow(workspace, id, resource, editor.activeSprite == id)) editor.activeSprite = id;
    if (editor.activeSprite && ImGui::TreeNode("Instances")) {
        bool any = false;
        for (const auto& [id, sprite] : editor.document().sprites) {
            if (sprite.resource != editor.activeSprite) continue;
            any = true;
            const auto label = "Sprite #" + std::to_string(id);
            if (ImGui::Selectable(label.c_str(), editor.selectedSprite() == &sprite)) {
                workspace.tools.setTool(WallTools::Tool::Select);
                workspace.tools.cancel();
                editor.selectSprite(id);
            }
        }
        if (!any) ImGui::TextDisabled("None placed");
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void resources(Workspace& workspace) {
    auto& editor = workspace.tools.editor;
    const auto& materials = editor.document().materials;
    // Discard stale handles before ImGui borrows any textures for this frame.
    auto prune = [](Thumbnails& cache, const auto& catalog) {
        for (auto it = cache.begin(); it != cache.end();) {
            const auto item = catalog.find(it->first);
            if (item == catalog.end() || !item->second.image || it->second.source.lock() != item->second.image)
                it = cache.erase(it);
            else ++it;
        }
    };
    if (workspace.thumbnailRevision != editor.materialRevision()) {
        prune(workspace.thumbnails, materials);
        workspace.thumbnailRevision = editor.materialRevision();
    }
    if (workspace.spriteThumbnailRevision != editor.resourceRevision()) {
        const auto& sprites = editor.document().spriteResources;
        prune(workspace.spriteThumbnails, sprites);
        for (const auto& [id, resource] : sprites)
            if (resource.image) thumbnail(workspace, workspace.spriteThumbnails, id, resource.image);
        workspace.spriteThumbnailRevision = editor.resourceRevision();
    }
    if (!workspace.resources) return;
    if (ImGui::Begin("Resources", &workspace.resources)) {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##filter","Find resources",&workspace.resourceFilter);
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
            if ((workspace.resourceFilter.empty() || ImStristr(material.name.c_str(),nullptr,workspace.resourceFilter.c_str(),nullptr)) &&
                resourceRow(workspace, id, material, editor.activeMaterial == id)) editor.activeMaterial = id;
        spriteResources(workspace, narrow);
    }
    ImGui::End();
}

} // namespace

bool materialPicker(Workspace& workspace, std::optional<std::uint16_t>& selected,
                    const vortex::Rgb* solid) {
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
    const char* empty = solid ? "Solid" : selected ? "Palette color" : "Mixed";
    if (ImGui::BeginCombo("##choose", assigned ? assigned->name.c_str() : empty)) {
        if (solid && ImGui::Selectable(empty, !selected)) selected.reset();
        for (const auto& [id, material] : materials) {
            if (resourceRow(workspace, id, material, id == selected)) {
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

namespace {
void surfaceMode(WallEditor& editor) {
    if (editor.document().automatic) return;
    auto planes = editor.document().planes;
    auto option = [&](const char* label, SurfaceMode mode, const char* hint) {
        const bool active = planes.mode == mode;
        if (active) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
        if (ImGui::SmallButton(label) && !active) {
            planes.mode = mode;
            editor.setPlanes(planes);
        }
        if (active) ImGui::PopStyleColor();
        ImGui::SetItemTooltip("%s", hint);
    };
    option("Global", SurfaceMode::Global, "Use infinite planes. Keep the region definitions.");
    ImGui::SameLine();
    option("Regions", SurfaceMode::Regions, "Limit the floor and ceiling to drawn regions.");
}

} // namespace

bool surfaceField(Workspace& workspace, const char* name, PlaneSurface& plane, bool background) {
    ImGui::PushID(name);
    ImGui::SeparatorText(name);
    bool changed = !background && materialPicker(workspace, plane.material, &plane.color);
    if (!background && plane.material) {
        ImGui::TextDisabled("Material #%u", unsigned(*plane.material));
    } else {
        auto& rgb = plane.color;
        std::uint8_t channels[]{rgb.r, rgb.g, rgb.b};
        ImGui::SetNextItemWidth(-3 * ImGui::GetFontSize());
        if (ImGui::InputScalarN("RGB", ImGuiDataType_U8, channels, 3)) {
            rgb = {channels[0], channels[1], channels[2]};
            changed = true;
        }
    }
    ImGui::PopID();
    return changed;
}

namespace {
void levelInspector(Workspace& workspace) {
    auto& editor = workspace.tools.editor;
    auto planes = editor.document().planes;
    const bool bounded = planes.mode == SurfaceMode::Regions;
    if (const auto& drawing = editor.document().automatic) {
        ImGui::Text("Faces %zu   Edges %zu", drawing->faces.size(), drawing->network->edges.size());
        ImGui::TextWrapped("Wall (W) creates floors and ceilings when a loop closes. Select (V) inside a face to edit it.");
    } else if (bounded) ImGui::TextWrapped("Draw regions with R. Outside them only the background colors apply.");
    if (surfaceField(workspace, bounded ? "Lower background" : "Floor", planes.floor, bounded))
        editor.setPlanes(planes);
    if (surfaceField(workspace, bounded ? "Upper background" : "Ceiling", planes.ceiling, bounded))
        editor.setPlanes(planes);
    ImGui::SeparatorText("Repeat");
    ImGui::SetNextItemWidth(-1);
    // ImGui validates scalar inputs on Enter or focus loss, once per edit.
    if (ImGui::InputDouble("##repeat", &planes.repeat, 0, 0, "%.17g") && !editor.setPlanes(planes))
        ImGui::SetTooltip("Use a positive finite period");
    ImGui::TextWrapped("World units per tile on both surfaces.");
    if (ImGui::Button("Reset surfaces", {-1, 0})) {
        LevelPlanes defaults;
        defaults.mode = planes.mode;
        if (bounded) {
            defaults.floor.material = planes.floor.material;
            defaults.ceiling.material = planes.ceiling.material;
        }
        editor.setPlanes(defaults);
    }
}

void automaticInspector(Workspace& workspace) {
    using namespace authoring;
    auto& tools = workspace.tools;
    const auto drawing = tools.editor.document().automatic;
    const auto& net = *drawing->network;
    const auto selection = tools.editor.selection();
    const auto id = selection.id;
    if (selection.kind == Kind::Door) return doorInspector(workspace,id);
    if (selection.kind == Kind::Face) {
        inspectRegion(workspace,id);
        return;
    }
    const auto coordinates = [&](VertexId vertex) {
        ImGui::Text("Vertex #%llu",static_cast<unsigned long long>(vertex));
        auto p = net.vertices.at(vertex);
        ImGui::SetNextItemWidth(-2*ImGui::GetFontSize());
        bool changed = ImGui::InputDouble("X",&p.x,0,0,"%.17g",ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SetNextItemWidth(-2*ImGui::GetFontSize());
        changed |= ImGui::InputDouble("Y",&p.y,0,0,"%.17g",ImGuiInputTextFlags_EnterReturnsTrue);
        if (changed) tools.apply(Move{vertex,p});
    };
    if (selection.kind == Kind::Vertex) {
        ImGui::BeginDisabled(workspace.preview.active);
        coordinates(id);
        ImGui::EndDisabled();
        if (!workspace.preview.active && ImGui::Button("Delete vertex",{-1,0})) tools.apply(Join{id});
        if (tools.issue.reason == Error::JoinFinish) {
            ImGui::TextWrapped("Keep both finishes from which edge?");
            for (const auto key : {tools.issue.first,tools.issue.second})
                if (ImGui::Button(("Keep edge #" + std::to_string(key)).c_str())) tools.apply(Join{id,key});
        }
        ImGui::SeparatorText("Incident edges");
        for (auto e : net.edges)
            if ((e.a == id || e.b == id) && ImGui::Selectable(("Edge #" + std::to_string(e.id)).c_str())) {
                tools.cancel();
                tools.editor.pick({Kind::Edge,e.id});
            }
        return;
    }
    const auto key = tools.selectedEdge();
    const auto it = std::find_if(net.edges.begin(),net.edges.end(),[&](Edge e){return e.id == key;});
    if (it == net.edges.end()) return;
    const auto a = net.vertices.at(it->a), b = net.vertices.at(it->b);
    const auto panel = drawing->vertical->panels.find(key);
    const bool hasPanel = panel != drawing->vertical->panels.end();
    const bool active = hasPanel && panel->second.active;
    ImGui::Text("Edge #%llu",static_cast<unsigned long long>(key));
    if (hasPanel) {
        ImGui::Text("%s #%llu",active ? "Physical wall" : "Opening, saved wall",
                    static_cast<unsigned long long>(panel->second.id));
        inspectPanel(workspace,*drawing,it-net.edges.begin(),panel->second);
    } else ImGui::TextDisabled("Open boundary");
    inspectTrims(workspace,*drawing,it-net.edges.begin());
    ImGui::BeginDisabled(workspace.preview.active);
    ImGui::SeparatorText("Boundary");
    if (active && ImGui::Button("Convert to Door",{-1,0}))
        tools.apply(EditDoor{key,doorFromEdge(*drawing,key)});
    if (ImGui::Button(active ? "Make opening" : hasPanel ? "Restore wall" : "Add wall",{-1,0})) {
        if (tools.apply(SetWall{key,!active,hasPanel ? std::nullopt : tools.editor.activeMaterial}))
            tools.editor.pick({Kind::Edge,key});
    }
    ImGui::SetItemTooltip("Keep the finish and both faces. Passage depends on height and clearance.");
    if (hasPanel && ImGui::Button(active ? "Delete physical wall" : "Forget saved wall",{-1,0})) {
        if (tools.apply(ErasePanel{key})) tools.editor.pick({Kind::Edge,key});
    }
    if (hasPanel) ImGui::SetItemTooltip("Discard the panel and both finishes. Keep the boundary.");
    if (ImGui::Button("Split at midpoint",{-1,0})) tools.apply(Split{key,vortex::segmentPoint(a,b,.5)});
    ImGui::SetNextItemWidth(-5*ImGui::GetFontSize());
    ImGui::InputDouble("At %",&tools.splitPercent,0,0,"%.8g");
    ImGui::BeginDisabled(!(tools.splitPercent > 0 && tools.splitPercent < 100));
    if (ImGui::Button("Insert vertex",{-1,0}))
        tools.apply(Split{key,vortex::segmentPoint(a,b,tools.splitPercent/100)});
    ImGui::EndDisabled();
    if (active && ImGui::Button("Open middle third",{-1,0}))
        tools.apply(OpenSpan{key,vortex::segmentPoint(a,b,1./3),vortex::segmentPoint(a,b,2./3)});
    if (ImGui::Button("Remove boundary",{-1,0})) tools.apply(Remove{key});
    ImGui::SetItemTooltip("Delete the entire edge. Faces may merge or open to the exterior.");
    if (ImGui::TreeNode("Endpoint coordinates")) {
        for (auto vertex : {it->a,it->b}) {
            ImGui::PushID(vertex == it->a ? "A" : "B");
            coordinates(vertex);
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    ImGui::EndDisabled();
}

void resolveMerge(WallTools& tools) {
    const auto issue = tools.issue;
    if (issue.reason != authoring::Error::Merge) return;
    constexpr char title[] = "Merge faces";
    if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    if (!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted("Choose floor and ceiling heights and finishes.");
    const auto choose = [&](const char* name, RegionId& donor, bool floor) {
        ImGui::PushID(name);
        ImGui::SeparatorText(name);
        for (auto id : {issue.first,issue.second}) {
            const auto& card = tools.editor.document().automatic->faces.at(id);
            const auto& plane = floor ? card.floor : card.ceiling;
            const auto label = "Face #" + std::to_string(id) + "   " +
                (plane.material ? tools.editor.document().materials.at(*plane.material).name :
                "RGB " + std::to_string(plane.color.r) + ", " + std::to_string(plane.color.g) +
                ", " + std::to_string(plane.color.b));
            ImGui::TextDisabled("Z %.3f%s",floor ? card.space.floor : card.space.ceiling,
                                card.space.solid ? " (solid)" : "");
            if (ImGui::RadioButton(label.c_str(),donor == id)) donor = id;
        }
        ImGui::PopID();
    };
    if (issue.floorConflict) choose("Floor",tools.floorFrom,true);
    if (issue.ceilingConflict) choose("Ceiling",tools.ceilingFrom,false);
    ImGui::BeginDisabled((issue.floorConflict && !tools.floorFrom) ||
                         (issue.ceilingConflict && !tools.ceilingFrom));
    if (ImGui::Button("Merge")) {
        tools.apply(authoring::Remove{issue.edge,tools.floorFrom,tools.ceilingFrom});
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        tools.cancel();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void regionInspector(Workspace& workspace) {
    auto& editor = workspace.tools.editor;
    const auto id = editor.selectedRegion();
    const auto& region = editor.document().regions.at(id);
    ImGui::PushID(("region" + std::to_string(id)).c_str());
    ImGui::Text("Region #%llu", static_cast<unsigned long long>(id));
    if (editor.document().planes.mode == SurfaceMode::Global)
        ImGui::TextWrapped("Switch to Regions to preview these surfaces.");
    auto floor = region.floor, ceiling = region.ceiling;
    const bool changed = surfaceField(workspace, "Floor", floor);
    if (surfaceField(workspace, "Ceiling", ceiling) || changed)
        editor.editRegion({region.contour, floor, ceiling});
    ImGui::SeparatorText("Contour");
    ImGui::Text("%zu vertices", region.contour.size());
    ImGui::BeginDisabled(workspace.preview.active);
    for (std::size_t i = 0; i < region.contour.size(); ++i) {
        ImGui::PushID(int(i));
        ImGui::TextDisabled("#%zu", i + 1);
        ImGui::SameLine();
        const bool insert = ImGui::SmallButton("Split");
        ImGui::SetItemTooltip("Insert a midpoint after this vertex, including on a shared edge.");
        ImGui::SameLine();
        const bool remove = ImGui::SmallButton("Remove");
        auto point = region.contour[i];
        auto field = [&](const char* label, double& value) {
            ImGui::SetNextItemWidth(-2 * ImGui::GetFontSize());
            return ImGui::InputDouble(label, &value, 0, 0, "%.17g");
        };
        bool moved = field("X", point.x);
        moved |= field("Y", point.y);
        ImGui::PopID();
        if (moved) {
            auto next = region;
            next.contour[i] = point;
            editor.editRegion(std::move(next));
        }
        if (insert || remove) {
            if (insert) editor.splitEdge(i);
            else editor.removeVertex(i);
            break;
        }
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

void spriteInspector(Workspace& workspace) {
    auto& editor = workspace.tools.editor;
    auto sprite = *editor.currentSprite();
    const auto& catalog = editor.document().spriteResources;
    ImGui::PushID(("sprite" + std::to_string(sprite.id)).c_str());
    ImGui::Text("Sprite #%llu", static_cast<unsigned long long>(sprite.id));
    const auto& assigned = catalog.at(sprite.resource);
    const float size = ImGui::GetFrameHeight();
    drawIcon(workspace.spriteThumbnails[sprite.resource].texture.get(), ImGui::GetCursorScreenPos(), size);
    ImGui::Dummy({size, size});
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::SetNextWindowSizeConstraints({16 * ImGui::GetFontSize(), 0}, {FLT_MAX, 12 * size});
    bool changed = false;
    const auto label = "#" + std::to_string(sprite.resource) + "  " + assigned.name;
    if (ImGui::BeginCombo("##resource", label.c_str())) {
        for (const auto& [id, resource] : catalog) {
            if (resourceRow(workspace, id, resource, id == sprite.resource)) {
                sprite.resource = id;
                changed = true;
            }
            if (id == sprite.resource) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if (!assigned.image) ImGui::TextWrapped("Missing PNG. Replace it in Resources.");
    ImGui::SeparatorText("Position");
    auto field = [&](const char* label, double& value) {
        ImGui::SetNextItemWidth(-4 * ImGui::GetFontSize());
        changed |= ImGui::InputDouble(label, &value, 0, 0, "%.17g");
    };
    field("X", sprite.position.x);
    field("Y", sprite.position.y);
    field("Z", sprite.z);
    field("Height", sprite.height);
    const float width = ImGui::GetContentRegionAvail().x;
    changed |= ImGui::Checkbox("Flip X", &sprite.flipX);
    if (width >= 2 * ImGui::GetItemRectSize().x + ImGui::GetStyle().ItemSpacing.x) ImGui::SameLine();
    changed |= ImGui::Checkbox("Flip Y", &sprite.flipY);
    if (changed) {
        if (editor.previewSprite(sprite)) editor.commit();
        else ImGui::SetTooltip("Use finite coordinates and a positive height");
    }
    ImGui::PopID();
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
        action = fileMenu(!workspace.tools.editor.document().automatic);
        editMenu(workspace.tools, idle && !workspace.author.looking && !workspace.author.dragging, !workspace.preview.active);
        if (ImGui::BeginMenu("View")) {
            ImGui::MenuItem("Grid Settings",nullptr,&workspace.tools.settingsOpen);
            if (ImGui::MenuItem("Fit Level")) {
                workspace.viewport = true;
                workspace.preview.active = false;
                if (workspace.author.active) workspace.author.fit=true;
                else workspace.view.fitRequested = true;
            }
            if (ImGui::BeginMenu("Map layers")) {
                auto& tools = workspace.tools;
                ImGui::MenuItem("Vertices",nullptr,&tools.showVertices);
                ImGui::MenuItem("Open boundaries",nullptr,&tools.showBoundaries);
                ImGui::MenuItem("Sprites and entities",nullptr,&tools.showSprites);
                ImGui::MenuItem("Dynamic elements",nullptr,&tools.showDynamics);
                ImGui::EndMenu();
            }
            ImGui::MenuItem("Resources", nullptr, &workspace.resources);
            ImGui::MenuItem("Viewport", nullptr, &workspace.viewport);
            ImGui::MenuItem("Inspector", nullptr, &workspace.inspector);
            ImGui::Separator();
            if (ImGui::BeginMenu("Rendering Backend")) {
                auto& preview = workspace.preview;
                for (auto option : {Backend::Automatic, Backend::CPU, Backend::GPU}) {
                    const char* label = option == Backend::Automatic ? "Automatic" :
                                        option == Backend::CPU ? "CPU" : "GPU";
                    if (ImGui::MenuItem(label, nullptr, option == preview.requested))
                        preview.selectBackend(option);
                }
                ImGui::Separator();
                const auto& author=workspace.author;
                const auto* backend=author.active && author.scene.texture ? (author.scene.metalOrGpu?"GPU":"CPU") :
                    preview.texture ? (preview.usingGpu?"GPU":"CPU") : "Idle";
                ImGui::TextDisabled("Viewport  %s",backend);
                if (!preview.gpuApi.empty()) ImGui::TextDisabled("Device: %s", preview.gpuApi.c_str());
                if (!preview.gpuError.empty()) {
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 22 * ImGui::GetFontSize());
                    ImGui::TextWrapped("%s", preview.gpuError.c_str());
                    ImGui::PopTextWrapPos();
                }
                ImGui::EndMenu();
            }
            workspace.view.navigation.menu();
            workspace.preview.navigationMenu();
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
        const std::string_view setting(line);
        if (setting.substr(0,5) == "Grid=") readGridPreference(setting.substr(5),w.tools.defaults);
        if (setting.substr(0,5) == "Game.") {
            const auto eq = setting.find('=');
            if (eq != setting.npos && eq > 5)
                w.files.gamePaths[std::string(setting.substr(5,eq-5))] = setting.substr(eq+1);
        }
        w.view.navigation.read(line);
        w.preview.readNavigation(line);
        auto& a=w.author;
        float speed,sensitivity,step,walk;
        int grid,vertical,local;
        if (std::sscanf(line,"Flight=%f,%f,%f,%d,%d,%d,%f",&speed,&sensitivity,&step,&grid,&vertical,&local,&walk)==7 &&
            speed>=8 && speed<=1024 && sensitivity>=.0002f && sensitivity<=.012f && step>=.01f && step<=4096 &&
            walk>=1 && walk<=4096) {
            a.speed=speed; a.sensitivity=sensitivity; a.zStep=step; a.grid3D=grid; a.verticalGrid=vertical; a.local=local;
            w.preview.walkSpeed=walk;
        }
        int zoom, resources, viewport, inspector;
        if (std::strcmp(line, "Backend=CPU") == 0) w.preview.selectBackend(Backend::CPU);
        if (std::strcmp(line, "Backend=GPU") == 0) w.preview.selectBackend(Backend::GPU);
        if (std::strcmp(line, "Backend=Automatic") == 0) w.preview.selectBackend(Backend::Automatic);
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
        out->appendf("[Vortex][Workspace]\nZoom=%d\nPanels=%d,%d,%d\nBackend=%s\n",
                     w.zoomPercent, w.resources, w.viewport, w.inspector,
                     w.preview.requested == Backend::GPU ? "GPU" : w.preview.requested == Backend::CPU ? "CPU" : "Automatic");
        const auto& a=w.author;
        out->appendf("Flight=%.9g,%.9g,%.9g,%d,%d,%d,%.9g\n",a.speed,a.sensitivity,a.zStep,a.grid3D,a.verticalGrid,a.local,w.preview.walkSpeed);
        out->appendf("Player=%.17g,%d\n",w.preview.slide.radius,w.preview.collision);
        out->appendf("Walking=%.17g,%.17g,%.17g\n",w.preview.eyeOffset,w.preview.bodyHeight,w.preview.maxStep);
        for (const auto& [key,path] : w.files.gamePaths)
            if (!path.empty() && path.find_first_of("\r\n") == path.npos)
                out->appendf("Game.%s=%s\n",key.c_str(),path.c_str());
        out->appendf("Grid=%s\n",gridPreference(w.tools.defaults).c_str());
        const auto& n = w.view.navigation;
        out->appendf("Navigation=%d,%.8g,%.8g,%d,%d,%d\n\n", int(n.profile), n.zoom, n.scroll,
                     n.invertX, n.invertY, n.invertZoom);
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
    auto& tools = workspace.tools;
    if (workspace.displayed != tools.editor.resetRevision()) {
        workspace.displayed = tools.editor.resetRevision();
        workspace.resourceFilter.clear();
        tools.loadGrid();
        if (tools.editor.document().game) {
            workspace.view.fitRequested = true;
            workspace.viewport = true;
            workspace.preview.active = false;
        }
    }
    workspace.preview.retireDocument(tools.editor);
    workspace.preview.syncGeometry(tools.editor);
    if (!workspace.play.running() && (workspace.preview.active || workspace.preview.doors.design)) workspace.preview.doors.tick(tools.editor,workspace.preview,std::min(.1,double(ImGui::GetIO().DeltaTime)));
    auto preferences = [&] {
        return std::make_tuple(workspace.zoomPercent, workspace.resources, workspace.viewport, workspace.inspector, workspace.preview.requested);
    };
    const auto previous = preferences();
    const bool playing=workspace.play.running();
    const auto action = playing ? FileAction::None : menuBar(workspace);
    if (workspace.resetLayout) buildLayout(workspace);
    ImGui::DockSpaceOverViewport(dockspace);

    if (!playing) tools.gridPanel();
    ImGui::BeginDisabled(playing);
    resources(workspace);
    ImGui::EndDisabled();
    bool visible = false;
    if (workspace.viewport) {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_DockingEmptyBg));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        visible = ImGui::Begin("Viewport", playing?nullptr:&workspace.viewport,
                               ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (visible && workspace.viewport)
            drawViewport(workspace,workspace.files.stage()==FileStage::Idle && action==FileAction::None);
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    if (!visible || !workspace.viewport) {
        workspace.view.navigation.cancel("viewport hidden");
        workspace.preview.release(workspace.window);
        workspace.play.player.release(workspace.window);
        workspace.author.release(workspace.window);
        workspace.author.cancel(tools);
        if (workspace.tools.tool == WallTools::Tool::Camera) workspace.tools.first.reset();
    }
    ImGui::BeginDisabled(workspace.play.running());
    if (workspace.inspector) {
        if (ImGui::Begin("Inspector", &workspace.inspector)) {
            auto& editor = workspace.tools.editor;
            const auto& group = workspace.tools.group;
            if (workspace.tools.multiSelect && group.vertices.size()+group.sprites.size() > 1) {
                ImGui::Text("Move %zu vertices, %zu objects",group.vertices.size(),group.sprites.size());
                ImGui::SetItemTooltip("Ctrl/Cmd-click to toggle members. Drag any member to move together.");
            }
            gameInspector(workspace.tools);
            const auto pick = editor.selection();
            if (editor.selected() || editor.selectedSprite() || editor.selectedRegion() || pick.id) {
                if (pick.id) {
                    ImGui::PushID((std::to_string(int(pick.kind)) + "/" + std::to_string(pick.id)).c_str());
                    automaticInspector(workspace);
                    ImGui::PopID();
                } else if (editor.selectedRegion()) {
                    surfaceMode(editor);
                    regionInspector(workspace);
                } else if (editor.selectedSprite()) spriteInspector(workspace);
                else wallInspector(workspace);
                if (ImGui::CollapsingHeader("Level surfaces")) {
                    if (!editor.selectedRegion()) surfaceMode(editor);
                    levelInspector(workspace);
                }
            } else {
                surfaceMode(editor);
                levelInspector(workspace);
            }
        }
        ImGui::End();
    }
    ImGui::EndDisabled();
    if (!playing) resolveMerge(workspace.tools);
    if (!workspace.play.error.empty()) {
        ImGui::OpenPopup("Playback unavailable");
        if (ImGui::BeginPopupModal("Playback unavailable",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("%s",workspace.play.error.c_str());
            if (ImGui::Button("Return to editor")) { workspace.play.error.clear(); ImGui::CloseCurrentPopup(); }
            ImGui::SameLine();
            if (ImGui::Button("Vortex Preview")) {
                workspace.play.native=false;
                workspace.play.start(workspace);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }
    if (previous != preferences()) ImGui::MarkIniSettingsDirty();
    workspace.files.request(action, workspace.tools);
    workspace.files.draw(workspace.window, workspace.tools);
    return workspace.files.stage() != FileStage::Exit;
}
