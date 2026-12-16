#include "workspace.h"
#include "game.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <cmath>

using namespace vortex::spatial;
using namespace authoring;
using K=SurfaceKind;
namespace {
constexpr double degree=vortex::math::pi/180;
Point2D center(const std::array<Vec,4>& q) { return ((q[0]+q[2])*.5).xy(); }
bool lift(WallEditor& work,const WallTools& tools,Surface s,double dz,bool absolute) {
    const auto& d=work.document().automatic;
    if (!d || !s.horizontal() || !d->faces.count(s.id)) return false;
    auto selection=tools.planes;
    if (!selection.count(s.id)) selection.clear();
    selection[s.id]=s.kind==K::Ceiling;
    for (auto [id,top]:selection) {
        if (!d->faces.count(id)) return false;
        auto z=work.space(id);
        auto& value=top?z.ceiling:z.floor;
        value=absolute?dz:value+dz;
        if (!z.valid() || !work.author(SetSpace{id,z})) return false;
    }
    work.pick({Kind::Face,s.id});
    return true;
}
void beginDraft(WallEditor& work,const WallEditor& editor) {
    work.reset(editor.document());
    work.activeMaterial=editor.activeMaterial;
    work.activeSprite=editor.activeSprite;
    work.pick(editor.selection());
    if (editor.selectedSprite()) work.selectSprite(editor.selectedSprite()->id);
}
bool placeObject(WallEditor& work,SpriteObject s,Vec position) {
    work.activeSprite=s.resource;
    if (!work.createSprite(position.xy())) return false;
    if (s.id) {
        s.id=work.selectedSprite()->id;
        s.position=position.xy();
    } else {
        s=*work.selectedSprite();
        s.z=position.z-work.space(work.regionAt(position.xy())).floor;
    }
    if (!work.previewSprite(s)) return false;
    work.commit();
    return true;
}
}
std::array<Vec,4> StairFlight::footprint(int step,double floor) const {
    const Vec forward{std::cos(direction*degree),std::sin(direction*degree),0};
    const auto side=cross({0,0,1},forward)*(width*.5);
    const auto base=at(start,floor+(step+1)*double(rise)*(descending?-1:1));
    const auto a=base+forward*(step*double(run)),b=base+forward*((step+1)*double(run));
    return {a-side,b-side,b+side,a+side};
}

bool StairFlight::generate(WallEditor& editor,RegionId parent,std::string& message) const {
    message="Choose a clear footprint inside one open region";
    const auto& d=editor.document().automatic;
    if (!d || !d->faces.count(parent) || count<1 || count>128 ||
        !(run>0 && width>0 && rise>0) || !std::isfinite(direction)) return false;
    const auto source=d->faces.at(parent);
    if (source.space.solid) return false;
    WallEditor work;
    beginDraft(work,editor);
    const auto floor=source.space.floor;
    const auto axis=footprint(0,floor);
    const auto forward=unit(axis[1]-axis[0]),side=unit(axis[3]-axis[0]);
    // Reject existing islands and crossings, even when the four corners fit.
    for (const auto& entry:d->network->vertices) {
        const auto delta=at(entry.second,axis[0].z)-axis[0];
        const double x=dot(delta,forward),y=dot(delta,side);
        if (x>=0 && x<=count*run && y>=0 && y<=width) return false;
    }
    std::set<RegionId> steps;
    for (int i=0;i<count;++i) {
        const auto q=footprint(i,floor);
        for (auto v:q) if (editor.regionAt(v.xy())!=parent) return false;
        for (int k=0;k<(i?3:4);++k)
            if (!work.author(Add{q[k].xy(),q[(k+1)%4].xy(),std::nullopt})) return false;
        const auto id=work.regionAt(center(q));
        if (!id || id==parent || !steps.insert(id).second ||
            work.document().automatic->faces.size()!=d->faces.size()+steps.size()) return false;
        auto z=source.space;
        z.floor=q[0].z;
        if (!z.valid()) { message="Step reaches the ceiling"; return false; }
        auto finish=source.floor;
        if (tread) finish.material=tread;
        if (!work.author(SetSpace{id,z}) || !work.author(Paint{id,finish,source.ceiling}) ||
            !work.author(PaintTrim{id,Finish::Lower,riser})) return false;
        work.pick({Kind::Face,id});
    }
    if (!editor.publish(work)) return false;
    message.clear();
    return true;
}

bool AuthorView::height(WallTools& tools,Surface s,double delta,bool absolute) {
    WallEditor work;
    beginDraft(work,tools.editor);
    return lift(work,tools,s,delta,absolute) && tools.editor.publish(work);
}
bool AuthorView::paint(WallTools& tools,Surface s,std::uint16_t material,bool group) {
    const auto& doc=tools.editor.document();
    if (!doc.automatic || (material && !doc.materials.count(material))) return false;
    if (s.horizontal() && s.id) {
        WallEditor work;
        beginDraft(work,tools.editor);
        auto selection=group?tools.planes:std::map<RegionId,bool>{};
        selection[s.id]=s.kind==K::Ceiling;
        for (auto [id,top]:selection) {
            if (!doc.automatic->faces.count(id)) return false;
            auto f=doc.automatic->faces.at(id);
            (top?f.ceiling:f.floor).material=material?std::optional{material}:std::nullopt;
            if (!work.author(Paint{id,f.floor,f.ceiling})) return false;
        }
        return tools.editor.publish(work);
    }
    if (s.kind==K::Door && doc.automatic->doors.count(s.id)) {
        auto door=doc.automatic->doors.at(s.id);
        if (group) door.materials.fill(material);
        else door.materials.at(s.side)=material;
        return tools.apply(EditDoor{s.id,door});
    }
    if (s.kind==K::Wall) {
        if (s.side>1) return tools.apply(PaintTrim{0,s.side==2?Finish::BandLeft:Finish::BandRight,material,s.id});
        if (group) return tools.apply(SetWall{s.id,true,material});
        return tools.apply(PaintSide{s.id,bool(s.side),material});
    }
    if (s.kind==K::Lower || s.kind==K::Upper || s.kind==K::Solid)
        return tools.apply(PaintTrim{s.owner,s.kind==K::Lower?Finish::Lower:s.kind==K::Upper?Finish::Upper:Finish::Solid,
                                     material,group && s.owner?0:s.id});
    return false;
}

void AuthorView::move(WallTools& tools,const Lens& view) {
    auto& editor=tools.editor;
    auto& doc=editor.document();
    if (!doc.automatic) return;
    if (!draft) draft=std::make_unique<WallEditor>();
    beginDraft(*draft,editor);
    invalid=true;
    const auto& grid=tools.grid;
    const bool snap=grid.snap && !tools.bypass;
    const auto s=grab.surface;
    const double scale=std::max(1.,grab.depth)/view.focal;
    const auto pixels=Vec{mouse.x-anchor.x,anchor.y-mouse.y,0};
    auto delta=(view.right*pixels.x+view.up*pixels.y)*scale;
    if (handle) {
        const auto u=dot(axis,view.right),v=dot(axis,view.up);
        delta=axis*((u*pixels.x+v*pixels.y)*scale/std::max(.08,u*u+v*v));
    } else {
        const auto point=view.ray(mouse).plane(grab.point,{0,0,1});
        if (point) delta=*point-grab.point;
        delta.z=0;
    }
    double dz=handle==3?delta.z:pixels.y*scale;
    if (snap) {
        const auto base=grid.relative?0:grab.point.z;
        dz=std::round((base+dz)/zStep)*zStep-base;
    }
    amount=dz;
    if (s.horizontal()) {
        if (snap && !grid.relative) {
            double nearest=zStep*.48;
            const auto& net=*doc.automatic->network;
            for (const auto& sides:net.topology.sides) {
                const auto a=net.faceIds[sides.left],b=net.faceIds[sides.right];
                if (a!=s.id && b!=s.id) continue;
                const auto other=a==s.id?b:a;
                if (!other || other==s.id) continue;
                const auto z=editor.space(other);
                const auto match=(s.kind==K::Floor?z.floor:z.ceiling)-grab.point.z;
                if (std::abs(match-dz)<nearest) { nearest=std::abs(match-dz); amount=match; }
            }
        }
        invalid=!lift(*draft,tools,s,amount,false);
        return;
    }
    if (s.kind==K::Door && (transform==Transform::Travel || handle==3)) {
        auto d=doc.automatic->doors.at(s.id);
        if (transform==Transform::Travel) {
            auto& spec=d.spec;
            if (spec.motion==vortex::world::Motion::hinge) spec.angle+=pixels.x*degree;
            else if (spec.motion==vortex::world::Motion::translation) {
                spec.offset.x+=delta.x; spec.offset.y+=delta.y; spec.lift+=delta.z;
            } else spec.distance=std::max(.01,(spec.distance?spec.distance:spec.width())+pixels.x*scale);
        } else { d.spec.bottom+=dz; d.spec.top+=dz; }
        invalid=!draft->author(EditDoor{s.id,d});
        return;
    }
    if (s.kind==K::Sprite && transform==Transform::Rotate && directional(tools)) {
        const auto& src=doc.game->source;
        const auto field=doc.edits.find({"Entity",s.id-1,0});
        const auto before=field==doc.edits.end()?src.entities[s.id-1].heading:std::get<double>(field->second);
        amount=snap?std::round(pixels.x/15)*15:pixels.x;
        heading=std::remainder(before+(src.presentation.yDown?-1:1)*amount*degree,2*vortex::math::pi);
        invalid=false;
        return;
    }
    if (s.kind==K::Sprite && (handle==3 || transform!=Transform::Move)) {
        auto obj=doc.sprites.at(s.id);
        if (transform!=Transform::Move) obj.height+=dz;
        else obj.z+=dz;
        if (!draft->previewSprite(obj)) return;
        draft->commit();
        invalid=false;
        return;
    }
    if (tools.group.vertices.empty() && tools.group.sprites.empty()) return;
    if (transform!=Transform::Move && tools.group.vertices.size()>1) {
        Reshape change;
        const auto& net=*doc.automatic->network;
        Vec middle{};
        for (auto id:tools.group.vertices) middle=middle+at(net.vertices.at(id),0);
        middle=middle*(1./tools.group.vertices.size());
        const auto angle=(snap?std::round(pixels.x/15)*15:pixels.x)*degree;
        const auto factor=std::max(.01,1+pixels.x*.01);
        amount=transform==Transform::Rotate?angle/degree:factor;
        for (auto id:tools.group.vertices) {
            const auto r=at(net.vertices.at(id),0)-middle;
            const auto next=transform==Transform::Rotate?
                r*std::cos(angle)+cross({0,0,1},r)*std::sin(angle):r*factor;
            change.points[id]=(middle+next).xy();
        }
        invalid=!draft->author(change);
        return;
    }
    auto moved=tools.group;
    const auto base=tools.pivot;
    const Point2D raw{base.x+delta.x,base.y+delta.y};
    auto target=snap?grid.movement(base,delta.xy()):raw;
    if (snap && grid.captureMoves && !handle)
        target=tools.index.resolve(editor,grid,{raw,target,grid.radius*scale,base,&moved}).display;
    moved.shift={target.x-base.x,target.y-base.y};
    if (handle) moved.shift=(axis*dot(axis,at(moved.shift,0))).xy();
    amount=std::hypot(moved.shift.x,moved.shift.y);
    invalid=!draft->author(moved);
}

void AuthorView::copy(WallTools& tools) {
    const auto& doc=tools.editor.document();
    if (!doc.automatic) return;
    copiedDoor.reset();
    copiedObject.reset();
    copiedWall.reset();
    finish=selected;
    copiedPlane.reset();
    copiedZ.reset();
    island.reset();
    if (selected.horizontal() && doc.automatic->faces.count(selected.id)) {
        const auto& f=doc.automatic->faces.at(selected.id);
        const bool top=selected.kind==K::Ceiling;
        copiedPlane=top?f.ceiling:f.floor;
        copiedZ=top?f.space.ceiling:f.space.floor;
        copyIsland(tools.editor);
    } else if (const auto* s=tools.editor.selectedSprite()) copiedObject=*s;
    else if (selected.kind==K::Door) copiedDoor=doc.automatic->doors.at(selected.id);
    else if (selected.edge()) {
        const auto& net=*doc.automatic->network;
        for (auto e:net.edges) if (e.id==selected.id) {
            copiedWall=Wall{0,net.vertices.at(e.a),net.vertices.at(e.b),0};
            const auto& panels=doc.automatic->vertical->panels;
            if (panels.count(e.id)) {
                copiedWall->material=panels.at(e.id).material;
                copiedWall->right=panels.at(e.id).right;
            }
        }
    }
}
void AuthorView::paste(WallTools& tools,Vec point) {
    auto& editor=tools.editor;
    if (!editor.document().automatic) return;
    WallEditor work;
    beginDraft(work,editor);
    bool ok=false;
    if (copiedPlane && copiedZ && hover.surface.horizontal() && hover.surface.id) {
        const auto id=hover.surface.id;
        auto f=work.document().automatic->faces.at(id);
        const bool top=hover.surface.kind==K::Ceiling;
        (top?f.ceiling:f.floor)=*copiedPlane;
        (top?f.space.ceiling:f.space.floor)=*copiedZ;
        ok=f.space.valid() && work.author(SetSpace{id,f.space}) &&
            work.author(Paint{id,f.floor,f.ceiling}) && editor.publish(work);
    } else if (copiedObject) ok=placeObject(work,*copiedObject,point);
    else if (copiedDoor || copiedWall) {
        const auto a=copiedDoor?copiedDoor->spec.frame.a:copiedWall->a;
        const auto b=copiedDoor?copiedDoor->spec.frame.b:copiedWall->b;
        const auto mid=vortex::segmentPoint(a,b,.5);
        const auto delta=point-at(mid,point.z);
        Add stroke{(at(a,0)+delta).xy(),(at(b,0)+delta).xy(),std::nullopt};
        if (copiedDoor) {
            stroke.door=copiedDoor;
            stroke.door->source.reset();
            stroke.door->spec.drive.group=0;
            stroke.material=stroke.door->materials[0];
        } else if (finish && finish->kind==K::Wall) stroke.material=copiedWall->material;
        const auto id=editor.document().next.edge;
        ok=work.author(stroke);
        if (ok && copiedWall && copiedWall->right) ok=work.author(PaintSide{id,true,*copiedWall->right});
    } else if (finish && finish->material) ok=paint(tools,hover.surface,*finish->material);
    if (!ok || ((copiedObject || copiedWall || copiedDoor) && !editor.publish(work)))
        message="Paste rejected. Check topology and resource bindings.";
}
void AuthorView::edit(Workspace& w,const Lens& view,bool hovered) {
    auto& tools=w.tools;
    auto& editor=tools.editor;
    auto& io=ImGui::GetIO();
    const auto& doc=editor.document();
    if (dragging) {
        if (ImGui::IsMouseDragging(0)) move(tools,view);
        if (!io.MouseDown[0]) {
            if (heading && !invalid) editor.setGameField({"Entity",grab.surface.id-1,0},*heading);
            else if (draft && !invalid && editor.publish(*draft)) message.clear();
            else if (invalid) message="Invalid transformation. Original restored.";
            cancel(tools);
        }
        return;
    }
    const auto target=at(placement.display,hover.point.z);
    const auto spawn=[&](std::uint16_t resource) {
        WallEditor work;
        beginDraft(work,editor);
        if (!placeObject(work,{0,resource,{}},target) || !editor.publish(work)) message="Cannot place this object";
    };
    if (doc.automatic && hover.depth && ImGui::BeginDragDropTarget()) {
        if (const auto* p=ImGui::AcceptDragDropPayload("LEVEL_MATERIAL",ImGuiDragDropFlags_AcceptBeforeDelivery)) {
            const auto id=*static_cast<const std::uint16_t*>(p->Data);
            if (p->IsDelivery()) {
                draft.reset();
                if (!paint(tools,hover.surface,id,io.KeyCtrl)) message="Target cannot use this material";
            } else {
                WallTools scratch;
                scratch.planes=tools.planes;
                beginDraft(scratch.editor,editor);
                if (paint(scratch,hover.surface,id,io.KeyCtrl)) draft=std::make_unique<WallEditor>(std::move(scratch.editor));
            }
        }
        if (const auto* p=ImGui::AcceptDragDropPayload("LEVEL_OBJECT"))
            spawn(*static_cast<const std::uint16_t*>(p->Data));
        ImGui::EndDragDropTarget();
    } else draft.reset();
    if (!hovered) return;
    if (ImGui::IsMouseReleased(1) && !ImGui::IsMouseDragPastThreshold(1) && hover.depth) {
        menuHit=hover;
        choose(tools,hover,false);
        ImGui::OpenPopup("Surface");
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_C)) copy(tools);
    if (hover.depth && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_V)) paste(tools,target);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_D)) {
        copy(tools);
        if (selected.horizontal()) {
            if (!hover.depth || !placeIsland(editor,target.xy()))
                message="Point at a clear destination for a detached region";
        } else paste(tools,pivot+Vec{tools.grid.interval,tools.grid.interval,0});
    }
    if (!hover.depth) return;
    if (ImGui::IsKeyPressed(ImGuiKey_I,false)) {
        if (hover.surface.kind==K::Sprite) editor.activeSprite=hover.surface.material;
        else editor.activeMaterial=hover.surface.material;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_P,false) && editor.activeMaterial)
        paint(tools,hover.surface,*editor.activeMaterial,io.KeyCtrl);
    if (ImGui::IsKeyPressed(ImGuiKey_M,false)) { measuring=!measuring; measureFrom=hover.point; }
    if (!ImGui::IsMouseClicked(0)) return;
    using Tool=WallTools::Tool;
    if (tools.tool==Tool::Select) {
        if (!handle) choose(tools,hover,io.KeyCtrl);
        if (!doc.automatic || io.KeyCtrl) return;
        if (selected.edge() && ImGui::IsMouseDoubleClicked(0)) {
            tools.apply(Split{selected.id,hover.point.xy()});
            return;
        }
        if (!selected.id || selected.kind==K::Marker) return;
        if (handle && !selected.horizontal() && tools.group.vertices.empty() && tools.group.sprites.empty())
            choose(tools,Aim{selected,pivot,view.project(pivot).z},false);
        grab=handle?Aim{selected,pivot,view.project(pivot).z}:hover;
        anchor=mouse;
        dragging=true;
        invalid=false;
    } else if (tools.tool==Tool::Camera) {
        w.preview.place({target.x,target.y,yaw});
    } else if (!doc.automatic) message="Migrate a copy for automatic drawing tools";
    else if (tools.tool==Tool::Sprite) {
        if (editor.activeSprite) spawn(*editor.activeSprite);
        else message="Choose a sprite in Resources";
    } else tools.stroke(placement,w.preview);
}

void AuthorView::popup(Workspace& w) {
    auto& tools=w.tools;
    auto& editor=tools.editor;
    const auto& doc=editor.document();
    const auto s=menuHit.surface;
    if (ImGui::BeginPopup("Surface")) {
        ImGui::TextDisabled("%s %llu",s.name(),static_cast<unsigned long long>(s.id));
        if (ImGui::MenuItem("Play From Here")) w.play.start(w,vortex::CameraPose{menuHit.point.x,menuHit.point.y,yaw});
        if (ImGui::MenuItem("Focus selection","F")) frame(tools,false);
        if (doc.automatic && s.id) {
            if (s.horizontal() && doc.automatic->faces.count(s.id)) {
                if (island && ImGui::MenuItem("Paste region footprint")) {
                    if (!placeIsland(editor,tools.snapped(menuHit.point.xy()))) message="Footprint intersects another boundary";
                }
                if (ImGui::MenuItem("Delete inner region")) {
                    copy(tools);
                    if (!placeIsland(editor,{},true)) message="Only isolated open islands can be removed as a group";
                }
                if (ImGui::MenuItem("Set exact height...")) { amount=menuHit.point.z; focusId=s.id; }
                if (ImGui::MenuItem("Generate stairs...")) {
                    stairs=true;
                    flight.start=tools.snapped(menuHit.point.xy());
                    flight.tread=s.material.value_or(0);
                    flight.riser=editor.activeMaterial.value_or(0);
                }
                if (editor.activeMaterial && ImGui::MenuItem("Paint room walls"))
                    tools.apply(PaintWalls{s.id,*editor.activeMaterial});
            }
            if (s.edge() && ImGui::MenuItem("Insert vertex")) tools.apply(Split{s.id,menuHit.point.xy()});
            if (s.kind==K::Vertex && ImGui::MenuItem("Join segments")) tools.apply(Join{s.id});
            if (s.kind==K::Wall && s.side<2 && ImGui::MenuItem("Convert to Door"))
                tools.apply(EditDoor{s.id,doorFromEdge(*doc.automatic,s.id)});
            if (s.kind==K::Door && ImGui::MenuItem("Convert to Wall")) tools.apply(EditDoor{s.id,std::nullopt,true});
            if (s.material && ImGui::MenuItem("Sample material","I")) editor.activeMaterial=s.material;
            if (editor.activeMaterial && ImGui::MenuItem("Paint","P")) paint(tools,s,*editor.activeMaterial);
            if (ImGui::MenuItem("Copy")) copy(tools);
            if (ImGui::MenuItem("Paste")) { hover=menuHit; paste(tools,menuHit.point); }
        }
        ImGui::EndPopup();
    }
    if (focusId) { ImGui::OpenPopup("Height"); focusId=0; }
    if (ImGui::BeginPopup("Height")) {
        ImGui::InputDouble("World Z",&amount,zStep,10*zStep,"%.10g");
        if (ImGui::Button("Apply")) {
            if (height(tools,s,amount,true)) ImGui::CloseCurrentPopup();
            else message="Invalid clearance";
        }
        ImGui::EndPopup();
    }
    if (stairs) {
        ImGui::SetNextWindowSize({330,0},ImGuiCond_Appearing);
        if (ImGui::Begin("Stair flight",&stairs,ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::SliderInt("Steps",&flight.count,1,64, "%d",ImGuiSliderFlags_AlwaysClamp);
            ImGui::InputDouble("Start X",&flight.start.x);
            ImGui::InputDouble("Start Y",&flight.start.y);
            ImGui::DragFloat("Rise",&flight.rise,.25f,.01f,4096);
            float total=flight.rise*flight.count;
            if (ImGui::InputFloat("Total",&total)) flight.rise=total/flight.count;
            ImGui::DragFloat("Depth",&flight.run,.5f,.01f,4096);
            ImGui::DragFloat("Width",&flight.width,.5f,.01f,4096);
            ImGui::DragFloat("Direction",&flight.direction,1,-360,360,"%.1f deg");
            ImGui::Checkbox("Descending",&flight.descending);
            auto select=[&](const char* title,std::uint16_t& id) {
                if (ImGui::BeginCombo(title,id && doc.materials.count(id)?doc.materials.at(id).name.c_str():"Default")) {
                    if (ImGui::Selectable("Default",id==0)) id=0;
                    for (const auto& pair:doc.materials)
                        if (ImGui::Selectable(pair.second.name.c_str(),id==pair.first)) id=pair.first;
                    ImGui::EndCombo();
                }
            };
            select("Treads",flight.tread);
            select("Risers",flight.riser);
            if (ImGui::Button("Build")) {
                invalid=!flight.generate(editor,s.id,message);
                stairs=invalid;
                if (!invalid) tools.planes.clear();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) stairs=invalid=false;
        }
        ImGui::End();
    }
}
