#include "document.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {
using Json = nlohmann::json;
constexpr char format[] = "Vortex Editor Level";

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Point2D point(const Json& value) {
    require(value.is_array() && value.size() == 2 && value[0].is_number() && value[1].is_number(),
            "Each endpoint needs two numeric coordinates.");
    return {value[0].get<double>(), value[1].get<double>()};
}

WallId wallId(const Json& value) {
    require(value.is_string(), "Wall IDs must be decimal strings.");
    const auto& text = value.get_ref<const std::string&>();
    WallId id = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, id);
    require(result.ec == std::errc{} && result.ptr == end && text.front() != '0',
            "Invalid wall ID. Use a positive 64-bit integer without leading zeros.");
    return id;
}

std::uint16_t materialId(const Json& value) {
    require(value.is_number_unsigned() && value.get<std::uint64_t>() <= UINT16_MAX,
            "Material ID must be an integer from 0 to 65535.");
    return value.get<std::uint16_t>();
}

std::uint8_t channel(const Json& value) {
    require(value.is_number_unsigned() && value.get<std::uint64_t>() <= 255, "Invalid fallback color.");
    return value.get<std::uint8_t>();
}

vortex::Rgb color(const Json& rgb) {
    require(rgb.is_array() && rgb.size() == 3, "Expected an RGB color.");
    return {channel(rgb[0]), channel(rgb[1]), channel(rgb[2])};
}

PlaneSurface readPlane(const Json& item) {
    require(item.size() == 2 && item.contains("material") && item.contains("color"),
            "Expected a plane material and a solid color.");
    PlaneSurface plane{{}, color(item["color"])};
    if (!item["material"].is_null()) plane.material = materialId(item["material"]);
    return plane;
}

Json encodePlane(const PlaneSurface& plane) {
    const auto rgb = plane.color;
    return {{"material", plane.material ? Json(*plane.material) : Json(nullptr)},
            {"color", {rgb.r, rgb.g, rgb.b}}};
}

void readMaterials(const Json& items, Materials& materials, const fs::path& directory) {
    require(items.is_array() && items.size() <= maxMaterials, "Expected up to 512 materials.");
    for (const auto& item : items) {
        require(item.size() == 4 && item.contains("id") && item.contains("name") &&
                item.contains("texture") && item.contains("fallback"), "Invalid material fields.");
        Material material{item["name"].get<std::string>(), item["texture"].get<std::string>(),
                          color(item["fallback"]), {}};
        require(material.valid(), "Invalid material name or relative texture path.");
        require(materials.emplace(materialId(item["id"]), std::move(material)).second, "Duplicate material ID.");
    }

    std::map<std::string, std::shared_ptr<const TextureImage>> loaded;
    std::size_t total = 0;
    for (auto& entry : materials) {
        auto& material = entry.second;
        const auto path = directory / material.reference;
        auto [it, first] = loaded.try_emplace(material.reference);
        if (first) {
            try {
                if (!fs::is_symlink(path.parent_path()) && !fs::is_symlink(path))
                    it->second = loadImage(path);
            } catch (const std::runtime_error&) {
                // A missing or unreadable image keeps its reference and fallback.
            }
        }
        material.image = it->second;
        if (material.image) total += material.image->size();
        require(total <= maxImageBytes, "Level images exceed 128 MiB.");
    }
}

LevelDocument decode(const std::string& bytes, const fs::path& directory) {
    require(!bytes.empty() && bytes.find('\0') == std::string::npos, "Empty or corrupt level file.");
    // Reject duplicate members before the JSON parser can overwrite a value.
    std::vector<std::set<std::string>> keys;
    using Event = Json::parse_event_t;
    auto check = [&](int depth, Event event, Json& value) {
        require(depth <= 4, "Unexpected nesting in level file.");
        if (event == Event::object_start) keys.emplace_back();
        if (event == Event::key)
            require(keys.back().insert(value.get<std::string>()).second, "Duplicate JSON field.");
        if (event == Event::object_end) keys.pop_back();
        return true;
    };
    const auto root = Json::parse(bytes, check);
    require(root.contains("format") && root["format"] == format, "Expected a Vortex Editor Level file.");
    require(root.contains("version") && root["version"].is_number_unsigned() &&
            root["version"] >= 1 && root["version"] <= LevelDocument::version,
            "Missing or unsupported level version. This editor supports versions 1 to 3.");
    const auto version = root["version"].get<unsigned>();
    const auto fieldCount = version == 1 ? 3u : version == 2 ? 4u : 5u;
    require(root.size() == fieldCount && root.contains("walls") && root["walls"].is_array() &&
            (version < 2 || root.contains("materials")) && (version < 3 || root.contains("planes")),
            "Missing or unexpected level fields.");
    LevelDocument document;
    for (const auto& item : root["walls"]) {
        require(item.size() == 4 && item.contains("id") && item.contains("material") &&
                item.contains("a") && item.contains("b"), "Missing or unexpected wall fields.");
        Wall wall{wallId(item["id"]), point(item["a"]), point(item["b"]), materialId(item["material"])};
        require(wall.valid(), "Wall endpoints must be distinct and have a finite distance.");
        require(document.walls.emplace(wall.id, wall).second, "Duplicate wall ID.");
    }
    if (version >= 2) readMaterials(root["materials"], document.materials, directory);
    if (version >= 3) {
        const auto& planes = root["planes"];
        require(planes.size() == 3 && planes.contains("floor") && planes.contains("ceiling") &&
                planes.contains("repeat") && planes["repeat"].is_number(), "Invalid level plane fields.");
        document.planes = {readPlane(planes["floor"]), readPlane(planes["ceiling"]), planes["repeat"].get<double>()};
        require(document.planes.valid(document.materials), "Use existing plane materials and a positive finite repeat period.");
    }
    return document;
}

std::string encode(const LevelDocument& document) {
    Json walls = Json::array();
    for (const auto& [id, wall] : document.walls) {
        require(id && id == wall.id && wall.valid(), "Cannot save an invalid wall.");
        walls.push_back({{"id", std::to_string(id)}, {"a", {wall.a.x, wall.a.y}},
                         {"b", {wall.b.x, wall.b.y}}, {"material", wall.material}});
    }
    Json materials = Json::array();
    require(document.materials.size() <= maxMaterials, "Too many materials.");
    std::size_t total = 0;
    for (const auto& [id, material] : document.materials) {
        require(material.valid(), "Cannot save an invalid material.");
        if (material.image) total += material.image->size();
        require(total <= maxImageBytes, "Level images exceed 128 MiB.");
        const auto rgb = material.fallback;
        materials.push_back({{"id", id}, {"name", material.name}, {"texture", material.reference},
                             {"fallback", {rgb.r, rgb.g, rgb.b}}});
    }
    const auto& planes = document.planes;
    require(planes.valid(document.materials), "Cannot save invalid level planes.");
    return Json{{"format", format}, {"version", LevelDocument::version},
                {"planes", {{"floor", encodePlane(planes.floor)}, {"ceiling", encodePlane(planes.ceiling)},
                            {"repeat", planes.repeat}}},
                {"walls", std::move(walls)}, {"materials", std::move(materials)}}.dump(2) + "\n";
}
} // namespace

LevelDocument readDocument(const fs::path& path) {
    require(fs::is_regular_file(path), "Cannot find or open the level file.");
    std::ifstream input(path, std::ios::binary);
    require(input.is_open(), "Cannot open the level for reading.");
    std::string bytes(fs::file_size(path), '\0');
    input.read(bytes.data(), bytes.size());
    require(input.good() && input.peek() == std::ifstream::traits_type::eof() && !input.bad(),
            "Could not read the entire level file.");
    try {
        return decode(bytes, path.parent_path());
    } catch (const Json::exception& error) {
        throw std::runtime_error(std::string("Invalid level JSON. ") + error.what());
    }
}

namespace {
void writeNew(const fs::path& temp, const std::string& bytes) {
#ifdef _WIN32
    auto* out = _wfopen(temp.c_str(), L"wbx");
#else
    auto* out = std::fopen(temp.c_str(), "wbx");
#endif
    require(out != nullptr, "Cannot create a file in the selected folder.");
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size() &&
                         std::fflush(out) == 0 && !std::ferror(out);
    const bool closed = std::fclose(out) == 0;
    if (written && closed) return;
    std::error_code ignored;
    fs::remove(temp, ignored);
    throw std::runtime_error("Cannot finish writing. Check the available disk space.");
}

bool sameFile(const fs::path& path, const std::string& bytes) {
    if (!fs::is_regular_file(path) || fs::file_size(path) != bytes.size()) return false;
    std::ifstream input(path, std::ios::binary);
    char block[16384];
    for (std::size_t offset = 0; offset < bytes.size(); offset += sizeof(block)) {
        const auto n = std::min(sizeof(block), bytes.size() - offset);
        if (!input.read(block, n) || !std::equal(block, block + n, bytes.data() + offset)) return false;
    }
    return true;
}
} // namespace

void writeDocument(const fs::path& path, const LevelDocument& document) {
    const auto bytes = encode(document);
    const auto temp = path.parent_path() / (".ve-" + std::to_string(std::random_device{}()) + ".tmp");
    // Immutable images first. Publish the new level only when every copy is complete.
    std::vector<fs::path> created;
    created.reserve(document.materials.size() + 1);
    try {
        for (const auto& entry : document.materials) {
            const auto& material = entry.second;
            if (!material.image) continue;
            auto dest = path.parent_path() / material.reference;
            require(!fs::is_symlink(dest.parent_path()) && !fs::is_symlink(dest),
                    "Cannot save textures through symbolic links.");
            if (fs::exists(dest)) {
                require(sameFile(dest, material.image->bytes),
                        "A texture file has changed. Replace its image or save in a different folder.");
                continue;
            }
            fs::create_directory(dest.parent_path());
            writeNew(dest, material.image->bytes);
            created.push_back(std::move(dest));
        }
        writeNew(temp, bytes);
        created.push_back(temp);
        std::error_code error;
        fs::rename(temp, path, error);
        if (error) throw std::runtime_error("Cannot replace the level file. " + error.message());
    } catch (...) {
        std::error_code ignored;
        for (const auto& file : created) fs::remove(file, ignored);
        throw;
    }
}
