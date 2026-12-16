#include "snapping.h"
#include "doors.h"

#include <vortex/core/geometry/contour.h>
#include <vortex/core/geometry/segment.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

void SnapIndex::prepare(const WallEditor& editor) {
    const auto& doc = editor.document();
    if (doc.automatic) {
        if (automatic_ && network_.lock() == doc.automatic->network) return;
    } else if (builds_ && !automatic_ && revision_ == editor.revision() && regions_ == editor.regionRevision()) return;
    byX_.clear();
    lines_.clear();
    const auto line = [&](Point2D a, Point2D b, VertexId first, VertexId last, EdgeId id, std::uint64_t owner) {
        lines_.push_back({a,b,first,last,id,owner,std::min(a.x,b.x),std::max(a.x,b.x),0});
    };
    if (doc.automatic) {
        const auto& net = *doc.automatic->network;
        std::map<VertexId,unsigned> degree;
        for (auto e : net.edges) {
            line(net.vertices.at(e.a),net.vertices.at(e.b),e.a,e.b,e.id,0);
            ++degree[e.a];
            ++degree[e.b];
        }
        for (const auto& [id,p] : net.vertices) byX_.push_back({p,id,degree[id] >= 3,0});
        network_ = doc.automatic->network;
    } else {
        for (const auto& [id,w] : doc.walls) {
            line(w.a,w.b,0,0,id,0);
            byX_.push_back({w.a,0,false,id});
            byX_.push_back({w.b,0,false,id});
        }
        for (const auto& [id,r] : doc.regions) {
            if (r.contour.empty()) continue;
            auto last = r.contour.back();
            for (auto p : r.contour) {
                line(last,p,0,0,0,id);
                byX_.push_back({p,0,false,0,id});
                last = p;
            }
        }
    }
    byY_ = byX_;
    std::sort(byX_.begin(),byX_.end(),[](const Node& a,const Node& b) {
        return std::tie(a.point.x,a.point.y,a.id) < std::tie(b.point.x,b.point.y,b.id);
    });
    std::sort(byY_.begin(),byY_.end(),[](const Node& a,const Node& b) {
        return std::tie(a.point.y,a.point.x,a.id) < std::tie(b.point.y,b.point.x,b.id);
    });
    std::sort(lines_.begin(),lines_.end(),[](const Line& a,const Line& b) {
        return std::tie(a.low,a.id,a.owner) < std::tie(b.low,b.id,b.owner);
    });
    double right = -std::numeric_limits<double>::infinity();
    for (auto& e : lines_) e.prefix = right = std::max(right,e.high);
    revision_ = editor.revision();
    regions_ = editor.regionRevision();
    automatic_ = bool(doc.automatic);
    ++builds_;
}

Target SnapIndex::resolve(const WallEditor& editor,const GridSettings& g,const SnapRequest& request) {
    prepare(editor);
    const auto q = request.cursor;
    const auto r = request.radius;
    Target result{request.fallback,request.fallback};
    if (!request.pick && (g.absolute || (request.moving && g.relative))) result.kind = Capture::Lattice;
    const auto excluded = [&](VertexId id) {
        return id && request.moving && request.moving->vertices.count(id);
    };
    const auto ignored = [&](const Node& n) {
        return excluded(n.id) || (n.wall && n.wall == request.ignoreWall) ||
               (n.region && n.region == request.ignoreRegion);
    };
    const auto distance = [&](Point2D p) { return std::hypot(p.x-q.x,p.y-q.y); };
    const auto begin = [&](const auto& nodes, bool x) {
        return std::lower_bound(nodes.begin(),nodes.end(),(x ? q.x : q.y)-r,
            [x](const Node& node,double v) { return (x ? node.point.x : node.point.y) < v; });
    };
    double best = r;
    if (g.vertices || g.intersections) {
        for (auto i = begin(byX_,true); i != byX_.end() && i->point.x <= q.x+r; ++i) {
            const bool junction = i->junction && g.intersections;
            if ((!junction && !g.vertices) || ignored(*i)) continue;
            const auto d = distance(i->point);
            if (d > best || (d == best && result.vertex)) continue;
            best = d;
            result = {i->point,i->point,i->id,0,junction ? Capture::Intersection : Capture::Vertex};
        }
        if (result.kind == Capture::Vertex || result.kind == Capture::Intersection) return result;
    }

    // The automatic drawing already splits all crossings into junctions.
    // Legacy walls can still cross without sharing an endpoint.
    std::vector<const Line*> nearby;
    if (request.pick) best *= .75;
    auto e = std::lower_bound(lines_.begin(),lines_.end(),q.x-r,
        [](const Line& edge,double x) { return edge.prefix < x; });
    for (; e != lines_.end() && e->low <= q.x+r; ++e) {
        if (e->high < q.x-r || std::min(e->a.y,e->b.y) > q.y+r || std::max(e->a.y,e->b.y) < q.y-r ||
            excluded(e->first) || excluded(e->last) ||
            (request.ignoreWall && request.ignoreWall == e->id) ||
            (request.ignoreRegion && request.ignoreRegion == e->owner)) continue;
        if (automatic_ && request.hideOpen) {
            const auto& panels = editor.document().automatic->vertical->panels;
            const auto it = panels.find(e->id);
            if (it == panels.end() || (!it->second.active &&
                !authoring::doorAt(*editor.document().automatic,e->id))) continue;
        }
        if (!automatic_ && g.intersections) {
            for (const auto* other : nearby) {
                if (vortex::segmentContact(e->a,e->b,other->a,other->b) != vortex::SegmentContact::crossing) continue;
                const auto t = vortex::raySegmentDistance(other->a,other->b,e->a,
                    {e->b.x-e->a.x,e->b.y-e->a.y},1);
                if (!t) continue;
                const auto p = vortex::segmentPoint(e->a,e->b,*t);
                const auto d = distance(p);
                if (d <= r && (result.kind != Capture::Intersection || d < best)) {
                    best = d;
                    result = {p,p,0,0,Capture::Intersection,e->a,e->b};
                }
            }
            nearby.push_back(&*e);
            if (result.kind == Capture::Intersection) continue;
        }
        if (g.midpoints) {
            const auto p = vortex::segmentPoint(e->a,e->b,.5);
            const auto d = distance(p);
            if (d <= r && (result.kind != Capture::Midpoint || d < best)) {
                best = d;
                result = {p,p,0,e->id,Capture::Midpoint,e->a,e->b};
            }
        }
        if (!g.segments || result.kind == Capture::Midpoint) continue;
        const auto p = vortex::closestSegmentPoint(e->a,e->b,q);
        const auto d = distance(p);
        if (d > best || (d == best && result.edge && e->id >= result.edge)) continue;
        best = d;
        const auto onGrid = vortex::closestSegmentPoint(e->a,e->b,request.fallback);
        const bool same = onGrid.x == request.fallback.x && onGrid.y == request.fallback.y &&
                          distance(onGrid) <= r;
        result = {same ? onGrid : q,same ? onGrid : p,0,e->id,Capture::Segment,e->a,e->b};
    }
    if (result.kind == Capture::Midpoint || result.kind == Capture::Intersection ||
        result.kind == Capture::Segment || request.pick) return result;

    const auto align = [&](const auto& nodes,bool x) {
        auto& guide = x ? result.guideX : result.guideY;
        double nearest = r;
        const auto consider = [&](Point2D p) {
            const double d = std::abs(x ? p.x-q.x : p.y-q.y);
            if (d > nearest || (d == nearest && guide)) return;
            nearest = d;
            guide = p;
            (x ? result.display.x : result.display.y) = x ? p.x : p.y;
            result.kind = Capture::Aligned;
        };
        if (request.anchor) consider(*request.anchor);
        for (auto it = begin(nodes,x); it != nodes.end(); ++it) {
            if ((x ? it->point.x : it->point.y) > (x ? q.x : q.y)+r) break;
            if (!ignored(*it)) consider(it->point);
        }
    };
    if (g.vertical) align(byX_,true);
    if (g.horizontal) align(byY_,false);
    result.query = result.display;
    return result;
}
