#pragma once
#include "preview.h"
#include "walls.h"
#include <vortex/render/first_person/perspective.h>
#ifdef VORTEX_EDITOR_GPU
#include <vortex/gpu/perspective.h>
#endif

using Vec = vortex::spatial::Vector;
using Lens = vortex::perspective::Camera;
enum class SurfaceKind { None, Floor, Ceiling, Wall, Lower, Upper, Solid, Door, Sprite, Vertex, Edge, Marker };
struct Surface {
    SurfaceKind kind{};
    std::uint64_t id{};
    unsigned side{};
    RegionId owner{};
    std::optional<std::uint16_t> material{};
    bool horizontal() const { return kind==SurfaceKind::Floor || kind==SurfaceKind::Ceiling; }
    bool edge() const { return kind==SurfaceKind::Wall || kind==SurfaceKind::Lower || kind==SurfaceKind::Upper ||
                               kind==SurfaceKind::Solid || kind==SurfaceKind::Edge; }
    auto key() const { return std::tie(kind,id,side); }
    bool operator==(const Surface& b) const { return key()==b.key(); }
    bool operator<(const Surface& b) const { return key()<b.key(); }
    const char* name() const;
};
struct Aim { Surface surface{}; Vec point{}; double depth{},orderDepth{}; };
struct SpatialScene {
    using Batch=vortex::perspective::Batch;
    using Tile=vortex::perspective::Tile;
    using Tint=vortex::perspective::Tint;
    vortex::perspective::Catalog atlas;
    Batch fixed,actors;
    std::map<Surface,std::uint32_t> tags;
    std::vector<Surface> surfaces{{}};
    std::vector<Aim> hits;
    void sync(const WallEditor&,const DoorPreview&,const Lens&,bool sprites,bool markers,const WallEditor* resources=nullptr);
    void trace(const Lens&,Point2D);
    bool draw(const Lens&,Tint,SDL_Renderer*,Backend);
    std::uint32_t tag(Surface s) const;
    void release();
    std::uint64_t geometry{},motion{},images{};
    std::string error;
    bool metalOrGpu=false;
#ifdef VORTEX_EDITOR_GPU
    std::unique_ptr<vortex::gpu::Perspective> gpu;
#endif
    std::unique_ptr<SDL_Texture,decltype(&SDL_DestroyTexture)> texture{nullptr,SDL_DestroyTexture};
private:
    std::map<unsigned,Tile> materials_,sprites_,opaque_;
    std::vector<vortex::perspective::Hit> samples_;
    vortex::perspective::Frame cpu_;
    std::unique_ptr<vortex::first_person::RenderWorkers> workers_;
    std::uint64_t document_{},catalog_{},resources_{},walls_{},spaces_{},finishes_{},objects_{},doors_{},regions_{};
    bool visibleSprites_{},markers_{};
    const WallEditor* source_{};
    std::uint64_t resourceDocument_{};
    std::shared_ptr<const authoring::Drawing> lastDrawing_;
    // XY decomposition survives material, elevation and mechanism edits.
    std::shared_ptr<const authoring::Network> planar_;
    std::map<RegionId,std::vector<std::array<Point2D,4>>> spans_;
    using RenderKey=std::tuple<double,double,double,double,double,double,double,double,double,double,
                               std::uint64_t,std::uint64_t,std::uint32_t,std::uint32_t,Backend>;
    std::optional<RenderKey> rendered_;
    // Store billboard pivots and original horizontal extents. Rotation only
    // needs to reposition four corners, independent of floor queries and door poses.
    struct Billboard { std::size_t index; Vec base; double left,width; };
    std::vector<Billboard> billboards_;
    vortex::perspective::ParallelLayers layers_;
    void orient(Vec right);
    Vec right_{};
    std::size_t fixedTags_{};
    std::uint32_t identify(Surface);
    Tile tile(const Surface&) const;
    void build(const WallEditor&);
    void animate(const WallEditor&,const DoorPreview&);
};
