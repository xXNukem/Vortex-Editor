#pragma once
#include "spatial_scene.h"
#include "viewport.h"

struct Workspace;

struct StairFlight {
    Point2D start{};
    int count=5;
    float rise=6,run=18,width=64,direction=0;
    bool descending=false;
    std::uint16_t tread{},riser{};
    std::array<Vec,4> footprint(int step,double floor) const;
    bool generate(WallEditor&,RegionId parent,std::string& message) const;
};
enum class Transform { Move, Rotate, Scale, Travel };
struct AuthorView {
    SpatialScene scene;
    bool active=false,looking=false,orbit=false,fit=false,local=false;
    bool through=false,planes=true,walls=true,actors=true,vertices=true,verticalGrid=false,grid3D=true;
    bool measuring=false,stairs=false;
    Vec eye{},pivot{},axis{},measureFrom{};
    Point2D motion{},mouse{},anchor{},context{};
    double yaw=0,pitch=-.18,orbitRadius=120,canvasScale=1;
    float speed=144,sensitivity=.003f,zStep=4;
    std::uint64_t document{},focusId{};
    int candidate=0,handle=0;
    Transform transform{};
    Aim hover{},menuHit{},grab{};
    Surface selected{};
    Target placement{};
    std::string message;
    StairFlight flight;
    std::optional<Surface> finish;
    std::optional<PlaneSurface> copiedPlane;
    std::optional<double> copiedZ;
    struct Island {
        authoring::Face card;
        std::vector<Point2D> ring;
        std::vector<EdgeId> edges;
        RegionId parent{};
        Point2D anchor{};
    };
    std::optional<Island> island;
    void copyIsland(const WallEditor&);
    bool placeIsland(WallEditor&,Point2D destination,bool erase=false);
    Point2D canvasOrigin{},canvasSize{};
    std::optional<SpriteObject> copiedObject;
    std::optional<authoring::Door> copiedDoor;
    std::optional<Wall> copiedWall;
    std::unique_ptr<WallEditor> draft;
    DoorPreview temporary;
    double amount=0;
    std::optional<double> heading;
    bool directional(const WallTools&) const;
    bool dragging=false,invalid=false;
    void release(SDL_Window*);
    void cancel(WallTools&);
    void controls(Workspace&);
    void draw(Workspace&,bool allow);
    void frame(WallTools&,bool all);
    void choose(WallTools&,Aim,bool extend);
    void updateSelection(WallTools&);
    void resolve(WallTools&,const Lens&);
    void overlay(Workspace&,const Lens&,Point2D origin);
    void edit(Workspace&,const Lens&,bool hovered);
    void popup(Workspace&);
    bool height(WallTools&,Surface,double,bool absolute=false);
    bool paint(WallTools&,Surface,std::uint16_t,bool group=false);
    void move(WallTools&,const Lens&);
    void copy(WallTools&);
    void paste(WallTools&,Vec);
};
