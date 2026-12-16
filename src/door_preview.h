#pragma once

#include "doors.h"
#include <vortex/audio/sdl_player.h>
#include <vortex/render/first_person/walls/moving_surfaces.h>
#include <vortex/world/door_system.h>

class WallEditor;
struct Preview3D;

// The drawing owns authoring data. Playback and audio belong to one viewport.
struct DoorPreview {
    using Id = EdgeId;
    using Body = vortex::world::Cylinder;
    vortex::world::DoorSystem system;
    std::uint64_t revision = 1;
    bool grant = false;
    bool design = false;
    std::string audioError;

    void sync(const WallEditor&);
    void tick(const WallEditor&,const Preview3D&,double dt);
    bool command(Id,vortex::world::Order,vortex::world::Trigger = vortex::world::Trigger::control);
    void use();
    void reset(Id);
    void scrub(Id,double value);
    vortex::world::Pose pose(Id) const;
    bool overlaps(const Body&) const;
    void prepare(vortex::first_person::MovingSurfaces&,const WallEditor&,vortex::Point) const;
    void test(unsigned cue,double gain);
    void closeAudio() { player_.reset(); }

private:
    std::shared_ptr<const authoring::Drawing> drawing_;
    std::optional<Body> actor_;
    std::vector<Body> blockers_;
    std::uint64_t document_ = 0, sprites_ = 0, spaces_ = 0;
    std::unique_ptr<vortex::audio::Player> player_;
    struct Sound { vortex::world::Phase phase{}; double remaining = 0; };
    std::map<Id,Sound> sound_;
    void cue(Id,unsigned slot);
};
