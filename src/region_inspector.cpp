#include "region_inspector.h"
#include "workspace.h"

#include <imgui.h>
#include <string>

std::optional<std::uint16_t> finish(Workspace& w, const char* label, std::optional<std::uint16_t> material) {
    ImGui::PushID(label);
    ImGui::SeparatorText(label);
    bool changed = materialPicker(w,material);
    int value = material.value_or(0);
    const auto flags = ImGuiInputTextFlags_EnterReturnsTrue |
                       (material ? ImGuiInputTextFlags_None : ImGuiInputTextFlags_DisplayEmptyRefVal);
    ImGui::SetNextItemWidth(5*ImGui::GetFontSize());
    if (ImGui::InputInt("ID",&value,0,0,flags) &&
        value >= 0 && value <= UINT16_MAX) {
        material = static_cast<std::uint16_t>(value);
        changed = true;
    }
    if (w.tools.editor.activeMaterial) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Use active")) {
            material = w.tools.editor.activeMaterial;
            changed = true;
        }
    }
    ImGui::PopID();
    return changed ? material : std::nullopt;
}

static void heightField(Workspace& w, RegionId id, bool ceiling) {
    auto& editor = w.tools.editor;
    auto space = editor.space(id);
    auto& value = ceiling ? space.ceiling : space.floor;
    const char* name = ceiling ? "Ceiling Height" : "Floor Height";
    ImGui::PushID(name);
    ImGui::TextUnformatted(name);
    ImGui::SetNextItemWidth(-5*ImGui::GetFontSize());
    const bool changed = ImGui::DragScalar("##z",ImGuiDataType_Double,&value,.25f,nullptr,nullptr,
                                           "%.15g",ImGuiSliderFlags_NoRoundToFormat);
    ImGui::SetItemTooltip("Drag or double-click to type. +/- uses the snap interval.");
    if (changed) editor.previewSpace({id,space});
    if (ImGui::IsItemDeactivated()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || !space.valid()) editor.cancel();
        else editor.commit();
    }
    ImGui::SameLine();
    const double step = w.tools.grid.snap ? w.tools.grid.interval : 1;
    const bool down = ImGui::Button("-");
    ImGui::SameLine();
    if (ImGui::Button("+") || down) {
        value += down ? -step : step;
        if (space.valid()) w.tools.apply(authoring::SetSpace{id,space});
    }
    if (!space.valid()) ImGui::TextColored({1,.5f,.3f,1},"Invalid height");
    ImGui::PopID();
}

void inspectTrims(Workspace& w, const authoring::Drawing& drawing, std::size_t i) {
    using namespace authoring;
    const auto& net = *drawing.network;
    const auto edge = net.edges[i].id;
    const auto sides = net.topology.sides[i];
    const auto left = net.faceIds[sides.left], right = net.faceIds[sides.right];
    const auto a = left ? drawing.faces.at(left) : Face{};
    const auto b = right ? drawing.faces.at(right) : Face{};
    for (auto kind : {Finish::BandLeft,Finish::BandRight}) {
        const auto& overrides = drawing.vertical->overrides;
        const auto it = overrides.find({edge,kind});
        if (it == overrides.end()) continue;
        if (auto m = finish(w,kind == Finish::BandLeft ? "Left band" : "Right band",it->second))
            w.tools.apply(PaintTrim{0,kind,*m,edge});
    }
    const auto panel = drawing.vertical->panels.find(edge);
    if (panel != drawing.vertical->panels.end() && panel->second.active) return;
    const auto field = [&](Finish kind, const char* label, std::uint16_t base) {
        const auto& overrides = drawing.vertical->overrides;
        const auto it = overrides.find({edge,kind});
        if (auto m = finish(w,label,it == overrides.end() ? base : it->second))
            w.tools.apply(PaintTrim{0,kind,*m,edge});
        if (it != overrides.end() && ImGui::SmallButton((std::string("Inherit ")+label).c_str()))
            w.tools.apply(PaintTrim{0,kind,{},edge});
    };
    if (a.space.solid != b.space.solid)
        field(Finish::Solid,"Solid side",a.space.solid ? a.sides : b.sides);
    else if (left && right && !a.space.solid) {
        if (a.space.floor != b.space.floor)
            field(Finish::Lower,"Lower",a.space.floor > b.space.floor ? a.lower : b.lower);
        if (a.space.ceiling != b.space.ceiling)
            field(Finish::Upper,"Upper",a.space.ceiling < b.space.ceiling ? a.upper : b.upper);
    }
}

void inspectRegion(Workspace& w, RegionId id) {
    using namespace authoring;
    const auto drawing = w.tools.editor.document().automatic;
    auto card = drawing->faces.at(id);
    ImGui::Text("Region #%llu",static_cast<unsigned long long>(id));
    ImGui::SeparatorText("Geometry");
    heightField(w,id,false);
    heightField(w,id,true);
    auto space = w.tools.editor.space(id);
    ImGui::Text("Clearance  %.6g",space.clearance());
    if (ImGui::Checkbox("Solid",&space.solid)) w.tools.apply(SetSpace{id,space});
    ImGui::SameLine();
    if (ImGui::SmallButton("Reset heights")) w.tools.apply(SetSpace{id,{0,64,space.solid}});
    const auto info = summarize(*drawing,id);
    ImGui::Spacing();
    ImGui::TextUnformatted("Materials");
    if (space.solid) {
        if (auto m = finish(w,"Solid sides",card.sides)) w.tools.apply(PaintTrim{id,Finish::Solid,*m});
    } else {
        if (auto m = finish(w,"Lower walls",card.lower)) w.tools.apply(PaintTrim{id,Finish::Lower,*m});
        if (auto m = finish(w,"Upper walls",card.upper)) w.tools.apply(PaintTrim{id,Finish::Upper,*m});
    }
    if (info.walls) {
        if (auto m = finish(w,"Walls",info.material)) w.tools.apply(PaintWalls{id,*m});
    } else ImGui::TextDisabled("No physical walls");
    if (!space.solid) {
        const bool floor = surfaceField(w,"Floor",card.floor);
        if (surfaceField(w,"Ceiling",card.ceiling) || floor) w.tools.apply(Paint{id,card.floor,card.ceiling});
    }
    ImGui::SeparatorText("Information");
    ImGui::Text("Vertices  %zu\nBoundaries  %zu\nPhysical walls  %zu\nConnected regions  %zu",
                info.vertices,info.edges,info.walls,info.neighbors);
}

void inspectPanel(Workspace& w, const authoring::Drawing& drawing, std::size_t i, authoring::Panel p) {
    using namespace authoring;
    const auto& net = *drawing.network;
    const auto edge = net.edges[i].id;
    const auto sides = net.topology.sides[i];
    for (bool right : {false,true}) {
        const auto face = net.faceIds[right ? sides.right : sides.left];
        std::string label = right ? "Right " : "Left ";
        label += face ? " / Region #" + std::to_string(face) : " / Exterior";
        if (auto m = finish(w,label.c_str(),right ? p.back() : p.material))
            w.tools.apply(PaintSide{edge,right,*m});
    }
    if (ImGui::Button("Copy left to both")) w.tools.apply(SetWall{edge,p.active,p.material});
    if (ImGui::Button("Copy right to both")) w.tools.apply(SetWall{edge,p.active,p.back()});
}
