#include "spatial_scene.h"
#include "game.h"
#include <SDL3/SDL.h>
#ifdef VORTEX_EDITOR_GPU
#include <vortex/gpu/presenter.h>
#endif

using namespace vortex::perspective;
using vortex::spatial::at;
using K=SurfaceKind;
namespace {
Tile solid(vortex::Rgb c) { return {vortex::packOpaqueRgb(c.r,c.g,c.b)}; }
Quad vertical(Point2D a,Point2D b,double bottom,double top,Tile tile,std::uint32_t tag,
              double u=0,double du=1,double v=0,double dv=1) {
    return {{Vertex{at(a,bottom),u,v+dv},Vertex{at(b,bottom),u+du,v+dv},
             Vertex{at(b,top),u+du,v},Vertex{at(a,top),u,v}},tile,tag};
}
}
const char* Surface::name() const {
    static constexpr const char* labels[]={"","Floor","Ceiling","Wall","Lower","Upper","Solid",
                                           "Door","Entity","Vertex","Boundary","Mechanism"};
    return labels[unsigned(kind)];
}
std::uint32_t SpatialScene::identify(Surface s) {
    auto entry=tags.emplace(s,std::uint32_t(surfaces.size()));
    if (entry.second) surfaces.push_back(s);
    return entry.first->second;
}
std::uint32_t SpatialScene::tag(Surface s) const {
    const auto it=tags.find(s);
    return it==tags.end()?0:it->second;
}
SpatialScene::Tile SpatialScene::tile(const Surface& s) const {
    const auto id=s.material.value_or(0);
    const auto it=materials_.find(id);
    return it==materials_.end()?solid(materialColor(id)):it->second;
}
void SpatialScene::build(const WallEditor& editor) {
    const auto& doc=editor.document();
    fixed.clear();
    tags.clear();
    surfaces.resize(1);
    std::map<RegionId,std::vector<vortex::Segment>> rings;
    const bool repartition=!doc.automatic || planar_!=doc.automatic->network;
    if (doc.automatic) {
        const auto& drawing=*doc.automatic;
        const auto& net=*drawing.network;
        std::vector<vortex::first_person::VerticalBand> bands;
        std::map<WallId,const Wall*> supports;
        for (std::size_t i=0;i<net.edges.size();++i) {
            const auto& e=net.edges[i];
            const auto sides=net.topology.sides[i];
            const auto left=net.faceIds[sides.left],right=net.faceIds[sides.right];
            const auto edge=Elevations::describe(editor,i);
            if (repartition && left!=right) {
                if (left) rings[left].push_back({edge.a,edge.b});
                if (right) rings[right].push_back({edge.a,edge.b});
            }
            const auto panel=drawing.vertical->panels.find(e.id);
            if (panel!=drawing.vertical->panels.end() && panel->second.active) {
                const auto it=drawing.vertical->supports.find(panel->second.id);
                if (it!=drawing.vertical->supports.end()) supports[panel->second.support]=&it->second;
            }
            for (unsigned side=0;side<2;++side) {
                const auto a=side?edge.a:edge.b,b=side?edge.b:edge.a;
                const auto& nearSide=side?edge.right:edge.left;
                const auto& farSide=side?edge.left:edge.right;
                bands.clear();
                vortex::first_person::appendBoundary(bands,edge.a,edge.b,{a.x+b.y-a.y,a.y+a.x-b.x},
                                                      edge.left,edge.right);
                for (const auto& band:bands) {
                    const auto kind=nearSide.physical?K::Wall:farSide.space.solid?K::Solid:
                        band.bottom==nearSide.space.floor && farSide.space.floor>nearSide.space.floor?K::Lower:K::Upper;
                    Surface s{kind,e.id,side,side?left:right,band.surface.material};
                    double u=0,du=1;
                    if (kind==K::Wall && panel!=drawing.vertical->panels.end()) {
                        const auto& support=*supports.at(panel->second.support);
                        const auto len=support.length();
                        du=std::hypot(b.x-a.x,b.y-a.y)/len;
                        const auto start=side?support.a:support.b;
                        u=std::hypot(a.x-start.x,a.y-start.y)/len;
                    }
                    fixed.push_back(vertical(a,b,band.bottom,band.top,tile(s),identify(s),u,du));
                }
                if (doc.game && doc.game->source.grid.secondaryHeights) {
                    using F=authoring::Finish;
                    const auto& overrides=drawing.vertical->overrides;
                    const auto it=overrides.find({e.id,side?F::BandRight:F::BandLeft});
                    if (it==overrides.end()) continue;
                    const auto z=*doc.game->source.grid.secondaryHeights;
                    Surface s{K::Wall,e.id,side+2,0,it->second};
                    fixed.push_back(vertical(a,b,z.floor*doc.game->scale(),z.ceiling*doc.game->scale(),tile(s),identify(s)));
                }
            }
        }
    } else {
        for (const auto& [id,w]:doc.walls) for (unsigned j=0;j<2;++j) {
            Surface s{K::Wall,id,j,0,w.material};
            fixed.push_back(vertical(j?w.a:w.b,j?w.b:w.a,0,64,tile(s),identify(s)));
        }
        for (const auto& [id,r]:doc.regions) {
            auto a=r.contour.back();
            for (auto b:r.contour) { rings[id].push_back({a,b}); a=b; }
        }
    }
    const bool global=doc.planes.mode==SurfaceMode::Global;
    if (repartition) {
        planar_=doc.automatic?doc.automatic->network:nullptr;
        spans_.clear();
        if (global || rings.empty()) {
            rings.clear();
            rings[0]={{{-32768,-32768},{-32768,32768}},{{32768,32768},{32768,-32768}}};
        }
        for (const auto& [id,edges]:rings) {
            auto& out=spans_[id];
            vortex::spatial::trapezoids(edges,[&](auto points){out.push_back(points);});
        }
    }
    for (const auto& entry:spans_) {
        const auto id=entry.first;
        const auto& spans=entry.second;
        const auto z=editor.space(id);
        if (z.solid) continue;
        const auto finish=[&](bool top) {
            if (!id) return top?doc.planes.ceiling:doc.planes.floor;
            if (doc.automatic) {
                const auto& r=doc.automatic->faces.at(id);
                return top?r.ceiling:r.floor;
            }
            const auto& r=doc.regions.at(id);
            return top?r.ceiling:r.floor;
        };
        for (const auto& points:spans) {
            for (const bool top:{false,true}) {
                const auto plane=finish(top);
                Surface s{top?K::Ceiling:K::Floor,id,0,id,plane.material};
                Quad q{{},plane.material?tile(s):solid(plane.color),identify(s)};
                for (int j=0;j<4;++j) {
                    const auto p=points[top?3-j:j];
                    q.corners[j]={at(p,top?z.ceiling:z.floor),p.x/doc.planes.repeat,-p.y/doc.planes.repeat};
                }
                fixed.push_back(q);
            }
        }
    }
    fixedTags_=surfaces.size();
    ++geometry;
}

void SpatialScene::animate(const WallEditor& editor,const DoorPreview& playback) {
    const auto& doc=editor.document();
    actors.clear();
    billboards_.clear();
    while (surfaces.size()>fixedTags_) {
        tags.erase(surfaces.back());
        surfaces.pop_back();
    }
    namespace w=vortex::world;
    if (doc.automatic) for (const auto& entry:doc.automatic->doors) {
        const auto id=entry.first;
        const auto& door=entry.second;
        const auto frame=door.spec.motion==w::Motion::sequence ?
            w::frameIndex(playback.system.state(id).fraction,door.frames.size()+1):0;
        const double du=door.repeatU*(door.mirror?-1:1);
        const double u=door.offsetU+(door.mirror?1:0);
        const auto texture=[&](Surface s) {
            const auto m=s.material.value_or(0);
            return !door.masked && opaque_.count(m)?opaque_.at(m):tile(s);
        };
        for (const auto& leaf:playback.pose(id)) {
            const auto ring=leaf.corners();
            const auto emit=[&](unsigned slot,int a,int b,double start,double span) {
                Surface s{K::Door,id,slot,0,frame && slot<2?door.frames[frame-1]:door.materials[slot]};
                actors.push_back(vertical(ring[a],ring[b],leaf.bottom,leaf.top,texture(s),identify(s),u+du*start,
                    du*span,door.offsetV+door.repeatV*leaf.v,door.repeatV*leaf.height));
            };
            emit(0,3,2,leaf.u,leaf.span);
            emit(1,1,0,1-leaf.u-leaf.span,leaf.span);
            if (!leaf.thickness) continue;
            emit(2,0,3,0,1);
            emit(2,2,1,0,1);
            for (unsigned slot:{3u,4u}) {
                Surface s{K::Door,id,slot,0,door.materials[slot]};
                Quad q{{},texture(s),identify(s)};
                for (int j=0;j<4;++j) {
                    const auto k=slot==3?3-j:j;
                    q.corners[j]={at(ring[k],slot==3?leaf.top:leaf.bottom),
                        u+du*(leaf.u+(k==1 || k==2?leaf.span:0)),door.offsetV+(k<2?door.repeatV:0)};
                }
                actors.push_back(q);
            }
        }
    }
    if (visibleSprites_) for (const auto& [id,s]:doc.sprites) {
        const auto space=editor.space(editor.regionAt(s.position));
        if (space.solid) continue;
        const auto image=sprites_.find(s.resource);
        const bool marker=doc.game && id && id<=doc.game->source.entities.size() &&
                          doc.game->source.entities[id-1].material==w::none;
        if (marker && !markers_) continue;
        const bool start=marker && doc.game->source.presentation.start==id-1;
        const auto tex=marker?Tile{start?0x66edbaffu:0xf9bd57ffu}:image==sprites_.end()?Tile{0x65b3ffff}:image->second;
        double width=s.height*.55,x=width*.5,z=space.floor+s.z;
        if (tex.height) {
            const auto factor=s.height/tex.height;
            width=tex.width*factor;
            x=width*.5;
            if (doc.game && s.resource && s.resource<=doc.game->source.materials.size()) {
                const auto anchor=doc.game->source.materials[s.resource-1].anchor;
                if (anchor) {
                    x=(*anchor)[0]*factor;
                    if (s.flipX) x=width-x;
                    z-=s.flipY?(*anchor)[1]*factor:s.height-(*anchor)[1]*factor;
                }
            }
        }
        if (marker) { width=start?6:3; x=width*.5; }
        billboards_.push_back({actors.size(),at(s.position,z),x,width});
        const auto p=at(s.position,z)-right_*x;
        actors.push_back(vertical(p.xy(),(p+right_*width).xy(),z,z+(marker?(start?18:8):s.height),tex,
            identify({K::Sprite,id,0,0,s.resource}),s.flipX,s.flipX?-1:1,s.flipY,s.flipY?-1:1));
    }
    if (markers_ && doc.game) {
        for (std::size_t i=0;i<doc.game->source.dynamics.size();++i) {
            const auto& d=doc.game->source.dynamics[i];
            if (d.door) continue;
            const auto p=doc.game->position(d.position);
            const auto base=at(p,editor.space(editor.regionAt(p)).floor+4);
            billboards_.push_back({actors.size(),base,2,4});
            actors.push_back(vertical((base-right_*2).xy(),(base+right_*2).xy(),base.z,base.z+6,
                                      {0xff9446ff},identify({K::Marker,i+1})));
        }
    }
    if (!billboards_.empty()) layers_.assign(actors,billboards_.front().index,{-right_.y,right_.x,0});
    ++motion;
}

void SpatialScene::orient(Vec right) {
    right_=right;
    if (billboards_.empty()) return;
    for (const auto& b:billboards_) {
        auto& corners=actors[b.index].corners;
        for (int i=0;i<4;++i) {
            const auto v=b.base+right*((i==1 || i==2?b.width:0)-b.left);
            corners[i].position.x=v.x;
            corners[i].position.y=v.y;
        }
    }
    layers_.assign(actors,billboards_.front().index,{-right.y,right.x,0});
    ++motion;
}

void SpatialScene::sync(const WallEditor& editor,const DoorPreview& playback,const Lens& view,bool sprites,bool markers,const WallEditor* resources) {
    const auto& base=resources?*resources:editor;
    const bool reset=source_!=&editor || document_!=editor.resetRevision() || !images ||
                     lastDrawing_!=editor.document().automatic;
    const auto& next=editor.document().automatic;
    source_=&editor;
    const bool catalog=!images || resourceDocument_!=base.resetRevision() ||
        catalog_!=base.catalogRevision() || resources_!=base.resourceRevision();
    if (catalog) {
        atlas.rgba.clear();
        materials_.clear();
        sprites_.clear();
        std::map<const TextureImage*,Tile> seen;
        auto bind=[&](const TextureImage* image) {
            const auto found=seen.find(image);
            if (found!=seen.end()) return found->second;
            return seen.emplace(image,atlas.append(image->wallTexture(),image->indices)).first->second;
        };
        for (const auto& [id,m]:editor.document().materials)
            materials_[id]=m.image?bind(m.image.get()):solid(m.fallback);
        for (const auto& [id,m]:editor.document().spriteResources)
            if (m.image) sprites_[id]=bind(m.image.get());
        resourceDocument_=base.resetRevision();
        catalog_=base.catalogRevision();
        resources_=base.resourceRevision();
        opaque_.clear();
        ++images;
    }
    // A material or mask change on a door need not invalidate the catalog.
    if ((reset || catalog || doors_!=playback.revision) && editor.document().automatic) {
        const auto& m=base.document().materials;
        for (const auto& pair:editor.document().automatic->doors) {
            if (pair.second.masked) continue;
            const auto bindOpaque=[&](auto id) {
                if (m.count(id) && m.at(id).masked() && !opaque_.count(id)) {
                    opaque_[id]=atlas.append(m.at(id).image->wallTexture());
                    ++images;
                }
            };
            for (auto id:pair.second.materials) bindOpaque(id);
            for (auto id:pair.second.frames) bindOpaque(id);
        }
    }
    const bool rebuild=reset || catalog || walls_!=editor.revision() || spaces_!=editor.spaceRevision() ||
        regions_!=editor.regionRevision() || finishes_!=editor.materialRevision();
    if (rebuild) {
        // Actor-only edits can share the entire static batch with a draft.
        const bool sameWorld=!catalog && next && lastDrawing_ && next->network==lastDrawing_->network &&
            next->vertical==lastDrawing_->vertical && next->faces.size()==lastDrawing_->faces.size() &&
            std::equal(next->faces.begin(),next->faces.end(),lastDrawing_->faces.begin(),[](auto& a,auto& b){
                const auto& x=a.second;
                const auto& y=b.second;
                return a.first==b.first && x.space==y.space && x.floor==y.floor && x.ceiling==y.ceiling &&
                       x.lower==y.lower && x.upper==y.upper && x.sides==y.sides;
            });
        if (!sameWorld || (!reset && finishes_!=editor.materialRevision())) build(editor);
        lastDrawing_=next;
        walls_=editor.revision();
        spaces_=editor.spaceRevision();
        regions_=editor.regionRevision();
        finishes_=editor.materialRevision();
    }
    if (rebuild || objects_!=editor.spriteRevision() || doors_!=playback.revision || visibleSprites_!=sprites ||
        markers_!=markers) {
        right_=view.right;
        visibleSprites_=sprites;
        markers_=markers;
        animate(editor,playback);
        objects_=editor.spriteRevision();
        doors_=playback.revision;
    }
    if (right_.x!=view.right.x || right_.y!=view.right.y) orient(view.right);
    document_=editor.resetRevision();
}
void SpatialScene::trace(const Lens& view,Point2D screen) {
    hits.clear();
    for (const auto batch:{&fixed,&actors}) {
        samples_.clear();
        vortex::perspective::trace(*batch,atlas,view.ray(screen),samples_);
        for (const auto& h:samples_) hits.push_back({surfaces.at((*batch)[h.index].tag),h.position,h.depth,h.orderDepth});
    }
    std::stable_sort(hits.begin(),hits.end(),[](auto& a,auto& b){return a.orderDepth<b.orderDepth;});
}

void SpatialScene::release() {
    rendered_.reset();
    texture.reset();
#ifdef VORTEX_EDITOR_GPU
    gpu.reset();
#endif
    metalOrGpu=false;
    error.clear();
}

bool SpatialScene::draw(const Lens& view,Tint tint,SDL_Renderer* renderer,Backend backend) {
    const int w=int(view.width),h=int(view.height);
    const RenderKey key{view.width,view.height,view.focal,view.eye.x,view.eye.y,view.eye.z,
                        view.forward.x,view.forward.y,view.forward.z,view.right.x,
                        geometry,motion,tint.hover,tint.selected,backend};
    if (rendered_==key && texture) return true;
    rendered_.reset();
    if (texture && (texture->w!=w || texture->h!=h)) texture.reset();
#ifdef VORTEX_EDITOR_GPU
    if (backend!=Backend::CPU && vortex::gpu::presenterDevice(renderer)) {
        if (!gpu) gpu=std::make_unique<vortex::gpu::Perspective>(vortex::gpu::presenterDevice(renderer));
        if (SDL_FlushRenderer(renderer) && gpu->render(view,atlas,images,fixed,geometry,actors,motion,tint)) {
            if (!metalOrGpu || !texture) {
                const auto props=SDL_CreateProperties();
                if (SDL_SetNumberProperty(props,SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER,SDL_PIXELFORMAT_RGBA32) &&
                    SDL_SetNumberProperty(props,SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER,w) &&
                    SDL_SetNumberProperty(props,SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER,h) &&
                    SDL_SetPointerProperty(props,SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER,gpu->target()))
                    texture.reset(SDL_CreateTextureWithProperties(renderer,props));
                SDL_DestroyProperties(props);
            }
            if (texture && SDL_GetPointerProperty(SDL_GetTextureProperties(texture.get()),
                    SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER,nullptr)==gpu->target()) {
                rendered_=key;
                metalOrGpu=true;
                error.clear();
                return true;
            }
        }
        error=SDL_GetError();
    }
#else
    (void)backend;
#endif
    if (metalOrGpu) { texture.reset(); metalOrGpu=false; }
    if (!texture) texture.reset(SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_STREAMING,w,h));
    if (!workers_) workers_=std::make_unique<vortex::first_person::RenderWorkers>();
    if (!texture || !cpu_.render(view,atlas,fixed,actors,tint,workers_.get()) ||
        !SDL_UpdateTexture(texture.get(),nullptr,cpu_.rgba.data(),w*4)) return false;
    rendered_=key;
    return true;
}
