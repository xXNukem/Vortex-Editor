#include "author_view.h"

#include <algorithm>
#include <set>

// Only detached virtual loops have an unambiguous owner after removal.
// Use the ordinary planar author for each candidate and publish once.
void AuthorView::copyIsland(const WallEditor& editor) {
    const auto& d=*editor.document().automatic;
    const auto& net=*d.network;
    const auto it=std::find(net.faceIds.begin(),net.faceIds.end(),selected.id);
    if (it==net.faceIds.end() || it==net.faceIds.begin()) return;
    const auto& f=net.topology.faces[std::size_t(it-net.faceIds.begin())];
    if (!f.inner.empty() || f.outer.size()<3) return;
    Island copy{};
    copy.card=d.faces.at(selected.id);
    copy.anchor=pivot.xy();
    std::set<VertexId> vertices;
    for (const auto use:f.outer) {
        const auto e=net.edges[use.edge];
        const auto sides=net.topology.sides[use.edge];
        const auto other=net.faceIds[use.reversed?sides.left:sides.right];
        if (!other || other==selected.id || (copy.parent && other!=copy.parent) ||
            d.vertical->panels.count(e.id)) return;
        for (const auto& entry:d.vertical->overrides)
            if (entry.first.first==e.id) return;
        const auto v=use.reversed?e.b:e.a;
        if (!vertices.insert(v).second) return;
        copy.edges.push_back(e.id);
        copy.ring.push_back(net.vertices.at(v));
        copy.parent=other;
    }
    for (const auto& e:net.edges) {
        if ((vertices.count(e.a) || vertices.count(e.b)) &&
            std::find(copy.edges.begin(),copy.edges.end(),e.id)==copy.edges.end()) return;
    }
    for (const auto& [id,door]:d.doors)
        if (vertices.count(door.a) || vertices.count(door.b)) return;
    island=std::move(copy);
}

bool AuthorView::placeIsland(WallEditor& editor,Point2D destination,bool erase) {
    using namespace authoring;
    if (!island || !editor.document().automatic) return false;
    WallEditor work;
    work.reset(editor.document());
    const auto& source=*island;
    const auto& prior=*editor.document().automatic;
    if (erase) {
        bool first=true;
        for (auto id:source.edges) {
            const auto donor=first?source.parent:0;
            if (!work.author(Remove{id,donor,donor})) return false;
            first=false;
        }
        if (work.document().automatic->faces.size()+1!=prior.faces.size()) return false;
    } else {
        const auto parent=editor.regionAt(destination);
        if (!parent || editor.space(parent).solid) return false;
        auto previous=source.ring.back();
        const auto shift=[&](Point2D p) {
            return Point2D{p.x+(destination.x-source.anchor.x),p.y+(destination.y-source.anchor.y)};
        };
        for (auto point:source.ring) {
            if (editor.regionAt(shift(point))!=parent ||
                !work.author(Add{shift(previous),shift(point),std::nullopt})) return false;
            previous=point;
        }
        const auto& result=*work.document().automatic;
        const auto id=work.regionAt(destination);
        if (!id || id==parent || result.faces.size()!=prior.faces.size()+1 ||
            result.network->vertices.size()!=prior.network->vertices.size()+source.ring.size() ||
            result.network->edges.size()!=prior.network->edges.size()+source.ring.size()) return false;
        const auto index=std::find(result.network->faceIds.begin(),result.network->faceIds.end(),id);
        if (!result.network->topology.faces[std::size_t(index-result.network->faceIds.begin())].inner.empty()) return false;
        const auto& f=source.card;
        if (!work.author(SetSpace{id,f.space}) || !work.author(Paint{id,f.floor,f.ceiling}) ||
            !work.author(PaintTrim{id,Finish::Lower,f.lower}) ||
            !work.author(PaintTrim{id,Finish::Upper,f.upper}) ||
            !work.author(PaintTrim{id,Finish::Solid,f.sides})) return false;
        work.pick({Kind::Face,id});
    }
    return editor.publish(work);
}
