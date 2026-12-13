#pragma once

#include "walls.h"

#include <filesystem>

// Return a complete validated level or throw with a user-facing diagnostic.
LevelDocument readDocument(const std::filesystem::path& path);
void writeDocument(const std::filesystem::path& path, const LevelDocument& document);
