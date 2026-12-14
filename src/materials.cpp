#include "materials.h"

#include <SDL3/SDL.h>
#include <png.h>

#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {
static_assert(sizeof(vortex::Rgb) == 3);

void allocate(vortex::Texture& texture, std::uint32_t width, std::uint32_t height) {
    if (!width || !height || width > 4096 || height > 4096 || width * height > 4194304)
        throw std::runtime_error("Images must fit within 4096 per side and 4 megapixels.");
    texture.width = int(width);
    texture.height = int(height);
    texture.pixels.resize(width * height);
}

void decodePNG(TextureImage& image) {
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    std::unique_ptr<png_image, decltype(&png_image_free)> cleanup(&png, png_image_free);
    if (!png_image_begin_read_from_memory(&png, image.bytes.data(), image.bytes.size()))
        throw std::runtime_error(png.message);
    allocate(image.texture, png.width, png.height);
    png.format = PNG_FORMAT_RGB;
    const png_color black{};
    if (!png_image_finish_read(&png, &black, image.texture.pixels.data(), 0, nullptr))
        throw std::runtime_error(png.message);
}

void decodeBMP(TextureImage& image) {
    // Limit SDL's convenience loader to bounded, uncompressed Windows RGB bitmaps.
    const auto& bytes = image.bytes;
    std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> input(
        SDL_IOFromConstMem(bytes.data(), bytes.size()), SDL_CloseIO);
    auto* io = input.get();
    Uint32 header, width, height, compression;
    Uint16 planes, bits;
    if (!io || bytes.compare(0, 2, "BM") || SDL_SeekIO(io, 14, SDL_IO_SEEK_SET) != 14 ||
        !SDL_ReadU32LE(io, &header) || header != 40 || !SDL_ReadU32LE(io, &width) ||
        !SDL_ReadU32LE(io, &height) || !SDL_ReadU16LE(io, &planes) || planes != 1 ||
        !SDL_ReadU16LE(io, &bits) || (bits != 24 && bits != 32) ||
        !SDL_ReadU32LE(io, &compression) || compression || SDL_SeekIO(io, 0, SDL_IO_SEEK_SET) != 0)
        throw std::runtime_error("Expected an uncompressed 24 or 32-bit Windows BMP.");
    auto& texture = image.texture;
    allocate(texture, width, height > INT32_MAX ? 0u - height : height);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(SDL_LoadBMP_IO(io, false), SDL_DestroySurface);
    if (!surface || surface->w != texture.width || surface->h != texture.height ||
        !SDL_ConvertPixels(surface->w, surface->h, surface->format, surface->pixels, surface->pitch,
                           SDL_PIXELFORMAT_RGB24, texture.pixels.data(), texture.width * 3))
        throw std::runtime_error("Cannot decode BMP image.");
}
} // namespace

vortex::Rgb materialColor(std::uint16_t id) {
    constexpr vortex::Rgb palette[] = {
        {149, 181, 205}, {224, 138, 105}, {116, 194, 161}, {224, 193, 122},
        {166, 145, 209}, {118, 195, 209}, {204, 129, 159}, {192, 202, 177}
    };
    return palette[id % std::size(palette)];
}

bool Material::valid() const {
    // Only portable, generated paths within the level's textures directory.
    return !name.empty() && name.size() <= 255 && name.find_first_of("\r\n\0", 0, 3) == std::string::npos &&
           reference.size() == 45 && reference.compare(0, 9, "textures/") == 0 &&
           reference.find_first_not_of("0123456789abcdef", 9) == 41 &&
           (reference.compare(41, 4, ".png") == 0 || reference.compare(41, 4, ".bmp") == 0) &&
           (!image || (vortex::validTexture(image->texture) && !image->bytes.empty()));
}

bool Material::operator==(const Material& other) const {
    return name == other.name && reference == other.reference && fallback.r == other.fallback.r &&
           fallback.g == other.fallback.g && fallback.b == other.fallback.b;
}

std::shared_ptr<const TextureImage> loadImage(const fs::path& path) {
    if (!fs::is_regular_file(path)) throw std::runtime_error("Cannot find texture file.");
    const auto size = fs::file_size(path);
    if (!size || size > 16 * 1024 * 1024) throw std::runtime_error("Expected a nonempty image up to 16 MiB.");
    auto image = std::make_shared<TextureImage>();
    image->bytes.resize(size);
    std::ifstream input(path, std::ios::binary);
    if (!input.read(image->bytes.data(), size) || input.peek() != std::ifstream::traits_type::eof() || input.bad())
        throw std::runtime_error("Cannot read the complete texture file.");
    const auto ext = path.extension().u8string();
    if (SDL_strcasecmp(ext.c_str(), ".png") == 0) decodePNG(*image);
    else if (SDL_strcasecmp(ext.c_str(), ".bmp") == 0) decodeBMP(*image);
    else throw std::runtime_error("Choose a PNG or BMP file.");
    return image;
}

Material importMaterial(const fs::path& path, vortex::Rgb fallback) {
    auto image = loadImage(path);
    std::string reference = "textures/";
    std::random_device random;
    for (int i = 0; i < 4; ++i) {
        auto word = random();
        for (int n = 0; n < 8; ++n, word >>= 4) reference += "0123456789abcdef"[word & 15];
    }
    reference += image->bytes[0] == 'B' ? ".bmp" : ".png";
    Material material{path.stem().u8string(), reference, fallback, std::move(image)};
    if (!material.valid()) throw std::runtime_error("Invalid material name or image.");
    return material;
}
