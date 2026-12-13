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
};

// Only committed walls are stored in the map. A drag or input field previews
// one replacement until release/validation, regardless of the number of frames.
class WallEditor {
public:
    const std::map<WallId, Wall>& walls() const { return walls_; }
    const Wall* selected() const;
    const Wall* current() const { return draft_ ? &*draft_ : selected(); }
    void select(WallId id);
    bool create(Point2D a, Point2D b);
    bool preview(Point2D a, Point2D b);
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

    std::map<WallId, Wall> walls_;
    WallId next_ = 1, selection_ = 0;
    std::optional<Wall> draft_;
    std::deque<Change> history_;
    std::size_t cursor_ = 0;
};
