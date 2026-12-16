#include <SDL3/SDL.h>
#include "workspace.h"
#include "document.h"
#include <iostream>
#include <iomanip>
#include <fstream>

namespace fs=std::filesystem;
namespace vw=vortex::world;
fs::path prepareTrial(const Workspace&,vw::Trial&,std::optional<vortex::CameraPose>);

int main(int argc,char** argv) try {
    if (argc<5) return 2;
    Workspace ws;
    const auto index=std::stoul(argv[3]);
    const auto out=fs::u8path(argv[4]);
    auto& e=ws.tools.editor;
    auto source=openGameSource(argv[1],fs::u8path(argv[2]));
    e.reset(importGameLevel(argv[1],index,source->read(index)));
    ws.files.gamePaths[argv[1]]=argv[2];
    const auto& doc=e.document();
    const auto& original=doc.game->source;
    const auto& grid=original.grid;
    if (argc==6 && std::string(argv[5])=="list") {
        std::cout<<std::setprecision(15);
        for (const auto& [id,s]:doc.sprites) std::cout<<"sprite "<<id<<" "<<s.position.x<<" "<<s.position.y<<" "<<original.entities.at(id-1).kind<<'\n';
        for (const auto& [id,s]:doc.automatic->doors)
            std::cout<<"door "<<id<<" "<<s.spec.drive.locked<<" "<<s.spec.drive.group<<'\n';
        for (const auto& [id,v]:doc.automatic->network->vertices) std::cout<<"vertex "<<id<<" "<<v.x<<" "<<v.y<<'\n';
        for (const auto& [id,p]:doc.automatic->vertical->panels) if (p.active)
            std::cout<<"panel "<<id<<" "<<p.material<<" "<<p.back()<<'\n';
        for (const auto& [id,m]:doc.materials) std::cout<<"art "<<id<<" "<<m.name<<'\n';
        for (std::size_t i=0;i<grid.cells.size();++i) {
            std::cout<<"cell "<<i;
            for (const auto& channel:grid.channels) std::cout<<" "<<int(channel.samples[i]);
            std::cout<<'\n';
        }
        return 0;
    }
    for (int i=5;i<argc;) {
        const std::string action=argv[i++];
        if (i>=argc) return 2;
        const auto id=std::stoull(argv[i++]);
        auto read=[&](){ if (i>=argc) throw std::invalid_argument("missing value"); return std::stod(argv[i++]); };
        bool ok=false;
        if (action=="door") {
            auto door=doc.automatic->doors.at(id);
            door.spec.drive.initial=read();
            door.spec.drive.state=vw::Phase::opening;
            ok=e.author(authoring::EditDoor{id,door});
        } else if (action=="sprite") {
            e.selectSprite(id);
            auto copy=*doc.sprites.find(id);
            copy.second.position={read(),read()};
            ok=e.previewSprite(copy.second);
            e.commit();
        } else if (action=="vertex") ok=e.author(authoring::Move{id,{read(),read()}});
        else if (action=="panel") ok=e.author(authoring::SetWall{id,true,std::uint16_t(read())});
        else if (action=="cell") {
            const auto field=std::size_t(read());
            ok=e.setGameField({"Cell",id,field},std::int64_t(read()));
        }
        if (!ok) throw std::runtime_error("Editor rejected "+action);
    }
    fs::create_directories(out);
    vw::Trial trial;
    const auto app=prepareTrial(ws,trial,{});
    if (app.empty()) throw std::runtime_error("No game runtime");
    if (argc>5 && (!e.dirty() || trial.changes.empty())) throw std::runtime_error("Missing native delta");
    if (SDL_getenv("VORTEX_TEST_LIVE")) {
        if (!SDL_Init(0)) throw std::runtime_error(SDL_GetError());
        ws.play.native=true;
        const auto initial=doc.automatic;
        for (int pass=0;pass<2;++pass) {
            if (!ws.play.start(ws)) throw std::runtime_error(ws.play.error);
            std::string status;
            for (int j=0;j<300;++j) {
                SDL_Delay(40);
                std::ifstream in(ws.play.folder/"status");
                if (std::getline(in,status) && !status.empty()) break;
                int exit{};
                if (SDL_WaitProcess(ws.play.process,false,&exit)) break;
            }
            std::cout<<"session "<<pass<<" "<<status<<std::endl;
            if (status.find("Ready ")!=0) { ws.play.stop(nullptr); throw std::runtime_error("No native frame"); }
            ws.play.pause(nullptr);
            SDL_Delay(180);
            ws.play.pause(nullptr);
            SDL_Delay(250);
            int exit{};
            if (SDL_WaitProcess(ws.play.process,false,&exit)) throw std::runtime_error("Exited while playing");
        }
        ws.play.stop(nullptr);
        if (doc.automatic!=initial || ws.play.running()) throw std::runtime_error("Authoring changed");
        SDL_Quit();
    }
    trial.write(out/"input");
    std::ofstream(out/"capture").put('1');
    std::ofstream(out/"launch")<<app.u8string();
    writeDocument(out/"copy.velevel",doc);
    const auto reloaded=readDocument(out/"copy.velevel");
    if (!(*reloaded.automatic==*doc.automatic) || reloaded.edits!=doc.edits || reloaded.sprites!=doc.sprites)
        throw std::runtime_error("Copy lost edits");
    e.reset(reloaded);
    vw::Trial roundtrip;
    if (prepareTrial(ws,roundtrip,{})!=app || roundtrip.changes.size()!=trial.changes.size())
        throw std::runtime_error("Reloaded trial mismatch");
    std::cout<<app<<" changes="<<trial.changes.size()<<'\n';
    return 0;
} catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
