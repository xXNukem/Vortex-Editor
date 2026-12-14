#include "preview.h"
#include "walls.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <vortex/core/geometry/segment.h>
#include <vortex/core/math/constants.h>
#include <vortex/render/first_person/planes/plane_renderer.h>
#include <vortex/render/first_person/raycast/raycast_geometry.h>
#include <vortex/render/first_person/walls/wall_catalog.h>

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
    const TextureImage* floor;
    const TextureImage* ceiling;
    bool shared;

    const TextureImage* resolve(const PlaneSurface& plane, std::uint32_t& background) const {
        const auto item = plane.material ? materials.find(*plane.material) : materials.end();
        const auto* entry = item == materials.end() ? nullptr : &item->second;
        const auto color = entry ? entry->fallback : plane.color;
        background = vortex::packOpaqueRgb(color.r, color.g, color.b);
        return entry && entry->image && vortex::validTexture(entry->image->texture) ? entry->image.get() : nullptr;
    }

    FrameMaterials(const LevelDocument& level, fp::SceneStyle& style)
        : materials(level.materials), floor(resolve(level.planes.floor, style.floorColor)),
          ceiling(resolve(level.planes.ceiling, style.ceilingColor)), shared(floor && floor == ceiling) {
        if (shared) ceiling = nullptr;
        if (floor) std::swap(bank.floor, floor->texture);
        if (ceiling) std::swap(bank.ceiling, ceiling->texture);
        if (floor || ceiling) style.planes = &bank;
        style.planeRepeat = level.planes.repeat;
        style.wallContext = this;
        style.wallMaterial = wall;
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
            if (image == frame.floor) catalog.overrideTexture = &frame.bank.floor;
            else if (image == frame.ceiling) catalog.overrideTexture = &frame.bank.ceiling;
            else catalog.overrideTexture = &image->texture;
        }
        return catalog.sample(hit);
    }
};

bool renderScene(fp::RenderWorkers& workers, const LevelDocument& level, const fp::View& view,
                 std::vector<std::uint32_t>& pixels, fp::RenderBuffers& buffers) {
    fp::SceneStyle style;
    FrameMaterials frame(level, style);
    // Workers finish reading the material bindings before any texture swap.
    if (!workers.render(view, style, pixels, buffers)) return false;
    if (frame.shared) {
        // Both slots cannot own one vector. Draw the ceiling with the same
        // image and Vortex's wall coverage, leaving the completed floor intact.
        std::swap(frame.bank.floor, frame.bank.ceiling);
        std::swap(frame.floor, frame.ceiling);
        const auto& p = view.projection;
        vortex::planes::render(pixels, view.camera,
            {p.width, p.height, view.planeAndSpriteFocal, p.eyeHeight, view.wallHeight},
            frame.bank, style.planeRepeat, &buffers.wallCoverage);
    }
    return true;
}

void prepare(vortex::PreparedRayScene& scene, const LevelDocument& level, vortex::Point origin) {
    scene.walls.clear();
    scene.walls.reserve(level.walls.size());
    for (const auto& entry : level.walls) {
        const Wall& wall = entry.second;
        const vortex::Point a{wall.a.x, wall.a.y}, b{wall.b.x, wall.b.y};
        auto surface = vortex::prepareRaySurface(a, b, origin, wall.material, 1.0);
        // U runs left to right on the visible side, independent of drawing order.
        if (!surface.facesCamera && level.materials.count(wall.material))
            surface = vortex::prepareRaySurface(b, a, origin, wall.material, 1.0);
        scene.walls.push_back(surface);
    }
}
} // namespace

void Preview3D::syncGeometry(const WallEditor& editor) {
    if (geometryRevision_ == editor.revision()) return;
    if (geometryRevision_ < editor.resetRevision()) autoFrame_ = true;
    segments_.clear();
    segments_.reserve(editor.walls().size());
    for (const auto& entry : editor.walls()) {
        const auto& wall = entry.second;
        segments_.push_back({{wall.a.x, wall.a.y}, {wall.b.x, wall.b.y}});
    }
    geometryRevision_ = editor.revision();
    // Frame a new drawing until its first preview or explicit placement.
    if (autoFrame_) resetCamera(editor.document());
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
    if (level.walls.empty()) return;
    const auto& first = level.walls.begin()->second;
    Point2D low = first.a, high = first.a;
    for (const auto& entry : level.walls) {
        for (auto point : {entry.second.a, entry.second.b}) {
            low.x = std::min(low.x, point.x);
            low.y = std::min(low.y, point.y);
            high.x = std::max(high.x, point.x);
            high.y = std::max(high.y, point.y);
        }
    }
    // Look towards a corner from the bounds midpoint. No enclosure is implied.
    camera = {low.x * .5 + high.x * .5, low.y * .5 + high.y * .5, vortex::math::pi / 4};
    if (level.walls.size() == 1 || low.x == high.x || low.y == high.y) {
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

bool Preview3D::update(const WallEditor& editor, SDL_Renderer* renderer, int width, int height) {
    if (width <= 0 || height <= 0) return false;
    syncGeometry(editor);
    const auto& level = editor.document();
    if (!level.walls.empty()) autoFrame_ = false;

    const bool prepareWalls = !texture || renderedRevision_ != editor.revision() ||
                              camera.x != rendered_.x || camera.y != rendered_.y;
    const bool resize = !texture || width != texture->w || height != texture->h;
    if (!resize && !prepareWalls && camera.angle == rendered_.angle &&
        materialRevision_ == editor.materialRevision()) return true;
    if (resize) {
        texture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888,
                                        SDL_TEXTUREACCESS_STREAMING, width, height));
        if (!texture) return false;
        SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_NEAREST);
    }

    if (prepareWalls) prepare(scene, level, {camera.x, camera.y});
    const auto projection = fp::standardProjection(width, height, camera.angle, eyeHeight, fov);
    const fp::View view{camera, projection.columns, wallHeight, projection.planeAndSpriteFocal,
                        scene, nullptr, {0.35, 160}};
    if (!workers_) workers_ = std::make_unique<fp::RenderWorkers>();
    if (!renderScene(*workers_, level, view, pixels, buffers) ||
        !SDL_UpdateTexture(texture.get(), nullptr, pixels.data(), width * int(sizeof(pixels[0])))) {
        texture.reset();
        return false;
    }
    renderedRevision_ = editor.revision();
    materialRevision_ = editor.materialRevision();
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
        if (editor.walls().empty()) message = "No walls yet. Draw walls in 2D.";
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
