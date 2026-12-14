#include "walls.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace {
bool samePoint(Point2D a, Point2D b) {
    return a.x == b.x && a.y == b.y;
}

bool sameContour(const Region& a, const Region& b) {
    return std::equal(a.contour.begin(), a.contour.end(), b.contour.begin(), b.contour.end(), samePoint);
}

std::string describe(const vortex::planes::RegionIssue& issue, const std::vector<RegionId>& ids) {
    using Error = vortex::planes::RegionError;
    auto location = [&](auto region, auto edge) {
        std::string text;
        if (region) text = "Region #" + std::to_string(ids.at(*region));
        if (edge) text += " edge " + std::to_string(*edge + 1);
        return text;
    };
    auto text = location(issue.region, issue.edge);
    if (issue.otherRegion) text += " and " + location(issue.otherRegion, issue.otherEdge);
    switch (issue.reason) {
    case Error::nonFinite: return text + ". Use finite coordinates.";
    case Error::numericRange: return text + ". Coordinate outside the supported range.";
    case Error::degenerate: return text + ". Use at least three distinct points with area and no backtracking.";
    case Error::selfContact: return text + ". The contour crosses or touches itself.";
    case Error::partialEdge: return text + ". Split both sides at every junction.";
    case Error::overlap: return text + ". Regions cannot overlap, nest or coincide.";
    default: return text + ". Invalid contour.";
    }
}

using Candidates = std::map<RegionId, const Region*>;

Candidates candidates(const Regions& regions) {
    Candidates result;
    for (const auto& [id, region] : regions) result.emplace_hint(result.end(), id, &region);
    return result;
}

bool prepare(const Candidates& entries, const Materials& materials, vortex::planes::RegionSet& geometry,
             std::vector<RegionId>& ids, std::string& error) {
    std::vector<vortex::planes::Contour> contours;
    std::vector<RegionId> order;
    contours.reserve(entries.size());
    order.reserve(entries.size());
    for (const auto& [id, region] : entries) {
        if (!id || !region->validMaterials(materials)) {
            error = "Region #" + std::to_string(id) + ". Use a positive ID and existing materials.";
            return false;
        }
        order.push_back(id);
        contours.push_back(region->contour);
    }
    vortex::planes::RegionIssue issue;
    if (!geometry.replace(contours, &issue)) {
        error = describe(issue, order);
        return false;
    }
    ids.swap(order);
    return true;
}
} // namespace

bool Region::operator==(const Region& other) const {
    return floor == other.floor && ceiling == other.ceiling && sameContour(*this, other);
}

void validateRegions(const LevelDocument& level) {
    vortex::planes::RegionSet geometry;
    std::vector<RegionId> ids;
    std::string error;
    if (!prepare(candidates(level.regions), level.materials, geometry, ids, error))
        throw std::runtime_error(error);
}

bool WallEditor::prepareRegions(const RegionChange& edits, bool forward) {
    // Surface edits keep the exact prepared snapshot, including boundary ownership.
    if (edits.size() == 1 && edits.front().before && edits.front().after &&
        sameContour(*edits.front().before, *edits.front().after)) {
        const auto& region = *(forward ? edits.front().after : edits.front().before);
        if (region.validMaterials(document_.materials)) return true;
        regionError_ = "Select existing materials.";
        return false;
    }
    auto entries = candidates(document_.regions);
    for (const auto& edit : edits) {
        const auto& value = forward ? edit.after : edit.before;
        if (value) entries[edit.id] = &*value;
        else entries.erase(edit.id);
    }
    if (!prepare(entries, document_.materials, regionSet_, regionIds_, regionError_)) return false;
    ++regionRevision_;
    return true;
}

RegionId WallEditor::regionAt(Point2D world) const {
    const auto index = regionSet().locate(world);
    if (document_.automatic) return index ? document_.automatic->network->published[*index] : 0;
    return index ? regionIds_[*index] : 0;
}

void WallEditor::selectRegion(RegionId id) {
    select(0);
    if (document_.regions.count(id)) regionSelection_ = id;
}

bool WallEditor::createRegion(vortex::planes::Contour contour) {
    if (document_.automatic) return false;
    while (!nextRegion_ || document_.regions.count(nextRegion_)) ++nextRegion_;
    commit();
    if (!record(RegionChange{{nextRegion_, std::nullopt, Region{std::move(contour)}}})) return false;
    ++nextRegion_;
    return true;
}

bool WallEditor::editRegion(Region candidate) {
    if (!regionSelection_) return false;
    const auto& current = document_.regions.at(regionSelection_);
    clearRegionError();
    return candidate == current || record(RegionChange{{regionSelection_, current, std::move(candidate)}});
}

bool WallEditor::splitEdge(std::size_t edge) {
    if (!regionSelection_) return false;
    const auto& regions = document_.regions;
    const auto& ring = regions.at(regionSelection_).contour;
    if (edge >= ring.size()) return false;
    const auto a = ring[edge], b = ring[(edge + 1) % ring.size()];
    const Point2D middle{(a.x + b.x) / 2, (a.y + b.y) / 2};
    RegionChange edits;
    auto split = [&](RegionId id, std::size_t index) {
        const auto& region = regions.at(id);
        auto next = region;
        next.contour.insert(next.contour.begin() + index + 1, middle);
        edits.push_back({id, region, std::move(next)});
    };
    split(regionSelection_, edge);
    // Only whole edges can be shared in a validated set. Copy one midpoint verbatim.
    for (const auto& [id, region] : regions) {
        if (id == regionSelection_) continue;
        const auto& points = region.contour;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto p = points[i], q = points[(i + 1) % points.size()];
            if ((samePoint(p, a) && samePoint(q, b)) || (samePoint(p, b) && samePoint(q, a))) {
                split(id, i);
                return record(std::move(edits));
            }
        }
    }
    return record(std::move(edits));
}

bool WallEditor::removeVertex(std::size_t index) {
    if (!regionSelection_) return false;
    auto next = document_.regions.at(regionSelection_);
    if (index >= next.contour.size()) return false;
    next.contour.erase(next.contour.begin() + index);
    return editRegion(std::move(next));
}
