#include "game_document.h"
#include "game.h"
#include "doors.h"

#include <nlohmann/json.hpp>
#include <vortex/world/level_validation.h>

#include <limits>
#include <set>
#include <stdexcept>
#include <type_traits>

namespace {
namespace w = vortex::world;
using Json = nlohmann::json;

void check(bool valid) {
    if (!valid) throw std::runtime_error("Invalid source record or binding in game level.");
}

// Fixed-order tuples keep dense cells compact. Read and write use the same schema.
template<class IO, class Record>
void fields(IO& io, Record& v) {
    using T = std::remove_const_t<Record>;
    if constexpr (std::is_same_v<T,vortex::Point>) io(v.x,v.y);
    else if constexpr (std::is_same_v<T,vortex::VerticalRange>) io(v.floor,v.ceiling,v.solid);
    else if constexpr (std::is_same_v<T,w::Presentation>) io(v.wallHeight,v.yDown,v.start,v.panorama,
        v.eyeFraction,v.horizontalFov,v.period,v.columns,v.rows,v.fullBackground,v.phase,v.planeRepeat);
    else if constexpr (std::is_same_v<T,w::Property>) io(v.name,v.value);
    else if constexpr (std::is_same_v<T,w::Space>) io(v.heights,v.floor,v.ceiling);
    else if constexpr (std::is_same_v<T,w::Cell>) io(v.shape,v.space,v.walls,v.secondary,v.secondaryMask);
    else if constexpr (std::is_same_v<T,w::Channel>) io(v.name,v.samples);
    else if constexpr (std::is_same_v<T,w::Grid>) io(v.width,v.height,v.origin,v.spacing,v.cells,v.channels,v.implicitFaces,v.secondaryHeights);
    else if constexpr (std::is_same_v<T,w::Material>) io(v.name,v.image,v.properties,v.billboard,v.widthFraction,v.anchor);
    else if constexpr (std::is_same_v<T,w::Route>) io(v.next,v.entry,v.exit);
    else if constexpr (std::is_same_v<T,w::Polygon>) io(v.vertices,v.routes,v.properties);
    else if constexpr (std::is_same_v<T,w::Region>) io(v.space,v.vertices,v.polygons,v.routes,v.properties);
    else if constexpr (std::is_same_v<T,w::Boundary>)
        io(v.line.a,v.line.b,v.front,v.back,v.region,v.adjacent,v.portal,v.properties,v.obstructed);
    else if constexpr (std::is_same_v<T,w::Entity>)
        io(v.kind,v.position,v.z,v.heading,v.region,v.material,v.properties,v.height,v.flipX,v.flipY);
    else if constexpr (std::is_same_v<T,w::Mechanism>)
        io(v.openingRate,v.closingRate,v.maximum,v.wait,v.initial,v.automatic,v.locked,v.manual,
           v.proximity,v.external,v.radius,v.condition,v.group,v.response,v.state);
    else if constexpr (std::is_same_v<T,w::Door>)
        io(v.frame.a,v.frame.b,v.bottom,v.top,v.thickness,v.motion,v.reverse,v.distance,
           v.pivot,v.angle,v.offset,v.lift,v.drive);
    else if constexpr (std::is_same_v<T,authoring::Door>)
        io(v.spec,v.a,v.b,v.edges,v.materials,v.repeatU,v.repeatV,v.offsetU,v.offsetV,
           v.mirror,v.masked,v.sounds,v.volume,v.range,v.source,v.frames);
    else if constexpr (std::is_same_v<T,w::Dynamic>) {
        bool typed = v.door.has_value();
        if constexpr (!std::is_const_v<Record>) typed = io.input.size() == 9;
        if (typed) io(v.kind,v.position,v.fraction,v.boundary,v.entity,v.properties,v.fragments,v.door,v.frames);
        else io(v.kind,v.position,v.fraction,v.boundary,v.entity,v.properties,v.fragments);
    }
    else static_assert(!sizeof(T),"Missing record type");
}

struct Writer {
    Json result = Json::array();
    template<class... Ts> void operator()(const Ts&... args) {
        (result.push_back(pack(args)), ...);
    }
    template<class T> static Json pack(const std::vector<T>& values) {
        auto out = Json::array();
        for (const auto& v : values) out.push_back(pack(v));
        return out;
    }
    template<class T, std::size_t N> static Json pack(const std::array<T,N>& values) {
        auto out = Json::array();
        for (auto v : values) out.push_back(pack(v));
        return out;
    }
    template<class T> static Json pack(const std::optional<T>& v) { return v ? pack(*v) : Json(nullptr); }
    static Json pack(const GameValue& value) {
        return std::visit([](const auto& v) -> Json { return v; },value);
    }
    template<class T> static Json pack(const T& v) {
        if constexpr (std::is_same_v<T,w::Id>) return v == w::none ? Json(nullptr) : Json(v);
        else if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T> || std::is_same_v<T,std::string>) return v;
        else {
            Writer out;
            fields(out,v);
            return std::move(out.result);
        }
    }
};

struct Reader {
    const Json& input;
    template<class... Ts> void operator()(Ts&... args) const {
        check(input.is_array() && input.size() == sizeof...(Ts));
        std::size_t i = 0;
        (get(input.at(i++),args), ...);
    }
    template<class T> static void get(const Json& j, std::vector<T>& items) {
        check(j.is_array());
        items.resize(j.size());
        for (std::size_t i = 0; i < items.size(); ++i) get(j.at(i),items[i]);
    }
    template<class T, std::size_t N> static void get(const Json& j, std::array<T,N>& items) {
        check(j.is_array() && j.size() == N);
        for (std::size_t i = 0; i < N; ++i) get(j.at(i),items[i]);
    }
    template<class T> static void get(const Json& j, std::optional<T>& item) {
        if (!j.is_null()) get(j,item.emplace());
    }
    static void get(const Json& j, GameValue& v) {
        if (j.is_string()) v = j.get<std::string>();
        else if (j.is_number_float()) v = j.get<double>();
        else {
            check(j.is_number_integer() && (!j.is_number_unsigned() || j.get<std::uint64_t>() <= INT64_MAX));
            v = j.get<std::int64_t>();
        }
    }
    template<class T> static void get(const Json& j, T& v) {
        if constexpr (std::is_same_v<T,w::Id>) {
            check(j.is_number_unsigned() || j.is_null());
            v = j.is_null() ? w::none : j.get<w::Id>();
        } else if constexpr (std::is_enum_v<T>) {
            constexpr unsigned last = std::is_same_v<T,w::Motion> ? unsigned(w::Motion::sequence) :
                std::is_same_v<T,w::Phase> ? unsigned(w::Phase::obstructed) :
                std::is_same_v<T,w::Response> ? unsigned(w::Response::ignore) : unsigned(vortex::CellShape::inset);
            check(j.is_number_unsigned() && j.get<std::uint64_t>() <= last);
            v = static_cast<T>(j.get<unsigned>());
        } else if constexpr (std::is_same_v<T,std::uint8_t>) {
            check(j.is_number_unsigned() && j.get<std::uint64_t>() <= 255);
            v = j.get<T>();
        } else if constexpr (std::is_same_v<T,std::uint64_t> || std::is_same_v<T,std::uint16_t>) {
            check(j.is_number_unsigned() && j.get<std::uint64_t>() <= std::numeric_limits<T>::max());
            v = j.get<T>();
        } else if constexpr (std::is_same_v<T,unsigned>) {
            check(j.is_number_unsigned() && j.get<std::uint64_t>() <= UINT32_MAX);
            v = j.get<unsigned>();
        } else if constexpr (std::is_same_v<T,int>) {
            check(j.is_number_integer() && (!j.is_number_unsigned() || j.get<std::uint64_t>() <= INT32_MAX));
            const auto value = j.get<std::int64_t>();
            check(value >= INT32_MIN && value <= INT32_MAX);
            v = int(value);
        } else if constexpr (std::is_same_v<T,double>) {
            check(j.is_number() && std::isfinite(j.get<double>()));
            v = j.get<double>();
        } else if constexpr (std::is_same_v<T,bool> || std::is_same_v<T,std::string>) j.get_to(v);
        else {
            Reader item{j};
            fields(item,v);
        }
    }
};

void validate(const GameData& data, const LevelDocument& doc) {
    const auto& src = data.source;
    check(!data.provider.empty() && data.imageCount != w::none && data.ordinal != w::none && doc.automatic);
    w::validateLayout(src,data.imageCount);
    for (const auto& [id,indices] : data.boundaries) {
        check(id && (!doc.next.edge || id < doc.next.edge));
        for (auto i : indices) check(i < src.boundaries.size());
    }
    for (const auto& [id,indices] : data.cells) {
        check(id && (!doc.next.edge || id < doc.next.edge));
        for (auto i : indices) check(i < src.grid.cells.size());
    }
    for (const auto& [id,sector] : data.sectors)
        check(id && (!doc.next.face || id < doc.next.face) && sector < src.regions.size());
    for (const auto& edge : doc.automatic->network->edges)
        check(!doc.next.edge || edge.origin < doc.next.edge);
    for (std::size_t i = 0; i < src.materials.size(); ++i)
        if (src.materials[i].image != w::none)
            check(i < UINT16_MAX-1 && (doc.materials.count(i+1) || doc.spriteResources.count(i+1)));
}
}

nlohmann::json encodeGame(const LevelDocument& doc) {
    const auto& data = *doc.game;
    const auto& src = data.source;
    validate(data,doc);
    auto edits = Json::array();
    for (const auto& [key,value] : doc.edits) edits.push_back({key,Writer::pack(value)});
    return {{"provider",data.provider},{"ordinal",data.ordinal},{"images",data.imageCount},
            {"name",src.name},{"presentation",Writer::pack(src.presentation)},
            {"properties",Writer::pack(src.properties)},{"grid",Writer::pack(src.grid)},
            {"regions",Writer::pack(src.regions)},{"boundaries",Writer::pack(src.boundaries)},
            {"entities",Writer::pack(src.entities)},{"dynamics",Writer::pack(src.dynamics)},
            {"materials",Writer::pack(src.materials)},{"edgeSources",data.boundaries},
            {"edgeCells",data.cells},{"sectors",data.sectors},{"degenerate",data.degenerate},
            {"conflicts",data.conflicts},{"edits",std::move(edits)}};
}

void readGame(const nlohmann::json& j, LevelDocument& doc) {
    auto game = std::make_shared<GameData>();
    auto& src = game->source;
    check(j.is_object() && j.size() == 18);
    j.at("provider").get_to(game->provider);
    Reader::get(j.at("ordinal"),game->ordinal);
    Reader::get(j.at("images"),game->imageCount);
    j.at("name").get_to(src.name);
    Reader::get(j.at("presentation"),src.presentation);
    Reader::get(j.at("properties"),src.properties);
    Reader::get(j.at("grid"),src.grid);
    Reader::get(j.at("regions"),src.regions);
    Reader::get(j.at("boundaries"),src.boundaries);
    Reader::get(j.at("entities"),src.entities);
    Reader::get(j.at("dynamics"),src.dynamics);
    Reader::get(j.at("materials"),src.materials);
    j.at("edgeSources").get_to(game->boundaries);
    j.at("edgeCells").get_to(game->cells);
    j.at("sectors").get_to(game->sectors);
    j.at("degenerate").get_to(game->degenerate);
    j.at("conflicts").get_to(game->conflicts);
    validate(*game,doc);
    doc.game = game;
    check(j.at("edits").is_array());
    for (const auto& pair : j.at("edits")) {
        check(pair.is_array() && pair.size() == 2 && pair.at(0).size() == 3);
        auto key = pair.at(0).get<FieldKey>();
        GameValue value;
        Reader::get(pair.at(1),value);
        check(validGameField(*game,key,value));
        check(doc.edits.emplace(std::move(key),std::move(value)).second);
    }
}

bool needsDoorFormat(const LevelDocument& doc) {
    if (doc.automatic && !doc.automatic->doors.empty()) return true;
    if (doc.game)
        for (const auto& d : doc.game->source.dynamics) if (d.door) return true;
    return false;
}

nlohmann::json encodeDoors(const LevelDocument& doc) {
    auto entries = Json::array();
    check(bool(doc.automatic));
    try { authoring::validateDoors(*doc.automatic); }
    catch (const authoring::Issue&) { throw std::runtime_error("Invalid door frame or panel binding."); }
    for (const auto& [id,door] : doc.automatic->doors) {
        check(door.valid() && !door.edges.empty());
        entries.push_back({id,Writer::pack(door)});
    }
    return entries;
}

void readDoors(const nlohmann::json& j,LevelDocument& doc) {
    check(doc.automatic && j.is_array() && j.size() <= doc.automatic->network->edges.size()+(doc.game ? doc.game->source.dynamics.size() : 0));
    auto drawing = std::make_shared<authoring::Drawing>(*doc.automatic);
    std::set<std::size_t> sources;
    for (const auto& entry : j) {
        authoring::Door door;
        check(entry.is_array() && entry.size() == 2 && entry.at(0).is_number_unsigned());
        Reader::get(entry.at(1),door);
        check(!door.edges.empty() && door.valid());
        if (door.source)
            check(doc.game && *door.source < doc.game->source.dynamics.size() &&
                  doc.game->source.dynamics[*door.source].door && sources.insert(*door.source).second);
        const auto id = entry.at(0).get<EdgeId>();
        check(drawing->doors.emplace(id,std::move(door)).second);
    }
    try { authoring::validateDoors(*drawing); }
    catch (const authoring::Issue&) { throw std::runtime_error("Invalid door frame or panel binding."); }
    doc.automatic = std::move(drawing);
}
