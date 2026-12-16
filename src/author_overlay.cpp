#include "workspace.h"
#include "game.h"
#include <imgui.h>
#include <cstdio>

using namespace vortex::spatial;
using K=SurfaceKind;
namespace {
constexpr ImU32 green=IM_COL32(88,233,163,240),amber=IM_COL32(255,199,82,255);
constexpr ImU32 blue=IM_COL32(78,182,255,255),red=IM_COL32(255,92,80,255);
}

void AuthorView::overlay(Workspace& w,const Lens& view,Point2D origin) {
    auto* list=ImGui::GetWindowDrawList();
    const auto& tools=w.tools;
    const auto screen=[&](Vec p){return ImVec2{float(origin.x+p.x),float(origin.y+p.y)};};
    const auto line=[&](Vec a,Vec b,ImU32 color,float width=1) {
        const double da=dot(a-eye,view.forward),db=dot(b-eye,view.forward);
        if (da<.5 && db<.5) return;
        if (da<.5) a=a+(b-a)*((.5-da)/(db-da));
        if (db<.5) b=b+(a-b)*((.5-db)/(da-db));
        list->AddLine(screen(view.project(a)),screen(view.project(b)),color,width);
    };
    const auto dotAt=[&](Vec a,ImU32 c,float r) {
        const auto p=view.project(a);
        if (p.z>.5) list->AddCircleFilled(screen(p),r,c);
    };
    const auto& grid=tools.grid;
    if (grid3D && grid.visible && (selected.id || hover.depth)) {
        const auto center=selected.id?pivot:hover.point;
        const double zoom=view.focal/std::max(1.,view.project(center).z);
        const auto step=grid.visualStep(zoom);
        const double x=grid.origin.x+std::round((center.x-grid.origin.x)/step.x)*step.x;
        const double y=grid.origin.y+std::round((center.y-grid.origin.y)/step.y)*step.y;
        const double z=center.z;
        const double sz=std::max(double(zStep),std::ceil(12/(zStep*zoom))*zStep);
        for (int i=-5;i<=5;++i) {
            const auto color=IM_COL32(143,205,238,int(grid.opacity*(i%grid.major?39:83)));
            line({x+i*step.x,y-5*step.y,z},{x+i*step.x,y+5*step.y,z},color);
            line({x-5*step.x,y+i*step.y,z},{x+5*step.x,y+i*step.y,z},color);
            if (verticalGrid) {
                Vec axisX{1,0,0};
                if (selected.edge() || selected.kind==K::Door) {
                    const auto key=scene.tag(selected);
                    const auto& batch=selected.kind==K::Door?scene.actors:scene.fixed;
                    for (const auto& q:batch) if (q.tag==key) {
                        axisX=unit(q.corners[1].position-q.corners[0].position);
                        break;
                    }
                }
                const Vec up{0,0,sz};
                const auto across=axisX*step.x;
                line(center+across*i-up*5,center+across*i+up*5,color);
                line(center-across*5+up*i,center+across*5+up*i,color);
            }
        }
    }
    const auto activeTag=scene.tag(selected),hotTag=scene.tag(hover.surface);
    for (auto batch:{&scene.fixed,&scene.actors}) for (const auto& q:*batch) {
        const auto& s=scene.surfaces[q.tag];
        const bool group=s.horizontal() && tools.planes.count(s.id) && tools.planes.at(s.id)==(s.kind==K::Ceiling);
        const bool multi=(s.kind==K::Sprite && tools.group.sprites.count(s.id) && tools.multiSelect) || group;
        if (q.tag!=activeTag && q.tag!=hotTag && !multi) continue;
        if (!s.id) continue;
        const auto c=invalid?red:q.tag==activeTag?green:multi?blue:amber;
        for (int i=0;i<4;++i) {
            const auto p=q.corners[i].position;
            line(p,q.corners[(i+1)%4].position,c,1.3f);
            if (s.edge()) dotAt(p,c,3);
        }
    }
    const auto& doc=tools.editor.document();
    if (doc.automatic) {
        const auto& net=*doc.automatic->network;
        for (auto id:tools.group.vertices) if (net.vertices.count(id)) dotAt(at(net.vertices.at(id),pivot.z),blue,4);
        for (const auto& target:{Aim{selected,pivot},hover}) {
            if (target.surface.kind==K::Edge)
                for (auto e:net.edges) if (e.id==target.surface.id)
                    line(at(net.vertices.at(e.a),target.point.z),at(net.vertices.at(e.b),target.point.z),amber,3);
            if (target.surface.kind==K::Vertex) dotAt(target.point,target.surface==selected?green:amber,6);
        }
        if (selected.kind==K::Door && doc.automatic->doors.count(selected.id)) {
            const auto& spec=doc.automatic->doors.at(selected.id).spec;
            auto last=vortex::world::pose(spec,0.);
            for (int i=1;i<=16;++i) {
                auto next=vortex::world::pose(spec,spec.drive.maximum*i/16);
                for (std::size_t k=0;k<std::min(last.count,next.count);++k) {
                    const auto& a=last.parts[k];
                    const auto& b=next.parts[k];
                    line(at(a.line.a,a.bottom),at(b.line.a,b.bottom),blue,2);
                    line(at(a.line.b,a.top),at(b.line.b,b.top),blue,2);
                }
                last=next;
            }
            dotAt(at(vortex::segmentPoint(spec.frame.a,spec.frame.b,spec.pivot),spec.bottom),amber,5);
            for (const auto& [id,obj]:doc.sprites) {
                if (doc.game && id<=doc.game->source.entities.size()) continue;
                const auto z=w.preview.spaceAt(obj.position).floor+obj.z;
                const vortex::world::Cylinder body{obj.position,std::min(8.,obj.height*.25),z,z+obj.height};
                if (vortex::world::sweptContact(spec,body,spec.drive.maximum,0)) {
                    line(at(obj.position,z),at(obj.position,z+obj.height),red,3);
                    dotAt(at(obj.position,z+obj.height),red,5);
                }
            }
        }
    }
    if (directional(tools)) {
        const auto& src=doc.game->source;
        const auto it=doc.edits.find({"Entity",selected.id-1,0});
        const auto original=it==doc.edits.end()?src.entities[selected.id-1].heading:std::get<double>(it->second);
        const auto angle=heading.value_or(original)*(src.presentation.yDown?-1:1);
        const auto end=pivot+Vec{std::cos(angle),std::sin(angle),0}*24;
        line(pivot,end,amber,2);
        dotAt(end,amber,4);
    }
    if (stairs && doc.automatic && doc.automatic->faces.count(menuHit.surface.id)) {
        const auto floor=tools.editor.space(menuHit.surface.id).floor;
        for (int i=0;i<flight.count;++i) {
            const auto f=flight.footprint(i,floor);
            for (int j=0;j<4;++j) line(f[j],f[(j+1)%4],invalid?red:blue,2);
        }
    }
    if (tools.tool!=WallTools::Tool::Select && hover.depth) {
        const auto p=at(placement.display,hover.point.z);
        dotAt(p,blue,5);
        if (tools.first) line(at(*tools.first,p.z),p,blue,2);
    }
    const auto base=view.project(pivot);
    if (!dragging) handle=0;
    if (selected.id && base.z>1 && tools.tool==WallTools::Tool::Select && selected.kind!=K::Marker) {
        const double size=base.z/view.focal*62*canvasScale;
        Vec x{1,0,0};
        if (local && doc.automatic && (selected.edge() || selected.kind==K::Door)) {
            const auto& net=*doc.automatic->network;
            const auto id=selected.kind==K::Door?doc.automatic->doors.at(selected.id).edges.front():selected.id;
            for (auto e:net.edges) if (e.id==id) x=unit(at(net.vertices.at(e.b),0)-at(net.vertices.at(e.a),0));
        }
        const Vec up{0,0,1};
        const auto arrow=[&](int i,Vec direction,ImU32 color) {
            const auto tip=pivot+direction*size;
            const auto b=view.project(tip);
            const auto t=vortex::closestSegmentFraction(base.xy(),b.xy(),mouse);
            const auto p=vortex::segmentPoint(base.xy(),b.xy(),t);
            if (!dragging && t>.2 && std::hypot(mouse.x-p.x,mouse.y-p.y)<7*canvasScale) {
                handle=i;
                axis=direction;
            }
            const auto tint=handle==i?amber:color;
            line(pivot,tip,tint,2.4f);
            dotAt(tip,tint,4);
        };
        if (transform==Transform::Rotate) {
            for (int i=0;i<40;++i) {
                const auto onRing=[&](double angle){return pivot+Vec{std::cos(angle),std::sin(angle),0}*size;};
                line(onRing(i*vortex::math::pi/20),onRing((i+1)*vortex::math::pi/20),amber,2);
            }
        }
        if (!selected.horizontal()) { arrow(1,x,red); arrow(2,cross(up,x),green); }
        if (selected.horizontal() || selected.kind==K::Sprite || selected.kind==K::Door) arrow(3,up,blue);
    }
    if (hover.depth || dragging) {
        char label[180];
        const auto hit=dragging?grab:hover;
        if (measuring) {
            line(measureFrom,hit.point,amber,2);
            std::snprintf(label,sizeof(label),"Length %.3f    dZ %+.3f",length(hit.point-measureFrom),hit.point.z-measureFrom.z);
        } else if (dragging) std::snprintf(label,sizeof(label),"%s   %+.4g",invalid?"Invalid":"Delta",amount);
        else std::snprintf(label,sizeof(label),"%s %llu   %.2f, %.2f, %.2f",hit.surface.name(),
            static_cast<unsigned long long>(hit.surface.id),hit.point.x,hit.point.y,hit.point.z);
        const auto size=ImGui::CalcTextSize(label);
        auto p=ImGui::GetMousePos();
        p.x=std::min(p.x+15,float(origin.x+view.width)-size.x-8);
        p.y-=size.y+13;
        list->AddRectFilled({p.x-4,p.y-3},{p.x+size.x+4,p.y+3},IM_COL32(13,20,28,215),4);
        list->AddText(p,invalid?red:amber,label);
    }
}
