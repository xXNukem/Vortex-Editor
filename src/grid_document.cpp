#include "grid_document.h"

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <type_traits>

namespace {
using Json = nlohmann::json;
void require(bool ok) {
    if (!ok) throw std::invalid_argument("Invalid grid settings.");
}

template<class T, class Apply>
void fields(T& g, Apply apply) {
    apply("auto",g.automatic);
    apply("width",g.width);
    apply("height",g.height);
    apply("x",g.origin.x);
    apply("y",g.origin.y);
    apply("subdivisions",g.divisions);
    apply("major",g.major);
    apply("visible",g.visible);
    apply("axes",g.axes);
    apply("adaptive",g.adaptive);
    apply("opacity",g.opacity);
    apply("minorColor",g.minorColor);
    apply("majorColor",g.majorColor);
    apply("axisX",g.axisX);
    apply("axisY",g.axisY);
    apply("snap",g.snap);
    apply("absolute",g.absolute);
    apply("relative",g.relative);
    apply("vertices",g.vertices);
    apply("segments",g.segments);
    apply("midpoints",g.midpoints);
    apply("intersections",g.intersections);
    apply("horizontal",g.horizontal);
    apply("vertical",g.vertical);
    apply("captureMoves",g.captureMoves);
    apply("interval",g.interval);
    apply("radius",g.radius);
}
}

nlohmann::json encodeGrid(const GridSettings& grid) {
    require(grid.valid());
    Json result = Json::object();
    fields(grid,[&](const char* key,const auto& v) { result[key] = v; });
    return result;
}

GridSettings decodeGrid(const nlohmann::json& input) {
    GridSettings result;
    std::size_t count = 0;
    fields(result,[&](const char* key,auto& v) {
        ++count;
        const auto& j = input.at(key);
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T,bool>) require(j.is_boolean());
        else if constexpr (std::is_same_v<T,int>) require(j.is_number_integer() && j >= 1 && j <= 128);
        else if constexpr (std::is_same_v<T,GridSettings::Color>) {
            require(j.is_array() && j.size() == v.size());
            for (const auto& channel : j) require(channel.is_number());
        } else require(j.is_number());
        j.get_to(v);
    });
    require(count == input.size() && result.valid());
    return result;
}

std::string gridPreference(const GridSettings& g) { return encodeGrid(g).dump(); }

bool readGridPreference(std::string_view text, GridSettings& value) {
    try {
        value = decodeGrid(Json::parse(text));
        return true;
    } catch (const std::exception&) {
        return false;
    }
}
