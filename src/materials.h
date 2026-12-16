#pragma once

#include <vortex/core/graphics/texture.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Pixels are immutable. The single UI thread may transfer their storage to
// PlaneBank for one synchronous render. Save As and undo retain the source bytes.
struct TextureImage {
    std::string bytes;
    mutable vortex::Texture texture;
    std::vector<std::uint8_t> indices; // Empty for opaque walls. Zero is a hole.
    // Fractional alpha needs separate straight RGB for walls and the original
    // black composite for planes. Binary images share the same RGB storage.
    vortex::Texture straight;
    bool transparent = false;
    const vortex::Texture& wallTexture() const { return straight.pixels.empty() ? texture : straight; }
    std::size_t size() const {
        return bytes.size() + (texture.pixels.size() + straight.pixels.size()) * sizeof(vortex::Rgb) + indices.size();
    }
};

struct Material {
    std::string name;
    std::string reference;
    vortex::Rgb fallback;
    std::shared_ptr<const TextureImage> image; // Empty if the file is unavailable.

    bool masked() const { return image && !image->indices.empty(); }
    bool valid() const;
    bool operator==(const Material& other) const;
};

struct SpriteResource {
    std::string name, reference;
    std::shared_ptr<const TextureImage> image;

    bool valid() const;
    bool operator==(const SpriteResource& other) const;
};

using SpriteResources = std::map<std::uint16_t, SpriteResource>;
constexpr std::size_t maxSpriteResources = 8192;
using Materials = std::map<std::uint16_t, Material>;
constexpr std::size_t maxMaterials = 8192;
constexpr std::size_t maxImageBytes = 128 * 1024 * 1024;

vortex::Rgb materialColor(std::uint16_t id);
Material importMaterial(const std::filesystem::path& path, vortex::Rgb fallback);
SpriteResource importSpriteResource(const std::filesystem::path& path);
std::shared_ptr<const TextureImage> loadImage(const std::filesystem::path& path, bool sprite = false);
