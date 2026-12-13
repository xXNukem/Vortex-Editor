#include "document.h"

#include <nlohmann/json.hpp>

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

LevelDocument decode(const std::string& bytes) {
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
            root["version"].get<std::uint64_t>() == LevelDocument::version,
            "Missing or unsupported level version. This editor supports version 1.");
    require(root.size() == 3 && root.contains("walls") && root["walls"].is_array(),
            "Expected a walls array and no extra fields.");
    LevelDocument document;
    for (const auto& item : root["walls"]) {
        require(item.size() == 4 && item.contains("id") && item.contains("material") &&
                item.contains("a") && item.contains("b"), "Missing or unexpected wall fields.");
        const auto& material = item["material"];
        require(material.is_number_unsigned() && material.get<std::uint64_t>() <= UINT16_MAX,
                "Material ID must be an integer from 0 to 65535.");
        Wall wall{wallId(item["id"]), point(item["a"]), point(item["b"]), material.get<std::uint16_t>()};
        require(wall.valid(), "Wall endpoints must be distinct and have a finite distance.");
        require(document.walls.emplace(wall.id, wall).second, "Duplicate wall ID.");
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
    return Json{{"format", format}, {"version", LevelDocument::version},
                {"walls", std::move(walls)}}.dump(2) + "\n";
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
        return decode(bytes);
    } catch (const Json::exception& error) {
        throw std::runtime_error(std::string("Invalid level JSON. ") + error.what());
    }
}

void writeDocument(const fs::path& path, const LevelDocument& document) {
    const auto bytes = encode(document);
    const auto temp = path.parent_path() / (".ve-" + std::to_string(std::random_device{}()) + ".tmp");
    // Exclusive creation in the destination directory. Never truncate the active file.
#ifdef _WIN32
    auto* out = _wfopen(temp.c_str(), L"wbx");
#else
    auto* out = std::fopen(temp.c_str(), "wbx");
#endif
    require(out != nullptr, "Cannot create a temporary file in the selected folder.");
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size() &&
                         std::fflush(out) == 0 && !std::ferror(out);
    const bool closed = std::fclose(out) == 0;
    std::error_code error;
    if (written && closed) {
        fs::rename(temp, path, error);
        if (!error) return;
    }
    std::error_code ignored;
    fs::remove(temp, ignored);
    if (error) throw std::runtime_error("Cannot replace the level file. " + error.message());
    throw std::runtime_error("Cannot finish writing the level. Check the available disk space.");
}
