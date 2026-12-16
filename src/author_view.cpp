#include "workspace.h"
#include "picking.h"
#include "grid_ui.h"
#include "game.h"
#include <SDL3/SDL.h>
#include <imgui_internal.h>

using K=SurfaceKind;
using namespace vortex::spatial;

void AuthorView::release(SDL_Window* window) {
    if (looking && window) SDL_SetWindowRelativeMouseMode(window,false);
    looking=orbit=false;
    motion={};
}
void AuthorView::cancel(WallTools& tools) {
    if (dragging) tools.editor.cancel();
    dragging=invalid=false;
    draft.reset();
    axis={};
    amount=0;
    heading.reset();
}
bool AuthorView::directional(const WallTools& tools) const {
    const auto& g=tools.editor.document().game;
    return g && selected.kind==K::Sprite && selected.id && selected.id<=g->source.entities.size();
}
void AuthorView::choose(WallTools& tools,Aim aim,bool extend) {
    using namespace authoring;
    using Part=WallTools::Part;
    auto& editor=tools.editor;
    auto& doc=editor.document();
    Hit hit{};
    auto s=aim.surface;
    if (s.horizontal() && s.id) {
        if (doc.automatic) hit.pick={Kind::Face,s.id};
        else { hit.part=Part::Region; hit.id=s.id; }
    } else if (s.kind==K::Sprite) { hit.part=Part::Sprite; hit.id=s.id; }
    else if (s.kind==K::Vertex) { hit.pick={Kind::Vertex,s.id}; hit.part=Part::Shared; }
    else if (s.kind==K::Door && doc.automatic) {
        hit.pick={Kind::Door,s.id};
        hit.edge=doc.automatic->doors.at(s.id).edges.front();
        hit.part=Part::Body;
    } else if (s.edge()) {
        if (!doc.automatic) hit.id=s.id;
        else {
            const auto& panels=doc.automatic->vertical->panels;
            const auto p=panels.find(s.id);
            hit.edge=s.id;
            hit.part=Part::Body;
            hit.pick=p!=panels.end() && p->second.active && s.kind==K::Wall ?
                Selection{Kind::Wall,p->second.id}:Selection{Kind::Edge,s.id};
        }
    }
    selectHit(tools,hit,aim.point.xy(),extend);
    tools.drag=Part::None;
    if (extend && s.horizontal() && !tools.planes.count(s.id)) {
        if (tools.planes.empty()) { editor.select(0); selected={}; }
        else {
            const auto [id,top]=*tools.planes.rbegin();
            editor.pick({Kind::Face,id});
            selected={top?K::Ceiling:K::Floor,0};
            updateSelection(tools);
        }
        return;
    }
    selected=s;
    pivot=aim.point;
    if (s.horizontal() && s.id && tools.planes.count(s.id)) tools.planes[s.id]=s.kind==K::Ceiling;
    tools.mechanism=s.kind==K::Marker?s.id:0;
    message.clear();
}
void AuthorView::updateSelection(WallTools& tools) {
    using namespace authoring;
    auto& editor=tools.editor;
    const auto pick=editor.selection();
    Surface s{};
    if (auto* object=editor.selectedSprite()) s={K::Sprite,object->id};
    else if (pick.kind==Kind::Face || editor.selectedRegion())
        s={selected.kind==K::Ceiling?K::Ceiling:K::Floor,pick.id?pick.id:editor.selectedRegion()};
    else if (pick.kind==Kind::Door) s={K::Door,pick.id};
    else if (pick.kind==Kind::Vertex) s={K::Vertex,pick.id};
    else if (const auto edge=tools.selectedEdge()) s={K::Wall,edge};
    else if (editor.selected()) s={K::Wall,editor.selected()->id};
    if (selected.kind==K::Marker && tools.mechanism==selected.id && !s.id) return;
    if (editor.document().automatic) {
        const auto& faces=editor.document().automatic->faces;
        for (auto it=tools.planes.begin();it!=tools.planes.end();)
            if (!faces.count(it->first)) it=tools.planes.erase(it);
            else ++it;
    }
    if (s.id==selected.id && (s.kind==selected.kind || (s.edge() && selected.edge()))) {
        if (const auto key=scene.tag(selected)) selected=scene.surfaces[key];
        if (s.horizontal() && s.id) {
            const auto space=editor.space(s.id);
            pivot.z=s.kind==K::Ceiling?space.ceiling:space.floor;
        }
        return;
    }
    selected=s;
    if (s.kind==K::Vertex && editor.document().automatic)
        pivot=at(editor.document().automatic->network->vertices.at(s.id),0);
    else if (s.id) {
        const auto index=scene.tag(s);
        if (index) {
            selected=scene.surfaces.at(index);
            for (auto batch:{&scene.fixed,&scene.actors}) for (const auto& q:*batch) if (q.tag==index) {
                pivot=(q.corners[0].position+q.corners[2].position)*.5;
                return;
            }
        }
    }
}
void AuthorView::frame(WallTools&,bool all) {
    Vec lo{1e15,1e15,1e15},hi=lo*(-1);
    const auto key=scene.tag(selected);
    for (auto batch:{&scene.fixed,&scene.actors}) for (const auto& q:*batch) {
        if (!scene.surfaces[q.tag].id || (!all && q.tag!=key)) continue;
        for (const auto& corner:q.corners) {
            const auto p=corner.position;
            lo={std::min(p.x,lo.x),std::min(p.y,lo.y),std::min(p.z,lo.z)};
            hi={std::max(p.x,hi.x),std::max(p.y,hi.y),std::max(p.z,hi.z)};
        }
    }
    if (lo.x<=hi.x) pivot=(lo+hi)*.5;
    orbitRadius=lo.x<=hi.x?std::max(32.,length(hi-lo)*.95):84;
    pitch=all?-1.35:selected.kind==K::Ceiling?.62:-.54;
    eye=pivot-Lens({},yaw,pitch,1,1,1).forward*orbitRadius;
    fit=false;
}
void AuthorView::resolve(WallTools& tools,const Lens& view) {
    scene.trace(view,mouse);
    hover={};
    int count=0;
    for (auto h:scene.hits) {
        const auto s=h.surface;
        const bool allowed=s.horizontal()?planes:s.edge()?walls:actors;
        if (allowed && count++==candidate) { hover=h; break; }
        if (!through && !candidate) break;
    }
    if (candidate && !hover.depth) { candidate=0; resolve(tools,view); return; }
    if (!hover.depth && !scene.hits.empty()) return;
    const auto& doc=tools.editor.document();
    if (!hover.depth) {
        const auto hit=view.ray(mouse).plane({},{0,0,1});
        if (!hit) return;
        hover.point=*hit;
        hover.depth=view.project(*hit).z;
    }
    const auto raw=hover.point.xy();
    const auto r=tools.grid.radius*canvasScale*hover.depth/view.focal;
    const auto useSnap=tools.grid.snap && !tools.bypass;
    placement={raw,raw};
    if (useSnap) placement=tools.index.resolve(tools.editor,tools.grid,{raw,tools.grid.placement(raw),r,tools.first});
    if (doc.automatic && tools.tool==WallTools::Tool::Select && (hover.surface.edge() || hover.surface.horizontal())) {
        SnapRequest request{raw,raw,r};
        request.pick=true;
        const auto hit=tools.index.resolve(tools.editor,tools.grid,request);
        if (vertices && tools.showVertices && hit.vertex && !ImGui::GetIO().KeyShift) {
            hover.surface={K::Vertex,hit.vertex};
            hover.point=at(hit.display,hover.point.z);
        } else if (hit.edge && (ImGui::GetIO().KeyAlt || (hover.surface.horizontal() && tools.showBoundaries))) {
            hover.surface={K::Edge,hit.edge};
            hover.point=at(hit.display,hover.point.z);
        }
    }
}

void AuthorView::controls(Workspace& w) {
    auto& tools=w.tools;
    const auto compact=ImGui::GetContentRegionAvail().x<44*ImGui::GetFontSize();
    ImGui::SetNextItemWidth(ImGui::GetFontSize()*6);
    int mode=int(tools.tool);
    if (ImGui::Combo("##Tool",&mode,"Select\0Wall\0Start\0Sprite\0Region\0Door\0"))
        tools.setTool(WallTools::Tool(mode));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize()*6);
    int operation=int(transform);
    const bool door=selected.kind==K::Door;
    const bool resizable=door || selected.edge() || selected.kind==K::Sprite;
    if (!resizable) operation=0;
    const bool billboard=selected.kind==K::Sprite && !directional(tools);
    if (billboard) operation=operation==int(Transform::Scale)?1:0;
    if (!door && operation==3) operation=0;
    if (resizable) {
        ImGui::Combo("##Operation",&operation,door?"Move\0Rotate\0Scale\0Travel\0":
                     billboard?"Move\0Scale\0":"Move\0Rotate\0Scale\0");
        ImGui::SameLine();
    }
    transform=billboard && operation==1?Transform::Scale:Transform(operation);
    if (ImGui::Button("Fit")) fit=true;
    ImGui::SameLine();
    if (ImGui::Button("Options")) ImGui::OpenPopup("Flight");
    if (ImGui::BeginPopup("Flight")) {
        bool changed=ImGui::SliderFloat("Speed",&speed,8,1024,"%.0f");
        changed|=ImGui::SliderFloat("Turn",&sensitivity,.0002f,.012f,"%.4f");
        changed|=ImGui::DragFloat("Z step",&zStep,.1f,.01f,4096,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        changed|=ImGui::Checkbox("Reference grid",&grid3D);
        changed|=ImGui::Checkbox("Vertical plane",&verticalGrid);
        changed|=ImGui::Checkbox("Local axes",&local);
        if (changed) ImGui::MarkIniSettingsDirty();
        ImGui::SeparatorText("Picking");
        ImGui::Checkbox("Through excluded surfaces",&through);
        ImGui::Checkbox("Floors and ceilings",&planes);
        ImGui::Checkbox("Walls",&walls);
        ImGui::Checkbox("Vertices",&vertices);
        ImGui::Checkbox("Objects and doors",&actors);
        if (ImGui::Button("Grid settings")) tools.settingsOpen=true;
        ImGui::EndPopup();
    }
    if (!compact) { ImGui::SameLine(); gridToolbar(tools); }
}


void AuthorView::draw(Workspace& w,bool allow) {
    auto& tools=w.tools;
    auto& editor=tools.editor;
    auto& io=ImGui::GetIO();
    const auto size=ImGui::GetContentRegionAvail();
    if (size.x<1 || size.y<1) { release(w.window); return; }
    ImGui::InvisibleButton("##author",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight|
                           ImGuiButtonFlags_MouseButtonMiddle);
    const auto p=ImGui::GetItemRectMin(),end=ImGui::GetItemRectMax();
    canvasOrigin={p.x,p.y};
    canvasSize={size.x,size.y};
    const bool hovered=ImGui::IsItemHovered(ImGui::GetDragDropPayload()?
                         ImGuiHoveredFlags_AllowWhenBlockedByActiveItem:ImGuiHoveredFlags_None);
    const bool input=allow && !io.WantTextInput &&
           !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
    if (document!=editor.resetRevision()) {
        document=editor.resetRevision();
        cancel(tools);
        selected={};
        stairs=measuring=false;
        copiedDoor.reset();
        copiedObject.reset();
        copiedWall.reset();
        finish.reset();
        copiedPlane.reset();
        copiedZ.reset();
        island.reset();
        focusId=0;
        tools.planes.clear();
        tools.mechanism=0;
        const auto& c=w.preview.camera;
        eye={c.x,c.y,w.preview.eyeZ()};
        yaw=c.angle;
        pitch=-.22;
        pivot=eye+Lens({},yaw,pitch,1,1,1).forward*80;
    }
    const auto lens=[&](){return Lens(eye,yaw,pitch,size.x,size.y,size.x*.5);};
    canvasScale=ImGui::GetStyle().FontScaleMain;
    mouse={io.MousePos.x-p.x,io.MousePos.y-p.y};
    tools.bypass=ImGui::IsKeyDown(ImGuiKey_X);
    const bool escape=ImGui::IsKeyPressed(ImGuiKey_Escape,false);
    if (!input || escape || !io.MouseDown[1]) release(w.window);
    if (escape || (!input && dragging)) {
        cancel(tools);
        if (escape) { tools.first.reset(); tools.outline.clear(); measuring=stairs=false; message.clear(); }
    }
    if (input && hovered && !dragging && ImGui::IsMouseClicked(1)) {
        context=mouse;
        menuHit=hover;
        orbit=io.KeyAlt;
        orbitRadius=std::max(2.,length(pivot-eye));
    }
    if (input && hovered && ImGui::IsItemActive() && !dragging && !looking && ImGui::IsMouseDragging(1))
        looking=SDL_SetWindowRelativeMouseMode(w.window,true);
    if (looking) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        yaw=std::remainder(yaw-motion.x*sensitivity,2*vortex::math::pi);
        pitch=std::clamp(pitch-motion.y*sensitivity,-1.569,1.569);
        motion={};
        if (orbit) eye=pivot-lens().forward*orbitRadius;
        else {
            const auto key=[](ImGuiKey a,ImGuiKey b){return int(ImGui::IsKeyDown(a))-ImGui::IsKeyDown(b);};
            const auto v=lens().forward*key(ImGuiKey_W,ImGuiKey_S)+lens().right*key(ImGuiKey_D,ImGuiKey_A)+
                         Vec{0,0,double(key(ImGuiKey_E,ImGuiKey_Q))};
            eye=eye+unit(v)*(speed*(io.KeyShift?4:io.KeyAlt?.2:1)*std::min(.1f,io.DeltaTime));
        }
    }
    FlightInput flight;
    const bool interact=w.view.navigation.interact(w.view,input && !looking && !dragging,hovered,
                                                      100+int(tools.tool),&flight);
    if (flight.zoom) eye=eye+unit(lens().ray(mouse).direction)*(speed*.105*flight.zoom);
    eye=eye+(lens().up*flight.dy-lens().right*flight.dx)*(speed*.003);
    w.preview.doors.sync(editor);
    if (!dragging || !draft) {
        scene.sync(editor,w.preview.doors,lens(),tools.showSprites,tools.showDynamics);
        updateSelection(tools);
    }
    if (fit || (interact && ImGui::IsKeyPressed(ImGuiKey_F,false))) frame(tools,fit || !selected.id);
    const auto view=lens();
    if ((interact || (input && hovered && ImGui::GetDragDropPayload())) && !dragging) {
        if (ImGui::IsKeyPressed(ImGuiKey_Tab,false)) ++candidate;
        else if (std::hypot(io.MouseDelta.x,io.MouseDelta.y)>1) candidate=0;
        resolve(tools,view);
        if (flight.elevation && hover.surface.horizontal() && hover.surface.id) {
            if (!(hover.surface==selected)) choose(tools,hover,false);
            const auto steps=std::copysign(std::clamp(std::round(std::abs(flight.elevation)),1.,64.),flight.elevation);
            if (!height(tools,selected,steps*zStep)) message="Invalid clearance";
        }
    } else if (!dragging) hover={};
    if (!escape) edit(w,view,interact && input);
    w.preview.doors.sync(editor);
    if (draft && !invalid) {
        temporary.sync(*draft);
        scene.sync(*draft,temporary,view,tools.showSprites,tools.showDynamics,&editor);
    } else scene.sync(editor,w.preview.doors,view,tools.showSprites,tools.showDynamics);
    const auto width=std::max(1.,std::round(double(size.x*io.DisplayFramebufferScale.x)));
    const auto height=std::max(1.,std::round(double(size.y*io.DisplayFramebufferScale.y)));
    const Lens physical(eye,yaw,pitch,width,height,width*.5);
    auto* list=ImGui::GetWindowDrawList();
    list->PushClipRect(p,end,true);
    if (scene.draw(physical,{scene.tag(hover.surface),scene.tag(selected)},SDL_GetRenderer(w.window),w.preview.requested))
        list->AddImage(reinterpret_cast<ImTextureID>(scene.texture.get()),p,end);
    else message=SDL_GetError();
    overlay(w,view,{p.x,p.y});
    char label[240];
    std::snprintf(label,sizeof(label)," %s  %.0f x %.0f    %s   XY %.3g   Z %.3g    %s",
        scene.metalOrGpu?w.preview.gpuApi.c_str():"CPU",width,height,tools.grid.snap && !tools.bypass?"Snap":"Free",
        tools.grid.interval,zStep,looking?"WASD   Q/E    Shift fast":"RMB fly    Alt orbit    F focus");
    list->AddRectFilled({p.x,end.y-ImGui::GetFrameHeight()},end,IM_COL32(19,23,29,220));
    list->AddText({p.x+4,end.y-ImGui::GetTextLineHeight()-4},IM_COL32(203,219,230,255),label);
    if (!message.empty() || !scene.error.empty())
        list->AddText({p.x+8,p.y+6},IM_COL32(255,157,94,255),message.empty()?scene.error.c_str():message.c_str());
    list->PopClipRect();
    popup(w);
}
