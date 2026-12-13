#include "walls.h"

#include <cmath>

double Wall::length() const {
    return std::hypot(b.x - a.x, b.y - a.y);
}

bool Wall::valid() const {
    const double size = length();
    return size > 0 && std::isfinite(size);
}

const Wall* WallEditor::selected() const {
    const auto it = walls_.find(selection_);
    return it == walls_.end() ? nullptr : &it->second;
}

void WallEditor::select(WallId id) {
    commit();
    selection_ = walls_.count(id) ? id : 0;
}

bool WallEditor::create(Point2D a, Point2D b) {
    Wall wall{next_, a, b};
    if (!wall.valid()) return false;
    commit();
    ++next_;
    record({std::nullopt, wall});
    return true;
}

bool WallEditor::preview(Point2D a, Point2D b) {
    const auto* wall = selected();
    if (!wall) return false;
    Wall candidate{wall->id, a, b, wall->material};
    draft_.reset();
    if (!candidate.valid()) return false;
    if (a.x != wall->a.x || a.y != wall->a.y || b.x != wall->b.x || b.y != wall->b.y)
        draft_ = candidate;
    return true;
}

void WallEditor::commit() {
    if (draft_) record({*selected(), draft_});
}

void WallEditor::eraseSelected() {
    if (const auto* wall = selected()) record({*wall, std::nullopt});
}

void WallEditor::apply(const Change& change, bool forward) {
    draft_.reset();
    const auto& value = forward ? change.after : change.before;
    if (value) {
        selection_ = value->id;
        walls_.insert_or_assign(selection_, *value);
    } else {
        walls_.erase((forward ? change.before : change.after)->id);
        selection_ = 0;
    }
}

void WallEditor::record(Change change) {
    constexpr std::size_t limit = 128;
    history_.resize(cursor_);
    history_.push_back(change);
    if (history_.size() > limit) history_.pop_front();
    cursor_ = history_.size();
    apply(change, true);
}

void WallEditor::undo() {
    if (canUndo()) apply(history_[--cursor_], false);
}

void WallEditor::redo() {
    if (canRedo()) apply(history_[cursor_++], true);
}
