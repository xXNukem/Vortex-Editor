#pragma once
#include "grid.h"
#include <nlohmann/json_fwd.hpp>

nlohmann::json encodeGrid(const GridSettings&);
GridSettings decodeGrid(const nlohmann::json&);
