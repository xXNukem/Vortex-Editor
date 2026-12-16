#pragma once

#include "authoring.h"

struct LevelDocument;
namespace authoring {
void buildSupports(const Network&,Vertical&);
EdgeId doorAt(const Drawing&,EdgeId edge);
Door doorFromEdge(const Drawing&,EdgeId edge);
void importDoors(LevelDocument&);
void validateDoors(const Drawing&);
Reshape reshapeDoor(const Drawing&,const Door&,vortex::Segment frame);
void setDoorPanels(Drawing&,Vertical&,const Door&,bool fixed);
}
