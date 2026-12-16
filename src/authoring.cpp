#include "authoring.h"
#include "document.h"
#include "doors.h"

#include <set>

#include <vortex/core/geometry/contour.h>

#include <algorithm>
#include <new>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace authoring {
namespace {
using Index = std::size_t;
using Chain = std::vector<vortex::PlanarFragment>;

constexpr Finish finishes[]{Finish::Lower,Finish::Upper,Finish::Solid,Finish::BandLeft,Finish::BandRight};

Finish oriented(Finish kind, bool reversed) {
    if (reversed && kind == Finish::BandLeft) return Finish::BandRight;
    if (reversed && kind == Finish::BandRight) return Finish::BandLeft;
    return kind;
}

bool same(Point2D a, Point2D b) { return a.x == b.x && a.y == b.y; }

std::uint64_t take(std::uint64_t& next) {
    if (!next) throw Issue{Error::Exhausted};
    return next++;
}

Index findEdge(const Network& net, EdgeId id) {
    const auto it = std::find_if(net.edges.begin(), net.edges.end(), [id](Edge e) { return e.id == id; });
    if (it == net.edges.end()) throw Issue{Error::Reference, id};
    return static_cast<Index>(it - net.edges.begin());
}

bool contains(const Drawing& drawing, Selection pick) {
    const auto& net = *drawing.network;
    switch (pick.kind) {
    case Kind::None: return !pick.id;
    case Kind::Door: return drawing.doors.count(pick.id);
    case Kind::Vertex: return net.vertices.count(pick.id);
    case Kind::Face: return drawing.faces.count(pick.id);
    case Kind::Edge:
        return std::any_of(net.edges.begin(), net.edges.end(), [pick](Edge e) { return e.id == pick.id; });
    case Kind::Wall:
        for (const auto& entry : drawing.vertical->panels)
            if (entry.second.id == pick.id && entry.second.active) return true;
        return false;
    }
    return false;
}

}

// Canonical edges are sorted by their starting XY. A straight continuous
// stroke therefore arrives in order even when the user drew it backwards.
void buildSupports(const Network& net, Vertical& vertical) {
    auto& walls = vertical.supports;
    walls.clear();
    std::map<WallId, Wall*> last;
    for (const auto& edge : net.edges) {
        const auto it = vertical.panels.find(edge.id);
        if (it == vertical.panels.end() || !it->second.active) continue;
        const Panel& panel = it->second;
        auto& previous = last[panel.support];
        const auto a = net.vertices.at(edge.a), b = net.vertices.at(edge.b);
        if (previous && previous->material == panel.material && previous->right == panel.right && same(previous->b, a) &&
            vortex::contourSide(previous->a, a, b) == 0) {
            previous->b = b;
        } else {
            previous = &walls.emplace(panel.id, Wall{panel.id, a, b, panel.material,panel.right}).first->second;
        }
    }
}

namespace {
Anchor anchor(const Network& net, vortex::PlanarFragment use) {
    const auto& edge = net.edges.at(use.edge);
    return {edge.id, use.reversed ? edge.b : edge.a};
}

Anchor firstAnchor(const Network& net, Index face) {
    const auto& ring = net.topology.faces.at(face).outer;
    return anchor(net, *std::min_element(ring.begin(), ring.end(), [&](auto a, auto b) {
        return net.edges[a.edge].id < net.edges[b.edge].id;
    }));
}

Index left(const Network& net, vortex::PlanarFragment use) {
    const auto sides = net.topology.sides.at(use.edge);
    return use.reversed ? sides.right : sides.left;
}

void prepareRegions(Network& net, const vortex::PlanarSubdivision& graph,
                    const std::map<RegionId, Face>& cards, Index maxUses) {
    std::vector<Index> order;
    for (Index i = 1; i < net.faceIds.size(); ++i) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](Index a, Index b) { return net.faceIds[a] < net.faceIds[b]; });
    for (auto index : order) {
        const auto& card = cards.at(net.faceIds[index]);
        const auto& ring = net.topology.faces[index].outer;
        if (std::none_of(ring.begin(), ring.end(), [&](auto use) {
                const auto a = anchor(net, use);
                return a.edge == card.anchor.edge && a.from == card.anchor.from;
            })) throw Issue{Error::Reference, card.anchor.edge};
        net.published.push_back(net.faceIds[index]);
    }
    Issue issue{Error::Preparation};
    if (!net.regions.replaceFaces(graph, net.topology, order, &issue.preparation, maxUses))
        throw issue;
}

// All allocations and prospective identifiers belong to one candidate.
// Sources start with the previous atomic edges in their Core direction.
struct Build {
    const Drawing& old;
    Ids& ids;
    const Network& prior;
    Network& net;
    Vertical& vertical;
    std::map<RegionId, Face>& cards;
    vortex::PlanarSubdivision graph;
    std::vector<VertexId> vertices;
    std::vector<Index> sources; // Source -> prior edge, except for the appended stroke.
    std::vector<Chain> chains; // Prior edge -> directed new pieces.
    std::vector<vortex::PlanarContact> contacts;

    Build(const Drawing& previous, Ids& counters, Network& network, Vertical& panels, Drawing& next)
        : old(previous), ids(counters), prior(*old.network), net(network), vertical(panels),
          cards(next.faces), chains(prior.edges.size()) {}

    Edge joined{};
    Index discard = std::numeric_limits<Index>::max();

    void join(Join request) {
        std::vector<Index> incident;
        for (Index i = 0; i < prior.edges.size(); ++i) {
            const auto e = prior.edges[i];
            if (e.a == request.vertex || e.b == request.vertex) incident.push_back(i);
        }
        if (incident.size() != 2) throw Issue{Error::Ambiguous};
        if (request.keep == prior.edges[incident[1]].id) std::swap(incident[0],incident[1]);
        joined = prior.edges[incident[0]];
        discard = incident[1];
        const auto other = prior.edges[discard];
        if (request.keep && request.keep != joined.id) throw Issue{Error::Reference};
        const auto& panels = old.vertical->panels;
        auto a = panels.find(joined.id), b = panels.find(other.id);
        if ((a == panels.end()) != (b == panels.end())) throw Issue{Error::Ambiguous};
        const bool reversed = (joined.a == request.vertex) == (other.a == request.vertex);
        if (a != panels.end()) {
            if (a->second.active != b->second.active) throw Issue{Error::Ambiguous};
            if (!request.keep && (a->second.material != (reversed ? b->second.back() : b->second.material) ||
                a->second.back() != (reversed ? b->second.material : b->second.back())))
                throw Issue{Error::JoinFinish,0,joined.id,other.id};
        }
        for (auto finish : finishes) {
            const auto& overrides = old.vertical->overrides;
            auto l = overrides.find({joined.id,finish}), r = overrides.find({other.id,oriented(finish,reversed)});
            if (!request.keep && ((l == overrides.end()) != (r == overrides.end()) ||
                (l != overrides.end() && l->second != r->second)))
                throw Issue{Error::JoinFinish,0,joined.id,other.id};
        }
        const auto far = other.a == request.vertex ? other.b : other.a;
        if (joined.a == request.vertex) joined.a = far;
        else joined.b = far;
    }

    void normalize(const Operation& operation) {
        if (const auto* request = std::get_if<Join>(&operation)) join(*request);
        const auto* add = std::get_if<Add>(&operation);
        const auto* remove = std::get_if<Remove>(&operation);
        const auto* move = std::get_if<Move>(&operation);
        if (move && !prior.vertices.count(move->vertex)) throw Issue{Error::Reference};
        const auto* reshape = std::get_if<Reshape>(&operation);
        const auto* group = std::get_if<Translate>(&operation);
        if (group)
            for (auto id : group->vertices) if (!prior.vertices.count(id)) throw Issue{Error::Reference};
        const auto skip = remove ? findEdge(prior, remove->edge) : prior.edges.size();
        std::vector<Point2D> points;
        std::vector<vortex::IndexedSegment> segments;
        std::map<VertexId, Index> input;
        const auto endpoint = [&](VertexId id) {
            const auto entry = input.emplace(id, points.size());
            if (entry.second) {
                auto p = move && move->vertex == id ? move->point : prior.vertices.at(id);
                if (reshape && reshape->points.count(id)) p = reshape->points.at(id);
                if (group && group->vertices.count(id)) {
                    p.x += group->shift.x;
                    p.y += group->shift.y;
                }
                points.push_back(p);
            }
            return entry.first->second;
        };
        for (Index i = 0; i < prior.edges.size(); ++i) {
            if (i == skip || i == discard) continue;
            const auto edge = prior.edges[i].id == joined.id ? joined : prior.edges[i];
            sources.push_back(i);
            segments.push_back({endpoint(edge.a), endpoint(edge.b)});
        }
        const auto contact = [&](EdgeId edge, Point2D p) {
            contacts.push_back({findEdge(prior, edge), p});
        };
        if (const auto* split = std::get_if<Split>(&operation)) contact(split->edge, split->at);
        if (const auto* span = std::get_if<OpenSpan>(&operation)) {
            contact(span->edge, span->a);
            contact(span->edge, span->b);
        }
        Issue failure{Error::Geometry};
        const auto build = [&] {
            if (!vortex::buildPlanarSubdivision(points, segments, graph, &failure.subdivision, contacts))
                throw failure;
        };
        if (add) {
            // A rounded projection need not be exactly on the original line.
            // Node the target first, then attach to that very vertex.
            if (add->contactA) contact(add->contactA, add->a);
            if (add->contactB) contact(add->contactB, add->b);
            if (!contacts.empty()) {
                build();
                for (auto& entry : input) entry.second = graph.inputVertices.at(entry.second);
                points = graph.vertices;
                segments.clear();
                sources.clear();
                for (Index i = 0; i < graph.fragments.size(); ++i) {
                    for (auto piece : graph.fragments[i]) {
                        const auto& edge = graph.edges[piece.edge];
                        segments.push_back(piece.reversed ? vortex::IndexedSegment{edge.b, edge.a}
                                                          : vortex::IndexedSegment{edge.a, edge.b});
                        sources.push_back(i);
                    }
                }
                contacts.clear();
            }
            const auto end = [&](Point2D p, EdgeId edge, Index index) {
                if (edge) return graph.contactVertices.at(index);
                points.push_back(p);
                return points.size() - 1;
            };
            segments.push_back({end(add->a, add->contactA, 0), end(add->b, add->contactB, add->contactA ? 1 : 0)});
        }
        build();
        if ((group || reshape) && (graph.vertices.size() != prior.vertices.size() || graph.edges.size() != prior.edges.size()))
            throw Issue{Error::Ambiguous};
        if (std::holds_alternative<Split>(operation) && graph.vertices.size() != prior.vertices.size()+1)
            throw Issue{Error::Geometry};
        if (joined.id && (graph.vertices.size()+1 != prior.vertices.size() ||
                          graph.edges.size()+1 != prior.edges.size())) throw Issue{Error::Ambiguous};
        vertices.resize(graph.vertices.size());
        for (const auto& [id, point] : input) {
            auto& target = vertices.at(graph.inputVertices.at(point));
            if (target) throw Issue{Error::Ambiguous};
            target = id;
        }
        for (Index i = 0; i < vertices.size(); ++i) {
            if (!vertices[i]) vertices[i] = take(ids.vertex);
            net.vertices.emplace(vertices[i], graph.vertices[i]);
        }
        for (Index i = 0; i < sources.size(); ++i) {
            auto& chain = chains[sources[i]];
            const auto& pieces = graph.fragments[i];
            chain.insert(chain.end(), pieces.begin(), pieces.end());
        }
    }

    void fragments(const Operation& operation) {
        const auto* add = std::get_if<Add>(&operation);
        const auto* span = std::get_if<OpenSpan>(&operation);
        const auto cut = span ? findEdge(prior, span->edge) : prior.edges.size();
        Index begin = 0, end = 0;
        if (span) {
            const auto position = [&](Index vertex) {
                Index i = 0;
                for (auto piece : chains[cut]) {
                    const auto& edge = graph.edges[piece.edge];
                    if ((piece.reversed ? edge.b : edge.a) == vertex) return i;
                    ++i;
                }
                return i;
            };
            begin = position(graph.contactVertices.at(0));
            end = position(graph.contactVertices.at(1));
            if (begin == end) throw Issue{Error::Geometry, span->edge};
            if (begin > end) std::swap(begin, end);
        }
        net.edges.resize(graph.edges.size());
        for (Index i = 0; i < chains.size(); ++i) {
            const auto source = prior.edges[i].id == joined.id ? joined : prior.edges[i];
            VertexId start = source.a;
            for (Index j = 0; j < chains[i].size(); ++j) {
                const auto piece = chains[i][j];
                const auto& e = graph.edges[piece.edge];
                auto& edge = net.edges[piece.edge];
                if (edge.id || vertices[piece.reversed ? e.b : e.a] != start)
                    throw Issue{Error::Ambiguous, source.id};
                start = vertices[piece.reversed ? e.a : e.b];
                edge = {j ? take(ids.edge) : source.id, vertices[e.a], vertices[e.b], source.origin};
                for (auto finish : finishes) {
                    const auto item = old.vertical->overrides.find({source.id,finish});
                    if (item != old.vertical->overrides.end())
                        vertical.overrides.emplace(Trim{edge.id,oriented(finish,piece.reversed)},item->second);
                }
                const auto it = old.vertical->panels.find(source.id);
                if (it != old.vertical->panels.end()) {
                    auto panel = it->second;
                    if (piece.reversed) panel.assign(panel.back(),panel.material);
                    if (j) panel.id = take(ids.wall);
                    if (i == cut && j >= begin && j < end) panel.active = false;
                    vertical.panels.emplace(edge.id, panel);
                }
            }
            if (!chains[i].empty() && start != source.b) throw Issue{Error::Ambiguous, source.id};
        }
        if (!add) return;
        WallId support = 0;
        for (auto piece : graph.fragments.back()) {
            auto& edge = net.edges[piece.edge];
            if (edge.id) {
                const auto found = vertical.panels.find(edge.id);
                const bool present = found != vertical.panels.end() && found->second.active;
                if (present != bool(add->material) || (present && found->second.material != *add->material))
                    throw Issue{Error::Coincidence, edge.id};
                continue;
            }
            const auto& e = graph.edges[piece.edge];
            edge = {take(ids.edge), vertices[e.a], vertices[e.b]};
            if (add->material) {
                const auto id = take(ids.wall);
                if (!support) support = id;
                vertical.panels.emplace(edge.id, Panel{id, support, *add->material, true});
            }
        }
    }

    // Follow the first surviving piece from the anchor's own origin. If
    // removed, continue around the old outer boundary, skipping bridges.
    std::pair<Index, Anchor> follow(Index face, const std::vector<Index>& owners) const {
        const auto& ring = prior.topology.faces[face].outer;
        const auto saved = old.faces.at(prior.faceIds[face]).anchor;
        const auto it = std::find_if(ring.begin(), ring.end(), [&](auto use) {
            return prior.edges[use.edge].id == saved.edge;
        });
        if (it == ring.end()) throw Issue{Error::Reference, saved.edge};
        for (Index n = 0; n < ring.size(); ++n) {
            const auto use = ring[(static_cast<Index>(it - ring.begin()) + n) % ring.size()];
            const auto& pieces = chains[use.edge];
            for (Index j = 0; j < pieces.size(); ++j) {
                auto p = pieces[use.reversed ? pieces.size() - 1 - j : j];
                p.reversed ^= use.reversed;
                const auto child = left(net, p);
                if (child && owners[child] == face && left(net, {p.edge, !p.reversed}) != child)
                    return {child, anchor(net, p)};
            }
        }
        throw Issue{Error::Ambiguous, saved.edge};
    }

    void publishFace(Index face, RegionId id, Face card) {
        if (!face || net.faceIds.at(face) || !cards.emplace(id, card).second) throw Issue{Error::Ambiguous};
        net.faceIds[face] = id;
    }

    void refine() {
        std::vector<Index> parents;
        Issue issue{Error::Topology};
        if (!vortex::planarFaceParents(prior.topology, net.topology, chains, parents, &issue.topology))
            throw issue;
        for (Index i = 1; i < prior.faceIds.size(); ++i) {
            const auto [child, use] = follow(i, parents);
            const auto id = prior.faceIds[i];
            auto card = old.faces.at(id);
            card.anchor = use;
            publishFace(child, id, card);
        }
        for (Index i = 1; i < parents.size(); ++i) {
            if (net.faceIds[i]) continue;
            Face card{firstAnchor(net, i)};
            if (parents[i]) {
                const auto& parent = old.faces.at(prior.faceIds[parents[i]]);
                const auto anchor = card.anchor;
                card = parent;
                card.anchor = anchor;
            }
            publishFace(i, take(ids.face), card);
        }
    }

    void coarsen(const Remove& remove) {
        // Deleting one atom does not fuse collinear neighbors. Each surviving
        // coarse edge must still be a single original, directed fine edge.
        std::vector<Chain> inverse(net.edges.size());
        for (Index i = 0; i < chains.size(); ++i) {
            if (chains[i].empty()) continue;
            if (chains[i].size() != 1) throw Issue{Error::Ambiguous, prior.edges[i].id};
            auto p = chains[i].front();
            inverse[p.edge].push_back({i, p.reversed});
        }
        std::vector<Index> owners;
        Issue issue{Error::Topology};
        if (!vortex::planarFaceParents(net.topology, prior.topology, inverse, owners, &issue.topology))
            throw issue;
        std::vector<std::vector<RegionId>> groups(net.faceIds.size());
        for (Index i = 1; i < owners.size(); ++i)
            if (owners[i]) groups[owners[i]].push_back(prior.faceIds[i]);
        bool merged = false;
        for (Index i = 1; i < groups.size(); ++i) {
            auto& group = groups[i];
            if (group.empty() || group.size() > 2) throw Issue{Error::Ambiguous};
            std::sort(group.begin(), group.end());
            auto card = old.faces.at(group.front());
            if (group.size() == 2) {
                merged = true;
                const auto& other = old.faces.at(group.back());
                const auto valid = [&](RegionId id) { return !id || id == group.front() || id == group.back(); };
                if (!valid(remove.floorFrom) || !valid(remove.ceilingFrom)) throw Issue{Error::Reference};
                Issue conflict{Error::Merge, remove.edge, group.front(), group.back()};
                conflict.floorConflict = !remove.floorFrom && (!(card.floor == other.floor) ||
                    card.space.floor != other.space.floor || card.space.solid != other.space.solid ||
                    card.lower != other.lower || card.sides != other.sides);
                conflict.ceilingConflict = !remove.ceilingFrom && (!(card.ceiling == other.ceiling) ||
                    card.space.ceiling != other.space.ceiling || card.upper != other.upper);
                if (conflict.floorConflict || conflict.ceilingConflict) throw conflict;
                if (remove.floorFrom) {
                    const auto& donor = old.faces.at(remove.floorFrom);
                    card.floor = donor.floor;
                    card.space.floor = donor.space.floor;
                    card.space.solid = donor.space.solid;
                    card.lower = donor.lower;
                    card.sides = donor.sides;
                }
                if (remove.ceilingFrom) {
                    const auto& donor = old.faces.at(remove.ceilingFrom);
                    card.ceiling = donor.ceiling;
                    card.space.ceiling = donor.space.ceiling;
                    card.upper = donor.upper;
                }
                if (!card.space.valid()) throw Issue{Error::Geometry};
            }
            const auto& ring = net.topology.faces[i].outer;
            const auto found = std::find_if(ring.begin(), ring.end(), [&](auto use) {
                return net.edges[use.edge].id == card.anchor.edge;
            });
            card.anchor = found == ring.end() ? firstAnchor(net, i) : anchor(net, *found);
            publishFace(i, group.front(), card);
        }
        if (!merged && (remove.floorFrom || remove.ceilingFrom)) throw Issue{Error::Reference};
    }

    // A deformation is not a refinement. Match complete surviving outer
    // cycles, including reversal. Reject simultaneous rewiring without proof.
    void deform() {
        if (net.faceIds.size() != prior.faceIds.size()) throw Issue{Error::Ambiguous};
        for (Index i = 1; i < prior.faceIds.size(); ++i) {
            const auto id = prior.faceIds[i];
            auto card = old.faces.at(id);
            Chain cycle;
            Index start = 0;
            for (auto use : prior.topology.faces[i].outer) {
                if (prior.edges[use.edge].id == card.anchor.edge) start = cycle.size();
                const auto& parts = chains[use.edge];
                for (Index j = 0; j < parts.size(); ++j) {
                    auto p = parts[use.reversed ? parts.size() - 1 - j : j];
                    p.reversed ^= use.reversed;
                    cycle.push_back(p);
                }
            }
            if (cycle.empty()) throw Issue{Error::Ambiguous};
            start %= cycle.size();
            for (bool reverse : {false,true}) {
                const auto first = cycle[start];
                const auto candidate = left(net, {first.edge, first.reversed != reverse});
                if (!candidate || net.faceIds[candidate]) continue;
                const auto& ring = net.topology.faces[candidate].outer;
                if (ring.size() != cycle.size()) continue;
                const auto found = std::find_if(ring.begin(), ring.end(),
                    [&](auto p) { return p.edge == first.edge; });
                if (found == ring.end()) continue;
                bool match = true;
                for (Index j = 0; j < ring.size(); ++j) {
                    const auto a = ring[(static_cast<Index>(found - ring.begin()) + j) % ring.size()];
                    const auto b = cycle[(start + (reverse ? cycle.size() - j : j)) % cycle.size()];
                    if (a.edge != b.edge || (a.reversed != b.reversed) != reverse) match = false;
                }
                if (!match) continue;
                card.anchor = anchor(net, *found);
                publishFace(candidate, id, card);
                break;
            }
            if (!cards.count(id)) throw Issue{Error::Ambiguous, card.anchor.edge, id};
        }
        // A whole loop can turn inside out even when a particular atom's
        // endpoints stay put. Bind the saved finishes to the surviving rooms.
        for (Index i = 0; i < chains.size(); ++i) {
            const auto before = prior.topology.sides[i];
            if (before.left == before.right) continue;
            for (auto part : chains[i]) {
                const auto after = net.topology.sides[part.edge];
                const auto l = prior.faceIds[part.reversed ? before.right : before.left];
                const auto r = prior.faceIds[part.reversed ? before.left : before.right];
                if (l != net.faceIds[after.right] || r != net.faceIds[after.left]) continue;
                auto it = vertical.panels.find(net.edges[part.edge].id);
                if (it != vertical.panels.end()) it->second.assign(it->second.back(),it->second.material);
            }
        }
    }

    EdgeId remapDoors(Drawing& drawing,const Add* add) const {
        if (!drawing.doors.empty()) {
            std::map<EdgeId,Index> byId;
            for (Index i = 0; i < prior.edges.size(); ++i) byId.emplace(prior.edges[i].id,i);
            for (auto& [id,door] : drawing.doors) {
                std::vector<EdgeId> pieces;
                for (auto key : door.edges) {
                    const auto& chain = chains.at(byId.at(key));
                    if (chain.empty()) throw Issue{Error::Reference,key};
                    for (auto piece : chain) pieces.push_back(net.edges.at(piece.edge).id);
                }
                door.edges = std::move(pieces);
                door.spec.frame = {net.vertices.at(door.a),net.vertices.at(door.b)};
            }
        }
        if (!add || !add->door) return 0;
        auto door = *add->door;
        door.edges.clear();
        for (auto fragment : graph.fragments.back()) {
            const auto e = net.edges.at(fragment.edge);
            if (std::any_of(prior.edges.begin(),prior.edges.end(),[&](Edge previous){ return previous.id == e.id; }) || !vertical.panels.count(e.id)) throw Issue{Error::Coincidence,e.id};
            if (door.edges.empty()) door.a = fragment.reversed ? e.b : e.a;
            door.b = fragment.reversed ? e.a : e.b;
            door.edges.push_back(e.id);
            vertical.panels.at(e.id).active = false;
        }
        if (door.edges.empty()) throw Issue{Error::Geometry};
        door.spec.frame = {net.vertices.at(door.a),net.vertices.at(door.b)};
        const auto id = door.edges.front();
        drawing.doors.emplace(id,std::move(door));
        return id;
    }

    void prepare(const Operation& operation, Index maxUses) {
        Issue issue{Error::Topology};
        if (!vortex::extractPlanarFaces(graph, net.topology, &issue.topology)) throw issue;
        net.faceIds.resize(net.topology.faces.size());
        if (const auto* remove = std::get_if<Remove>(&operation)) coarsen(*remove);
        else if (joined.id || std::holds_alternative<Reshape>(operation) || std::holds_alternative<Move>(operation) || std::holds_alternative<Translate>(operation)) deform();
        else refine();

        prepareRegions(net, graph, cards, maxUses);
    }
};
} // namespace

bool Drawing::operator==(const Drawing& other) const {
    // Core order is canonical for a given geometry. Prepared data and
    // alternative anchors on the same face do not participate in Dirty.
    if (doors != other.doors) return false;
    if (network != other.network) {
        const auto& a = *network;
        const auto& b = *other.network;
        if (a.faceIds != b.faceIds ||
            !std::equal(a.vertices.begin(), a.vertices.end(), b.vertices.begin(), b.vertices.end(),
                [](const auto& x, const auto& y) { return x.first == y.first && same(x.second, y.second); }) ||
            !std::equal(a.edges.begin(), a.edges.end(), b.edges.begin(), b.edges.end(),
                [](Edge x, Edge y) { return std::tie(x.id,x.a,x.b,x.origin) == std::tie(y.id,y.a,y.b,y.origin); })) return false;
    }
    const auto& a = vertical->panels;
    const auto& b = other.vertical->panels;
    if (vertical != other.vertical && vertical->overrides != other.vertical->overrides) return false;
    return (vertical == other.vertical || std::equal(a.begin(), a.end(), b.begin(), b.end(),
        [](const auto& x, const auto& y) {
            const auto& p = x.second;
            const auto& q = y.second;
            return std::tie(x.first,p.id,p.support,p.material,p.active,p.right) ==
                   std::tie(y.first,q.id,q.support,q.material,q.active,q.right);
        })) && std::equal(faces.begin(), faces.end(), other.faces.begin(), other.faces.end(),
        [](const auto& x, const auto& y) {
            return x.first == y.first && x.second.floor == y.second.floor && x.second.ceiling == y.second.ceiling &&
                x.second.space == y.second.space && x.second.lower == y.second.lower &&
                x.second.upper == y.second.upper && x.second.sides == y.second.sides;
        });
}
} // namespace authoring

void WallEditor::startAutomatic() {
    auto drawing = std::make_shared<authoring::Drawing>();
    reset();
    document_.automatic = savedDrawing_ = std::move(drawing);
}

bool WallEditor::pick(authoring::Selection selection) {
    if (!document_.automatic || !authoring::contains(*document_.automatic, selection)) return false;
    select(0);
    picked_ = selection;
    return true;
}

bool WallEditor::author(const authoring::Operation& operation, authoring::Issue* issue, std::size_t maxUses) {
    using namespace authoring;
    if (issue) *issue = {};
    const auto& current = document_.automatic;
    try {
        if (!current) throw Issue{Error::Inactive};
        const auto* translation = std::get_if<Translate>(&operation);
        std::vector<SpriteChange> objects;
        if (translation) {
            for (auto id : translation->sprites) {
                const auto& original = document_.sprites.at(id);
                auto moved = original;
                moved.position.x += translation->shift.x;
                moved.position.y += translation->shift.y;
                if (!moved.valid(document_.spriteResources)) throw Issue{Error::Geometry};
                if (!(original == moved)) objects.push_back({original,moved});
            }
            if (translation->vertices.empty())
                return objects.empty() || record(DrawingChange{current,current,picked_,picked_,std::move(objects),spriteSelection_});
        }
        auto counters = document_.next;
        auto next = std::make_shared<Drawing>(Drawing{current->network, current->vertical, {}});
        next->doors = current->doors;
        EdgeId newDoor = 0;
        if (const auto* edit = std::get_if<EditDoor>(&operation)) {
            next->faces = current->faces;
            const auto old = current->doors.find(edit->id);
            if (edit->value) {
                const auto& door = *edit->value;
                if (door.edges.empty() || (old == current->doors.end() && door.edges.front() != edit->id)) throw Issue{Error::Reference};
                if (old == current->doors.end()) {
                    auto vertical = std::make_shared<Vertical>(*current->vertical);
                    setDoorPanels(*next,*vertical,door,false);
                    buildSupports(*current->network,*vertical);
                    next->vertical = std::move(vertical);
                }
                next->doors[edit->id] = door;
                newDoor = edit->id;
            } else {
                if (old == current->doors.end()) throw Issue{Error::Reference};
                if (edit->wall) {
                    auto vertical = std::make_shared<Vertical>(*current->vertical);
                    setDoorPanels(*next,*vertical,old->second,true);
                    buildSupports(*current->network,*vertical);
                    next->vertical = std::move(vertical);
                }
                next->doors.erase(edit->id);
            }
        } else if (const auto* paint = std::get_if<Paint>(&operation)) {
            if (!paint->floor.valid(document_.materials) || !paint->ceiling.valid(document_.materials))
                throw Issue{Error::Material};
            next->faces = current->faces;
            auto& card = next->faces.at(paint->face);
            card.floor = paint->floor;
            card.ceiling = paint->ceiling;
        } else if (const auto* space = std::get_if<SetSpace>(&operation)) {
            if (!space->space.valid()) throw Issue{Error::Geometry};
            next->faces = current->faces;
            next->faces.at(space->face).space = space->space;
        } else if (const auto* trim = std::get_if<PaintTrim>(&operation)) {
            next->faces = current->faces;
            if (trim->edge) findEdge(*current->network,trim->edge);
            paintTrim(*next,*trim);
        } else if (std::holds_alternative<PaintWalls>(operation) || std::holds_alternative<PaintSide>(operation)) {
            auto vertical = std::make_shared<Vertical>();
            vertical->panels = current->vertical->panels;
            vertical->overrides = current->vertical->overrides;
            paintPanels(*current,*vertical,operation);
            buildSupports(*current->network,*vertical);
            next->vertical = std::move(vertical);
            next->faces = current->faces;
        } else if (const auto* group = std::get_if<SetPanels>(&operation)) {
            auto vertical = std::make_shared<Vertical>(*current->vertical);
            for (auto id : group->edges) vertical->panels.at(id).active = group->active;
            buildSupports(*current->network,*vertical);
            next->vertical = std::move(vertical);
            next->faces = current->faces;
        } else if (const auto* removal = std::get_if<ErasePanel>(&operation)) {
            auto vertical = std::make_shared<Vertical>(*current->vertical);
            if (!vertical->panels.erase(removal->edge)) throw Issue{Error::Reference};
            buildSupports(*current->network,*vertical);
            next->vertical = std::move(vertical);
            next->faces = current->faces;
        } else if (const auto* wall = std::get_if<SetWall>(&operation)) {
            findEdge(*current->network, wall->edge);
            auto vertical = std::make_shared<Vertical>();
            vertical->panels = current->vertical->panels;
            vertical->overrides = current->vertical->overrides;
            auto& panel = vertical->panels[wall->edge];
            if (!panel.id) {
                if (!wall->active) return true;
                panel.id = panel.support = take(counters.wall);
            }
            panel.active = wall->active;
            if (wall->material) panel.assign(*wall->material,*wall->material);
            buildSupports(*current->network, *vertical);
            next->vertical = std::move(vertical);
            next->faces = current->faces;
        } else {
            auto network = std::make_shared<Network>();
            auto vertical = std::make_shared<Vertical>();
            Build candidate(*current, counters, *network, *vertical, *next);
            candidate.normalize(operation);
            candidate.fragments(operation);
            candidate.prepare(operation, maxUses);
            newDoor = candidate.remapDoors(*next,std::get_if<Add>(&operation));
            buildSupports(*network, *vertical);
            next->network = std::move(network);
            next->vertical = std::move(vertical);
        }
        validateDoors(*next);
        if (objects.empty() && *next == *current) return true;
        auto pickAfter = contains(*next, picked_) ? picked_ : Selection{};
        if (newDoor) pickAfter = {Kind::Door,newDoor};
        if (std::holds_alternative<Split>(operation))
            pickAfter = {Kind::Vertex,document_.next.vertex};
        if (!record(DrawingChange{current,next,picked_,pickAfter,std::move(objects),
                                  translation ? spriteSelection_ : 0})) return false;
        document_.next = counters;
        return true;
    } catch (const Issue& error) {
        if (issue) *issue = error;
    } catch (const std::out_of_range&) {
        if (issue) *issue = {Error::Reference};
    } catch (const std::length_error&) {
        if (issue) *issue = {Error::Exhausted};
    } catch (const std::bad_alloc&) {
        if (issue) *issue = {Error::Allocation};
    }
    return false;
}

void finishDrawing(LevelDocument& level, authoring::Network&& net, authoring::Vertical&& vertical,
                          std::map<RegionId, authoring::Face>&& faces, const vortex::PlanarSubdivision& graph) {
    using namespace authoring;
    try {
        prepareRegions(net, graph, faces, std::numeric_limits<Index>::max());
    } catch (const Issue&) {
        throw std::runtime_error("Invalid directed outer anchor or unrepresentable face.");
    }
    buildSupports(net, vertical);
    level.automatic = std::make_shared<Drawing>(Drawing{std::make_shared<Network>(std::move(net)),
        std::make_shared<Vertical>(std::move(vertical)), std::move(faces)});
}

void restoreDrawing(LevelDocument& level, authoring::Network net, authoring::Vertical vertical,
                    std::map<RegionId, authoring::Face> faces) {
    using namespace authoring;
    const auto& next = level.next;
    const auto check = [](std::uint64_t id, std::uint64_t limit) {
        if (!id || (limit && id >= limit)) throw std::runtime_error("ID outside its recorded allocation range.");
    };
    if (!level.sprites.empty()) check(level.sprites.rbegin()->first, level.nextSprite);
    std::map<VertexId, Index> input;
    std::vector<Point2D> points;
    const auto endpoint = [&](VertexId id) {
        const auto vertex = net.vertices.find(id);
        if (vertex == net.vertices.end()) throw std::runtime_error("Missing edge endpoint.");
        const auto entry = input.emplace(id, points.size());
        if (entry.second) points.push_back(vertex->second);
        return entry.first->second;
    };
    std::vector<vortex::IndexedSegment> segments;
    std::set<EdgeId> ids;
    for (auto edge : net.edges) {
        check(edge.id, next.edge);
        if (!ids.insert(edge.id).second) throw std::runtime_error("Duplicate edge ID.");
        segments.push_back({endpoint(edge.a), endpoint(edge.b)});
    }
    if (!net.vertices.empty()) check(net.vertices.rbegin()->first, next.vertex);
    std::map<WallId, WallId> supports;
    for (auto [edge, panel] : vertical.panels) {
        check(panel.id, next.wall);
        check(panel.support, next.wall);
        if (!ids.count(edge) || !supports.emplace(panel.id, panel.support).second)
            throw std::runtime_error("Invalid panel reference or duplicate wall ID.");
    }
    for (auto [id, support] : supports) {
        const auto source = supports.find(support);
        if (source != supports.end() && source->second != support)
            throw std::runtime_error("Conflicting wall provenance.");
    }

    vortex::PlanarSubdivision graph;
    if (input.size() != net.vertices.size() ||
        !vortex::buildPlanarSubdivision(points, segments, graph) ||
        graph.vertices.size() != points.size() || graph.edges.size() != segments.size())
        throw std::runtime_error("Expected a complete, normalized drawing.");
    std::vector<Edge> ordered(graph.edges.size());
    std::map<EdgeId, Index> indices;
    for (Index i = 0; i < graph.fragments.size(); ++i) {
        const auto& chain = graph.fragments[i];
        if (chain.size() != 1 || chain.front().reversed || ordered[chain.front().edge].id)
            throw std::runtime_error("Expected unique atomic edges in canonical direction.");
        ordered[chain.front().edge] = net.edges[i];
        indices.emplace(net.edges[i].id, chain.front().edge);
    }
    net.edges.swap(ordered);
    if (!vortex::extractPlanarFaces(graph, net.topology) || net.topology.faces.size() != faces.size() + 1)
        throw std::runtime_error("Expected one card per bounded face.");
    net.faceIds.resize(net.topology.faces.size());
    for (const auto& [id, card] : faces) {
        check(id, next.face);
        if (!card.space.valid()) throw std::runtime_error("Invalid region heights.");
        if (!card.floor.valid(level.materials) || !card.ceiling.valid(level.materials))
            throw std::runtime_error("Missing face material.");
        const auto it = indices.find(card.anchor.edge);
        if (it == indices.end()) throw std::runtime_error("Missing anchor edge.");
        const auto edge = net.edges[it->second];
        const auto face = left(net, {it->second, card.anchor.from == edge.b});
        if (!face || net.faceIds[face]) throw std::runtime_error("Exterior or duplicate face anchor.");
        net.faceIds[face] = id;
    }
    finishDrawing(level, std::move(net), std::move(vertical), std::move(faces), graph);
}

// First certify the legacy regions alone. A complete legacy contour must match
// exactly one outer boundary. Core then supplies the parent of each finer face.
LevelDocument migrateDocument(const LevelDocument& legacy) {
    using namespace authoring;
    if (legacy.automatic) throw std::runtime_error("Already automatic.");
    validateRegions(legacy);
    std::vector<Point2D> points;
    std::vector<vortex::IndexedSegment> segments;
    for (const auto& entry : legacy.regions) {
        const auto start = points.size();
        for (auto point : entry.second.contour) {
            segments.push_back({points.size(), points.size()+1});
            points.push_back(point);
        }
        segments.back().b = start;
    }
    vortex::PlanarSubdivision coarse;
    vortex::PlanarFaces original;
    if (!vortex::buildPlanarSubdivision(points, segments, coarse) ||
        !vortex::extractPlanarFaces(coarse, original))
        throw std::runtime_error("Cannot certify the historical boundaries.");
    std::map<std::set<Index>, Index> rings;
    for (Index i = 1; i < original.faces.size(); ++i) {
        std::set<Index> ring;
        for (auto use : original.faces[i].outer) ring.insert(use.edge);
        rings.emplace(std::move(ring), i);
    }
    Index source = 0;
    std::vector<RegionId> owners(original.faces.size());
    for (const auto& [id, region] : legacy.regions) {
        std::set<Index> ring;
        for (Index i = 0; i < region.contour.size(); ++i)
            for (auto piece : coarse.fragments.at(source++)) ring.insert(piece.edge);
        const auto it = rings.find(ring);
        if (it == rings.end() || owners[it->second]) throw std::runtime_error("Ambiguous historical contour.");
        owners[it->second] = id;
    }

    points = coarse.vertices;
    segments.clear();
    for (const auto& e : coarse.edges) segments.push_back({e.a,e.b});
    for (const auto& entry : legacy.walls) {
        segments.push_back({points.size(), points.size()+1});
        points.push_back(entry.second.a);
        points.push_back(entry.second.b);
    }
    vortex::PlanarSubdivision graph;
    Network net;
    if (!vortex::buildPlanarSubdivision(points, segments, graph) || !vortex::extractPlanarFaces(graph, net.topology))
        throw std::runtime_error("Cannot normalize the historical walls.");
    std::vector<Index> parents;
    if (!vortex::planarFaceParents(original, net.topology,
            std::vector<Chain>(graph.fragments.begin(), graph.fragments.begin()+coarse.edges.size()), parents))
        throw std::runtime_error("Cannot certify material inheritance.");

    LevelDocument result = legacy;
    result.walls.clear();
    result.regions.clear();
    result.planes.mode = SurfaceMode::Regions;
    auto& next = result.next;
    if (!legacy.walls.empty()) next.wall = legacy.walls.rbegin()->first + 1;
    if (!legacy.regions.empty()) next.face = legacy.regions.rbegin()->first + 1;
    if (!legacy.sprites.empty()) result.nextSprite = legacy.sprites.rbegin()->first + 1;
    for (auto p : graph.vertices) net.vertices.emplace(next.vertex++, p);
    for (const auto& e : graph.edges) net.edges.push_back({next.edge++, e.a+1, e.b+1});
    const auto allocate = [](std::uint64_t& counter) {
        if (!counter) throw std::runtime_error("Migration would exhaust the available IDs.");
        return counter++;
    };
    Vertical vertical;
    source = coarse.edges.size();
    for (const auto& [id, wall] : legacy.walls) {
        bool first = true;
        for (auto use : graph.fragments.at(source++)) {
            const Panel panel{first ? id : allocate(next.wall), id, wall.material, true};
            if (!vertical.panels.emplace(net.edges[use.edge].id, panel).second)
                throw std::runtime_error("Overlapping walls. Resolve duplicate physical spans before migration.");
            first = false;
        }
    }
    net.faceIds.resize(parents.size());
    std::map<RegionId, Face> cards;
    for (Index i = 1; i < parents.size(); ++i) {
        const auto parent = owners.at(parents[i]);
        Face card{firstAnchor(net,i)};
        if (parent) {
            const auto& region = legacy.regions.at(parent);
            card.floor = region.floor;
            card.ceiling = region.ceiling;
        } else if (legacy.planes.mode == SurfaceMode::Global) {
            card.floor = legacy.planes.floor;
            card.ceiling = legacy.planes.ceiling;
        }
        const auto id = parent && !cards.count(parent) ? parent : allocate(next.face);
        net.faceIds[i] = id;
        cards.emplace(id, card);
    }
    for (const auto& entry : legacy.regions)
        if (!cards.count(entry.first)) throw std::runtime_error("Migration would drop a region.");
    finishDrawing(result, std::move(net), std::move(vertical), std::move(cards), graph);
    return result;
}
