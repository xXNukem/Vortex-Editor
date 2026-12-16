#pragma once
#include "authoring.h"

struct Workspace;
bool materialPicker(Workspace&, std::optional<std::uint16_t>&, const vortex::Rgb* solid = nullptr);
bool surfaceField(Workspace&, const char*, PlaneSurface&, bool background = false);
void inspectRegion(Workspace&, RegionId);
void inspectTrims(Workspace&, const authoring::Drawing&, std::size_t);
void inspectPanel(Workspace&, const authoring::Drawing&, std::size_t, authoring::Panel);
