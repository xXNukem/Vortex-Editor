#include "preview.h"
#include "walls.h"
#include "game.h"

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
    double eye, body, step, radius;
    int enabled;
    if (std::sscanf(line,"Player=%lf,%d",&radius,&enabled)==2 &&
        radius>=.01 && radius<=4096 && (enabled==0 || enabled==1)) {
        slide.radius=radius;
        collision=enabled!=0;
    }
    if (std::sscanf(line,"Walking=%lf,%lf,%lf",&eye,&body,&step) == 3 &&
        eye >= .1 && eye <= body && body >= 1 && body <= 4096 && step >= 0 && step <= 4096) {
        eyeOffset = eye;
        bodyHeight = body;
        maxStep = step;
    }
}

void Preview3D::syncGeometry(const WallEditor& editor) {
    doors.sync(editor);
    const bool geometryChanged = geometryRevision_ != editor.revision() || spaceRevision_ != editor.spaceRevision();
    if (!geometryChanged && cachedStep_ == maxStep && cachedBody_ == bodyHeight) return syncBarriers(editor);
    cachedStep_ = maxStep;
    cachedBody_ = bodyHeight;
    spaceRevision_ = editor.spaceRevision();
    if (geometryChanged) elevations_.rebuild(editor);
    network_.reset();
    if (geometryRevision_ < editor.resetRevision()) {
        autoFrame_ = true;
        const auto& game = editor.document().game;
        sourceEye_ = game ? 64 * (game->source.presentation.eyeFraction - .5) : 0;
    }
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
    fixed_ = segments_.size();
    barriers_ = 0;
    geometryRevision_ = editor.revision();
    syncBarriers(editor);
    // Frame a new drawing until its first preview or explicit placement.
    if (autoFrame_) resetCamera(editor.document());
}

void Preview3D::syncBarriers(const WallEditor& editor) {
    const auto& drawing = editor.document().automatic;
    if (!drawing || drawing->doors.empty()) {
        segments_.resize(fixed_);
        return;
    }
    const auto floor = spaceAt({camera.x,camera.y}).floor;
    if (barriers_ == doors.revision && cachedFloor_ == floor) return;
    segments_.resize(fixed_);
    for (const auto& [id,door] : drawing->doors)
        vortex::world::appendBarriers(doors.pose(id),floor,floor+bodyHeight,segments_);
    barriers_ = doors.revision;
    cachedFloor_ = floor;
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
    return space.floor + std::clamp(eyeOffset+sourceEye_+lift,margin,gap-margin);
}

bool Preview3D::overlaps(vortex::Point point) const {
    const auto space = spaceAt(point);
    if (space.clearance() < bodyHeight || doors.overlaps({point,slide.radius,space.floor,space.floor+bodyHeight})) return true;
    for (const auto& wall : segments_) {
        const auto nearest = vortex::closestSegmentPoint(wall.a, wall.b, point);
        if (std::hypot(point.x - nearest.x, point.y - nearest.y) < slide.radius) return true;
    }
    return false;
}

bool Preview3D::place(vortex::CameraPose pose) {
    if (!std::isfinite(pose.x) || !std::isfinite(pose.y) || !std::isfinite(pose.angle) ||
        (collision && overlaps({pose.x, pose.y}))) return false;
    lift=fallSpeed=0;
    camera = pose;
    autoFrame_ = false;
    return true;
}

void Preview3D::resetCamera(const LevelDocument& level) {
    camera = {};
    if (level.game) {
        const auto& src = level.game->source;
        const auto id = src.presentation.start;
        const auto sprite = level.sprites.find(id+1);
        if (id != vortex::world::none && sprite != level.sprites.end()) {
            const auto& p = sprite->second.position;
            auto heading = src.entities.at(id).heading;
            const auto edit = level.edits.find({"Entity",id,0});
            if (edit != level.edits.end()) heading = std::get<double>(edit->second);
            camera = {p.x,p.y,src.presentation.yDown ? -heading : heading};
            autoFrame_ = false;
            return;
        }
    }
    // A standalone moving frame needs the same stand-off as a single
    // fixed panel. Centering the camera on its bounds would trap the body.
    const bool singleDoor = level.supports().empty() && level.automatic && level.automatic->doors.size() == 1;
    if (level.supports().empty() && !singleDoor) {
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
    const auto first = singleDoor ? level.automatic->doors.begin()->second.spec.frame :
        vortex::Segment{level.supports().begin()->second.a,level.supports().begin()->second.b};
    Point2D low = first.a, high = singleDoor ? first.b : first.a;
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
    if (singleDoor || level.supports().size() == 1 || low.x == high.x || low.y == high.y) {
        camera.angle = std::atan2(first.b.y - first.a.y, first.b.x - first.a.x) + vortex::math::pi / 2;
        const auto standOff = singleDoor ?
            wallHeight + level.automatic->doors.begin()->second.spec.thickness*.5 : wallHeight;
        camera.x -= standOff * std::cos(camera.angle);
        camera.y -= standOff * std::sin(camera.angle);
    }
}

void Preview3D::settle(double seconds) {
    if (!gravity || lift<=0) return;
    constexpr double acceleration=384; // World units per second squared.
    const auto dt=std::clamp(seconds,0.,.1);
    lift=std::max(0.,lift-dt*(fallSpeed+.5*acceleration*dt));
    fallSpeed=lift>0?fallSpeed+acceleration*dt:0;
}

void Preview3D::navigate(const WallEditor& editor, double forward, double right, double seconds) {
    syncGeometry(editor);
    if (mouseDelta == 0 && forward == 0 && right == 0) return;
    autoFrame_ = false;
    const double speed = walkSpeed; // World units per second.
    constexpr double radiansPerUnit = .003;
    camera.angle = std::remainder(camera.angle - std::exchange(mouseDelta, 0.) * radiansPerUnit,
                                  2 * vortex::math::pi);
    const double step = speed * std::clamp(seconds, 0., .1) / std::max(1., std::hypot(forward, right));
    const double x = std::cos(camera.angle), y = std::sin(camera.angle);
    const vortex::Point motion{step * (forward * x + right * y), step * (forward * y - right * x)};
    if (collision) {
        if (spaceAt({camera.x,camera.y}).clearance() < bodyHeight) return;
        const auto next = vortex::slideCircle(segments_, {camera.x, camera.y}, motion, slide);
        const auto nextSpace=spaceAt(next);
        if (nextSpace.clearance() < bodyHeight) return;
        if (gravity) {
            lift=std::clamp(lift+spaceAt({camera.x,camera.y}).floor-nextSpace.floor,
                            0.,nextSpace.clearance()-bodyHeight);
            if (!lift) fallSpeed=0;
        }
        camera.x = next.x;
        camera.y = next.y;
    } else {
        camera.x += motion.x;
        camera.y += motion.y;
    }
}
