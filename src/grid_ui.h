#pragma once
#include <imgui.h>

struct Viewport2D;
struct WallTools;

void gridToolbar(WallTools&);
void drawGrid(const Viewport2D&,const WallTools&,ImVec2 min,ImVec2 max);
void drawSnapFeedback(const Viewport2D&,const WallTools&,ImVec2 min,ImVec2 max,bool hovered);
