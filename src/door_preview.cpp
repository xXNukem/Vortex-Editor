#include "door_preview.h"
#include "preview.h"
#include "game.h"
#include <tuple>
#include "walls.h"
#include <SDL3/SDL_init.h>

namespace w = vortex::world;
namespace fp = vortex::first_person;

void DoorPreview::sync(const WallEditor& editor) {
    const auto& drawing = editor.document().automatic;
    if (drawing == drawing_ && document_ == editor.resetRevision()) return;
    const bool reset = document_ != editor.resetRevision();
    if (reset) {
        grant = false;
        design = false;
        actor_.reset();
        sprites_ = spaces_ = 0;
    }
    w::DoorSystem next;
    sound_.clear();
    const auto initial = [](const w::Mechanism& drive) {
        return std::tie(drive.initial,drive.state,drive.group,drive.locked,drive.condition);
    };
    if (drawing) for (const auto& [id,door] : drawing->doors) {
        next.add(id,door.spec);
        if (next.leader(id) == id && !reset && drawing_ && drawing_->doors.count(id) &&
            system.leader(id) == id && initial(system.drive(id)) == initial(next.drive(id))) {
            auto& current = next.state(id);
            current = system.state(id);
            current.fraction = std::min(current.fraction,next.drive(id).maximum);
            if (current.state == w::Phase::open && current.fraction < next.drive(id).maximum)
                current.state = w::Phase::opening;
        }
        sound_[id].phase = next.state(id).state;
    }
    system = std::move(next);
    drawing_ = drawing;
    document_ = editor.resetRevision();
    ++revision;
}

void DoorPreview::tick(const WallEditor& editor,const Preview3D& preview,double dt) {
    sync(editor);
    if (!drawing_ || drawing_->doors.empty()) return;
    actor_.reset();
    if (preview.active) {
        const vortex::Point p{preview.camera.x,preview.camera.y};
        const auto z = preview.spaceAt(p).floor;
        actor_ = Body{p,preview.slide.radius,z,z+preview.bodyHeight};
    }
    if (sprites_ != editor.spriteRevision() || spaces_ != editor.spaceRevision()) {
        sprites_ = editor.spriteRevision();
        spaces_ = editor.spaceRevision();
        blockers_.clear();
        // Native decorations and markers have no guaranteed collision shape.
        const auto& game = editor.document().game;
        for (const auto& [id,s] : editor.document().sprites) {
            if (game && id <= game->source.entities.size()) continue;
            const auto z = preview.spaceAt(s.position).floor+s.z;
            blockers_.push_back({s.position,std::min(8.,s.height*.25),z,z+s.height});
        }
    }
    if (system.advance(dt,actor_,blockers_)) ++revision;
    for (auto& [id,s] : sound_) {
        const auto& clock = system.state(id);
        if (clock.paused) continue;
        const auto phase = clock.state;
        if (phase == w::Phase::opening || phase == w::Phase::closing) {
            if (s.phase != phase) {
                cue(id,phase == w::Phase::opening ? 0 : 1);
                s.remaining = 0;
            }
            if ((s.remaining -= dt) <= 0) {
                cue(id,2);
                s.remaining = .25;
            }
        }
        s.phase = phase;
    }
}

bool DoorPreview::command(Id id,w::Order order,w::Trigger source) {
    if (!system.request(id,order,source,grant)) {
        cue(id,3);
        return false;
    }
    design=true;
    system.state(id).paused = false;
    return true;
}

void DoorPreview::use() {
    if (actor_) if (auto id = system.nearest(*actor_)) command(*id,w::Order::toggle,w::Trigger::manual);
}

void DoorPreview::reset(Id id) {
    system.state(id).reset(system.drive(id));
    design=false;
    for (const auto& pair:sound_) {
        const auto& state=system.state(pair.first);
        if (!state.paused && state.fraction!=system.drive(pair.first).initial) design=true;
    }
    ++revision;
}

void DoorPreview::scrub(Id id,double value) {
    auto& clock = system.state(id);
    clock.seek(system.drive(id),value);
    clock.paused = true;
    ++revision;
}

w::Pose DoorPreview::pose(Id id) const {
    return w::pose(drawing_->doors.at(id).spec,system.state(id).fraction);
}

bool DoorPreview::overlaps(const Body& body) const {
    if (drawing_) for (const auto& [id,d] : drawing_->doors)
        for (const auto& leaf : pose(id)) if (w::overlaps(leaf,body)) return true;
    return false;
}

void DoorPreview::prepare(fp::MovingSurfaces& out,const WallEditor& editor,vortex::Point eye) const {
    out.clear();
    if (!drawing_) return;
    const auto& catalog = editor.document().materials;
    for (const auto& entry : drawing_->doors) {
        const auto id = entry.first;
        const auto& d = entry.second;
        const auto index = d.spec.motion == w::Motion::sequence ?
            w::frameIndex(system.state(id).fraction,d.frames.size()+1) : 0;
        const auto face = [&](unsigned slot) {
            const auto m = index && slot < 2 ? d.frames[index-1] : d.materials[slot];
            const auto it = catalog.find(m);
            return fp::FaceMaterial{m,d.masked && it != catalog.end() && it->second.masked()};
        };
        out.append(pose(id),eye,{face(0),face(1),face(2),face(3),face(4),
                                 d.repeatU,d.repeatV,d.offsetU,d.offsetV,d.mirror});
    }
}

void DoorPreview::cue(Id id,unsigned slot) {
    const auto& d = drawing_->doors.at(id);
    const double dist = actor_ ? w::DoorSystem::distance(d.spec,actor_->center) : 0.;
    test(d.sounds.at(slot),d.volume*(1-dist/d.range));
}

void DoorPreview::test(unsigned cue,double gain) {
    if (!cue || gain <= 0 || cue > 5) return;
    if (!player_) {
        if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            audioError = SDL_GetError();
            return;
        }
        constexpr int rate = 24000;
        std::vector<vortex::audio::Sample> bank;
        for (const double hz : {148.,98.,56.,440.,220.}) {
            vortex::audio::MonoTrack track(rate,.25);
            track.mix(0,.25,[hz](double t) {
                const auto phase = 2*vortex::math::pi*t*(hz+(hz == 56 ? 0 : 60*t));
                return float(.19*std::sin(phase)+.1*std::sin(phase*2.03))*float(std::sin(t*4*vortex::math::pi));
            });
            vortex::audio::Sample sample;
            sample.pcm = track.finish();
            bank.push_back(std::move(sample));
        }
        player_ = std::make_unique<vortex::audio::Player>(vortex::audio::MixerConfig{8,48,1});
        audioError.clear();
        if (!player_->open(rate,std::move(bank),audioError)) { player_.reset(); return; }
    }
    vortex::audio::PlayOptions options;
    options.gain = float(gain);
    player_->play(cue-1,options);
}
