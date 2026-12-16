#include "walls.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <stdexcept>
#include <type_traits>
#include <utility>

double Wall::length() const {
    return std::hypot(b.x - a.x, b.y - a.y);
}

bool Wall::valid() const {
    const double size = length();
    return size > 0 && std::isfinite(size);
}

bool Wall::operator==(const Wall& other) const {
    return id == other.id && material == other.material && right == other.right && a.x == other.a.x &&
           a.y == other.a.y && b.x == other.b.x && b.y == other.b.y;
}

bool SpriteObject::valid(const SpriteResources& resources) const {
    return id && resource && resources.count(resource) && std::isfinite(position.x) &&
           std::isfinite(position.y) && std::isfinite(z) && height > 0 && std::isfinite(z + height);
}

bool SpriteObject::operator==(const SpriteObject& other) const {
    return id == other.id && resource == other.resource && position.x == other.position.x &&
           position.y == other.position.y && z == other.z && height == other.height &&
           flipX == other.flipX && flipY == other.flipY;
}

bool PlaneSurface::operator==(const PlaneSurface& other) const {
    return material == other.material && color.r == other.color.r && color.g == other.color.g &&
           color.b == other.color.b;
}

bool LevelPlanes::valid(const Materials& materials) const {
    return std::isfinite(repeat) && repeat > 0 && floor.valid(materials) && ceiling.valid(materials);
}

bool LevelPlanes::operator==(const LevelPlanes& other) const {
    return floor == other.floor && ceiling == other.ceiling && repeat == other.repeat && mode == other.mode;
}

bool WallEditor::setPlanes(const LevelPlanes& planes) {
    if (document_.automatic && planes.mode != SurfaceMode::Regions) return false;
    if (!planes.valid(document_.materials)) return false;
    if (!(planes == document_.planes)) {
        commit();
        record(PlaneChange{document_.planes, planes});
    }
    return true;
}

void WallEditor::reset(LevelDocument document) {
    if (document.automatic && (!document.walls.empty() || !document.regions.empty() ||
                              document.planes.mode != SurfaceMode::Regions))
        throw std::invalid_argument("Cannot combine automatic and legacy geometry.");
    const auto revision = revision_ + 1, catalog = catalogRevision_ + 1;
    const auto materials = materialRevision_ + 1, masks = maskRevision_ + 1;
    const auto sprites = spriteRevision_ + 1, resources = resourceRevision_ + 1;
    WallEditor replacement;
    replacement.document_ = std::move(document);
    if (!replacement.document_.automatic && !replacement.prepareRegions({}, true)) throw std::runtime_error(replacement.regionError_);
    replacement.regionRevision_ = regionRevision_ + 1;
    replacement.spaceRevision_ = spaceRevision_ + 1;
    *this = std::move(replacement);
    spriteRevision_ = sprites;
    resourceRevision_ = resources;
    materialRevision_ = materials;
    catalogRevision_ = catalog;
    maskRevision_ = masks;
    resetRevision_ = revision_ = revision;
    if (!document_.regions.empty()) nextRegion_ = document_.regions.rbegin()->first + 1;
    markSaved();
    if (!document_.automatic && !document_.sprites.empty()) document_.nextSprite = document_.sprites.rbegin()->first + 1;
    if (!document_.spriteResources.empty()) activeSprite = document_.spriteResources.begin()->first;
    if (!walls().empty()) next_ = walls().rbegin()->first + 1;
}

const Wall* WallEditor::selected() const {
    const auto it = walls().find(selection_);
    return it == walls().end() ? nullptr : &it->second;
}

void WallEditor::select(WallId id) {
    commit();
    picked_ = {};
    regionSelection_ = spriteSelection_ = 0;
    clearRegionError();
    selection_ = walls().count(id) ? id : 0;
}

bool WallEditor::create(Point2D a, Point2D b) {
    if (document_.automatic) return author(authoring::Add{a, b, activeMaterial.value_or(0)});
    // A file can contain UINT64_MAX. Wrap to the next free nonzero ID.
    while (next_ == 0 || walls().count(next_)) ++next_;
    Wall wall{next_, a, b};
    if (!wall.valid()) return false;
    commit();
    record(WallChange{std::nullopt, wall});
    ++next_;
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

const SpriteObject* WallEditor::selectedSprite() const {
    const auto it = document_.sprites.find(spriteSelection_);
    return it == document_.sprites.end() ? nullptr : &it->second;
}

void WallEditor::selectSprite(SpriteId id) {
    commit();
    picked_ = {};
    regionSelection_ = selection_ = 0;
    clearRegionError();
    spriteSelection_ = document_.sprites.count(id) ? id : 0;
}

bool WallEditor::createSprite(Point2D position) {
    if (!activeSprite) return false;
    if (document_.automatic && !document_.nextSprite) return false;
    while (!document_.nextSprite || document_.sprites.count(document_.nextSprite)) ++document_.nextSprite;
    SpriteObject sprite{document_.nextSprite, *activeSprite, position};
    if (!sprite.valid(document_.spriteResources)) return false;
    commit();
    record(SpriteChange{std::nullopt, sprite});
    ++document_.nextSprite;
    return true;
}

bool WallEditor::previewSprite(SpriteObject candidate) {
    const auto* sprite = selectedSprite();
    spriteDraft_.reset();
    if (!sprite || candidate.id != sprite->id || !candidate.valid(document_.spriteResources)) return false;
    if (!(candidate == *sprite)) spriteDraft_ = candidate;
    return true;
}

vortex::VerticalRange WallEditor::space(RegionId id) const {
    if (!document_.automatic || !id) return {0,64};
    if (spaceDraft_ && spaceDraft_->face == id) return spaceDraft_->space;
    return document_.automatic->faces.at(id).space;
}

bool WallEditor::previewSpace(authoring::SetSpace change) {
    if (!change.space.valid() || !document_.automatic || !document_.automatic->faces.count(change.face)) {
        cancel();
        return false;
    }
    spaceDraft_ = change;
    ++spaceRevision_;
    return true;
}

void WallEditor::cancel() {
    draft_.reset();
    spriteDraft_.reset();
    if (spaceDraft_) ++spaceRevision_;
    spaceDraft_.reset();
}

void WallEditor::commit() {
    if (spaceDraft_) {
        const auto change = *spaceDraft_;
        spaceDraft_.reset();
        author(change);
    }
    if (spriteDraft_) record(SpriteChange{*selectedSprite(), spriteDraft_});
    if (draft_) record(WallChange{*selected(), draft_});
}

void WallEditor::eraseSelected() {
    if (regionSelection_)
        record(RegionChange{{regionSelection_, document_.regions.at(regionSelection_), std::nullopt}});
    if (const auto* sprite = selectedSprite()) record(SpriteChange{*sprite, std::nullopt});
    if (const auto* wall = selected()) record(WallChange{*wall, std::nullopt});
}

template<class Catalog>
static std::size_t imageBytes(const Catalog& catalog, std::optional<std::uint16_t> skip = {}) {
    std::size_t bytes = 0;
    for (const auto& [id, resource] : catalog)
        if (id != skip && resource.image) bytes += resource.image->size();
    return bytes;
}

void WallEditor::importSprite(const std::filesystem::path& path, std::optional<std::uint16_t> replace) {
    const auto& resources = document_.spriteResources;
    std::optional<SpriteResource> before;
    std::uint16_t id = 1;
    if (replace) {
        id = *replace;
        before = resources.at(id);
    } else {
        if (resources.size() >= maxSpriteResources) throw std::runtime_error("Sprite catalog full.");
        while (resources.count(id)) ++id;
    }
    auto resource = importSpriteResource(path);
    if (resource.image->size() + imageBytes(resources, id) + imageBytes(document_.materials) > maxImageBytes)
        throw std::runtime_error("Level images exceed 128 MiB.");
    commit();
    record(ResourceChange{id, before, std::move(resource)});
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
        if (document_.automatic)
            for (const auto& entry : document_.automatic->vertical->panels) {
                used.set(entry.second.material);
                used.set(entry.second.back());
            }
        if (document_.automatic) {
            for (const auto& entry : document_.automatic->faces) {
                used.set(entry.second.lower);
                used.set(entry.second.upper);
                used.set(entry.second.sides);
            }
            for (const auto& item : document_.automatic->vertical->overrides) used.set(item.second);
        }
        if (draft_) used.set(draft_->material);
        while (id && (used[id] || materials.count(id))) ++id;
        if (!id) throw std::runtime_error("No unused material ID.");
    }
    auto material = importMaterial(path, before ? before->fallback : materialColor(id));
    const auto size = material.image->size() + imageBytes(materials, id) + imageBytes(document_.spriteResources);
    if (size > maxImageBytes) throw std::runtime_error("Level images exceed 128 MiB.");
    commit();
    record(MaterialChange{id, before, std::move(material)});
}

// Stage only touched map nodes, including their Dirty baselines. Publishing
// transfers nodes with the same allocator or moves into an existing value.
template<class Id, class Item>
struct PendingEdit {
    std::map<Id, Item> values;
    std::map<Id, std::optional<Item>> saved;

    void stage(Id id, const std::optional<Item>& before, const std::optional<Item>& after, bool forward,
               const std::map<Id, std::optional<Item>>& originals) {
        const auto& value = forward ? after : before;
        if (value) values.emplace(id, *value);
        const auto it = originals.find(id);
        const auto& baseline = it == originals.end() ? (forward ? before : after) : it->second;
        if (!(baseline == value)) saved.emplace(id, baseline);
    }

    bool publish(Id id, std::map<Id, Item>& items, std::map<Id, std::optional<Item>>& originals) {
        static_assert(std::is_nothrow_move_assignable_v<Item>);
        originals.erase(id);
        if (auto node = saved.extract(id)) originals.insert(std::move(node));
        auto node = values.extract(id);
        if (!node) {
            items.erase(id);
            return false;
        }
        auto result = items.insert(std::move(node));
        if (!result.inserted) result.position->second = std::move(result.node.mapped());
        return true;
    }
};

bool WallEditor::apply(const Change& change, bool forward) {
    auto update = [forward](auto& items, auto& originals, auto id, const auto& before, const auto& after) {
        PendingEdit<decltype(id), typename std::decay_t<decltype(items)>::mapped_type> pending;
        pending.stage(id, before, after, forward, originals);
        return pending.publish(id, items, originals);
    };
    auto catalog = [&](auto& items, auto& originals, auto& active, const auto& edit) {
        if (update(items, originals, edit.id, edit.before, std::optional{edit.after})) active = edit.id;
        else if (active == edit.id) active.reset();
    };
    if (const auto* field = std::get_if<FieldChange>(&change)) {
        const auto& value = forward ? field->after : field->before;
        if (value) document_.edits.insert_or_assign(field->key, *value);
        else document_.edits.erase(field->key);
        return true;
    }
    if (const auto* drawing = std::get_if<DrawingChange>(&change)) {
        const auto& next = forward ? drawing->after : drawing->before;
        const auto& current = document_.automatic;
        if (!drawing->objects.empty()) {
            PendingEdit<SpriteId,SpriteObject> staged;
            for (const auto& edit : drawing->objects)
                staged.stage(edit.before?edit.before->id:edit.after->id,edit.before,edit.after,forward,originalSprites_);
            for (const auto& edit : drawing->objects)
                staged.publish(edit.before?edit.before->id:edit.after->id,document_.sprites,originalSprites_);
            ++spriteRevision_;
        }
        if (current == next) {
            picked_ = forward ? drawing->next : drawing->previous;
            spriteSelection_ = document_.sprites.count(drawing->sprite)?drawing->sprite:0;
            cancel();
            return true;
        }
        if (current->network != next->network) {
            ++regionRevision_;
            ++spaceRevision_;
        } else if (!std::equal(current->faces.begin(),current->faces.end(),next->faces.begin(),
                               [](const auto& a, const auto& b){return a.second.space == b.second.space;})) {
            ++spaceRevision_;
        }
        if (current->vertical != next->vertical) ++revision_;
        ++materialRevision_;
        document_.automatic = next;
        picked_ = forward ? drawing->next : drawing->previous;
        spriteSelection_ = document_.sprites.count(drawing->sprite)?drawing->sprite:0;
    } else if (const auto* edit = std::get_if<PlaneChange>(&change)) {
        document_.planes = forward ? edit->after : edit->before;
        ++materialRevision_;
    } else if (const auto* edits = std::get_if<RegionChange>(&change)) {
        PendingEdit<RegionId, Region> pending;
        for (const auto& edit : *edits)
            pending.stage(edit.id, edit.before, edit.after, forward, originalRegions_);
        if (!prepareRegions(*edits, forward)) return false;
        for (const auto& edit : *edits) pending.publish(edit.id, document_.regions, originalRegions_);
        selection_ = spriteSelection_ = 0;
        const auto id = edits->front().id;
        regionSelection_ = document_.regions.count(id) ? id : 0;
        ++materialRevision_;
    } else if (const auto* edit = std::get_if<MaterialChange>(&change)) {
        catalog(document_.materials, originalMaterials_, activeMaterial, *edit);
        ++catalogRevision_;
        if ((edit->before && edit->before->masked()) != edit->after.masked()) ++maskRevision_;
        ++materialRevision_;
    } else if (const auto* resource = std::get_if<ResourceChange>(&change)) {
        catalog(document_.spriteResources, originalResources_, activeSprite, *resource);
        ++resourceRevision_;
        ++spriteRevision_;
    } else if (const auto* sprite = std::get_if<SpriteChange>(&change)) {
        const auto id = sprite->after ? sprite->after->id : sprite->before->id;
        spriteSelection_ = update(document_.sprites, originalSprites_, id, sprite->before, sprite->after) ? id : 0;
        picked_ = {};
        ++spriteRevision_;
        selection_ = regionSelection_ = 0;
    } else {
        const auto& wall = std::get<WallChange>(change);
        const auto id = wall.after ? wall.after->id : wall.before->id;
        selection_ = update(document_.walls, originals_, id, wall.before, wall.after) ? id : 0;
        spriteSelection_ = regionSelection_ = 0;
        ++revision_;
    }
    cancel();
    clearRegionError();
    return true;
}

bool WallEditor::record(Change change) {
    // Reserve the new entry while the redo branch is still intact.
    static_assert(std::is_nothrow_move_assignable_v<Change>);
    history_.push_back(std::move(change));
    try {
        if (!apply(history_.back(), true)) {
            history_.pop_back();
            return false;
        }
    } catch (...) {
        history_.pop_back();
        throw;
    }
    constexpr std::size_t limit = 128;
    if (cursor_ + 1 < history_.size()) {
        history_[cursor_] = std::move(history_.back());
        while (history_.size() > cursor_ + 1) history_.pop_back();
    }
    if (history_.size() > limit) history_.pop_front();
    // Bound image retention on both sides of the undo cursor.
    if (std::holds_alternative<MaterialChange>(history_.back()) ||
        std::holds_alternative<ResourceChange>(history_.back())) {
        std::size_t bytes = 0;
        auto count = [&](const auto* edit) {
            if (!edit) return;
            bytes += edit->after.image->size();
            if (edit->before && edit->before->image) bytes += edit->before->image->size();
        };
        for (auto i = history_.size(); i > 0; --i) {
            count(std::get_if<MaterialChange>(&history_[i - 1]));
            count(std::get_if<ResourceChange>(&history_[i - 1]));
            if (bytes > maxImageBytes) {
                history_.erase(history_.begin(), history_.begin() + i);
                break;
            }
        }
    }
    cursor_ = history_.size();
    return true;
}

void WallEditor::undo() {
    if (canUndo() && apply(history_[cursor_ - 1], false)) --cursor_;
}

void WallEditor::redo() {
    if (canRedo() && apply(history_[cursor_], true)) ++cursor_;
}

bool WallEditor::publish(const WallEditor& draft) {
    const auto& next=draft.document_;
    if (!document_.automatic || !next.automatic || document_.game!=next.game) return false;
    std::vector<SpriteChange> objects;
    for (const auto& [id,s]:document_.sprites) {
        const auto it=next.sprites.find(id);
        if (it==next.sprites.end()) objects.push_back({s,{}});
        else if (!(s==it->second)) objects.push_back({s,it->second});
    }
    for (const auto& [id,s]:next.sprites)
        if (!document_.sprites.count(id)) objects.push_back({{},s});
    if (objects.empty() && *document_.automatic==*next.automatic) return true;
    if (!record(DrawingChange{document_.automatic,next.automatic,picked_,draft.picked_,
                              std::move(objects),draft.spriteSelection_})) return false;
    document_.next=next.next;
    document_.nextSprite=next.nextSprite;
    return true;
}
