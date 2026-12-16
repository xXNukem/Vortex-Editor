#pragma once

#include "elevations.h"
#include "door_preview.h"
#include <SDL3/SDL_render.h>
#include <vortex/core/geometry/slide.h>
#include <vortex/core/math/constants.h>
#include <vortex/render/first_person/planes/plane_regions.h>
#include <vortex/render/first_person/render_workers.h>
#include <vortex/render/first_person/scene_renderer.h>

#ifdef VORTEX_EDITOR_GPU
#include <vortex/gpu/scene_materials.h>
#endif

#include <string>
#include <cstdint>
#include <memory>
#include <map>
#include <vector>

namespace authoring { struct Network; }
struct LevelDocument;
struct TextureImage;
class WallEditor;

enum class Backend { Automatic, CPU, GPU };

struct Preview3D {
    Backend requested = Backend::Automatic;
    bool usingGpu = false;
    std::string gpuApi, gpuError;
    void resetGraphics();
    void selectBackend(Backend backend);
    void retireDocument(const WallEditor& editor);

    static constexpr double fov = vortex::math::pi / 2;
    bool active = false;
    bool captured = false;
    bool waitForKeyRelease = false;
    double mouseDelta = 0;
    vortex::CameraPose camera;

    bool collision = true;
    float walkSpeed = 96;
    // Only the disposable Play player settles after a downward step.
    bool gravity = false;
    double lift = 0, fallSpeed = 0;
    void settle(double seconds);
    double eyeOffset = 32, bodyHeight = 40, maxStep = 8;
    double eyeZ() const;
    vortex::VerticalRange spaceAt(vortex::Point point) const;
    void navigationMenu();
    void readNavigation(const char* line);
    vortex::SlideSettings slide{8., .01, 6};

    DoorPreview doors;
    void syncGeometry(const WallEditor& editor);
    bool overlaps(vortex::Point point) const;
    bool place(vortex::CameraPose pose);
    void resetCamera(const LevelDocument& level);
    void navigate(const WallEditor& editor, double forward, double right, double seconds);
    void release(SDL_Window* window);

private:
#ifdef VORTEX_EDITOR_GPU
    struct GpuScene {
        explicit GpuScene(SDL_GPUDevice* device)
            : scene(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM), materials(device, {}) {}
        vortex::gpu::SceneRenderer scene;
        vortex::gpu::SceneMaterials materials;
        std::vector<vortex::planes::Surface> sources;
        std::uint64_t catalog = 0, walls = 0, spaces = 0, finishes = 0;
    };
    // Destroy the SDL view before releasing the Vortex color attachment.
    std::unique_ptr<GpuScene> gpu_;
    bool updateGpu(const WallEditor&, const vortex::first_person::View&, SDL_Renderer*);
#endif
    std::uint64_t documentRevision_ = 0;
    bool drawScene(const WallEditor&, const vortex::first_person::View&);

public:
    // Per-viewport resources. The scene and material callback are borrowed by
    // Vortex only for the synchronous render. ImGui borrows the texture per frame.
    vortex::PreparedRayScene scene;
    vortex::first_person::RenderBuffers buffers;
    std::vector<std::uint32_t> pixels;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture{nullptr, SDL_DestroyTexture};

    bool update(const WallEditor& editor, SDL_Renderer* renderer, int width, int height);

private:
    // The UI thread serializes renders. Keep the non-movable pool across frames.
    std::unique_ptr<vortex::first_person::RenderWorkers> workers_;
    std::vector<vortex::planes::RegionMaterials> regionMaterials_;
    void syncSprites(const WallEditor& editor);
    vortex::sprites::Bank bank_;
    std::vector<vortex::sprites::Instance> objects_;
    std::map<std::uint16_t, std::size_t> slots_;
    std::vector<std::weak_ptr<const TextureImage>> sources_;
    std::uint64_t spriteRevision_ = 0, resourceRevision_ = 0;
    vortex::first_person::MovingSurfaces moving_;
    std::uint64_t renderedMotion_ = 0, barriers_ = 0;
    std::size_t fixed_ = 0;
    double cachedFloor_ = 0;
    void syncBarriers(const WallEditor&);
    std::vector<vortex::Segment> segments_;
    std::vector<vortex::PreparedRaySurface> maskedWalls_;
    std::unique_ptr<vortex::StaticRayGrid> rayGrid_;
    std::vector<std::uint64_t> opaqueWalls_;
    bool autoFrame_ = true;
    double sourceEye_ = 0;
    Elevations elevations_;
    std::shared_ptr<const authoring::Network> network_;
    double cachedStep_ = -1, cachedBody_ = -1, renderedEye_ = 0;
    std::uint64_t spaceRevision_ = 0, renderedSpace_ = 0;
    std::uint64_t geometryRevision_ = 0;
    std::uint64_t renderedRevision_ = 0;
    std::uint64_t materialRevision_ = 0, maskRevision_ = 0;
    vortex::CameraPose rendered_;
};

void drawPreview(Preview3D& preview, const WallEditor& editor, SDL_Window* window, bool allowInput);
