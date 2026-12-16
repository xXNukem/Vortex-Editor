#include "document.h"
#include "game_document.h"
#include "grid_document.h"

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
            "Each point needs two numeric coordinates.");
    return {value[0].get<double>(), value[1].get<double>()};
}

std::uint64_t objectId(const Json& value) {
    require(value.is_string(), "Object IDs must be decimal strings.");
    const auto& text = value.get_ref<const std::string&>();
    std::uint64_t id = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, id);
    require(result.ec == std::errc{} && result.ptr == end && text.front() != '0',
            "Invalid object ID. Use a positive 64-bit integer without leading zeros.");
    return id;
}

std::uint16_t catalogId(const Json& value) {
    require(value.is_number_unsigned() && value.get<std::uint64_t>() <= UINT16_MAX,
            "Catalog ID must be an integer from 0 to 65535.");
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
    if (!item["material"].is_null()) plane.material = catalogId(item["material"]);
    return plane;
}

Json encodePlane(const PlaneSurface& plane) {
    const auto rgb = plane.color;
    return {{"material", plane.material ? Json(*plane.material) : Json(nullptr)},
            {"color", {rgb.r, rgb.g, rgb.b}}};
}

void readMaterials(const Json& items, Materials& materials) {
    require(items.is_array() && items.size() <= maxMaterials, "Material catalog limit exceeded.");
    for (const auto& item : items) {
        require(item.size() == 4 && item.contains("id") && item.contains("name") &&
                item.contains("texture") && item.contains("fallback"), "Invalid material fields.");
        Material material{item["name"].get<std::string>(), item["texture"].get<std::string>(),
                          color(item["fallback"]), {}};
        require(material.valid(), "Invalid material name or relative texture path.");
        require(materials.emplace(catalogId(item["id"]), std::move(material)).second, "Duplicate material ID.");
    }
}

void readSprites(const Json& root, LevelDocument& document) {
    const auto& resources = root["spriteResources"];
    require(resources.is_array() && resources.size() <= maxSpriteResources, "Sprite catalog limit exceeded.");
    for (const auto& item : resources) {
        require(item.size() == 3 && item.contains("id") && item.contains("name") && item.contains("texture"),
                "Invalid sprite resource fields.");
        const auto id = catalogId(item["id"]);
        SpriteResource resource{item["name"].get<std::string>(), item["texture"].get<std::string>(), {}};
        require(id && resource.valid(), "Invalid sprite ID, name or relative PNG path.");
        require(document.spriteResources.emplace(id, std::move(resource)).second, "Duplicate sprite resource ID.");
    }
    require(root["sprites"].is_array(), "Expected an array of sprites.");
    for (const auto& item : root["sprites"]) {
        require(item.size() == 8 && item.contains("id") && item.contains("resource") &&
                item.at("x").is_number() && item.at("y").is_number() &&
                item.at("z").is_number() && item.at("height").is_number() &&
                item.at("flipX").is_boolean() && item.at("flipY").is_boolean(), "Invalid sprite fields.");
        SpriteObject sprite{objectId(item["id"]), catalogId(item["resource"]),
                            {item["x"].get<double>(), item["y"].get<double>()},
                            item["z"].get<double>(), item["height"].get<double>(),
                            item["flipX"].get<bool>(), item["flipY"].get<bool>()};
        require(sprite.valid(document.spriteResources), "Expected an existing sprite resource and positive height.");
        require(document.sprites.emplace(sprite.id, sprite).second, "Duplicate sprite instance ID.");
    }
}

template<class Catalog>
void loadImages(Catalog& items, const fs::path& directory, bool sprite, std::size_t& total) {
    std::map<std::string, std::shared_ptr<const TextureImage>> loaded;
    for (auto& entry : items) {
        auto& resource = entry.second;
        const auto path = directory / resource.reference;
        auto [it, first] = loaded.try_emplace(resource.reference);
        if (first) {
            try {
                if (!fs::is_symlink(path.parent_path()) && !fs::is_symlink(path))
                    it->second = loadImage(path, sprite);
            } catch (const std::runtime_error&) {
                // A missing or unreadable image keeps its reference.
            }
        }
        resource.image = it->second;
        if (resource.image) total += resource.image->size();
        require(total <= maxImageBytes, "Level images exceed 128 MiB.");
    }
}

void readDrawing(const Json& root, LevelDocument& level) {
    using namespace authoring;
    const bool elevated = root.at("version") >= 7;
    const auto& next = root.at("next");
    require(next.size() == 5 && root.at("vertices").is_array() && root.at("edges").is_array() &&
            root.at("faces").is_array(), "Missing or unexpected drawing fields.");
    const auto counter = [&](const char* name) {
        const auto& value = next.at(name);
        return value == "0" ? std::uint64_t{0} : objectId(value);
    };
    level.next = {counter("vertex"), counter("edge"), counter("wall"), counter("face")};
    level.nextSprite = counter("sprite");
    Network net;
    Vertical vertical;
    std::map<RegionId, Face> cards;
    for (const auto& v : root.at("vertices")) {
        require(v.size() == 2 && net.vertices.emplace(objectId(v.at("id")), point(v.at("xy"))).second,
                "Invalid or duplicate vertex.");
    }
    for (const auto& e : root.at("edges")) {
        require(e.size() == (root.at("version") == 8 ? 6 : elevated ? 5 : 4), "Invalid edge.");
        const auto id = objectId(e.at("id"));
        net.edges.push_back({id, objectId(e.at("a")), objectId(e.at("b"))});
        if (root.at("version") == 8 && !e.at("origin").is_null()) net.edges.back().origin = objectId(e.at("origin"));
        if (elevated) {
            const auto& trims = e.at("overrides");
            require(trims.is_object() && trims.size() == (root.at("version") == 8 ? 5 : 3), "Invalid wall overrides.");
            const auto read = [&](const char* key, Finish kind) {
                if (!trims.at(key).is_null()) vertical.overrides.emplace(Trim{id,kind},catalogId(trims.at(key)));
            };
            read("lower",Finish::Lower);
            read("upper",Finish::Upper);
            read("solid",Finish::Solid);
            if (root.at("version") == 8) {
                read("bandLeft",Finish::BandLeft);
                read("bandRight",Finish::BandRight);
            }
        }
        const auto& wall = e.at("wall");
        if (wall.is_null()) continue;
        require(wall.size() == (elevated ? 5 : 4) && wall.at("active").is_boolean(), "Invalid wall.");
        vertical.panels.emplace(id, Panel{objectId(wall.at("id")), objectId(wall.at("support")),
                                          catalogId(wall.at("material")), wall.at("active").get<bool>()});
        if (elevated) {
            auto& panel = vertical.panels.at(id);
            panel.assign(panel.material,catalogId(wall.at("right")));
        }
    }
    for (const auto& item : root.at("faces")) {
        const auto& a = item.at("anchor");
        require(item.size() == (elevated ? 10 : 4) && a.size() == 2, "Invalid face.");
        Face card{{objectId(a.at("edge")), objectId(a.at("from"))},
                  readPlane(item.at("floor")), readPlane(item.at("ceiling"))};
        if (elevated) {
            require(item.at("floorHeight").is_number() && item.at("ceilingHeight").is_number() &&
                    item.at("solid").is_boolean(), "Invalid region geometry.");
            card.space = {item.at("floorHeight").get<double>(),item.at("ceilingHeight").get<double>(),
                          item.at("solid").get<bool>()};
            require(card.space.valid(), "Invalid region heights.");
            card.lower = catalogId(item.at("lower"));
            card.upper = catalogId(item.at("upper"));
            card.sides = catalogId(item.at("sides"));
        }
        require(cards.emplace(objectId(item.at("id")), card).second, "Duplicate face ID.");
    }
    restoreDrawing(level, std::move(net), std::move(vertical), std::move(cards));
}

void encodeDrawing(Json& root, const LevelDocument& level) {
    require(level.walls.empty() && level.regions.empty() && level.planes.mode == SurfaceMode::Regions,
            "Cannot combine automatic and legacy geometry.");
    const auto& drawing = *level.automatic;
    const auto& next = level.next;
    using std::to_string;
    root["next"] = {{"vertex", to_string(next.vertex)}, {"edge", to_string(next.edge)},
                    {"wall", to_string(next.wall)}, {"face", to_string(next.face)},
                    {"sprite", to_string(level.nextSprite)}};
    auto& vertices = root["vertices"] = Json::array();
    auto& edges = root["edges"] = Json::array();
    auto& faces = root["faces"] = Json::array();
    for (const auto& [id,p] : drawing.network->vertices)
        vertices.push_back({{"id", to_string(id)}, {"xy", {p.x,p.y}}});
    for (auto edge : drawing.network->edges) {
        Json wall;
        const auto found = drawing.vertical->panels.find(edge.id);
        if (found != drawing.vertical->panels.end()) {
            const auto& panel = found->second;
            wall = {{"id", to_string(panel.id)}, {"support", to_string(panel.support)},
                    {"material", panel.material}, {"right",panel.back()}, {"active", panel.active}};
        }
        const auto value = [&](authoring::Finish kind) {
            const auto it = drawing.vertical->overrides.find({edge.id,kind});
            return it == drawing.vertical->overrides.end() ? Json(nullptr) : Json(it->second);
        };
        Json overrides{{"lower",value(authoring::Finish::Lower)},{"upper",value(authoring::Finish::Upper)},
                       {"solid",value(authoring::Finish::Solid)}};
        if (level.game) {
            overrides["bandLeft"] = value(authoring::Finish::BandLeft);
            overrides["bandRight"] = value(authoring::Finish::BandRight);
        }
        edges.push_back({{"overrides",std::move(overrides)},{"id", to_string(edge.id)}, {"a", to_string(edge.a)},
                         {"b", to_string(edge.b)}, {"wall", std::move(wall)}});
        if (level.game) edges.back()["origin"] = edge.origin ? Json(to_string(edge.origin)) : Json(nullptr);
    }
    for (const auto& [id,card] : drawing.faces) {
        require(card.space.valid(),"Invalid region heights.");
        faces.push_back({{"id", to_string(id)}, {"anchor", {{"edge", to_string(card.anchor.edge)},
                         {"from", to_string(card.anchor.from)}}}, {"floor", encodePlane(card.floor)},
                         {"ceiling", encodePlane(card.ceiling)}, {"floorHeight",card.space.floor},
                         {"ceilingHeight",card.space.ceiling}, {"solid",card.space.solid},
                         {"lower",card.lower}, {"upper",card.upper}, {"sides",card.sides}});
    }
}

LevelDocument decode(const std::string& bytes, const fs::path& directory) {
    require(!bytes.empty() && bytes.find('\0') == std::string::npos, "Empty or corrupt level file.");
    // Reject duplicate members before the JSON parser can overwrite a value.
    std::vector<std::set<std::string>> keys;
    using Event = Json::parse_event_t;
    auto check = [&](int depth, Event event, Json& value) {
        require(depth <= 12, "Unexpected nesting in level file.");
        if (event == Event::object_start) keys.emplace_back();
        if (event == Event::key)
            require(keys.back().insert(value.get<std::string>()).second, "Duplicate JSON field.");
        if (event == Event::object_end) keys.pop_back();
        return true;
    };
    auto root = Json::parse(bytes, check);
    require(root.contains("format") && root["format"] == format, "Expected a Vortex Editor Level file.");
    LevelDocument document;
    Json doors;
    const bool mechanisms = root.contains("version") && root.at("version").is_number_unsigned() &&
                            root.at("version") == 10;
    if (mechanisms) {
        doors = std::move(root.at("doors"));
        root.erase("doors");
        root["version"] = root.at("baseVersion");
        root.erase("baseVersion");
    }
    if (root.contains("version") && root.at("version").is_number_unsigned() && root.at("version") == 9) {
        const auto& metadata = root.at("editor");
        require(metadata.is_object() && metadata.size() == 3,"Invalid editor metadata.");
        document.grid = DocumentGrid{decodeGrid(metadata.at("initialGrid")),decodeGrid(metadata.at("grid"))};
        root["version"] = metadata.at("contentVersion");
        root.erase("editor");
    }
    require(root.contains("version") && root["version"].is_number_unsigned() &&
            root["version"] >= 1 && root["version"] <= 8,
            "Missing or unsupported level version. This editor supports versions 1 to 10.");
    const auto version = root["version"].get<unsigned>();
    const auto fieldCount = version < 4 ? version + 2 : version == 4 ? 7u : version == 5 ? 9u : version == 8 ? 11u : 10u;
    require(root.size() == fieldCount && (version >= 6 || (root.contains("walls") && root["walls"].is_array())) &&
            (version < 2 || root.contains("materials")) && (version < 3 || root.contains("planes")) &&
            (version < 4 || (root.contains("spriteResources") && root.contains("sprites"))) &&
            (version != 5 || (root.contains("surfaceMode") && root.contains("regions"))),
            "Missing or unexpected level fields.");
    require(!mechanisms || version >= 7,"Doors require automatic geometry.");
    if (version < 6) document.legacyVersion = version;
    if (version < 6) for (const auto& item : root["walls"]) {
        require(item.size() == 4 && item.contains("id") && item.contains("material") &&
                item.contains("a") && item.contains("b"), "Missing or unexpected wall fields.");
        Wall wall{objectId(item["id"]), point(item["a"]), point(item["b"]), catalogId(item["material"])};
        require(wall.valid(), "Wall endpoints must be distinct and have a finite distance.");
        require(document.walls.emplace(wall.id, wall).second, "Duplicate wall ID.");
    }
    if (version >= 2) readMaterials(root["materials"], document.materials);
    if (version >= 3) {
        const auto& planes = root["planes"];
        require(planes.size() == 3 && planes.contains("floor") && planes.contains("ceiling") &&
                planes.contains("repeat") && planes["repeat"].is_number(), "Invalid level plane fields.");
        document.planes = {readPlane(planes["floor"]), readPlane(planes["ceiling"]), planes["repeat"].get<double>()};
        require(document.planes.valid(document.materials), "Use existing plane materials and a positive finite repeat period.");
    }
    if (version >= 4) readSprites(root, document);
    if (version >= 6) {
        readDrawing(root, document);
        if (version == 8) readGame(root.at("game"),document);
        if (mechanisms) readDoors(doors,document);
        else require(!needsDoorFormat(document),"Typed mechanisms require version 10.");
    } else if (version < 5) {
        // Older files only had infinite planes, including files without a planes block.
        document.planes.mode = SurfaceMode::Global;
    } else {
        const auto& mode = root["surfaceMode"];
        require(mode == "global" || mode == "regions", "Expected global or regions surface mode.");
        document.planes.mode = mode == "regions" ? SurfaceMode::Regions : SurfaceMode::Global;
        require(root["regions"].is_array(), "Expected an array of regions.");
        for (const auto& item : root["regions"]) {
            require(item.size() == 4 && item.contains("id") && item.at("contour").is_array() &&
                    item.contains("floor") && item.contains("ceiling"), "Invalid region fields.");
            Region region{{}, readPlane(item["floor"]), readPlane(item["ceiling"])};
            for (const auto& vertex : item["contour"]) region.contour.push_back(point(vertex));
            require(document.regions.emplace(objectId(item["id"]), std::move(region)).second, "Duplicate region ID.");
        }
    }
    std::size_t total = 0;
    loadImages(document.materials, directory, false, total);
    loadImages(document.spriteResources, directory, true, total);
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
    Json resources = Json::array(), sprites = Json::array();
    require(document.spriteResources.size() <= maxSpriteResources, "Too many sprite resources.");
    for (const auto& [id, resource] : document.spriteResources) {
        require(id && resource.valid(), "Cannot save an invalid sprite resource.");
        if (resource.image) total += resource.image->size();
        require(total <= maxImageBytes, "Level images exceed 128 MiB.");
        resources.push_back({{"id", id}, {"name", resource.name}, {"texture", resource.reference}});
    }
    for (const auto& [id, sprite] : document.sprites) {
        require(id == sprite.id && sprite.valid(document.spriteResources), "Cannot save an invalid sprite.");
        sprites.push_back({{"id", std::to_string(id)}, {"resource", sprite.resource},
                           {"x", sprite.position.x}, {"y", sprite.position.y}, {"z", sprite.z},
                           {"height", sprite.height}, {"flipX", sprite.flipX}, {"flipY", sprite.flipY}});
    }
    Json regions = Json::array();
    for (const auto& [id, region] : document.regions) {
        Json contour = Json::array();
        for (auto vertex : region.contour) contour.push_back({vertex.x, vertex.y});
        regions.push_back({{"id", std::to_string(id)}, {"contour", std::move(contour)},
                           {"floor", encodePlane(region.floor)}, {"ceiling", encodePlane(region.ceiling)}});
    }
    const auto& planes = document.planes;
    require(planes.valid(document.materials), "Cannot save invalid level planes.");
    const auto version = contentVersion(document);
    Json root{{"format", format}, {"version", version}};
    if (document.automatic) encodeDrawing(root, document);
    else root["walls"] = std::move(walls);
    if (version == 5) {
        root["surfaceMode"] = planes.mode == SurfaceMode::Regions ? "regions" : "global";
        root["regions"] = std::move(regions);
    }
    if (version >= 2) root["materials"] = std::move(materials);
    if (version >= 3)
        root["planes"] = {{"floor", encodePlane(planes.floor)}, {"ceiling", encodePlane(planes.ceiling)},
                          {"repeat", planes.repeat}};
    if (version >= 4) {
        root["spriteResources"] = std::move(resources);
        root["sprites"] = std::move(sprites);
    }

    if (document.grid) {
        root["version"] = 9;
        root["editor"] = {{"contentVersion",version},{"initialGrid",encodeGrid(document.grid->initial)},
                          {"grid",encodeGrid(document.grid->current)}};
    }
    if (needsDoorFormat(document)) {
        root["baseVersion"] = root.at("version");
        root["version"] = 10;
        root["doors"] = encodeDoors(document);
    }
    if (document.game) {
        root["game"] = encodeGame(document);
        return root.dump() + "\n";
    }
    return root.dump(2) + "\n";
}
} // namespace

static LevelDocument readLevel(const fs::path& path) {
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

LevelDocument readDocument(const fs::path& path) {
    auto level = readLevel(path);
    validateRegions(level);
    return level;
}

void openDocument(const fs::path& path, WallEditor& editor) {
    editor.reset(readLevel(path)); // Prepare and validate once, before replacing the workspace.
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

static void writeLevel(const fs::path& path, const LevelDocument& document, bool exclusive = false) {
    if (document.game) require(path.extension() == ".velevel","Save game copies with a .velevel extension.");
    require(!fs::is_symlink(path), "Cannot replace a symbolic link.");
    const auto bytes = encode(document);
    const auto temp = path.parent_path() / (".ve-" + std::to_string(std::random_device{}()) + ".tmp");
    // Immutable images first. Publish the new level only when every copy is complete.
    std::vector<fs::path> created;
    created.reserve(document.materials.size() + document.spriteResources.size() + 1);
    try {
        auto writeImage = [&](const auto& resource) {
            if (!resource.image) return;
            auto dest = path.parent_path() / resource.reference;
            require(!fs::is_symlink(dest.parent_path()) && !fs::is_symlink(dest),
                    "Cannot save textures through symbolic links.");
            if (fs::exists(dest)) {
                require(sameFile(dest, resource.image->bytes),
                        "A texture file has changed. Replace its image or save in a different folder.");
                return;
            }
            fs::create_directory(dest.parent_path());
            writeNew(dest, resource.image->bytes);
            created.push_back(std::move(dest));
        };
        for (const auto& entry : document.materials) writeImage(entry.second);
        for (const auto& entry : document.spriteResources) writeImage(entry.second);
        writeNew(temp, bytes);
        created.push_back(temp);
        std::error_code error;
        if (exclusive) {
            fs::create_hard_link(temp, path, error); // Atomic create without clobbering an existing name.
            if (!error) {
                std::error_code ignored;
                fs::remove(temp, ignored);
            }
        } else fs::rename(temp, path, error);
        if (error) throw std::runtime_error("Cannot replace the level file. " + error.message());
    } catch (...) {
        std::error_code ignored;
        for (const auto& file : created) fs::remove(file, ignored);
        throw;
    }
}

void writeDocument(const fs::path& path, const LevelDocument& document) {
    validateRegions(document);
    writeLevel(path, document);
}

void saveDocument(const fs::path& path, const WallEditor& editor) {
    writeLevel(path, editor.document()); // The committed contours are already validated.
}

void writeMigrationCopy(const fs::path& path, const LevelDocument& migrated) {
    require(bool(migrated.automatic), "Expected an automatic level.");
    require(!fs::exists(path), "Choose a new file for the migrated copy.");
    writeLevel(path, migrated, true);
}

unsigned saveVersion(const LevelDocument& level) {
    if (needsDoorFormat(level)) return 10;
    return level.grid ? 9 : contentVersion(level);
}

unsigned contentVersion(const LevelDocument& level) {
    if (level.game) return 8;
    if (level.automatic) return LevelDocument::version;
    const auto version = level.legacyVersion;
    require(version >= 1 && version <= 5, "Invalid historical version.");
    LevelPlanes initial;
    initial.mode = SurfaceMode::Global;
    if (level.planes.mode != SurfaceMode::Global || !level.regions.empty() ||
        (version < 2 && !level.materials.empty()) || (version < 3 && !(level.planes == initial)) ||
        (version < 4 && (!level.sprites.empty() || !level.spriteResources.empty()))) return 5;
    return version;
}
