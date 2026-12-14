#include "walls.h"

#include <bitset>
#include <cmath>
#include <stdexcept>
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

bool PlaneSurface::operator==(const PlaneSurface& other) const {
    return material == other.material && color.r == other.color.r && color.g == other.color.g &&
           color.b == other.color.b;
}

bool LevelPlanes::valid(const Materials& materials) const {
    return std::isfinite(repeat) && repeat > 0 &&
           (!floor.material || materials.count(*floor.material)) &&
           (!ceiling.material || materials.count(*ceiling.material));
}

bool LevelPlanes::operator==(const LevelPlanes& other) const {
    return floor == other.floor && ceiling == other.ceiling && repeat == other.repeat;
}

bool WallEditor::setPlanes(const LevelPlanes& planes) {
    if (!planes.valid(document_.materials)) return false;
    if (!(planes == document_.planes)) {
        commit();
        record(PlaneChange{document_.planes, planes});
    }
    return true;
}

void WallEditor::reset(LevelDocument document) {
    const auto revision = revision_ + 1;
    const auto materials = materialRevision_ + 1;
    *this = WallEditor{};
    materialRevision_ = materials;
    resetRevision_ = revision_ = revision;
    document_ = std::move(document);
    savedPlanes_ = document_.planes;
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
    record(WallChange{std::nullopt, wall});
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
    if (draft_) record(WallChange{*selected(), draft_});
}

void WallEditor::eraseSelected() {
    if (const auto* wall = selected()) record(WallChange{*wall, std::nullopt});
}

void WallEditor::importTexture(const std::filesystem::path& path, std::optional<std::uint16_t> replace) {
    const auto& materials = document_.materials;
    std::optional<Material> before;
    std::uint16_t id = 1;
    if (replace) {
        id = *replace;
        before = materials.at(id);
    } else {
        if (materials.size() >= maxMaterials) throw std::runtime_error("Material catalog full.");
        // Never change a legacy wall's appearance just by importing an image.
        std::bitset<65536> used;
        for (const auto& entry : walls()) used.set(entry.second.material);
        if (draft_) used.set(draft_->material);
        while (id && (used[id] || materials.count(id))) ++id;
        if (!id) throw std::runtime_error("No unused material ID.");
    }
    auto material = importMaterial(path, before ? before->fallback : materialColor(id));
    auto size = material.image->size();
    for (const auto& [key, other] : materials)
        if (key != id && other.image) size += other.image->size();
    if (size > maxImageBytes) throw std::runtime_error("Level images exceed 128 MiB.");
    commit();
    record(MaterialChange{id, before, std::move(material)});
}

void WallEditor::apply(const Change& change, bool forward) {
    draft_.reset();
    if (const auto* edit = std::get_if<PlaneChange>(&change)) {
        document_.planes = forward ? edit->after : edit->before;
        ++materialRevision_;
        return;
    }
    if (const auto* edit = std::get_if<MaterialChange>(&change)) {
        ++materialRevision_;
        const std::optional<Material> after = edit->after;
        const auto& value = forward ? after : edit->before;
        const auto& prior = forward ? edit->before : after;
        auto original = originalMaterials_.try_emplace(edit->id, prior).first;
        if (original->second == value) originalMaterials_.erase(original);
        if (value) {
            document_.materials.insert_or_assign(edit->id, *value);
            activeMaterial = edit->id;
        } else {
            document_.materials.erase(edit->id);
            if (activeMaterial == edit->id) activeMaterial.reset();
        }
        return;
    }
    ++revision_;
    const auto& wall = std::get<WallChange>(change);
    const auto& value = forward ? wall.after : wall.before;
    const auto& prior = forward ? wall.before : wall.after;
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
    // Bound image retention on both sides of the undo cursor.
    if (std::holds_alternative<MaterialChange>(change)) {
        std::size_t bytes = 0;
        for (auto i = history_.size(); i > 0; --i) {
            const auto* edit = std::get_if<MaterialChange>(&history_[i - 1]);
            if (!edit) continue;
            bytes += edit->after.image->size();
            if (edit->before && edit->before->image) bytes += edit->before->image->size();
            if (bytes > maxImageBytes) {
                history_.erase(history_.begin(), history_.begin() + i);
                break;
            }
        }
    }
    cursor_ = history_.size();
    apply(change, true);
}

void WallEditor::undo() {
    if (canUndo()) apply(history_[--cursor_], false);
}

void WallEditor::redo() {
    if (canRedo()) apply(history_[cursor_++], true);
}
