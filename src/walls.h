#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <optional>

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

struct LevelDocument {
    static constexpr unsigned version = 1;
    std::map<WallId, Wall> walls;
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
    void markSaved() { originals_.clear(); }
    bool dirty() const { return !originals_.empty(); }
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
    struct Change { std::optional<Wall> before, after; };
    void record(Change change);
    void apply(const Change& change, bool forward);

    LevelDocument document_;
    std::uint64_t revision_ = 0, resetRevision_ = 0;
    // Saved values only for IDs that differ, independent of history eviction.
    std::map<WallId, std::optional<Wall>> originals_;
    WallId next_ = 1, selection_ = 0;
    std::optional<Wall> draft_;
    std::deque<Change> history_;
    std::size_t cursor_ = 0;
};
