#pragma once

#include <SDL3/SDL_render.h>
#include <vortex/core/geometry/slide.h>
#include <vortex/core/math/constants.h>
#include <vortex/render/first_person/render_workers.h>
#include <vortex/render/first_person/scene_renderer.h>

#include <cstdint>
#include <memory>
#include <vector>

struct LevelDocument;
class WallEditor;

struct Preview3D {
    static constexpr double fov = vortex::math::pi / 2;
    bool active = false;
    bool captured = false;
    bool waitForKeyRelease = false;
    double mouseDelta = 0;
    vortex::CameraPose camera;

    bool collision = true;
    vortex::SlideSettings slide{8., .01, 6};

    void syncGeometry(const WallEditor& editor);
    bool overlaps(vortex::Point point) const;
    bool place(vortex::CameraPose pose);
    void resetCamera(const LevelDocument& level);
    void navigate(const WallEditor& editor, double forward, double right, double seconds);
    void release(SDL_Window* window);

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
    std::vector<vortex::Segment> segments_;
    bool autoFrame_ = true;
    std::uint64_t geometryRevision_ = 0;
    std::uint64_t renderedRevision_ = 0;
    std::uint64_t materialRevision_ = 0;
    vortex::CameraPose rendered_;
};

void drawPreview(Preview3D& preview, const WallEditor& editor, SDL_Window* window, bool allowInput);
