#pragma once

#include <vortex/core/graphics/texture.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

// Pixels are immutable. The single UI thread may transfer their storage to
// PlaneBank for one synchronous render. Save As and undo retain the source bytes.
struct TextureImage {
    std::string bytes;
    mutable vortex::Texture texture;
    std::size_t size() const { return bytes.size() + texture.pixels.size() * sizeof(vortex::Rgb); }
};

struct Material {
    std::string name;
    std::string reference;
    vortex::Rgb fallback;
    std::shared_ptr<const TextureImage> image; // Empty if the file is unavailable.

    bool valid() const;
    bool operator==(const Material& other) const;
};

using Materials = std::map<std::uint16_t, Material>;
constexpr std::size_t maxMaterials = 512;
constexpr std::size_t maxImageBytes = 128 * 1024 * 1024;

vortex::Rgb materialColor(std::uint16_t id);
Material importMaterial(const std::filesystem::path& path, vortex::Rgb fallback);
std::shared_ptr<const TextureImage> loadImage(const std::filesystem::path& path);
