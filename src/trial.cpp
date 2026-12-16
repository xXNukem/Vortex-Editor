#include "workspace.h"
#include "game_document.h"
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace vw=vortex::world;
using C=vw::Change;
namespace {
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(std::string("Game Runtime cannot reproduce ")+why+". Use Vortex Preview.");
}
bool same(Point2D a,Point2D b) { return a.x==b.x && a.y==b.y; }
template<class Map>
bool resources(const Map& a,const Map& b) {
    if (a.size()!=b.size()) return false;
    for (const auto& [id,entry]:a) {
        if (!b.count(id)) return false;
        const auto& original=b.at(id);
        if (entry.reference!=original.reference || entry.name!=original.name ||
            bool(entry.image)!=bool(original.image) || (entry.image && entry.image->bytes!=original.image->bytes))
            return false;
    }
    return true;
}
}

std::filesystem::path prepareTrial(const Workspace& w,vw::Trial& trial,std::optional<vortex::CameraPose> here) {
    const auto& doc=w.tools.editor.document();
    require(doc.game && doc.automatic,"a standalone level");
    const auto& data=*doc.game;
    const auto found=w.files.gamePaths.find(data.provider);
    require(found!=w.files.gamePaths.end() && !found->second.empty(),"missing originals. Set the resource path in Open Game Level");
    trial.resources=std::filesystem::absolute(std::filesystem::u8path(found->second));
    trial.ordinal=data.ordinal;
    trial.changes.clear();
    auto source=openGameSource(data.provider,trial.resources);
    auto baseline=importGameLevel(data.provider,data.ordinal,source->read(data.ordinal));
    auto metadata=encodeGame(doc);
    metadata["edits"]=nlohmann::json::array();
    require(metadata==encodeGame(baseline),"a changed source snapshot");
    require(resources(doc.materials,baseline.materials) && resources(doc.spriteResources,baseline.spriteResources),
            "replaced or additional assets");
    for (const auto& [id,m]:doc.materials) {
        const auto c=baseline.materials.at(id).fallback;
        require(c.r==m.fallback.r && c.g==m.fallback.g && c.b==m.fallback.b,"changed fallback colors");
    }
    require(doc.planes==baseline.planes,"a changed level background or texture scale");
    const auto& src=data.source;
    const auto native=[&](Point2D p) {return Point2D{p.x/data.scale(),p.y/data.scale()*(src.presentation.yDown?-1:1)};};
    const auto& drawing=*doc.automatic;
    auto expected=*baseline.automatic;
    auto net=std::make_shared<authoring::Network>(*expected.network);
    expected.network=net;
    for (auto& [id,p]:net->vertices) {
        const auto next=drawing.network->vertices.find(id);
        require(next!=drawing.network->vertices.end(),"a removed vertex");
        if (same(p,next->second)) continue;
        const auto after=native(next->second);
        const auto count=trial.changes.size();
        for (std::size_t j=0;j<src.boundaries.size();++j) {
            const auto& edge=src.boundaries[j].line;
            for (unsigned end=0;end<2;++end) if (same(data.position(end?edge.b:edge.a),p))
                trial.changes.push_back({C::endpoint,j,end,{after.x,after.y}});
        }
        require(count!=trial.changes.size(),"movement off the native grid");
        p=next->second;
    }
    auto vertical=std::make_shared<authoring::Vertical>(*expected.vertical);
    expected.vertical=vertical;
    for (auto& [id,p]:vertical->panels) {
        const auto& panels=drawing.vertical->panels;
        require(panels.count(id),"a removed wall");
        const auto& after=panels.at(id);
        if (p.material==after.material && p.back()==after.back()) continue;
        const auto& edges=baseline.automatic->network->edges;
        const auto it=std::find_if(edges.begin(),edges.end(),[key=id](auto e){return e.id==key;});
        require(it!=edges.end(),"an unknown wall");
        const auto a=baseline.automatic->network->vertices.at(it->a),b=baseline.automatic->network->vertices.at(it->b);
        const auto binding=data.boundaries.find(id);
        if (binding!=data.boundaries.end()) {
            require(binding->second.size()==1,"ambiguous coincident surfaces");
            const auto index=binding->second.front();
            const auto line=src.boundaries.at(index).line;
            const auto first=data.position(line.a),last=data.position(line.b);
            const bool reversed=same(a,last) && same(b,first);
            require(reversed || (same(a,first) && same(b,last)),"a partial native face");
            const auto front=reversed?after.material:after.back();
            const auto back=reversed?after.back():after.material;
            require(front && (front==back || back==(reversed?p.back():p.material)),"a distinct rear material");
            trial.changes.push_back({C::surface,index,std::size_t(front-1)});
        } else {
            const auto cells=data.cells.find(id);
            require(cells!=data.cells.end() && cells->second.size()==1 && after.material &&
                    after.back()==after.material,"a partial cell material");
            trial.changes.push_back({C::surface,cells->second.front(),std::size_t(after.material-1),{1}});
        }
        p.assign(after.material,after.back());
    }
    for (auto& [id,door]:expected.doors) {
        require(drawing.doors.count(id),"a removed mechanism");
        const auto& after=drawing.doors.at(id);
        if (door==after) continue;
        require(bool(door.source),"a custom door");
        const auto& drive=after.spec.drive;
        trial.changes.push_back({C::door,*door.source,0,{drive.initial,double(drive.locked),double(drive.state)}});
        door.spec.drive.initial=drive.initial;
        door.spec.drive.locked=drive.locked;
        door.spec.drive.state=drive.state;
        require(door==after,"custom door geometry, timing or materials");
    }
    require(expected==drawing,"changed topology, heights or unmapped finishes");
    require(doc.sprites.size()==baseline.sprites.size(),"added or removed entities");
    for (const auto& [id,obj]:doc.sprites) {
        require(baseline.sprites.count(id),"new entity IDs");
        auto before=baseline.sprites.at(id);
        const auto heading=doc.edits.find({"Entity",id-1,0});
        if (before==obj && heading==doc.edits.end()) continue;
        before.position=obj.position;
        require(before==obj,"entity art, scale or elevation");
        const auto p=native(obj.position);
        const auto a=heading==doc.edits.end()?src.entities.at(id-1).heading:std::get<double>(heading->second);
        trial.changes.push_back({id-1==src.presentation.start?C::start:C::entity,id-1,0,{p.x,p.y,a}});
    }
    for (const auto& [key,v]:doc.edits) {
        const auto& [category,id,field]=key;
        if (category=="Entity" && !field) continue;
        if (category=="Cell") trial.changes.push_back({C::cell,id,field,{double(std::get<std::int64_t>(v))}});
        else if (category=="Dynamic" && !field)
            trial.changes.push_back({C::door,id,1,{std::get<double>(v)}});
        else require(false,"a provider property without a runtime binding");
    }
    if (here) {
        const auto p=native({here->x,here->y});
        trial.changes.push_back({C::start,src.presentation.start,1,{p.x,p.y,src.presentation.yDown?-here->angle:here->angle}});
    }
    return source->prepare(trial);
}
