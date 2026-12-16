#pragma once

#include "authoring.h"
#include "grid.h"

#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

enum class SurfaceMode { Global, Regions };

struct Region {
    vortex::planes::Contour contour;
    PlaneSurface floor{{}, {94, 103, 111}};
    PlaneSurface ceiling{{}, {62, 77, 95}};

    bool validMaterials(const Materials& materials) const {
        return floor.valid(materials) && ceiling.valid(materials);
    }
    bool operator==(const Region& other) const;
};

using Regions = std::map<RegionId, Region>;

struct LevelPlanes {
    PlaneSurface floor{{}, {69, 74, 79}};
    PlaneSurface ceiling{{}, {41, 52, 69}};
    double repeat = 64; // Shared world-space period in Vortex's SceneStyle.
    SurfaceMode mode = SurfaceMode::Regions;

    bool valid(const Materials& materials) const;
    bool operator==(const LevelPlanes& other) const;
};

struct SpriteObject {
    SpriteId id;
    std::uint16_t resource;
    Point2D position;
    double z = 0, height = 32;
    bool flipX = false, flipY = false;

    bool valid(const SpriteResources& resources) const;
    bool operator==(const SpriteObject& other) const;
};

struct GameData;
using GameValue = std::variant<std::int64_t, double, std::string>;
using FieldKey = std::tuple<std::string,std::size_t,std::size_t>;
using GameEdits = std::map<FieldKey,GameValue>;

struct LevelDocument {
    static constexpr unsigned version = 7;
    std::shared_ptr<const GameData> game;
    GameEdits edits;
    unsigned legacyVersion = 5;
    std::map<WallId, Wall> walls;
    Materials materials;
    LevelPlanes planes;
    Regions regions;
    SpriteResources spriteResources;
    std::map<SpriteId, SpriteObject> sprites;
    // Optional editor metadata has no effect on prepared geometry.
    std::optional<DocumentGrid> grid;
    // v6 and later. Legacy geometry maps stay empty in this mode.
    std::shared_ptr<const authoring::Drawing> automatic;
    authoring::Ids next;
    SpriteId nextSprite = 1;
    const auto& supports() const { return automatic ? automatic->vertical->supports : walls; }
};

// Validate standalone documents at the file boundary.
void validateRegions(const LevelDocument& level);

// Only committed objects are stored in the maps. A drag or input field previews
// one replacement until release/validation, regardless of the number of frames.
class WallEditor {
public:
    const LevelDocument& document() const { return document_; }
    const auto& walls() const { return document_.walls; }
    void reset(LevelDocument document = {});
    void startAutomatic();
    // Publish a validated geometry / instance draft in one history slot.
    bool publish(const WallEditor& draft);
    bool author(const authoring::Operation& operation, authoring::Issue* issue = nullptr,
                std::size_t maxUses = std::numeric_limits<std::size_t>::max());
    authoring::Selection selection() const { return picked_; }
    bool pick(authoring::Selection selection);
    // Transient invalidation counters for consumers of committed geometry.
    std::uint64_t revision() const { return revision_; }
    std::uint64_t resetRevision() const { return resetRevision_; }
    std::uint64_t catalogRevision() const { return catalogRevision_; }
    std::uint64_t materialRevision() const { return materialRevision_; }
    std::uint64_t maskRevision() const { return maskRevision_; }
    std::uint64_t spriteRevision() const { return spriteRevision_; }
    std::uint64_t resourceRevision() const { return resourceRevision_; }
    void setGrid(const DocumentGrid& grid, bool initializing = false) {
        if (!grid.initial.valid() || !grid.current.valid()) return;
        // An uncustomized file retains its original schema, even after G twice.
        if (!savedGrid_ && grid.initial == grid.current) document_.grid.reset();
        else document_.grid = grid;
        if (initializing) savedGrid_ = document_.grid;
    }
    void markSaved(unsigned writtenVersion = 0) {
        if (writtenVersion && !document_.automatic) document_.legacyVersion = writtenVersion;
        savedGrid_ = document_.grid;
        savedEdits_ = document_.edits;
        savedDrawing_ = document_.automatic;
        originals_.clear();
        originalRegions_.clear();
        originalMaterials_.clear();
        originalSprites_.clear();
        originalResources_.clear();
        savedPlanes_ = document_.planes;
    }
    bool dirty() const {
        const auto& drawing = document_.automatic;
        return !(savedGrid_ == document_.grid) || document_.edits != savedEdits_ || (drawing != savedDrawing_ && (!drawing || !savedDrawing_ || !(*drawing == *savedDrawing_))) ||
               !originalRegions_.empty() || !originals_.empty() || !originalMaterials_.empty() ||
               !originalSprites_.empty() || !originalResources_.empty() || !(document_.planes == savedPlanes_);
    }
    const vortex::planes::RegionSet& regionSet() const {
        return document_.automatic ? document_.automatic->network->regions : regionSet_;
    }
    std::uint64_t regionRevision() const { return regionRevision_; }
    const std::string& regionError() const { return regionError_; }
    void clearRegionError() { regionError_.clear(); }
    RegionId regionAt(Point2D world) const;
    RegionId selectedRegion() const { return regionSelection_; }
    void selectRegion(RegionId id);
    bool createRegion(vortex::planes::Contour contour);
    bool editRegion(Region candidate);
    bool splitEdge(std::size_t edge);
    bool removeVertex(std::size_t index);
    bool setPlanes(const LevelPlanes& planes);
    std::optional<std::uint16_t> activeMaterial;
    void importTexture(const std::filesystem::path& path, std::optional<std::uint16_t> replace = {});
    std::optional<std::uint16_t> activeSprite;
    void importSprite(const std::filesystem::path& path, std::optional<std::uint16_t> replace = {});
    const SpriteObject* selectedSprite() const;
    const SpriteObject* currentSprite() const { return spriteDraft_ ? &*spriteDraft_ : selectedSprite(); }
    void selectSprite(SpriteId id);
    bool createSprite(Point2D position);
    bool previewSprite(SpriteObject candidate);
    const Wall* selected() const;
    const Wall* current() const { return draft_ ? &*draft_ : selected(); }
    void select(WallId id);
    bool create(Point2D a, Point2D b);
    bool preview(Point2D a, Point2D b, std::optional<std::uint16_t> material = {});
    vortex::VerticalRange space(RegionId id) const;
    bool previewSpace(authoring::SetSpace change);
    std::uint64_t spaceRevision() const { return spaceRevision_; }
    void cancel();
    void commit();
    void eraseSelected();

    bool setGameField(const FieldKey&, const GameValue&);
    bool canUndo() const { return cursor_ > 0; }
    bool canRedo() const { return cursor_ < history_.size(); }
    void undo();
    void redo();

private:
    struct WallChange { std::optional<Wall> before, after; };
    struct SpriteChange { std::optional<SpriteObject> before, after; };
    template<class T> struct ImageChange {
        std::uint16_t id;
        std::optional<T> before;
        T after;
    };
    struct RegionEdit {
        RegionId id;
        std::optional<Region> before, after;
    };
    using RegionChange = std::vector<RegionEdit>; // A shared edge can change both owners.
    bool prepareRegions(const RegionChange& edits, bool forward);
    struct PlaneChange { LevelPlanes before, after; };
    using MaterialChange = ImageChange<Material>;
    using ResourceChange = ImageChange<SpriteResource>;
    struct DrawingChange {
        std::shared_ptr<const authoring::Drawing> before, after;
        authoring::Selection previous, next;
        std::vector<SpriteChange> objects{};
        SpriteId sprite = 0;
    };
    authoring::Selection picked_;
    std::shared_ptr<const authoring::Drawing> savedDrawing_;
    GameEdits savedEdits_;
    std::optional<DocumentGrid> savedGrid_;
    struct FieldChange { FieldKey key; std::optional<GameValue> before, after; };
    using Change = std::variant<FieldChange, WallChange, MaterialChange, PlaneChange, SpriteChange, ResourceChange, RegionChange, DrawingChange>;
    bool record(Change change);
    bool apply(const Change& change, bool forward);

    LevelDocument document_;
    vortex::planes::RegionSet regionSet_;
    std::vector<RegionId> regionIds_; // Engine index to stable ID.
    RegionId nextRegion_ = 1, regionSelection_ = 0;
    std::uint64_t regionRevision_ = 0;
    std::string regionError_;
    std::map<RegionId, std::optional<Region>> originalRegions_;
    std::uint64_t catalogRevision_ = 0;
    std::uint64_t revision_ = 0, resetRevision_ = 0, materialRevision_ = 0;
    // Saved values only for IDs that differ, independent of history eviction.
    std::map<WallId, std::optional<Wall>> originals_;
    std::map<std::uint16_t, std::optional<Material>> originalMaterials_;
    std::map<SpriteId, std::optional<SpriteObject>> originalSprites_;
    std::map<std::uint16_t, std::optional<SpriteResource>> originalResources_;
    std::uint64_t spriteRevision_ = 0, resourceRevision_ = 0, maskRevision_ = 0;
    SpriteId spriteSelection_ = 0;
    std::optional<SpriteObject> spriteDraft_;
    LevelPlanes savedPlanes_;
    WallId next_ = 1, selection_ = 0;
    std::optional<Wall> draft_;
    std::optional<authoring::SetSpace> spaceDraft_;
    std::uint64_t spaceRevision_ = 0;
    std::deque<Change> history_;
    std::size_t cursor_ = 0;
};
