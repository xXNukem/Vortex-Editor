#include "preview.h"
#include "walls.h"
#include "game.h"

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

// PlaneBank owns its two textures by value. Lend it the pixel vectors for the
// synchronous draw, including any walls that use those same images. No other
// editor code accesses the images until the storage is restored on scope exit.
struct FrameMaterials {
    const Materials& materials;
    vortex::PlaneBank bank;
    const TextureImage* floor = nullptr;
    const TextureImage* ceiling = nullptr;
    bool shared = false;
    const vortex::world::Level* source = nullptr;
    vortex::planes::Backdrop background{};

    vortex::planes::Surface surface(const PlaneSurface& plane) const {
        if (!plane.material) return {nullptr, plane.color, nullptr, background.full};
        const auto& entry = materials.at(*plane.material);
        if (source && entry.masked())
            return {&entry.image->texture,entry.fallback,&entry.image->indices,entry.image->transparent};
        return {entry.image ? &entry.image->texture : nullptr, entry.fallback};
    }

    FrameMaterials(const LevelDocument& level, fp::SceneStyle& style, bool lendPixels, double angle) : materials(level.materials) {
        source = level.game ? &level.game->source : nullptr;
        if (level.game) {
            const auto& view = level.game->source.presentation;
            const auto it = materials.find(static_cast<std::uint16_t>(view.panorama+1));
            if (view.panorama != vortex::world::none && it != materials.end() && it->second.image) {
                const auto* texture = &it->second.image->texture;
                const auto u = view.phase-angle/(2*vortex::math::pi);
                const auto first = int((u-std::floor(u))*view.period);
                background = {texture,first,view.columns ? view.columns : texture->width,
                              view.rows ? view.rows : texture->height,view.fullBackground};
                if (!background.valid()) background = {texture,0,texture->width,texture->height,view.fullBackground};
            }
        }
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
        auto sample = hit;
        if (frame.source && hit.type && hit.type <= frame.source->materials.size())
            sample.textureSpan *= frame.source->materials[hit.type-1].widthFraction;
        return catalog.sample(sample);
    }
};

bool prepare(vortex::PreparedRayScene& scene, std::vector<vortex::PreparedRaySurface>& masked,
             const LevelDocument& level, vortex::Point origin, std::vector<WallId>& opaque) {
    bool changed = false;
    masked.clear();
    scene.walls.clear();
    scene.walls.reserve(level.supports().size());
    for (const auto& entry : level.supports()) {
        const Wall& wall = entry.second;
        const vortex::Point a{wall.a.x, wall.a.y}, b{wall.b.x, wall.b.y};
        auto surface = vortex::prepareRaySurface(a, b, origin, wall.material, 1.0);
        // U runs left to right on the visible side, independent of drawing order.
        if (surface.facesCamera && wall.right) surface.material = *wall.right;
        const auto material = level.materials.find(surface.material);
        if (!surface.facesCamera && material != level.materials.end())
            surface = vortex::prepareRaySurface(b, a, origin, wall.material, 1.0);
        if (material != level.materials.end() && material->second.masked()) masked.push_back(surface);
        else {
            const auto i = scene.walls.size();
            if (i == opaque.size()) { opaque.push_back(wall.id); changed = true; }
            else if (opaque[i] != wall.id) { opaque[i] = wall.id; changed = true; }
            scene.walls.push_back(surface);
        }
    }
    changed |= opaque.size() != scene.walls.size();
    opaque.resize(scene.walls.size());
    return changed;
}
} // namespace

bool Preview3D::drawScene(const WallEditor& editor, const fp::View& view) {
    const fp::SpriteLayer layer{&bank_, &objects_};
    const auto& masked = maskedWalls_;
    auto& pairs = regionMaterials_;
    const auto& level = editor.document();
    fp::SceneStyle style;
    FrameMaterials frame(level, style, !usingGpu,view.camera.angle);
    fp::MaskedWallLayer cutouts{masked, [](const void* ctx, std::uint16_t id) {
        const auto& materials = *static_cast<const Materials*>(ctx);
        const auto it = materials.find(id);
        return it != materials.end() && it->second.image ? &it->second.image->indices : nullptr;
    }, &level.materials};
    if (!moving_.faces.empty() || !moving_.caps.empty()) cutouts.moving = &moving_;
    const bool hasCutouts = !masked.empty() || cutouts.moving;
    auto regionalWalls = cutouts;
    if (!elevations_.spaces.empty()) {
        regionalWalls.bands = &elevations_.bands;
        style.maskedWalls = &regionalWalls;
    } else if (hasCutouts && !frame.shared) style.maskedWalls = &cutouts;
    // A shared plane image needs a second pass. Request depth now and
    // defer cutouts and billboards until both planes are complete.
    const fp::SpriteLayer depthOnly{};
    if (!layer.objects->empty() || (frame.shared && hasCutouts)) {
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
        const vortex::planes::RegionLayer regions{editor.regionSet(), pairs,
            elevations_.spaces.empty() ? nullptr : &elevations_.spaces,frame.background};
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
        if (hasCutouts) {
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
            if (!image || image->transparent) {
                if (!bank_.images[slot].indices.empty()) bank_.editImage(slot) = {};
                sources_[slot].reset();
                continue;
            }
            slots_.emplace(id, slot);
            // The bank owns one RGB/mask pair per loaded resource, never per instance.
            if (sources_[slot].lock() != image) {
                auto x = image->texture.width/2, y = image->texture.height;
                if (level.game && id && id <= level.game->source.materials.size()) {
                    if (const auto& anchor = level.game->source.materials[id-1].anchor) {
                        x = (*anchor)[0];
                        y = (*anchor)[1];
                    }
                }
                bank_.editImage(slot) = {image->texture,x,y,image->indices};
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
        const auto space = spaceAt(sprite.position);
        if (space.solid) continue;
        const double z = space.floor + sprite.z;
        const bool anchored = level.game && sprite.resource <= level.game->source.materials.size() &&
                              level.game->source.materials[sprite.resource-1].anchor;
        objects_.push_back({sprite.position.x, sprite.position.y,
                            sprite.flipY && !anchored ? z + sprite.height : z, sprite.height,
                            slot->second, sprite.flipX, sprite.flipY});
    }
    spriteRevision_ = editor.spriteRevision();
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
    if (gpu_->catalog != editor.catalogRevision() || gpu_->walls != editor.revision() ||
        gpu_->spaces != editor.spaceRevision() || gpu_->finishes != editor.materialRevision()) {
        gpu_->finishes = editor.materialRevision();
        gpu_->spaces = editor.spaceRevision();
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
        if (level.automatic) for (const auto& [id,d] : level.automatic->doors) {
            const auto fallback = [&](auto material) {
                if (!level.materials.count(material)) sources.push_back({nullptr,materialColor(material)});
            };
            for (auto material : d.materials) fallback(material);
            for (auto material : d.frames) fallback(material);
        }
        for (const auto& edge : elevations_.boundaries) {
            for (const auto* side : {&edge.left,&edge.right})
                for (auto material : {side->lower,side->upper,side->solid})
                    if (!level.materials.count(material)) sources.push_back({nullptr,materialColor(material)});
        }
        for (const auto& [id, wall] : level.supports()) {
            if (!level.materials.count(wall.material)) sources.push_back({nullptr, materialColor(wall.material)});
            if (wall.right && !level.materials.count(*wall.right)) sources.push_back({nullptr, materialColor(*wall.right)});
        }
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
    if (!level.supports().empty() || editor.regionSet().size()) autoFrame_ = false;

    const bool prepareWalls = !texture || renderedSpace_ != editor.spaceRevision() || renderedRevision_ != editor.revision() ||
                              maskRevision_ != editor.maskRevision() ||
                              camera.x != rendered_.x || camera.y != rendered_.y;
    const bool resize = !texture || width != texture->w || height != texture->h;
    const double eyeHeight = eyeZ();
    const bool spritesChanged = spriteRevision_ != editor.spriteRevision() ||
                                renderedSpace_ != editor.spaceRevision();
    if (spritesChanged) syncSprites(editor);
    const bool motion = renderedMotion_ != doors.revision;
    if (!motion && !spritesChanged && !resize && !prepareWalls && renderedEye_ == eyeHeight && camera.angle == rendered_.angle &&
        materialRevision_ == editor.materialRevision()) return true;
    if (resize) texture.reset();
    if (motion || prepareWalls || materialRevision_ != editor.materialRevision()) {
        doors.prepare(moving_,editor,{camera.x,camera.y});
        auto& opaque = scene.dynamicSurfaces;
        opaque.clear();
        // Full opaque leaves can terminate the ray just like native opening
        // surfaces. Retain the interval pass for cutouts and transformed UVs.
        if (elevations_.spaces.empty()) {
            auto& faces = moving_.faces;
            const auto promote = [&](const fp::VerticalBand& face) {
                if (face.masked || face.bottom != 0 || face.top != wallHeight ||
                    face.u != 0 || face.du != 1 || face.v != 0 || face.dv != 1) return false;
                opaque.push_back(face.surface);
                return true;
            };
            faces.erase(std::remove_if(faces.begin(),faces.end(),promote),faces.end());
        }
    }
    if (prepareWalls) {
        if (elevations_.spaces.empty()) {
            const bool changed = prepare(scene,maskedWalls_,level,{camera.x,camera.y},opaqueWalls_);
            if (changed || renderedRevision_ != editor.revision() || renderedSpace_ != editor.spaceRevision()) {
                rayGrid_.reset();
                if (scene.walls.size() >= vortex::StaticRayGrid::minimumWalls)
                    rayGrid_ = std::make_unique<vortex::StaticRayGrid>([&](auto visit) {
                        for (const auto& wall : scene.walls) visit(wall.start,wall.finish);
                    });
            }
        } else {
            rayGrid_.reset();
            scene.walls.clear();
            maskedWalls_.clear();
            elevations_.prepare(level,{camera.x,camera.y});
        }
    }
    const auto lens = level.game ? level.game->source.presentation.horizontalFov : 0.;
    const auto projection = fp::standardProjection(width, height, camera.angle, eyeHeight, lens > 0 ? lens : fov);
    const fp::View view{camera, projection.columns, wallHeight, projection.planeAndSpriteFocal,
                        scene, rayGrid_ && rayGrid_->valid() ? rayGrid_.get() : nullptr, {0.35, 160}};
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
    renderedMotion_ = doors.revision;
    renderedRevision_ = editor.revision();
    renderedSpace_ = editor.spaceRevision();
    materialRevision_ = editor.materialRevision();
    maskRevision_ = editor.maskRevision();
    renderedEye_ = eyeHeight;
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
        if (ImGui::IsKeyPressed(ImGuiKey_E,false)) preview.doors.use();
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
        if (editor.document().supports().empty() && editor.document().sprites.empty() && !editor.regionSet().size() && (!editor.document().automatic || editor.document().automatic->doors.empty()))
            message = "No walls yet. Draw walls in 2D.";
        else if (preview.collision && preview.overlaps({preview.camera.x, preview.camera.y}))
            message = "Insufficient clearance. Move away, place in 2D or disable collision.";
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
