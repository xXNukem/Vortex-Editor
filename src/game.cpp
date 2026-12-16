#include "game.h"
#include "doors.h"

#include <vortex/world/level_validation.h>
#ifdef VORTEX_EDITOR_PROVIDERS
#include <providers.h>
#endif

#include <png.h>
#include <vortex/core/geometry/segment.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace w = vortex::world;

const std::vector<w::Provider>& gameProviders() {
#ifdef VORTEX_EDITOR_PROVIDERS
    static const std::vector<w::Provider> registry(std::begin(providers), std::end(providers));
#else
    static const std::vector<w::Provider> registry;
#endif
    return registry;
}

std::unique_ptr<w::LevelSource> openGameSource(std::string_view key, const std::filesystem::path& path) {
    for (const auto& provider : gameProviders()) {
        if (key != provider.name) continue;
        auto source = provider.open(path);
        if (!source || !source->count()) throw std::runtime_error("The catalog is empty.");
        return source;
    }
    throw std::runtime_error("Unavailable level provider.");
}

namespace {
// Encode once. Reuse an immutable filename across levels sharing a bank.
// The atomic writer checks the full bytes before reusing a file.
std::string reference(const std::string& bytes) {
    std::uint64_t a = 14695981039346656037ull, b = 5381;
    for (unsigned char c : bytes) {
        a = (a ^ c) * 1099511628211ull;
        b = b * 33 + c;
    }
    char name[46];
    std::snprintf(name, sizeof name, "textures/%016llx%016llx.png",
                  static_cast<unsigned long long>(a), static_cast<unsigned long long>(b));
    return name;
}

std::shared_ptr<TextureImage> convert(w::Image&& source, bool sprite) {
    auto result = std::make_shared<TextureImage>();
    auto& texture = result->texture = std::move(source.rgb);
    if (texture.width > 4096 || texture.height > 4096 || texture.pixels.size() > 4194304)
        throw std::runtime_error("Provider image exceeds document limits.");
    auto& mask = result->indices = std::move(source.opacity);
    if (mask.empty() && sprite) mask.assign(texture.pixels.size(), 1);
    if (!sprite && std::find(mask.begin(), mask.end(), 0) == mask.end()) mask.clear();
    result->transparent = !mask.empty() && std::none_of(mask.begin(),mask.end(),[](auto v){return v != 0;});
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    png.width = texture.width;
    png.height = texture.height;
    png.format = PNG_FORMAT_RGBA;
    png.flags = PNG_IMAGE_FLAG_FAST;
    std::vector<png_byte> rgba(PNG_IMAGE_SIZE(png));
    for (std::size_t i = 0; i < texture.pixels.size(); ++i) {
        auto& pixel = texture.pixels[i];
        const bool visible = mask.empty() || mask[i];
        if (!visible && !sprite) pixel = {};
        rgba[4*i] = pixel.r;
        rgba[4*i+1] = pixel.g;
        rgba[4*i+2] = pixel.b;
        rgba[4*i+3] = visible ? 255 : 0;
    }
    png_alloc_size_t size = PNG_IMAGE_PNG_SIZE_MAX(png);
    result->bytes.resize(size);
    if (!png_image_write_to_memory(&png, result->bytes.data(), &size, 0, rgba.data(), 0, nullptr))
        throw std::runtime_error(png.message);
    result->bytes.resize(size);
    return result;
}

void resources(LevelDocument& doc, w::Level& level) {
    if (level.materials.size() >= UINT16_MAX) throw std::runtime_error("Too many source materials.");
    std::vector<bool> sprite(level.materials.size()), surface(sprite);
    for (const auto& entity : level.entities)
        if (entity.material != w::none) sprite.at(entity.material) = true;
    const auto use = [&](w::Id id) { if (id != w::none) surface.at(id) = true; };
    for (const auto& area : level.regions) { use(area.space.floor); use(area.space.ceiling); }
    for (const auto& cell : level.grid.cells) {
        use(cell.space.floor);
        use(cell.space.ceiling);
        for (auto id : cell.walls) use(id);
        for (auto id : cell.secondary) use(id);
    }
    for (const auto& edge : level.boundaries) { use(edge.front); use(edge.back); }
    use(level.presentation.panorama);
    std::map<std::pair<w::Id,bool>, std::pair<std::string,std::shared_ptr<TextureImage>>> cache;
    std::size_t total = 0;
    for (w::Id i = 0; i < level.materials.size(); ++i) {
        const auto& m = level.materials[i];
        const auto id = static_cast<std::uint16_t>(i + 1);
        const auto name = m.name.empty() ? "Resource " + std::to_string(id) : m.name;
        if (m.image == w::none) continue;
        for (bool billboard : {false,true}) {
            if (billboard ? !sprite[i] && !m.billboard : m.billboard && !surface[i]) continue;
            auto& [ref, image] = cache[{m.image,billboard}];
            if (!image) {
                const auto alternate = cache.find({m.image,!billboard});
                if (alternate != cache.end()) {
                    auto& other = *alternate->second.second;
                    image = convert({other.texture,other.indices},billboard);
                } else image = convert(std::move(level.images[m.image]),billboard);
                ref = reference(image->bytes);
            }
            total += image->size();
            if (billboard) doc.spriteResources.emplace(id, SpriteResource{name,ref,image});
            else doc.materials.emplace(id, Material{name,ref,materialColor(id),image});
        }
    }
    level.images.clear();
    if (doc.spriteResources.size() >= maxSpriteResources || doc.materials.size() > maxMaterials ||
        total > maxImageBytes) throw std::runtime_error("Catalog exceeds document capacity.");
}

void entities(LevelDocument& doc, const GameData& data) {
    constexpr std::uint16_t marker = UINT16_MAX;
    for (const auto& entity : data.source.entities) {
        auto id = static_cast<std::uint16_t>(entity.material + 1);
        if (!doc.spriteResources.count(id)) {
            id = marker;
            if (!doc.spriteResources.count(id)) {
                auto image = convert({{1,1,{{}}},{0}},true);
                doc.spriteResources.emplace(id,SpriteResource{"Map marker",reference(image->bytes),image});
            }
        }
        const auto pos = data.position(entity.position);
        const auto height = entity.height ? entity.height * data.scale() : 64.;
        double floor = 0;
        const auto& net = *doc.automatic->network;
        if (const auto face = net.regions.locate(pos)) floor = doc.automatic->faces.at(net.published.at(*face)).space.floor;
        const auto key = doc.nextSprite++;
        SpriteObject sprite{key,id,pos,entity.z * data.scale() - floor,height,entity.flipX,entity.flipY};
        if (!sprite.valid(doc.spriteResources)) throw std::runtime_error("Invalid object pose.");
        doc.sprites.emplace(key,sprite);
    }
}
}

LevelDocument importGameLevel(std::string_view key, std::size_t ordinal, w::Level level) {
    w::validate(level);
    auto data = std::make_shared<GameData>();
    data->provider = key;
    data->ordinal = ordinal;
    data->imageCount = level.images.size();
    LevelDocument doc;
    resources(doc, level);
    data->source = std::move(level);
    if (data->source.presentation.planeRepeat)
        doc.planes.repeat = data->source.presentation.planeRepeat * data->scale();
    if (!doc.planes.valid(doc.materials)) throw std::runtime_error("Invalid plane repeat.");
    buildGameDrawing(doc,*data);
    entities(doc,*data);
    doc.game = std::move(data);
    authoring::importDoors(doc);
    return doc;
}

const std::vector<DynamicLink>& DynamicLinks::get(const LevelDocument& doc) {
    const auto& net = doc.automatic->network;
    if (network.lock() == net) return items;
    const auto& game = *doc.game;
    const auto& source = game.source;
    std::vector<std::vector<std::size_t>> owners(source.boundaries.size());
    items.assign(source.dynamics.size(),{});
    std::vector<double> lengths(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& d = source.dynamics[i];
        if (d.boundary != w::none) owners[d.boundary].push_back(i);
        for (auto id : d.fragments) owners[id].push_back(i);
    }
    for (const auto& edge : net->edges) {
        const auto from = game.boundaries.find(edge.origin);
        if (from == game.boundaries.end()) continue;
        for (auto boundary : from->second) for (auto i : owners[boundary]) {
            auto& link = items[i];
            if (!link.edges.empty() && link.edges.back() == edge.id) continue;
            link.edges.push_back(edge.id);
            const auto a = net->vertices.at(edge.a), b = net->vertices.at(edge.b);
            const auto mid = vortex::segmentPoint(a,b,.5);
            const auto length = std::hypot(a.x-b.x,a.y-b.y);
            lengths[i] += length;
            link.center = vortex::segmentPoint(link.center,mid,length/lengths[i]);
        }
    }
    network = net;
    return items;
}

PropertyList gameFields(const GameData& game, const std::string& group, std::size_t index) {
    const auto& level = game.source;
    if (group == "Level" && !index) return level.properties;
    if (group == "Boundary") return level.boundaries.at(index).properties;
    if (group == "Sector") {
        const auto& sector = level.regions.at(index);
        auto result = sector.properties;
        for (std::size_t i = 0; i < sector.polygons.size(); ++i)
            for (const auto& p : sector.polygons[i].properties)
                result.push_back({"Polygon #" + std::to_string(i+1) + " / " + p.name,p.value});
        return result;
    }
    if (group == "Resource") return level.materials.at(index).properties;
    if (group == "Entity") {
        const auto& e = level.entities.at(index);
        PropertyList result{{"Heading (rad)",e.heading}};
        result.insert(result.end(), e.properties.begin(), e.properties.end());
        return result;
    }
    if (group == "Dynamic") {
        const auto& item = level.dynamics.at(index);
        PropertyList result{{"Progress",item.fraction}};
        result.insert(result.end(), item.properties.begin(), item.properties.end());
        return result;
    }
    PropertyList result;
    if (group == "Cell")
        for (const auto& channel : level.grid.channels)
            result.push_back({channel.name, std::int64_t(channel.samples.at(index))});
    return result;
}

bool validGameField(const GameData& data, const FieldKey& key, const GameValue& value) {
    const auto& [group, index, field] = key;
    const auto fields = gameFields(data,group,index);
    if (field >= fields.size() || fields[field].value.index() != value.index()) return false;
    if (const auto* v = std::get_if<double>(&value))
        if (!std::isfinite(*v) || (group == "Dynamic" && !field && (*v < 0 || *v > 1))) return false;
    if (group == "Cell" && (std::get<std::int64_t>(value) < 0 || std::get<std::int64_t>(value) > 255)) return false;
    return true;
}

bool WallEditor::setGameField(const FieldKey& key, const GameValue& value) {
    if (!document_.game || !validGameField(*document_.game,key,value)) return false;
    const auto& [group, index, field] = key;
    const auto fields = gameFields(*document_.game,group,index);
    FieldChange change{key,{},{}};
    const auto old = document_.edits.find(key);
    if (old != document_.edits.end()) change.before = old->second;
    if (value != fields[field].value) change.after = value;
    if (change.before == change.after) return false;
    return record(std::move(change));
}
