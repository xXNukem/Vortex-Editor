#include "grid_ui.h"
#include "picking.h"
#include "viewport.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

void WallTools::loadGrid() {
    cancel();
    const auto& doc = editor.document();
    if (doc.grid) {
        initialGrid = doc.grid->initial;
        grid = doc.grid->current;
    } else {
        initialGrid = detectGrid(doc);
        grid = defaults == GridSettings{} ? initialGrid : detectGrid(doc,defaults);
        if (!(grid == initialGrid)) editor.setGrid({initialGrid,grid},true);
    }
}

void WallTools::changeGrid(GridSettings value) {
    if (!value.valid() || grid == value) return;
    if (drag != Part::None) cancel();
    grid = value;
    editor.setGrid({initialGrid,grid});
}

namespace {
void automatic(GridSettings& g,const GridSettings& initial) {
    g.automatic = true;
    g.width = initial.width;
    g.height = initial.height;
    g.origin = initial.origin;
    g.divisions = initial.divisions;
    g.interval = initial.interval;
}

bool number(const char* label,double& value) {
    ImGui::SetNextItemWidth(10*ImGui::GetFontSize());
    return ImGui::InputDouble(label,&value,0,0,"%.17g",ImGuiInputTextFlags_EnterReturnsTrue);
}

void visualControls(GridSettings& g) {
    ImGui::Checkbox("Visible",&g.visible);
    ImGui::SameLine();
    ImGui::Checkbox("Axes",&g.axes);
    ImGui::SameLine();
    ImGui::Checkbox("Adapt to zoom",&g.adaptive);
    const auto width = 10*ImGui::GetFontSize();
    ImGui::SetNextItemWidth(width);
    ImGui::SliderInt("Subdivisions",&g.divisions,1,128,"%d",ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(width);
    ImGui::SliderInt("Major every",&g.major,1,128,"%d cells",ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(width);
    ImGui::SliderFloat("Opacity",&g.opacity,0,1,"%.2f",ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::TreeNode("Colors")) {
        const auto color = [](const char* label,GridSettings::Color& c) {
            ImGui::ColorEdit4(label,c.data(),ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
        };
        color("Minor",g.minorColor);
        ImGui::SameLine();
        color("Major",g.majorColor);
        color("X axis",g.axisX);
        ImGui::SameLine();
        color("Y axis",g.axisY);
        ImGui::TreePop();
    }
}

void snapControls(GridSettings& g) {
    ImGui::SeparatorText("Snap");
    ImGui::Checkbox("Enabled (G)",&g.snap);
    ImGui::SameLine();
    ImGui::TextDisabled("Hold X to suspend");
    number("Snap interval",g.interval);
    number("Capture radius (px)",g.radius);
    ImGui::Checkbox("Absolute grid",&g.absolute);
    ImGui::SameLine();
    ImGui::Checkbox("Relative moves",&g.relative);
    ImGui::SetItemTooltip("Quantize displacement from the original point. Takes priority during a drag.");
    ImGui::Checkbox("Vertices",&g.vertices);
    ImGui::SameLine();
    ImGui::Checkbox("Segments",&g.segments);
    ImGui::Checkbox("Midpoints",&g.midpoints);
    ImGui::SameLine();
    ImGui::Checkbox("Intersections",&g.intersections);
    ImGui::Checkbox("Capture these targets while moving",&g.captureMoves);
    ImGui::Checkbox("Horizontal",&g.horizontal);
    ImGui::SameLine();
    ImGui::Checkbox("Vertical",&g.vertical);
}

ImU32 tint(const GridSettings::Color& c,float opacity) {
    return ImGui::GetColorU32({c[0],c[1],c[2],c[3]*opacity});
}
}

void WallTools::gridPanel() {
    if (!settingsOpen) return;
    const auto font = ImGui::GetFontSize();
    ImGui::SetNextWindowSize({28*font,36*font},ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Grid Settings",&settingsOpen)) {
        auto g = grid;
        const auto& doc = editor.document();
        ImGui::TextDisabled("%s",doc.game && doc.game->source.grid.width ? "Native cell grid" :
                                doc.game ? "Estimated from geometry" : "Document grid");
        if (ImGui::RadioButton("Automatic",g.automatic)) automatic(g,initialGrid);
        ImGui::SameLine();
        if (ImGui::RadioButton("Manual",!g.automatic)) g.automatic = false;
        ImGui::SeparatorText("World units");
        double cell = g.width;
        if (number("Square cell",cell)) {
            g.width = g.height = cell;
            g.automatic = false;
        }
        if (number("Horizontal spacing",g.width)) g.automatic = false;
        if (number("Vertical spacing",g.height)) g.automatic = false;
        if (number("Origin X",g.origin.x)) g.automatic = false;
        if (number("Origin Y",g.origin.y)) g.automatic = false;
        visualControls(g);
        snapControls(g);
        if (!g.valid()) ImGui::TextColored({1,.55f,.34f,1},"Invalid spacing, origin or radius.");
        else changeGrid(g);
        ImGui::SeparatorText("Presets");
        if (ImGui::Button("Restore level grid")) changeGrid(initialGrid);
        ImGui::SameLine();
        if (ImGui::Button("Restore defaults")) changeGrid(detectGrid(doc,defaults));
        if (ImGui::Button("Use as my defaults")) {
            defaults = grid;
            ImGui::MarkIniSettingsDirty();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset my defaults")) {
            defaults = {};
            ImGui::MarkIniSettingsDirty();
        }
    }
    ImGui::End();
}

void gridToolbar(WallTools& tools) {
    const auto font = ImGui::GetFontSize();
    auto g = tools.grid;
    if (ImGui::Checkbox("Snap",&g.snap)) tools.changeGrid(g);
    ImGui::SetItemTooltip("G toggles all snapping. Hold X for free movement.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(5.5f*font);
    char label[48];
    std::snprintf(label,sizeof(label),"%.5g",g.interval);
    if (ImGui::BeginCombo("##interval",label)) {
        for (double step : {.125,.25,.5,1.,2.,4.,8.,16.,32.,64.,128.,256.}) {
            std::snprintf(label,sizeof(label),"%.5g",step);
            if (ImGui::Selectable(label,g.interval == step)) {
                g.interval = step;
                tools.changeGrid(g);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Snap interval in world units");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(7.5f*font);
    if (g.width == g.height) std::snprintf(label,sizeof(label),"Grid %.4g",g.width);
    else std::snprintf(label,sizeof(label),"%.4g x %.4g",g.width,g.height);
    if (ImGui::BeginCombo("##cell",label)) {
        if (ImGui::Selectable("Grid Settings...")) tools.settingsOpen = true;
        if (ImGui::Selectable("Automatic",g.automatic)) {
            automatic(g,tools.initialGrid);
            tools.changeGrid(g);
        }
        for (int step : {1,2,4,8,16,32,64,128,256,512}) {
            std::snprintf(label,sizeof(label),"%d",step);
            if (ImGui::Selectable(label,g.width == step && g.height == step)) {
                g.automatic = false;
                g.width = g.height = step;
                tools.changeGrid(g);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Change the visible cell size. Snap keeps its own precision.");
}

void drawGrid(const Viewport2D& view,const WallTools& tools,ImVec2 min,ImVec2 max) {
    const auto& g = tools.grid;
    if (!g.visible || !g.opacity) return;
    auto* list = ImGui::GetWindowDrawList();
    list->PushClipRect(min,max,true);
    const auto axis = view.worldToScreen(g.origin);
    const float ui = ImGui::GetStyle().FontScaleMain;
    const auto step = g.visualStep(view.zoom());
    const auto lines = [&](double lo,double hi,double zero,double cell,double pitch,bool vertical) {
        const double spacing = pitch*view.screenUnitsPerWorldUnit();
        // A visible coarse line represents an integral number of cells.
        // Keep the major cadence anchored to the configured origin.
        const int major = pitch > cell ?
            g.major/std::gcd(g.major,int(std::round(pitch/cell))) :
            int(std::round(cell/pitch))*g.major;
        const double phase = std::remainder(zero-lo,spacing*major);
        if (!std::isfinite(phase) || spacing < .01) return;
        const int first = int(std::ceil(-phase/spacing));
        for (int i = first; i-first < 8192; ++i) {
            const double p = lo + std::fma(i,spacing,phase);
            if (p >= hi) break;
            if (g.axes && std::abs(p-zero) < .5) continue;
            const auto color = tint(i%major ? g.minorColor : g.majorColor,g.opacity);
            if (vertical) list->AddLineV(float(p),min.y,max.y,color);
            else list->AddLineH(min.x,max.x,float(p),color);
        }
    };
    lines(min.x,max.x,axis.x,g.width,step.x,true);
    lines(min.y,max.y,axis.y,g.height,step.y,false);
    const double spacing = g.interval*view.screenUnitsPerWorldUnit();
    if (g.snap && g.absolute && !tools.bypass && spacing >= 18*ui &&
        std::isfinite(axis.x) && std::isfinite(axis.y)) {
        const auto first = [spacing](double lo,double center) {
            const auto remainder = std::fmod(center-lo,spacing);
            return lo + (remainder < 0 ? spacing+remainder : remainder);
        };
        const double left = first(min.x,axis.x), top = first(min.y,axis.y);
        const auto color = tint(g.majorColor,.85f*g.opacity);
        if ((max.x-left)/spacing*(max.y-top)/spacing < 12000)
            for (double y = top; y < max.y; y += spacing)
                for (double x = left; x < max.x; x += spacing)
                    list->AddCircleFilled({float(x),float(y)},1.25f*ui,color,4);
    }
    const float x = float(axis.x), y = float(axis.y), inset = ImGui::GetFontSize();
    const auto cx = tint(g.axisX,g.opacity), cy = tint(g.axisY,g.opacity);
    if (g.axes && y >= min.y && y < max.y) {
        list->AddLineH(min.x,max.x,y,cx,1.5f*ui,ImDrawFlags_StrokeCenter);
        list->AddText({max.x-inset,y-inset*1.25f},cx,"X");
    }
    if (g.axes && x >= min.x && x < max.x) {
        list->AddLineV(x,min.y,max.y,cy,1.5f*ui,ImDrawFlags_StrokeCenter);
        list->AddText({x+inset*.35f,min.y+inset*.4f},cy,"Y");
    }
    if (g.axes && x >= min.x && x < max.x && y >= min.y && y < max.y)
        list->AddCircle({x,y},5*ui,cy,0,1.5f*ui);
    list->PopClipRect();
}

void drawSnapFeedback(const Viewport2D& view,const WallTools& tools,ImVec2 min,ImVec2 max,bool hovered) {
    using Tool = WallTools::Tool;
    const bool dragging = tools.drag != WallTools::Part::None;
    if (!hovered || tools.tool == Tool::Camera || (!dragging && tools.tool == Tool::Select)) return;
    const auto target = dragging ? tools.feedback : targetAt(view,tools,ImGui::GetMousePos(),true);
    if (target.kind == Capture::Free && dragging) return;
    const auto project = [&](Point2D point) {
        const auto p = view.worldToScreen(point);
        return ImVec2{float(p.x),float(p.y)};
    };
    auto* list = ImGui::GetWindowDrawList();
    const auto p = project(target.display);
    const auto ui = ImGui::GetStyle().FontScaleMain;
    const auto accent = IM_COL32(92,230,174,225);
    if (target.guideX) {
        list->AddLineV(p.x,min.y,max.y,accent);
        list->AddCircleFilled(project(*target.guideX),3*ui,accent);
    }
    if (target.guideY) {
        list->AddLineH(min.x,max.x,p.y,accent);
        list->AddCircleFilled(project(*target.guideY),3*ui,accent);
    }
    if (target.kind == Capture::Segment || target.kind == Capture::Midpoint)
        list->AddLine(project(target.a),project(target.b),IM_COL32(80,212,182,155),3*ui);
    const float r = 5*ui;
    const auto color = target.kind == Capture::Free ? IM_COL32(127,200,245,245) : accent;
    list->AddQuad({p.x,p.y-r},{p.x+r,p.y},{p.x,p.y+r},{p.x-r,p.y},color,1.6f*ui);
    const char* text = target.kind == Capture::Midpoint ? "Midpoint" :
        target.kind == Capture::Intersection ? "Intersection" :
        target.kind == Capture::Vertex ? "Vertex" :
        target.kind == Capture::Segment ? "Segment" :
        target.kind == Capture::Aligned ? "Aligned" : nullptr;
    if (text) {
        const auto size = ImGui::CalcTextSize(text);
        const float x = std::max(min.x,std::min(p.x+10*ui,max.x-size.x));
        const float y = p.y-size.y-10*ui;
        list->AddText({x,y >= min.y ? y : p.y+12*ui+ImGui::GetFrameHeight()},color,text);
    }
}
