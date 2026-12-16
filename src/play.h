#pragma once
#include "preview.h"
#include "walls.h"
#include <SDL3/SDL_process.h>
struct Workspace;

struct PlaySession {
    bool native=false,paused=false,fromCamera=false;
    std::optional<vortex::CameraPose> origin;
    std::unique_ptr<WallEditor> snapshot;
    Preview3D player;
    SDL_Process* process=nullptr;
    std::filesystem::path folder;
    std::string error;
    bool running() const { return bool(snapshot); }
    bool start(Workspace&,std::optional<vortex::CameraPose> here={});
    void pause(SDL_Window*);
    void stop(SDL_Window*);
    void draw(Workspace&,bool allow);
    void toolbar(Workspace&);
};
