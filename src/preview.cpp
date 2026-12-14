#include "preview.h"
#include "walls.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#ifdef VORTEX_EDITOR_GPU
#include <vortex/gpu/presenter.h>
#endif
#include <vortex/core/geometry/segment.h>
#include <vortex/core/math/constants.h>
#include <vortex/render/first_person/planes/plane_renderer.h>
#include <vortex/render/first_person/raycast/raycast_geometry.h>
#include <vortex/render/first_person/walls/wall_catalog.h>
#include <vortex/render/first_person/sprites/sprite_renderer.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace fp = vortex::first_person;

namespace {
constexpr double wallHeight = 64;
constexpr double eyeHeight = wallHeight / 2;

// PlaneBank owns its two textures by value. Lend it the pixel vectors for the
// synchronous draw, including any walls that use those same images. No other
// editor code accesses the images until the storage is restored on scope exit.
struct FrameMaterials {
    const Materials& materials;
    vortex::PlaneBank bank;
    const TextureImage* floor = nullptr;
    const TextureImage* ceiling = nullptr;
    bool shared = false;

    vortex::planes::Surface surface(const PlaneSurface& plane) const {
        if (!plane.material) return {nullptr, plane.color};
        const auto& entry = materials.at(*plane.material);
        return {entry.image ? &entry.image->texture : nullptr, entry.fallback};
    }

    FrameMaterials(const LevelDocument& level, fp::SceneStyle& style, bool lendPixels) : materials(level.materials) {
        style.planeRepeat = level.planes.repeat;
        style.wallContext = this;
        style.wallMaterial = wall;
        auto bind = [&](const PlaneSurface& plane, std::uint32_t& background) -> const TextureImage* {
            const bool global = level.planes.mode == SurfaceMode::Global;
            const auto color = global ? surface(plane).fallback : plane.color;
            background = vortex::packOpaqueRgb(color.r, color.g, color.b);
            if (!global || !plane.material) return nullptr;
            const auto* image = materials.at(*plane.material).image.get();
            return image && vortex::validTexture(image->texture) ? image : nullptr;
        };
        floor = bind(level.planes.floor, style.floorColor);
        ceiling = bind(level.planes.ceiling, style.ceilingColor);
        if (!lendPixels) {
            floor = ceiling = nullptr;
            return;
        }
        shared = floor && floor == ceiling;
        if (shared) ceiling = nullptr;
        if (floor) std::swap(bank.floor, floor->texture);
        if (ceiling) std::swap(bank.ceiling, ceiling->texture);
        if (floor || ceiling) style.planes = &bank;
    }
    FrameMaterials(const FrameMaterials&) = delete;
    FrameMaterials& operator=(const FrameMaterials&) = delete;
    ~FrameMaterials() {
        if (floor) std::swap(bank.floor, floor->texture);
        if (ceiling) std::swap(bank.ceiling, ceiling->texture);
    }

    static fp::WallSample wall(const void* context, const vortex::RayHit& hit) {
        const auto& frame = *static_cast<const FrameMaterials*>(context);
        const auto it = frame.materials.find(hit.type);
        if (it == frame.materials.end()) return {nullptr, 0, materialColor(hit.type)};
        const auto& entry = it->second;
        fp::WallCatalog catalog;
        catalog.fallback = entry.fallback;
        if (const auto* image = entry.image.get()) {
            if (!image->straight.pixels.empty()) catalog.overrideTexture = &image->straight;
            else if (image == frame.floor) catalog.overrideTexture = &frame.bank.floor;
            else if (image == frame.ceiling) catalog.overrideTexture = &frame.bank.ceiling;
            else catalog.overrideTexture = &image->texture;
        }
        return catalog.sample(hit);
    }
};

void prepare(vortex::PreparedRayScene& scene, std::vector<vortex::PreparedRaySurface>& masked,
             const LevelDocument& level, vortex::Point origin) {
    masked.clear();
    scene.walls.clear();
    scene.walls.reserve(level.supports().size());
    for (const auto& entry : level.supports()) {
        const Wall& wall = entry.second;
        const vortex::Point a{wall.a.x, wall.a.y}, b{wall.b.x, wall.b.y};
        auto surface = vortex::prepareRaySurface(a, b, origin, wall.material, 1.0);
        // U runs left to right on the visible side, independent of drawing order.
        const auto material = level.materials.find(wall.material);
        if (!surface.facesCamera && material != level.materials.end())
            surface = vortex::prepareRaySurface(b, a, origin, wall.material, 1.0);
        if (material != level.materials.end() && material->second.masked()) masked.push_back(surface);
        else scene.walls.push_back(surface);
    }
}
} // namespace

bool Preview3D::drawScene(const WallEditor& editor, const fp::View& view) {
    const fp::SpriteLayer layer{&bank_, &objects_};
    const auto& masked = maskedWalls_;
    auto& pairs = regionMaterials_;
    const auto& level = editor.document();
    fp::SceneStyle style;
    FrameMaterials frame(level, style, !usingGpu);
    const fp::MaskedWallLayer cutouts{masked, [](const void* ctx, std::uint16_t id) {
        const auto& materials = *static_cast<const Materials*>(ctx);
        const auto it = materials.find(id);
        return it != materials.end() && it->second.image ? &it->second.image->indices : nullptr;
    }, &level.materials};
    if (!masked.empty() && !frame.shared) style.maskedWalls = &cutouts;
    // A shared plane image needs a second pass. Request depth now and
    // defer cutouts and billboards until both planes are complete.
    const fp::SpriteLayer depthOnly{};
    if (!layer.objects->empty() || (frame.shared && !masked.empty())) {
        style.layers = frame.shared ? &depthOnly : &layer;
        style.layerCount = 1;
    }
    if (level.planes.mode == SurfaceMode::Regions) {
        // Map iteration matches the prepared ID order. Keep only capacity between frames.
        pairs.clear();
        pairs.reserve(editor.regionSet().size());
        const auto bind = [&](const auto& faces) {
            for (const auto& [id, face] : faces)
                pairs.push_back({frame.surface(face.floor), frame.surface(face.ceiling)});
        };
        if (level.automatic) bind(level.automatic->faces);
        else bind(level.regions);
        const vortex::planes::RegionLayer regions{editor.regionSet(), pairs};
        const bool ok =
#ifdef VORTEX_EDITOR_GPU
            usingGpu ? gpu_->materials.renderWithRegions(gpu_->scene, view, style, regions, {1, 0}, gpu_->sources) :
#endif
            workers_->renderWithRegions(view, style, regions, pixels, buffers);
        pairs.clear();
        return ok;
    }
#ifdef VORTEX_EDITOR_GPU
    if (usingGpu)
        return gpu_->materials.renderSurfaces(gpu_->scene, view, style,
            {frame.surface(level.planes.floor), frame.surface(level.planes.ceiling)}, {1, 0}, gpu_->sources);
#endif
    // Workers finish reading the material bindings before any texture swap.
    if (!workers_->render(view, style, pixels, buffers)) return false;
    if (frame.shared) {
        // Both slots cannot own one vector. Draw the ceiling with the same
        // image and Vortex's wall coverage, leaving the completed floor intact.
        std::swap(frame.bank.floor, frame.bank.ceiling);
        std::swap(frame.floor, frame.ceiling);
        const auto& p = view.projection;
        vortex::planes::render(pixels, view.camera,
            {p.width, p.height, view.planeAndSpriteFocal, p.eyeHeight, view.wallHeight},
            frame.bank, style.planeRepeat, &buffers.wallCoverage);
        if (!masked.empty()) {
            style.maskedWalls = &cutouts;
            if (!workers_->composeMaskedWalls(view, style, pixels, buffers)) return false;
        }
        if (!layer.objects->empty())
            vortex::sprites::render(pixels, buffers.depth, *layer.bank, *layer.objects, view.camera,
                {p.width, p.height, view.planeAndSpriteFocal, p.eyeHeight,
                 buffers.wallDepthColumns.data(), view.spriteReferenceHeight}, vortex::sprites::DepthInput::NoNaN);
    }
    return true;
}

void Preview3D::syncGeometry(const WallEditor& editor) {
    if (geometryRevision_ == editor.revision()) return;
    if (geometryRevision_ < editor.resetRevision()) autoFrame_ = true;
    segments_.clear();
    if (const auto& drawing = editor.document().automatic) {
        const auto& net = *drawing->network;
        segments_.reserve(net.edges.size());
        for (const auto& edge : net.edges) {
            const auto panel = drawing->vertical->panels.find(edge.id);
            if (panel != drawing->vertical->panels.end() && panel->second.active)
                segments_.push_back({net.vertices.at(edge.a), net.vertices.at(edge.b)});
        }
    } else {
        segments_.reserve(editor.walls().size());
        for (const auto& [id, wall] : editor.walls()) segments_.push_back({wall.a, wall.b});
    }
    geometryRevision_ = editor.revision();
    // Frame a new drawing until its first preview or explicit placement.
    if (autoFrame_) resetCamera(editor.document());
}

void Preview3D::syncSprites(const WallEditor& editor) {
    const auto& level = editor.document();
    if (resourceRevision_ != editor.resourceRevision()) {
        const auto count = level.spriteResources.size();
        if (bank_.images.size() != count) {
            bank_.images.resize(count);
            bank_.version.invalidate();
            sources_.resize(count);
        }
        slots_.clear();
        std::size_t index = 0;
        for (const auto& [id, resource] : level.spriteResources) {
            const auto slot = index++;
            const auto& image = resource.image;
            if (!image) {
                if (!bank_.images[slot].indices.empty()) bank_.editImage(slot) = {};
                sources_[slot].reset();
                continue;
            }
            slots_.emplace(id, slot);
            // The bank owns one RGB/mask pair per loaded resource, never per instance.
            if (sources_[slot].lock() != image) {
                bank_.editImage(slot) = {image->texture, image->texture.width / 2,
                                         image->texture.height, image->indices};
                sources_[slot] = image;
            }
        }
        resourceRevision_ = editor.resourceRevision();
    }
    objects_.clear();
    objects_.reserve(level.sprites.size());
    for (const auto& [id, sprite] : level.sprites) {
        const auto slot = slots_.find(sprite.resource);
        if (slot == slots_.end()) continue; // Missing PNG, still editable on the map.
        // Vortex mirrors the anchor too. Keep the authored Z at the bottom.
        objects_.push_back({sprite.position.x, sprite.position.y,
                            sprite.flipY ? sprite.z + sprite.height : sprite.z, sprite.height,
                            slot->second, sprite.flipX, sprite.flipY});
    }
    spriteRevision_ = editor.spriteRevision();
}

bool Preview3D::overlaps(vortex::Point point) const {
    for (const auto& wall : segments_) {
        const auto nearest = vortex::closestSegmentPoint(wall.a, wall.b, point);
        if (std::hypot(point.x - nearest.x, point.y - nearest.y) < slide.radius) return true;
    }
    return false;
}

bool Preview3D::place(vortex::CameraPose pose) {
    if (!std::isfinite(pose.x) || !std::isfinite(pose.y) || !std::isfinite(pose.angle) ||
        (collision && overlaps({pose.x, pose.y}))) return false;
    camera = pose;
    autoFrame_ = false;
    return true;
}

void Preview3D::resetCamera(const LevelDocument& level) {
    camera = {};
    if (level.supports().empty()) return;
    const auto& first = level.supports().begin()->second;
    Point2D low = first.a, high = first.a;
    for (const auto& entry : level.supports()) {
        for (auto point : {entry.second.a, entry.second.b}) {
            low.x = std::min(low.x, point.x);
            low.y = std::min(low.y, point.y);
            high.x = std::max(high.x, point.x);
            high.y = std::max(high.y, point.y);
        }
    }
    // Look towards a corner from the bounds midpoint. No enclosure is implied.
    camera = {low.x * .5 + high.x * .5, low.y * .5 + high.y * .5, vortex::math::pi / 4};
    if (level.supports().size() == 1 || low.x == high.x || low.y == high.y) {
        camera.angle = std::atan2(first.b.y - first.a.y, first.b.x - first.a.x) + vortex::math::pi / 2;
        camera.x -= wallHeight * std::cos(camera.angle);
        camera.y -= wallHeight * std::sin(camera.angle);
    }
}

void Preview3D::navigate(const WallEditor& editor, double forward, double right, double seconds) {
    syncGeometry(editor);
    if (mouseDelta == 0 && forward == 0 && right == 0) return;
    autoFrame_ = false;
    constexpr double speed = 96; // World units per second.
    constexpr double radiansPerUnit = .003;
    camera.angle = std::remainder(camera.angle - std::exchange(mouseDelta, 0.) * radiansPerUnit,
                                  2 * vortex::math::pi);
    const double step = speed * std::clamp(seconds, 0., .1) / std::max(1., std::hypot(forward, right));
    const double x = std::cos(camera.angle), y = std::sin(camera.angle);
    const vortex::Point motion{step * (forward * x + right * y), step * (forward * y - right * x)};
    if (collision) {
        const auto next = vortex::slideCircle(segments_, {camera.x, camera.y}, motion, slide);
        camera.x = next.x;
        camera.y = next.y;
    } else {
        camera.x += motion.x;
        camera.y += motion.y;
    }
}

void Preview3D::release(SDL_Window* window) {
    if (captured) SDL_SetWindowRelativeMouseMode(window, false);
    captured = false;
    waitForKeyRelease = false;
    mouseDelta = 0;
}

void Preview3D::resetGraphics() {
    texture.reset();
#ifdef VORTEX_EDITOR_GPU
    gpu_.reset();
#endif
    usingGpu = false;
    if (!gpuApi.empty()) gpuError.clear();
}

void Preview3D::selectBackend(Backend backend) {
    if (backend == requested && gpuError.empty()) return;
    requested = backend;
    resetGraphics();
}

void Preview3D::retireDocument(const WallEditor& editor) {
    if (documentRevision_ == editor.resetRevision()) return;
    documentRevision_ = editor.resetRevision();
    resetGraphics();
}

#ifdef VORTEX_EDITOR_GPU
bool Preview3D::updateGpu(const WallEditor& editor, const fp::View& view, SDL_Renderer* renderer) {
    if (!gpu_) {
        auto* device = vortex::gpu::presenterDevice(renderer);
        if (!device) return SDL_SetError("No compatible SDL GPU presenter");
        gpu_ = std::make_unique<GpuScene>(device);
    }
    const auto& level = editor.document();
    if (gpu_->catalog != editor.catalogRevision() || gpu_->walls != editor.revision()) {
        // Only catalog changes can retire immutable images or reuse their addresses.
        if (gpu_->catalog != editor.catalogRevision()) gpu_->materials.invalidate();
        gpu_->catalog = editor.catalogRevision();
        gpu_->walls = editor.revision();
        auto& sources = gpu_->sources;
        sources.clear();
        for (const auto& [id, material] : level.materials) {
            sources.push_back({nullptr, material.fallback});
            if (material.image) {
                sources.push_back({&material.image->texture});
                if (!material.image->straight.pixels.empty()) sources.push_back({&material.image->straight});
            }
        }
        for (const auto& [id, wall] : level.supports())
            if (!level.materials.count(wall.material)) sources.push_back({nullptr, materialColor(wall.material)});
    }
    if (!SDL_FlushRenderer(renderer) || !drawScene(editor, view)) return false;
    if (texture) return true;
    const auto props = SDL_CreateProperties();
    if (!props) return false;
    if (SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32) &&
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, view.projection.width) &&
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, view.projection.height) &&
        SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, gpu_->scene.colorTarget()))
        texture.reset(SDL_CreateTextureWithProperties(renderer, props));
    SDL_DestroyProperties(props);
    if (!texture) return false;
    if (SDL_GetPointerProperty(SDL_GetTextureProperties(texture.get()),
                               SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr) != gpu_->scene.colorTarget())
        return SDL_SetError("SDL did not expose the Vortex color attachment");
    return SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_NEAREST);
}
#endif

bool Preview3D::update(const WallEditor& editor, SDL_Renderer* renderer, int width, int height) {
    if (width <= 0 || height <= 0) return false;
    retireDocument(editor);
    syncGeometry(editor);
    const auto& level = editor.document();
    if (!level.supports().empty()) autoFrame_ = false;

    const bool prepareWalls = !texture || renderedRevision_ != editor.revision() ||
                              maskRevision_ != editor.maskRevision() ||
                              camera.x != rendered_.x || camera.y != rendered_.y;
    const bool resize = !texture || width != texture->w || height != texture->h;
    const bool spritesChanged = spriteRevision_ != editor.spriteRevision();
    if (spritesChanged) syncSprites(editor);
    if (!spritesChanged && !resize && !prepareWalls && camera.angle == rendered_.angle &&
        materialRevision_ == editor.materialRevision()) return true;
    if (resize) texture.reset();
    if (prepareWalls) prepare(scene, maskedWalls_, level, {camera.x, camera.y});
    const auto projection = fp::standardProjection(width, height, camera.angle, eyeHeight, fov);
    const fp::View view{camera, projection.columns, wallHeight, projection.planeAndSpriteFocal,
                        scene, nullptr, {0.35, 160}};
#ifdef VORTEX_EDITOR_GPU
    if (requested != Backend::CPU && gpuError.empty()) {
        usingGpu = true;
        if (!updateGpu(editor, view, renderer)) {
            const std::string error = SDL_GetError();
            resetGraphics();
            gpuError = error.empty() ? "GPU scene failed" : error;
            SDL_Log("Using CPU preview. GPU error: %s", gpuError.c_str());
        }
    }
#endif
    if (!usingGpu) {
        if (!texture) {
            texture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888,
                                            SDL_TEXTUREACCESS_STREAMING, width, height));
            if (!texture) return false;
            SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_NEAREST);
        }
        if (!workers_) workers_ = std::make_unique<fp::RenderWorkers>();
        if (!drawScene(editor, view) ||
            !SDL_UpdateTexture(texture.get(), nullptr, pixels.data(), width * int(sizeof(pixels[0])))) {
            texture.reset();
            return false;
        }
    }
    renderedRevision_ = editor.revision();
    materialRevision_ = editor.materialRevision();
    maskRevision_ = editor.maskRevision();
    rendered_ = camera;
    return true;
}

void drawPreview(Preview3D& preview, const WallEditor& editor, SDL_Window* window, bool allowInput) {
    const auto size = ImGui::GetContentRegionAvail();
    if (size.x < 1 || size.y < 1) return preview.release(window);
    const auto& io = ImGui::GetIO();
    const bool click = ImGui::InvisibleButton("##preview", size);
    const bool focused = allowInput && SDL_GetKeyboardFocus() == window && ImGui::IsWindowFocused() &&
                         !io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    if (!focused || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        preview.release(window);
    } else if (click && ImGui::IsItemHovered() && !preview.captured) {
        preview.captured = SDL_SetWindowRelativeMouseMode(window, true);
        preview.waitForKeyRelease = true;
    }
    if (preview.captured) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        // A held shortcut or movement key must not carry into a new capture.
        if (preview.waitForKeyRelease)
            preview.waitForKeyRelease = ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_S) ||
                                        ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_D);
        auto axis = [&](ImGuiKey a, ImGuiKey b) {
            if (io.KeyMods || preview.waitForKeyRelease) return 0;
            return int(ImGui::IsKeyDown(a)) - int(ImGui::IsKeyDown(b));
        };
        preview.navigate(editor, axis(ImGuiKey_W, ImGuiKey_S), axis(ImGuiKey_D, ImGuiKey_A), io.DeltaTime);
    }

    // Match physical pixels up to 4 MP, reducing both axes by the same factor.
    const double w = size.x * io.DisplayFramebufferScale.x;
    const double h = size.y * io.DisplayFramebufferScale.y;
    const double scale = std::min({1., 4096. / std::max(w, h), std::sqrt(4194304. / (w * h))});
    const int width = std::max(1, int(std::round(w * scale)));
    const int height = std::max(1, int(std::round(h * scale)));
    const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    auto* list = ImGui::GetWindowDrawList();
    const char* message = nullptr;
    if (preview.update(editor, SDL_GetRenderer(window), width, height)) {
        auto& platform = ImGui::GetPlatformIO();
        list->AddCallback(platform.DrawCallback_SetSamplerNearest, nullptr);
        list->AddImage(reinterpret_cast<ImTextureID>(preview.texture.get()), min, max);
        list->AddCallback(platform.DrawCallback_SetSamplerLinear, nullptr);
        char status[180];
        const float fps = io.Framerate;
        const bool fallback = preview.requested != Backend::CPU && !preview.gpuError.empty();
        SDL_snprintf(status, sizeof(status), "%s%s  %d x %d   %.0f FPS   %.1f ms%s",
                     preview.usingGpu ? "GPU " : "CPU", preview.usingGpu ? preview.gpuApi.c_str() : "",
                     width, height, fps, fps > 0 ? 1000.f / fps : 0.f,
                     fallback ? "   GPU unavailable (View menu)" : "");
        const auto text = ImGui::CalcTextSize(status);
        list->AddRectFilled(min, {min.x + text.x + 16, min.y + text.y + 8}, IM_COL32(0, 0, 0, 165));
        list->AddText({min.x + 8, min.y + 4}, IM_COL32_WHITE, status);
        if (editor.document().supports().empty() && editor.document().sprites.empty() && !editor.regionSet().size())
            message = "No walls yet. Draw walls in 2D.";
        else if (preview.collision && preview.overlaps({preview.camera.x, preview.camera.y}))
            message = "Camera overlaps a wall. Move away, place in 2D or disable collision.";
    } else {
        preview.release(window);
        message = "Could not render the Vortex preview.";
    }
    if (message) {
        const float pad = ImGui::GetStyle().FramePadding.x;
        const float width = std::max(1.f, size.x - 4 * pad);
        const auto text = ImGui::CalcTextSize(message, nullptr, false, width);
        const ImVec2 pos{min.x + (size.x - text.x) / 2, min.y + (size.y - text.y) / 2};
        list->AddRectFilled({pos.x - pad, pos.y - pad}, {pos.x + text.x + pad, pos.y + text.y + pad},
                            ImGui::GetColorU32(ImGuiCol_PopupBg), pad);
        list->AddText(nullptr, 0, pos, ImGui::GetColorU32(ImGuiCol_Text), message, nullptr, width);
    }
}
