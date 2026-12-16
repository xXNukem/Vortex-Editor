#pragma once
#include <nlohmann/json_fwd.hpp>

struct LevelDocument;
nlohmann::json encodeGame(const LevelDocument&);
void readGame(const nlohmann::json&, LevelDocument&);

bool needsDoorFormat(const LevelDocument&);
nlohmann::json encodeDoors(const LevelDocument&);
void readDoors(const nlohmann::json&,LevelDocument&);
