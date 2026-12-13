#include "walls.h"

#include <cmath>
#include <utility>

double Wall::length() const {
    return std::hypot(b.x - a.x, b.y - a.y);
}

bool Wall::valid() const {
    const double size = length();
    return size > 0 && std::isfinite(size);
}

bool Wall::operator==(const Wall& other) const {
    return id == other.id && material == other.material && a.x == other.a.x &&
           a.y == other.a.y && b.x == other.b.x && b.y == other.b.y;
}

void WallEditor::reset(LevelDocument document) {
    const auto revision = revision_ + 1;
    *this = WallEditor{};
    resetRevision_ = revision_ = revision;
    document_ = std::move(document);
    if (!walls().empty()) next_ = walls().rbegin()->first + 1;
}

const Wall* WallEditor::selected() const {
    const auto it = walls().find(selection_);
    return it == walls().end() ? nullptr : &it->second;
}

void WallEditor::select(WallId id) {
    commit();
    selection_ = walls().count(id) ? id : 0;
}

bool WallEditor::create(Point2D a, Point2D b) {
    // A file can contain UINT64_MAX. Wrap to the next free nonzero ID.
    while (next_ == 0 || walls().count(next_)) ++next_;
    Wall wall{next_, a, b};
    if (!wall.valid()) return false;
    commit();
    ++next_;
    record({std::nullopt, wall});
    return true;
}

bool WallEditor::preview(Point2D a, Point2D b, std::optional<std::uint16_t> material) {
    const auto* wall = selected();
    if (!wall) return false;
    Wall candidate{wall->id, a, b, material.value_or(wall->material)};
    draft_.reset();
    if (!candidate.valid()) return false;
    if (!(candidate == *wall)) draft_ = candidate;
    return true;
}

void WallEditor::commit() {
    if (draft_) record({*selected(), draft_});
}

void WallEditor::eraseSelected() {
    if (const auto* wall = selected()) record({*wall, std::nullopt});
}

void WallEditor::apply(const Change& change, bool forward) {
    ++revision_;
    draft_.reset();
    const auto& value = forward ? change.after : change.before;
    const auto& prior = forward ? change.before : change.after;
    const WallId id = value ? value->id : prior->id;
    auto original = originals_.try_emplace(id, prior).first;
    if (original->second == value) originals_.erase(original);
    if (value) {
        selection_ = id;
        document_.walls.insert_or_assign(id, *value);
    } else {
        document_.walls.erase(id);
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
