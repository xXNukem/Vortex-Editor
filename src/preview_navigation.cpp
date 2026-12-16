#include "preview.h"
#include "walls.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <vortex/core/geometry/segment.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace {
constexpr double wallHeight = 64;
}

void Preview3D::navigationMenu() {
    if (!ImGui::BeginMenu("3D Navigation")) return;
    const auto field = [](const char* name, double& value, double minimum, double maximum) {
        return ImGui::DragScalar(name,ImGuiDataType_Double,&value,.25f,&minimum,&maximum,"%.2f",
                                 ImGuiSliderFlags_AlwaysClamp);
    };
    bool change = field("Body height",bodyHeight,1,4096);
    change |= field("Eye offset",eyeOffset,.1,bodyHeight);
    change |= field("Max step",maxStep,0,4096);
    eyeOffset = std::min(eyeOffset,bodyHeight);
    if (ImGui::Button("Restore defaults")) {
        eyeOffset = 32;
        bodyHeight = 40;
        maxStep = 8;
        change = true;
    }
    if (change) ImGui::MarkIniSettingsDirty();
    ImGui::EndMenu();
}

void Preview3D::readNavigation(const char* line) {
    double eye, body, step;
    if (std::sscanf(line,"Walking=%lf,%lf,%lf",&eye,&body,&step) == 3 &&
        eye >= .1 && eye <= body && body >= 1 && body <= 4096 && step >= 0 && step <= 4096) {
        eyeOffset = eye;
        bodyHeight = body;
        maxStep = step;
    }
}

void Preview3D::syncGeometry(const WallEditor& editor) {
    const bool geometryChanged = geometryRevision_ != editor.revision() || spaceRevision_ != editor.spaceRevision();
    if (!geometryChanged && cachedStep_ == maxStep && cachedBody_ == bodyHeight) return;
    cachedStep_ = maxStep;
    cachedBody_ = bodyHeight;
    spaceRevision_ = editor.spaceRevision();
    if (geometryChanged) elevations_.rebuild(editor);
    network_.reset();
    if (geometryRevision_ < editor.resetRevision()) autoFrame_ = true;
    segments_.clear();
    if (const auto& drawing = editor.document().automatic) {
        const auto& net = *drawing->network;
        segments_.reserve(net.edges.size());
        network_ = drawing->network;
        for (std::size_t i = 0; i < net.edges.size(); ++i) {
            const auto edge = net.edges[i];
            const auto panel = drawing->vertical->panels.find(edge.id);
            const auto sides = net.topology.sides[i];
            const auto a = editor.space(net.faceIds[sides.left]);
            const auto b = editor.space(net.faceIds[sides.right]);
            const bool wall = panel != drawing->vertical->panels.end() && panel->second.active;
            if (wall || (sides.left != sides.right &&
                (vortex::verticalOpening(a,b).clearance() < bodyHeight || std::abs(a.floor-b.floor) > maxStep)))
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

vortex::VerticalRange Preview3D::spaceAt(vortex::Point point) const {
    if (network_ && !elevations_.spaces.empty()) {
        if (const auto index = network_->regions.locate(point)) return elevations_.spaces.at(*index);
    }
    return {0,64};
}

double Preview3D::eyeZ() const {
    const auto space = spaceAt({camera.x,camera.y});
    const double gap = space.ceiling-space.floor;
    const double margin = std::min(.01,gap/2);
    return space.floor + std::clamp(eyeOffset,margin,gap-margin);
}

bool Preview3D::overlaps(vortex::Point point) const {
    if (spaceAt(point).clearance() < bodyHeight) return true;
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
    if (level.supports().empty()) {
        if (level.automatic && !level.automatic->network->vertices.empty()) {
            const auto& vertices = level.automatic->network->vertices;
            auto low = vertices.begin()->second, high = low;
            for (const auto& entry : vertices) {
                low.x = std::min(low.x,entry.second.x);
                low.y = std::min(low.y,entry.second.y);
                high.x = std::max(high.x,entry.second.x);
                high.y = std::max(high.y,entry.second.y);
            }
            camera = {low.x*.5+high.x*.5,low.y*.5+high.y*.5,0};
        }
        return;
    }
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
        if (spaceAt({camera.x,camera.y}).clearance() < bodyHeight) return;
        const auto next = vortex::slideCircle(segments_, {camera.x, camera.y}, motion, slide);
        if (spaceAt(next).clearance() < bodyHeight) return;
        camera.x = next.x;
        camera.y = next.y;
    } else {
        camera.x += motion.x;
        camera.y += motion.y;
    }
}
