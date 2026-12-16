#pragma once

#include "walls.h"

#include <vortex/world/provider.h>

#include <filesystem>
#include <string_view>

// Source ordinals never change. The drawing and sprite maps hold current geometry.
// Native image storage is transferred to the editable resource catalogs.
struct GameData {
    std::string provider;
    std::size_t ordinal{}, imageCount{};
    vortex::world::Level source;
    std::map<EdgeId, std::vector<std::size_t>> boundaries;
    std::map<RegionId, std::size_t> sectors;
    std::map<EdgeId, std::vector<std::size_t>> cells;
    std::size_t degenerate{}, conflicts{};

    double scale() const { return 64 / source.presentation.wallHeight; }
    Point2D position(Point2D p) const {
        return {p.x * scale(), (source.presentation.yDown ? -p.y : p.y) * scale()};
    }
};

struct DynamicLink {
    Point2D center{};
    std::vector<EdgeId> edges;
};
struct DynamicLinks {
    std::weak_ptr<const authoring::Network> network;
    std::vector<DynamicLink> items;
    const std::vector<DynamicLink>& get(const LevelDocument&);
};

const std::vector<vortex::world::Provider>& gameProviders();
std::unique_ptr<vortex::world::LevelSource> openGameSource(std::string_view key,
                                                         const std::filesystem::path& path);
LevelDocument importGameLevel(std::string_view key, std::size_t ordinal, vortex::world::Level level);
void buildGameDrawing(LevelDocument&, GameData&);
bool validGameField(const GameData&, const FieldKey&, const GameValue&);
using PropertyList = std::vector<vortex::world::Property>;
PropertyList gameFields(const GameData&, const std::string& group, std::size_t index);
