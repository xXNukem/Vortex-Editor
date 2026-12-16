#pragma once

#include "walls.h"

#include <filesystem>

// Return a complete validated level or throw with a user-facing diagnostic.
LevelDocument readDocument(const std::filesystem::path& path);
void writeDocument(const std::filesystem::path& path, const LevelDocument& document);

void openDocument(const std::filesystem::path& path, WallEditor& editor);
void saveDocument(const std::filesystem::path& path, const WallEditor& editor);

// Rebuild and certify canonical data before making it available to the workspace.
void restoreDrawing(LevelDocument& level, authoring::Network network, authoring::Vertical vertical,
                    std::map<RegionId, authoring::Face> faces);
LevelDocument migrateDocument(const LevelDocument& legacy);
void writeMigrationCopy(const std::filesystem::path& path, const LevelDocument& migrated);

unsigned contentVersion(const LevelDocument& level);
unsigned saveVersion(const LevelDocument& level);

void finishDrawing(LevelDocument&, authoring::Network&&, authoring::Vertical&&,
                   std::map<RegionId, authoring::Face>&&, const vortex::PlanarSubdivision&);
