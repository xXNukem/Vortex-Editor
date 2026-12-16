#pragma once

#include "doors.h"

struct Viewport2D;
struct WallTools;
struct Workspace;
struct DoorPreview;
class WallEditor;

void drawDoors(const Viewport2D&,const WallTools&,const DoorPreview&);
void doorInspector(Workspace&,EdgeId);
void doorSourceProperties(WallEditor&,std::size_t);
