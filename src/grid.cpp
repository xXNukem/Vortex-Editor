#include "grid.h"
#include "game.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <vector>

namespace {
auto fields(const GridSettings& g) {
    return std::tie(g.automatic,g.visible,g.axes,g.adaptive,g.width,g.height,g.origin.x,g.origin.y,
                    g.divisions,g.major,g.opacity,g.minorColor,g.majorColor,g.axisX,g.axisY,g.snap,
                    g.absolute,g.relative,g.vertices,g.segments,g.midpoints,g.intersections,
                    g.horizontal,g.vertical,g.captureMoves,g.interval,g.radius);
}

double quantize(double x, double step, double origin = 0) {
    const double units = (x-origin)/step;
    if (std::abs(units) >= 0x1p52) return x;
    return std::fma(std::round(units),step,origin);
}

struct Axis {
    double step{}, origin{}, cell{};
};

// Score common binary, decimal and observed increments. Count distinct
// coordinates so a long subdivided wall cannot outweigh the rest of the map.
Axis estimate(std::vector<double>& values, double unit) {
    if (values.empty()) return {unit,0};
    std::sort(values.begin(),values.end());
    values.erase(std::unique(values.begin(),values.end()),values.end());
    const double span = values.back()-values.front();
    if (values.size() < 2 || !std::isfinite(span)) return {unit,values.front()};
    const double limit = std::clamp(span/16,unit,64*unit);
    std::vector<double> candidates;
    for (double base : {unit,1.}) {
        for (int i = -12; i <= 12; ++i) candidates.push_back(std::ldexp(base,i));
        for (int i = -6; i <= 6; ++i)
            for (double m : {1.,2.,2.5,5.}) candidates.push_back(base*m*std::pow(10.,i));
    }
    for (std::size_t i = 1; i < std::min<std::size_t>(values.size(),33); ++i)
        candidates.push_back(values[i]-values[i-1]);
    std::sort(candidates.rbegin(),candidates.rend());
    candidates.erase(std::unique(candidates.begin(),candidates.end()),candidates.end());
    Axis inferred{unit,0};
    for (const auto step : candidates) {
        if (step > limit || step < 1e-6) continue;
        const double phase = std::remainder(values.front(),step);
        std::size_t misses = 0;
        const auto allowance = values.size()/100;
        for (double x : values) {
            const double tolerance = 8*std::numeric_limits<double>::epsilon()*std::max(std::abs(x),step);
            if (std::abs(x-quantize(x,step,phase)) > tolerance && ++misses > allowance) break;
        }
        if (misses <= allowance) {
            inferred = {step,phase};
            break;
        }
    }

    // Fine details may demand a much smaller edit step than the dominant
    // structure. Prefer a coarser visual lattice when many coordinates
    // share its phase. Keep the edit step and its original phase intact.
    if (values.size() < 12 || span < 512*inferred.step) return inferred;
    double best = 0;
    for (const auto pitch : candidates) {
        if (pitch < 8*inferred.step || pitch > span/16 || pitch > 2.5e8) continue;
        if (std::abs(std::remainder(pitch,2*inferred.step)) > 1e-10*inferred.step) continue;
        const double phase = std::remainder(values.front(),pitch);
        std::size_t hits = 0;
        for (auto v : values)
            if (std::abs(std::remainder(v-phase,pitch)) <= 1e-8*inferred.step) ++hits;
        const auto score = hits*std::sqrt(std::sqrt(pitch));
        if (hits * 2 >= values.size() && score > best) {
            best = score;
            inferred.cell = 4*pitch;
            inferred.origin = phase;
        }
    }
    return inferred;
}

// A narrow part of a map may supply too few samples to infer a visual
// period on its own. Borrow the other period only with local support.
void matchAxis(Axis& axis,const Axis& peer,const std::vector<double>& values) {
    if (axis.cell || !peer.cell || values.size() < 4) return;
    const auto pitch = peer.cell/4;
    if (pitch < 8*axis.step || std::abs(std::remainder(pitch,2*axis.step)) > 1e-10*axis.step) return;
    const double phase = std::remainder(values.front(),pitch);
    std::size_t hits = 0;
    for (auto v : values)
        if (std::abs(std::remainder(v-phase,pitch)) <= 1e-8*axis.step) ++hits;
    if (hits >= 4 && hits*3 >= values.size()) {
        axis.cell = peer.cell;
        axis.origin = phase;
    }
}
}

bool GridSettings::valid() const {
    const auto length = [](double n) { return n >= 1e-6 && n <= 1e9; };
    for (const auto& color : {minorColor,majorColor,axisX,axisY})
        for (const auto c : color) if (!(c >= 0 && c <= 1)) return false;
    return length(width) && length(height) && length(interval) &&
           std::abs(origin.x) <= 1e15 && std::abs(origin.y) <= 1e15 &&
           divisions >= 1 && divisions <= 128 && major >= 1 && major <= 128 &&
           opacity >= 0 && opacity <= 1 && radius >= 1 && radius <= 64;
}

bool GridSettings::operator==(const GridSettings& other) const { return fields(*this) == fields(other); }

vortex::Point GridSettings::placement(vortex::Point raw) const {
    if (!snap || !absolute) return raw;
    return {quantize(raw.x,interval,origin.x),quantize(raw.y,interval,origin.y)};
}

vortex::Point GridSettings::movement(vortex::Point anchor, vortex::Point delta) const {
    const auto move = [&](double value, double d, double base) {
        if (!d) return value;
        if (snap && relative) return value+quantize(d,interval);
        if (snap && absolute) return quantize(value+d,interval,base);
        return value+d;
    };
    return {move(anchor.x,delta.x,origin.x),move(anchor.y,delta.y,origin.y)};
}

vortex::Point GridSettings::visualStep(double zoom) const {
    const auto pitch = [&](double cell) {
        double step = cell/divisions;
        // Suppress subpixel lines even in fixed mode. Always skip whole
        // subdivisions and then whole cells, keeping the lattice phase.
        const double minimum = (adaptive ? 12. : 1.)/zoom;
        if (step < minimum) {
            if (cell >= minimum) {
                for (int i = divisions-1; i > 0; --i)
                    if (divisions % i == 0 && cell/i >= minimum) return cell/i;
            }
            step = cell;
            while (step < minimum) step *= 2;
        }
        return step;
    };
    return {pitch(width),pitch(height)};
}

GridSettings detectGrid(const LevelDocument& doc, GridSettings result) {
    if (!result.automatic || !doc.game) return result;
    result.relative = true;
    const auto& game = *doc.game;
    const auto& grid = game.source.grid;
    if (grid.width && grid.height) {
        auto native = result;
        native.width = native.height = grid.spacing*game.scale();
        native.origin = game.position(grid.origin);
        native.divisions = 4;
        native.interval = native.width/8;
        if (native.valid()) return native;
    }
    // Estimate from the immutable source so edits and generated junctions
    // cannot change the inferred pitch when reopening a document.
    std::vector<double> x, y;
    const auto append = [&](vortex::Point p) { x.push_back(p.x); y.push_back(p.y); };
    for (const auto& edge : game.source.boundaries) {
        append(game.position(edge.line.a));
        append(game.position(edge.line.b));
    }
    if (x.empty() && doc.automatic)
        for (const auto& item : doc.automatic->network->vertices) append(item.second);
    if (x.empty())
        for (const auto& item : doc.sprites) append(item.second.position);
    if (x.size() < 2) return result;
    const auto unit = std::clamp(game.scale(),1e-6,1e6);
    auto a = estimate(x,unit), b = estimate(y,unit);
    matchAxis(a,b,x);
    matchAxis(b,a,y);
    result.origin = {a.origin,b.origin};
    result.interval = std::min(a.step,b.step);
    result.width = a.cell ? a.cell : 8*a.step;
    result.height = b.cell ? b.cell : 8*b.step;
    result.divisions = 8;
    return result.valid() ? result : GridSettings{};
}
