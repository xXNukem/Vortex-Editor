#pragma once

#include "materials.h"

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <variant>

struct Point2D { double x, y; };
using WallId = std::uint64_t;

struct Wall {
    WallId id;
    Point2D a, b;
    std::uint16_t material = 0;

    double length() const;
    bool valid() const;
    bool operator==(const Wall& other) const;
};

struct PlaneSurface {
    std::optional<std::uint16_t> material;
    vortex::Rgb color{}; // Solid color when no material is selected.

    bool operator==(const PlaneSurface& other) const;
};

struct LevelPlanes {
    PlaneSurface floor{{}, {69, 74, 79}};
    PlaneSurface ceiling{{}, {41, 52, 69}};
    double repeat = 64; // Shared world-space period in Vortex's SceneStyle.

    bool valid(const Materials& materials) const;
    bool operator==(const LevelPlanes& other) const;
};

struct LevelDocument {
    static constexpr unsigned version = 3;
    std::map<WallId, Wall> walls;
    Materials materials;
    LevelPlanes planes;
};

// Only committed walls are stored in the map. A drag or input field previews
// one replacement until release/validation, regardless of the number of frames.
class WallEditor {
public:
    const LevelDocument& document() const { return document_; }
    const auto& walls() const { return document_.walls; }
    void reset(LevelDocument document = {});
    // Transient invalidation counters for consumers of committed geometry.
    std::uint64_t revision() const { return revision_; }
    std::uint64_t resetRevision() const { return resetRevision_; }
    std::uint64_t materialRevision() const { return materialRevision_; }
    void markSaved() { originals_.clear(); originalMaterials_.clear(); savedPlanes_ = document_.planes; }
    bool dirty() const {
        return !originals_.empty() || !originalMaterials_.empty() || !(document_.planes == savedPlanes_);
    }
    bool setPlanes(const LevelPlanes& planes);
    std::optional<std::uint16_t> activeMaterial;
    void importTexture(const std::filesystem::path& path, std::optional<std::uint16_t> replace = {});
    const Wall* selected() const;
    const Wall* current() const { return draft_ ? &*draft_ : selected(); }
    void select(WallId id);
    bool create(Point2D a, Point2D b);
    bool preview(Point2D a, Point2D b, std::optional<std::uint16_t> material = {});
    void cancel() { draft_.reset(); }
    void commit();
    void eraseSelected();

    bool canUndo() const { return cursor_ > 0; }
    bool canRedo() const { return cursor_ < history_.size(); }
    void undo();
    void redo();

private:
    struct WallChange { std::optional<Wall> before, after; };
    struct MaterialChange {
        std::uint16_t id;
        std::optional<Material> before;
        Material after;
    };
    struct PlaneChange { LevelPlanes before, after; };
    using Change = std::variant<WallChange, MaterialChange, PlaneChange>;
    void record(Change change);
    void apply(const Change& change, bool forward);

    LevelDocument document_;
    std::uint64_t revision_ = 0, resetRevision_ = 0, materialRevision_ = 0;
    // Saved values only for IDs that differ, independent of history eviction.
    std::map<WallId, std::optional<Wall>> originals_;
    std::map<std::uint16_t, std::optional<Material>> originalMaterials_;
    LevelPlanes savedPlanes_;
    WallId next_ = 1, selection_ = 0;
    std::optional<Wall> draft_;
    std::deque<Change> history_;
    std::size_t cursor_ = 0;
};
