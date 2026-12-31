// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/GfsGrid.h"
#include <algorithm>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <sstream>
#include <utility>

namespace GfsGrid {
namespace {
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    constexpr double pi = 3.14159265358979323846;
    constexpr double earthRadius = 6371229.0;

    double wrap(double lon, double from) {   // lon moved into from .. from + 360
        while (lon < from) {
            lon += 360.0;
        }
        while (lon >= from + 360.0) {
            lon -= 360.0;
        }
        return lon;
    }
}

namespace {
    // the value of "key": "value" (or a bare number) in a one-line JSON object
    std::string jsonValue(const std::string& line, const std::string& key) {
        const auto at = line.find("\"" + key + "\"");
        if (at == std::string::npos) {
            return {};
        }
        auto from = line.find(':', at);
        if (from == std::string::npos) {
            return {};
        }
        from++;
        while (from < line.size() && (line[from] == ' ' || line[from] == '"')) {
            from++;
        }
        auto to = from;
        while (to < line.size() && line[to] != '"' && line[to] != ',' && line[to] != '}') {
            to++;
        }
        return line.substr(from, to - from);
    }
}

std::vector<IdxRecord> parseEcmwfIndex(const std::string& text, const std::string& member) {
    // ECMWF parameter -> NOAA name, and the level the record is at
    struct Name {
        const char * param;
        const char * variable;
        const char * level;   // "" for a pressure level (the record's own)
    };
    static const Name names[] = {
        {"gh", "HGT", ""}, {"t", "TMP", ""}, {"u", "UGRD", ""}, {"v", "VGRD", ""}, {"r", "RH", ""}, {"q", "SPFH", ""}, {"w", "VVEL", ""},
        {"2t", "TMP", "2 m above ground"}, {"2d", "DPT", "2 m above ground"}, {"10u", "UGRD", "10 m above ground"}, {"10v", "VGRD", "10 m above ground"},
        {"msl", "PRMSL", "mean sea level"}, {"10fg", "GUST", "surface"}, {"tcc", "TCDC", "entire atmosphere"}, {"lcc", "LCDC", "low cloud layer"}, {"mcc", "MCDC", "middle cloud layer"}, {"hcc", "HCDC", "high cloud layer"}, {"tcwv", "PWAT", "entire atmosphere (considered as a single layer)"},
        {"mucape", "CAPE", "surface"}, {"tp", "APCP", "surface"}, {"sf", "WEASD", "surface"}, {"tprate", "PRATE", "surface"}};
    std::vector<IdxRecord> records;
    std::istringstream in{text};
    std::string line;
    int number = 0;
    // the AIFS ensemble's files have the geopotential `z` on the pressure levels and no `gh` (the height; the IFS and the single AIFS have both): then `z` is the height's field, and the model's
    // value_scale (HGT:0.10197, 1 / g) makes meters of it
    const bool heightFromZ = text.find("\"param\": \"gh\"") == std::string::npos;
    static const Name zName{"z", "HGT", ""};
    while (std::getline(in, line)) {
        number++;
        const auto param = jsonValue(line, "param");
        const auto type = jsonValue(line, "type");
        if (member.empty() ? type == "pf" : jsonValue(line, "number") != member) {   // a plain field is the unperturbed one; a member is by its number
            continue;
        }
        if (param == "ptype" && jsonValue(line, "levtype") == "sfc") {   // the precipitation type (codes of the ECMWF table: 1 rain, 2 thunderstorm, 3 freezing rain, 4 mixed or ice, 5 snow, 6 wet snow, 7 rain and snow, 8 ice pellets,
                                                                       // 9 graupel, 10 hail, 11 drizzle, 12 freezing drizzle) as the four flags NOAA's files have, so the charts of the flags read it
            const auto step = jsonValue(line, "step");
            for (const auto& [variable, codes] : {std::pair<const char *, const char *>{"CRAIN", "1,2,10,11"}, {"CSNOW", "5,6"}, {"CFRZR", "3,12"}, {"CICEP", "4,7,8,9"}}) {
                IdxRecord r;
                r.number = number;
                r.start = std::atoll(jsonValue(line, "_offset").c_str());
                r.end = r.start + std::atoll(jsonValue(line, "_length").c_str()) - 1;
                r.variable = variable;
                r.level = "surface";
                r.forecast = step + " hour fcst";
                r.codes = codes;
                records.push_back(std::move(r));
            }
            continue;
        }
        const Name * name = nullptr;
        for (const auto& n : names) {
            if (param == n.param) {
                name = &n;
            }
        }
        if (!name && heightFromZ && param == "z") {
            name = &zName;
        }
        if (!name) {
            continue;
        }
        const auto levtype = jsonValue(line, "levtype");
        IdxRecord r;
        r.number = number;
        r.start = std::atoll(jsonValue(line, "_offset").c_str());
        r.end = r.start + std::atoll(jsonValue(line, "_length").c_str()) - 1;
        r.variable = name->variable;
        if (name->level[0] == '\0') {
            if (levtype != "pl") {
                continue;
            }
            r.level = jsonValue(line, "levelist") + " mb";
        } else {
            if (levtype != "sfc") {
                continue;
            }
            r.level = name->level;
        }
        const auto step = jsonValue(line, "step");
        r.forecast = (param == "tp" || param == "sf") ? "0-" + step + " hour acc fcst" : step + " hour fcst";
        records.push_back(std::move(r));
    }
    return records;
}

std::vector<IdxRecord> parseIdx(const std::string& text) {
    std::vector<IdxRecord> records;
    std::istringstream in{text};
    std::string line;
    while (std::getline(in, line)) {
        std::vector<std::string> parts;
        size_t from = 0;
        while (true) {
            const auto colon = line.find(':', from);
            if (colon == std::string::npos) {
                parts.push_back(line.substr(from));
                break;
            }
            parts.push_back(line.substr(from, colon - from));
            from = colon + 1;
        }
        if (parts.size() < 6 || parts[0].empty() || !std::isdigit(static_cast<unsigned char>(parts[0][0]))) {
            continue;
        }
        IdxRecord r;
        r.number = std::atoi(parts[0].c_str());
        if (const auto dot = parts[0].find('.'); dot != std::string::npos) {
            r.band = std::max(1, std::atoi(parts[0].c_str() + dot + 1));
        }
        r.start = std::atoll(parts[1].c_str());
        if (parts[2].compare(0, 2, "d=") == 0) {
            r.date = parts[2].substr(2);
        }
        r.variable = parts[3];
        r.level = parts[4];
        r.forecast = parts[5];
        r.detail = parts.size() > 6 ? parts[6] : std::string{};
        r.more = parts.size() > 7 ? parts[7] : std::string{};
        if (!records.empty() && r.start != records.back().start) {   // (the fields of one message share its bytes: they all end where the next message begins)
            for (auto k = records.rbegin(); k != records.rend() && k->start == records.back().start; ++k) {
                k->end = r.start - 1;
            }
        }
        records.push_back(std::move(r));
    }
    return records;
}

// "" matches anything; "0-*" matches every forecast string starting with "0-"; otherwise the whole string
// a subhourly file names a time in minutes ("195 min fcst", "0-195 min acc fcst") and the hour itself sometimes in hours ("4 hour fcst", the RRFS) and sometimes in minutes ("120 min fcst", the
// HRRR): a whole hour in minutes is the same time as in hours
static std::string wholeHours(const std::string& text) {
    const bool accumulated = text.size() > 13 && text.compare(text.size() - 13, 13, " min acc fcst") == 0;
    const bool plain = text.size() > 9 && text.compare(text.size() - 9, 9, " min fcst") == 0;
    if (!accumulated && !plain) {
        return text;
    }
    const auto dash = text.find('-');
    const int minutes = std::atoi(text.c_str() + (accumulated && dash != std::string::npos ? dash + 1 : 0));
    if (minutes <= 0 || minutes % 60 != 0 || (!accumulated && dash != std::string::npos)) {
        return text;
    }
    return accumulated ? "0-" + std::to_string(minutes / 60) + " hour acc fcst" : std::to_string(minutes / 60) + " hour fcst";
}

static bool matches(const std::string& have, const std::string& want) {
    if (want.empty()) {
        return true;
    }
    if (want.back() == '*') {
        return have.compare(0, want.size() - 1, want, 0, want.size() - 1) == 0;
    }
    return have == want || wholeHours(have) == wholeHours(want);
}

namespace {
    std::string plainLevel(const std::string& level) {   // "entire atmosphere" and "entire atmosphere (considered as a single layer)" are one level (the GFS and the HRRR say the first, the NAM the second)
        static const std::string suffix = " (considered as a single layer)";
        return level.size() > suffix.size() && level.compare(level.size() - suffix.size(), suffix.size(), suffix) == 0 ? level.substr(0, level.size() - suffix.size()) : level;
    }
}

const IdxRecord * find(const std::vector<IdxRecord>& records, const std::string& variable, const std::string& level, const std::string& forecast, const std::string& detail, const std::string& date) {
    const IdxRecord * first = nullptr;
    const IdxRecord * last = nullptr;
    const auto wantLevel = plainLevel(level);
    const auto bar = detail.find('|');   // "aerosol=Total aerosol|aerosol_size <2.5e-06": the detail and the field after it (two records differ only there)
    const std::string wantDetail = bar == std::string::npos ? detail : detail.substr(0, bar);
    const std::string wantMore = bar == std::string::npos ? std::string{} : detail.substr(bar + 1);
    for (const auto& r : records) {
        if (r.variable == variable && (r.level == level || plainLevel(r.level) == wantLevel) && matches(r.forecast, forecast) && (detail == "*" || r.detail == wantDetail) &&
            (bar == std::string::npos || r.more == wantMore) && (date.empty() || r.date == date)) {
            if (!forecast.empty()) {
                return &r;
            }
            first = first != nullptr ? first : &r;
            last = &r;
        }
    }
    // any time asked for, and the file holds several (a subhourly file: the quarter hours "195 min fcst" ... and the hour, "4 hour fcst" or "240 min fcst", last): the hour the file is for
    if (first != nullptr && first != last && first->forecast.size() > 9 && first->forecast.compare(first->forecast.size() - 9, 9, " min fcst") == 0) {
        return last;
    }
    return first;
}

void closeWrapGap(Grid& g) {
    if (g.empty() || !g.global()) {
        return;
    }
    const int columns = g.columns;
    for (int row = 0; row < g.rows; row++) {
        int lead = 0, trail = 0;
        while (lead < columns && std::isnan(g.at(lead, row))) {
            lead++;
        }
        if (lead == columns) {
            continue;
        }
        while (std::isnan(g.at(columns - 1 - trail, row))) {
            trail++;
        }
        const int gap = lead + trail;
        if (gap == 0 || gap * g.step > 2.0) {
            continue;
        }
        const float before = g.at(columns - 1 - trail, row), after = g.at(lead, row);   // the last value before the wrap and the first after it
        for (int k = 1; k <= gap; k++) {
            const float value = before + (after - before) * static_cast<float>(k) / static_cast<float>(gap + 1);
            const int column = k <= trail ? columns - 1 - trail + k : k - trail - 1;   // the trailing columns first, then the leading ones
            g.values[static_cast<size_t>(row) * static_cast<size_t>(columns) + static_cast<size_t>(column)] = value;
        }
    }
}

float Grid::sample(double lon, double lat) const {
    if (empty()) {
        return nan;
    }
    const double fy = (lat0 - lat) / step;
    if (fy < 0.0 || fy > rows - 1) {
        return nan;
    }
    double fx = (wrap(lon, lon0) - lon0) / step;
    int x0 = static_cast<int>(std::floor(fx));
    const double tx = fx - x0;
    int x1 = x0 + 1;
    if (global()) {
        x0 %= columns;
        x1 %= columns;
    } else if (x0 < 0 || x1 > columns) {
        return nan;
    } else if (x1 >= columns) {
        x1 = columns - 1;
    }
    const int y0 = static_cast<int>(std::floor(fy));
    const int y1 = std::min(y0 + 1, rows - 1);
    const double ty = fy - y0;
    const float a = at(x0, y0), b = at(x1, y0), c = at(x0, y1), d = at(x1, y1);
    if (std::isnan(a) || std::isnan(b) || std::isnan(c) || std::isnan(d)) {
        return nan;
    }
    return static_cast<float>((a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty);
}

Grid sampledOnto(const Grid& in, const Grid& shape) {
    Grid out;
    out.columns = shape.columns;
    out.rows = shape.rows;
    out.lon0 = shape.lon0;
    out.lat0 = shape.lat0;
    out.step = shape.step;
    out.values.assign(static_cast<size_t>(std::max(0, out.columns)) * static_cast<size_t>(std::max(0, out.rows)), nan);
    const auto band = [&in, &out] (int from, int to) {
        for (int r = from; r < to; r++) {
            for (int c = 0; c < out.columns; c++) {
                out.values[static_cast<size_t>(r) * static_cast<size_t>(out.columns) + static_cast<size_t>(c)] = in.sample(out.lon0 + c * out.step, out.lat0 - r * out.step);
            }
        }
    };
    forRows(out.rows, out.values.size(), band);
    return out;
}

void forPoints(size_t cells, const std::function<void(size_t from, size_t to)>& band) {
    constexpr size_t row = 4096;
    const int rows = static_cast<int>((cells + row - 1) / row);
    forRows(rows, cells, [&] (int from, int to) {
        band(static_cast<size_t>(from) * row, std::min(cells, static_cast<size_t>(to) * row));
    });
}

void forRows(int rows, size_t cells, const std::function<void(int from, int to)>& band) {
    const int threads = cells < 200000 ? 1 : std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 8);
    if (threads <= 1 || rows < threads * 4) {
        band(0, rows);
        return;
    }
    std::vector<std::thread> running;
    const int per = (rows + threads - 1) / threads;
    for (int t = 0; t < threads; t++) {
        const int from = t * per, to = std::min(rows, from + per);
        if (from < to) {
            running.emplace_back(band, from, to);
        }
    }
    for (auto& thread : running) {
        thread.join();
    }
}

float Grid::sampleCubic(double lon, double lat) const {
    if (empty()) {
        return nan;
    }
    const double fy = (lat0 - lat) / step;
    if (fy < 0.0 || fy > rows - 1) {
        return nan;
    }
    const double fx = (wrap(lon, lon0) - lon0) / step;
    const int x1 = static_cast<int>(std::floor(fx));
    const int y1 = static_cast<int>(std::floor(fy));
    const double tx = fx - x1, ty = fy - y1;
    const auto weights = [] (double t, double w[4]) {
        w[0] = 0.5 * (-t * t * t + 2 * t * t - t);
        w[1] = 0.5 * (3 * t * t * t - 5 * t * t + 2);
        w[2] = 0.5 * (-3 * t * t * t + 4 * t * t + t);
        w[3] = 0.5 * (t * t * t - t * t);
    };
    double wx[4], wy[4];
    weights(tx, wx);
    weights(ty, wy);
    double sum = 0.0;
    for (int j = 0; j < 4; j++) {
        const int row = std::clamp(y1 - 1 + j, 0, rows - 1);
        double line = 0.0;
        for (int i = 0; i < 4; i++) {
            int col = x1 - 1 + i;
            if (global()) {
                col = ((col % columns) + columns) % columns;
            } else {
                col = std::clamp(col, 0, columns - 1);
            }
            const float value = at(col, row);
            if (std::isnan(value)) {
                return nan;
            }
            line += wx[i] * value;
        }
        sum += wy[j] * line;
    }
    return static_cast<float>(sum);
}

Grid anomaly(const Grid& model, const Grid& reference) {
    Grid out = model;
    forRows(model.rows, model.values.size(), [&] (int from, int to) {
    for (int row = from; row < to; row++) {
        const double lat = model.lat0 - row * model.step;
        for (int col = 0; col < model.columns; col++) {
            const size_t i = static_cast<size_t>(row) * static_cast<size_t>(model.columns) + static_cast<size_t>(col);
            const float ref = reference.sampleCubic(model.lon0 + col * model.step, lat);
            out.values[i] = std::isnan(ref) ? nan : model.values[i] - ref;
        }
    }
    });
    return out;
}

Grid speed(const Grid& u, const Grid& v) {
    if (u.values.size() != v.values.size()) {
        return Grid{};
    }
    Grid out = u;
    forPoints(out.values.size(), [&] (size_t from, size_t to) {
        for (size_t i = from; i < to; i++) {
            out.values[i] = std::hypot(u.values[i], v.values[i]);
        }
    });
    return out;
}

namespace {
    // The two horizontal derivatives the vorticity and divergence share, on the sphere: dx of one field and (1/cos) d(field * cos)/dy of another.
    // mode 0: vorticity  dv/dx - (1/cos) d(u cos)/dy        mode 1: divergence  du/dx + (1/cos) d(v cos)/dy
    Grid spherical(const Grid& u, const Grid& v, bool divergence) {
        Grid out = u;
        std::fill(out.values.begin(), out.values.end(), nan);
        const double dy = earthRadius * pi / 180.0 * u.step;
        forRows(u.rows, u.values.size(), [&] (int from, int to) {   // (each row writes its own)
        for (int row = std::max(1, from); row < std::min(to, u.rows - 1); row++) {
            const double lat = u.lat0 - row * u.step;
            const double cosLat = std::cos(lat * pi / 180.0);
            if (cosLat < 0.02) {
                continue;
            }
            const double cosNorth = std::cos((lat + u.step) * pi / 180.0), cosSouth = std::cos((lat - u.step) * pi / 180.0);
            const double dx = dy * cosLat;
            for (int col = 0; col < u.columns; col++) {
                const int left = col > 0 ? col - 1 : (u.global() ? u.columns - 1 : col);
                const int right = col < u.columns - 1 ? col + 1 : (u.global() ? 0 : col);
                const double span = (left == col || right == col) ? 1.0 : 2.0;
                const Grid& along = divergence ? u : v;     // differentiated along x
                const Grid& across = divergence ? v : u;    // differentiated along y (with the cosine)
                const double dAlong = (along.at(right, row) - along.at(left, row)) / (span * dx);
                // rows run south: row - 1 is the north neighbor
                const double dAcross = (across.at(col, row - 1) * cosNorth - across.at(col, row + 1) * cosSouth) / (2.0 * dy * cosLat);
                out.values[static_cast<size_t>(row) * static_cast<size_t>(u.columns) + static_cast<size_t>(col)] = static_cast<float>(divergence ? dAlong + dAcross : dAlong - dAcross);
            }
        }
        });
        return out;
    }
}

namespace {
    // The vorticity near a pole. The formula on a latitude-longitude grid divides by cos(latitude), so it is not worked out within about 1.25 degrees of a pole (and is poor beside that). The winds there
    // are known to the pole itself: they are put on a polar stereographic grid centred on the pole (spacing of the grid's own, a conformal map with no singularity: its scale is k = 2 / (1 + sin latitude)
    // for north), the vorticity worked out there as k^2 (d(Vy/k)/dx - d(Vx/k)/dy) from the winds turned to the map's axes, and read back onto the latitude rows from `fromLat` to the pole. north: true for the
    // north pole. `out` is the vorticity of the rows between (from spherical), which keeps its values below `fromLat`.
    void polarCap(const Grid& u, const Grid& v, Grid& out, bool north, double fromLat) {
        const double s = north ? 1.0 : -1.0;               // the map's y runs with the east (north pole) or against it (south pole): (x, y, vertical) stays right-handed
        const double nsign = north ? -1.0 : 1.0;            // north is toward the centre of the map at the north pole, away from it at the south
        const double d = earthRadius * pi / 180.0 * u.step;   // map spacing in meters (about the true spacing near the pole)
        const double colatMax = (90.0 - fromLat + 1.5) * pi / 180.0;   // the map runs 1.5 degrees past the rows it fills, for the differences at its edge
        const double rhoMax = 2.0 * earthRadius * std::tan(colatMax / 2.0);
        const int half = static_cast<int>(std::ceil(rhoMax / d)) + 1;
        const int n = 2 * half + 1;
        std::vector<double> wx(static_cast<size_t>(n) * static_cast<size_t>(n), nan), wy(wx), scale(wx);
        for (int j = 0; j < n; j++) {
            for (int i = 0; i < n; i++) {
                const double x = (i - half) * d, y = (j - half) * d, rho = std::hypot(x, y);
                const double colat = 2.0 * std::atan(rho / (2.0 * earthRadius));
                const double lat = north ? 90.0 - colat * 180.0 / pi : -90.0 + colat * 180.0 / pi;
                const double lon = std::atan2(s * y, x);   // radians, east
                const double k = 2.0 / (1.0 + std::cos(colat));
                const double uu = u.sample(lon * 180.0 / pi, lat), vv = v.sample(lon * 180.0 / pi, lat);
                if (std::isnan(uu) || std::isnan(vv)) {
                    continue;
                }
                const size_t at = static_cast<size_t>(j) * static_cast<size_t>(n) + static_cast<size_t>(i);
                // the wind turned to the map's axes: east is (-sin lon, s cos lon), north is nsign times the outward direction (cos lon, s sin lon)
                wx[at] = (-uu * std::sin(lon) + vv * nsign * std::cos(lon)) / k;
                wy[at] = (s * uu * std::cos(lon) + vv * nsign * s * std::sin(lon)) / k;
                scale[at] = k;
            }
        }
        std::vector<double> zeta(wx.size(), nan);
        for (int j = 1; j + 1 < n; j++) {
            for (int i = 1; i + 1 < n; i++) {
                const size_t at = static_cast<size_t>(j) * static_cast<size_t>(n) + static_cast<size_t>(i);
                const double dwy = (wy[at + 1] - wy[at - 1]) / (2.0 * d), dwx = (wx[at + static_cast<size_t>(n)] - wx[at - static_cast<size_t>(n)]) / (2.0 * d);
                zeta[at] = scale[at] * scale[at] * (dwy - dwx);
            }
        }
        for (int row = 0; row < out.rows; row++) {
            const double lat = out.lat0 - row * out.step;
            if (north ? lat < fromLat : lat > -fromLat) {
                continue;
            }
            const double colat = (north ? 90.0 - lat : 90.0 + lat) * pi / 180.0;
            const double rho = 2.0 * earthRadius * std::tan(colat / 2.0);
            for (int col = 0; col < out.columns; col++) {
                const double lon = (out.lon0 + col * out.step) * pi / 180.0;
                const double fx = half + rho * std::cos(lon) / d, fy = half + rho * s * std::sin(lon) / d;   // (y = s rho sin lon)
                const int i = static_cast<int>(std::floor(fx)), j = static_cast<int>(std::floor(fy));
                if (i < 1 || j < 1 || i + 2 > n - 1 || j + 2 > n - 1) {
                    continue;
                }
                const double tx = fx - i, ty = fy - j;
                const auto z = [&] (int a, int b) { return zeta[static_cast<size_t>(b) * static_cast<size_t>(n) + static_cast<size_t>(a)]; };
                const double value = (z(i, j) * (1 - tx) + z(i + 1, j) * tx) * (1 - ty) + (z(i, j + 1) * (1 - tx) + z(i + 1, j + 1) * tx) * ty;
                if (!std::isnan(value)) {
                    out.values[static_cast<size_t>(row) * static_cast<size_t>(out.columns) + static_cast<size_t>(col)] = static_cast<float>(value);
                }
            }
        }
    }
}

Grid vorticity(const Grid& u, const Grid& v) {
    auto out = spherical(u, v, false);
    if (!u.empty() && u.global() && u.rows > 20 && u.lat0 > 89.0 && u.lat0 - (u.rows - 1) * u.step < -89.0) {   // a global grid that reaches the poles
        polarCap(u, v, out, true, 86.0);
        polarCap(u, v, out, false, 86.0);
    }
    return out;
}

Grid divergence(const Grid& u, const Grid& v) {
    return spherical(u, v, true);
}

void gradient(const Grid& f, Grid& dx, Grid& dy) {
    dx = f;
    dy = f;
    std::fill(dx.values.begin(), dx.values.end(), nan);
    std::fill(dy.values.begin(), dy.values.end(), nan);
    const double step = earthRadius * pi / 180.0 * f.step;
    forRows(f.rows, f.values.size(), [&] (int from, int to) {
    for (int row = from; row < to; row++) {
        const double lat = f.lat0 - row * f.step;
        const double cosLat = std::cos(lat * pi / 180.0);
        if (cosLat < 0.02) {
            continue;
        }
        const int north = row > 0 ? row - 1 : row, south = row < f.rows - 1 ? row + 1 : row;
        for (int col = 0; col < f.columns; col++) {
            const int left = col > 0 ? col - 1 : (f.global() ? f.columns - 1 : col);
            const int right = col < f.columns - 1 ? col + 1 : (f.global() ? 0 : col);
            const size_t i = static_cast<size_t>(row) * static_cast<size_t>(f.columns) + static_cast<size_t>(col);
            if (left != right) {
                dx.values[i] = static_cast<float>((f.at(right, row) - f.at(left, row)) / ((right == col || left == col ? 1.0 : 2.0) * step * cosLat));
            }
            if (north != south) {
                dy.values[i] = static_cast<float>((f.at(col, north) - f.at(col, south)) / ((north == row || south == row ? 1.0 : 2.0) * step));
            }
        }
    }
    });
}

Grid velocityPotential(const Grid& div, int iterations) {
    (void) iterations;   // (exact now: kept for the callers)
    if (div.empty() || !div.global()) {
        return Grid{};
    }
    // on a grid of about 1 degree; each row's zonal wavenumbers m (a real Fourier series), and for each m the equation in latitude
    //   (1 / (a^2 cos)) d/dphi (cos dchi/dphi) - m^2 chi / (a^2 cos^2) = div
    // as a tridiagonal system (no flux through the half-levels next to the poles), solved directly; m = 0 pinned at its first row (a constant is free)
    const int factor = std::max(1, static_cast<int>(std::lround(1.0 / div.step)));
    Grid g;
    g.step = div.step * factor;
    g.lon0 = div.lon0;
    g.lat0 = div.lat0;
    g.columns = div.columns / factor;
    g.rows = (div.rows - 1) / factor + 1;
    const int N = g.columns, R = g.rows;
    g.values.assign(static_cast<size_t>(N) * static_cast<size_t>(R), 0.0f);
    std::vector<double> rhs(static_cast<size_t>(N) * static_cast<size_t>(R), 0.0);
    double mean = 0.0, weights = 0.0;
    for (int r = 0; r < R; r++) {
        const double w = std::cos((g.lat0 - r * g.step) * pi / 180.0);
        for (int c = 0; c < N; c++) {
            const float v = div.sample(g.lon0 + c * g.step, g.lat0 - r * g.step);
            const double value = std::isnan(v) ? 0.0 : v;
            rhs[static_cast<size_t>(r) * static_cast<size_t>(N) + static_cast<size_t>(c)] = value;
            mean += value * w;
            weights += w;
        }
    }
    mean /= std::max(1e-12, weights);   // the whole sphere's divergence must be zero for a solution
    for (auto& v : rhs) {
        v -= mean;
    }
    const double h = g.step * pi / 180.0, a = earthRadius;
    const int first = 1, last = R - 2;   // the rows solved (the pole rows take their neighbor's mean)
    const int M = N / 2;
    std::vector<double> cosRow(static_cast<size_t>(R)), cosHalf(static_cast<size_t>(R) + 1);   // cosHalf[r]: between row r - 1 and row r
    for (int r = 0; r < R; r++) {
        cosRow[static_cast<size_t>(r)] = std::cos((g.lat0 - r * g.step) * pi / 180.0);
    }
    for (int r = 0; r <= R; r++) {
        cosHalf[static_cast<size_t>(r)] = (r <= first || r > last) ? 0.0 : std::cos((g.lat0 - (r - 0.5) * g.step) * pi / 180.0);
    }
    std::vector<double> cosTable(static_cast<size_t>(N) * static_cast<size_t>(M + 1)), sinTable(cosTable.size());
    for (int m = 0; m <= M; m++) {
        for (int c = 0; c < N; c++) {
            const double t = 2.0 * pi * m * c / N;
            cosTable[static_cast<size_t>(m) * static_cast<size_t>(N) + static_cast<size_t>(c)] = std::cos(t);
            sinTable[static_cast<size_t>(m) * static_cast<size_t>(N) + static_cast<size_t>(c)] = std::sin(t);
        }
    }
    std::vector<double> chi(rhs.size(), 0.0);
    const int n = last - first + 1;
    std::vector<double> lower(static_cast<size_t>(n)), diag(static_cast<size_t>(n)), upper(static_cast<size_t>(n)), re(static_cast<size_t>(n)), im(static_cast<size_t>(n));
    for (int m = 0; m <= M; m++) {
        for (int k = 0; k < n; k++) {   // the coefficients of wavenumber m on each row
            const int r = first + k;
            double sc = 0.0, ss = 0.0;
            for (int c = 0; c < N; c++) {
                const double v = rhs[static_cast<size_t>(r) * static_cast<size_t>(N) + static_cast<size_t>(c)];
                sc += v * cosTable[static_cast<size_t>(m) * static_cast<size_t>(N) + static_cast<size_t>(c)];
                ss += v * sinTable[static_cast<size_t>(m) * static_cast<size_t>(N) + static_cast<size_t>(c)];
            }
            re[static_cast<size_t>(k)] = sc;
            im[static_cast<size_t>(k)] = ss;
            const double cr = cosRow[static_cast<size_t>(r)];
            const double cn = cosHalf[static_cast<size_t>(r)], cs = cosHalf[static_cast<size_t>(r) + 1];
            const double scale = 1.0 / (a * a * h * h * cr);
            lower[static_cast<size_t>(k)] = cn * scale;
            upper[static_cast<size_t>(k)] = cs * scale;
            diag[static_cast<size_t>(k)] = -(cn + cs) * scale - static_cast<double>(m) * m / (a * a * cr * cr);
        }
        if (m == 0) {   // the constant is free: the first row pinned to zero
            lower[0] = 0.0;
            upper[0] = 0.0;
            diag[0] = 1.0;
            re[0] = 0.0;
            im[0] = 0.0;
        }
        // Thomas' algorithm for both parts
        std::vector<double> cp(static_cast<size_t>(n)), dr(static_cast<size_t>(n)), di(static_cast<size_t>(n));
        for (int k = 0; k < n; k++) {
            const double l = k > 0 ? lower[static_cast<size_t>(k)] : 0.0;
            const double denom = diag[static_cast<size_t>(k)] - (k > 0 ? l * cp[static_cast<size_t>(k) - 1] : 0.0);
            cp[static_cast<size_t>(k)] = upper[static_cast<size_t>(k)] / denom;
            dr[static_cast<size_t>(k)] = (re[static_cast<size_t>(k)] - (k > 0 ? l * dr[static_cast<size_t>(k) - 1] : 0.0)) / denom;
            di[static_cast<size_t>(k)] = (im[static_cast<size_t>(k)] - (k > 0 ? l * di[static_cast<size_t>(k) - 1] : 0.0)) / denom;
        }
        for (int k = n - 2; k >= 0; k--) {
            dr[static_cast<size_t>(k)] -= cp[static_cast<size_t>(k)] * dr[static_cast<size_t>(k) + 1];
            di[static_cast<size_t>(k)] -= cp[static_cast<size_t>(k)] * di[static_cast<size_t>(k) + 1];
        }
        // back to the rows: the real series' weights (1/N for m = 0 and N/2, 2/N between)
        const double weight = (m == 0 || (N % 2 == 0 && m == M)) ? 1.0 / N : 2.0 / N;
        for (int k = 0; k < n; k++) {
            const int r = first + k;
            for (int c = 0; c < N; c++) {
                chi[static_cast<size_t>(r) * static_cast<size_t>(N) + static_cast<size_t>(c)] += weight * (dr[static_cast<size_t>(k)] * cosTable[static_cast<size_t>(m) * static_cast<size_t>(N) + static_cast<size_t>(c)] +
                                                                                                          di[static_cast<size_t>(k)] * sinTable[static_cast<size_t>(m) * static_cast<size_t>(N) + static_cast<size_t>(c)]);
            }
        }
    }
    for (const int pole : {0, R - 1}) {   // the pole rows: the mean of the next row
        const int next = pole == 0 ? 1 : R - 2;
        double sum = 0.0;
        for (int c = 0; c < N; c++) {
            sum += chi[static_cast<size_t>(next) * static_cast<size_t>(N) + static_cast<size_t>(c)];
        }
        for (int c = 0; c < N; c++) {
            chi[static_cast<size_t>(pole) * static_cast<size_t>(N) + static_cast<size_t>(c)] = sum / N;
        }
    }
    for (size_t i = 0; i < chi.size(); i++) {
        g.values[i] = static_cast<float>(chi[i]);
    }
    return g;
}

Grid difference(const Grid& a, const Grid& b) {
    if (a.values.size() != b.values.size()) {   // a field that is missing (or of another grid): nothing to subtract, not a read past the end
        return Grid{};
    }
    Grid out = a;
    for (size_t i = 0; i < out.values.size(); i++) {
        out.values[i] = a.values[i] - b.values[i];
    }
    return out;
}

bool noData(const std::string& variable, float value) {
    return variable == "SNOD" && value > 9998.5f;
}

Grid scaled(const Grid& in, double scale, double offset) {
    Grid out = in;
    for (auto& value : out.values) {
        value = static_cast<float>(value * scale + offset);
    }
    return out;
}

Grid cropped(const Grid& in, double west, double south, double east, double north) {
    if (in.empty()) {
        return in;
    }
    Grid out;
    out.step = in.step;
    const double top = std::min(in.lat0, north + in.step), bottom = std::max(in.lat0 - (in.rows - 1) * in.step, south - in.step);
    out.rows = static_cast<int>(std::floor((top - bottom) / in.step)) + 1;
    out.columns = static_cast<int>(std::ceil((east - west) / in.step)) + 3;
    if (out.rows <= 0 || static_cast<size_t>(out.rows) * static_cast<size_t>(out.columns) >= in.values.size()) {   // the view is the grid (a storm's own): nothing to cut
        return in;
    }
    out.lat0 = top;
    out.lon0 = west - in.step;
    return sampledOnto(in, out);
}

Grid blockAverage(const Grid& in, int factor) {
        Grid out;
        out.columns = (in.columns + factor - 1) / factor;
        out.rows = (in.rows + factor - 1) / factor;
        out.step = in.step * factor;
        out.lon0 = in.lon0 + (factor - 1) * in.step / 2.0;
        out.lat0 = in.lat0 - (factor - 1) * in.step / 2.0;
        out.values.assign(static_cast<size_t>(out.columns) * static_cast<size_t>(out.rows), std::numeric_limits<float>::quiet_NaN());
        for (int r = 0; r < out.rows; r++) {
            for (int c = 0; c < out.columns; c++) {
                double sum = 0.0;
                int count = 0, total = 0;
                for (int dr = 0; dr < factor && r * factor + dr < in.rows; dr++) {
                    for (int dc = 0; dc < factor && c * factor + dc < in.columns; dc++) {
                        total++;
                        const float v = in.at(c * factor + dc, r * factor + dr);
                        if (!std::isnan(v)) {
                            sum += v;
                            count++;
                        }
                    }
                }
                if (count * 2 > total) {   // a block over the edge of the data stays empty
                    out.values[static_cast<size_t>(r) * static_cast<size_t>(out.columns) + static_cast<size_t>(c)] = static_cast<float>(sum / count);
                }
            }
        }
        return out;
    }

Grid reducedTo(const Grid& in, size_t maxCells) {
    if (in.values.size() <= maxCells) {
        return in;
    }
    return blockAverage(in, std::max(2, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(in.values.size()) / static_cast<double>(maxCells))))));
}

Grid reducedForLines(const Grid& in, size_t maxCells) {
    const size_t cells = in.values.size();
    if (in.step >= 0.1 || cells <= maxCells) {
        return in;
    }
    return blockAverage(in, std::max(2, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(cells) / static_cast<double>(maxCells))))));
}

Grid smoothed(const Grid& in, int passes) {
    Grid out = in;
    for (int pass = 0; pass < passes; pass++) {
        Grid next = out;
        forRows(out.rows, out.values.size(), [&out, &next] (int from, int to) {   // (each pass reads the one before: the rows are independent)
        for (int row = from; row < to; row++) {
            for (int col = 0; col < out.columns; col++) {
                double sum = 0.0;
                int count = 0;
                for (int dr = -1; dr <= 1; dr++) {
                    const int r = row + dr;
                    if (r < 0 || r >= out.rows) {
                        continue;
                    }
                    for (int dc = -1; dc <= 1; dc++) {
                        int c = col + dc;
                        if (c < 0 || c >= out.columns) {
                            if (!out.global()) {
                                continue;
                            }
                            c = (c + out.columns) % out.columns;
                        }
                        const float value = out.at(c, r);
                        if (!std::isnan(value)) {
                            sum += value;
                            count++;
                        }
                    }
                }
                next.values[static_cast<size_t>(row) * static_cast<size_t>(out.columns) + static_cast<size_t>(col)] = count ? static_cast<float>(sum / count) : nan;
            }
        }
        });
        out = std::move(next);
    }
    return out;
}

std::vector<Line> contour(const Grid& g, double rawLevel, double west, double south, double east, double north) {
    // a value exactly on the level (common with whole numbers) would make lines meet at a grid point; leaning the level a hair keeps every crossing inside an edge
    const double level = rawLevel + (std::abs(rawLevel) * 1e-6 + 1e-6);
    struct Seg {
        Point a, b;
    };
    std::vector<Seg> segments;
    const int firstRow = std::max(0, static_cast<int>(std::floor((g.lat0 - north) / g.step)));
    const int lastRow = std::min(g.rows - 2, static_cast<int>(std::ceil((g.lat0 - south) / g.step)));
    const int firstCol = static_cast<int>(std::floor((west - g.lon0) / g.step));
    const int lastCol = static_cast<int>(std::ceil((east - g.lon0) / g.step));
    for (int row = firstRow; row <= lastRow; row++) {
        for (int c = firstCol; c <= lastCol; c++) {
            int c0 = c, c1 = c + 1;
            if (g.global()) {
                c0 = ((c0 % g.columns) + g.columns) % g.columns;
                c1 = ((c1 % g.columns) + g.columns) % g.columns;
            } else if (c0 < 0 || c1 >= g.columns) {
                continue;
            }
            // corners: 0 top-left, 1 top-right, 2 bottom-right, 3 bottom-left
            const float v[4] = {g.at(c0, row), g.at(c1, row), g.at(c1, row + 1), g.at(c0, row + 1)};
            if (std::isnan(v[0]) || std::isnan(v[1]) || std::isnan(v[2]) || std::isnan(v[3])) {
                continue;
            }
            const double x0 = g.lon0 + c * g.step, y0 = g.lat0 - row * g.step;
            const double cx[4] = {x0, x0 + g.step, x0 + g.step, x0};
            const double cy[4] = {y0, y0, y0 - g.step, y0 - g.step};
            int index = 0;
            for (int k = 0; k < 4; k++) {
                index |= (v[k] >= level ? 1 : 0) << k;
            }
            if (index == 0 || index == 15) {
                continue;
            }
            const auto edge = [&] (int k) {   // the crossing on the edge from corner k to k + 1
                int a = k, m = (k + 1) % 4;
                // the same arithmetic from both cells that share an edge, so the two ends meet exactly: always from the western (then northern) corner
                if (cx[m] < cx[a] || (cx[m] == cx[a] && cy[m] > cy[a])) {
                    std::swap(a, m);
                }
                const double t = v[m] == v[a] ? 0.5 : (level - v[a]) / (v[m] - v[a]);
                return Point{cx[a] + (cx[m] - cx[a]) * t, cy[a] + (cy[m] - cy[a]) * t};
            };
            const auto add = [&] (int e1, int e2) { segments.push_back({edge(e1), edge(e2)}); };
            switch (index) {
                case 1: case 14: add(3, 0); break;
                case 2: case 13: add(0, 1); break;
                case 3: case 12: add(3, 1); break;
                case 4: case 11: add(1, 2); break;
                case 6: case 9: add(0, 2); break;
                case 7: case 8: add(2, 3); break;
                case 5: case 10: {   // a saddle: decide by the center
                    const bool centerHigh = (v[0] + v[1] + v[2] + v[3]) / 4.0f >= level;
                    if (centerHigh == (index == 5)) {
                        add(3, 2);
                        add(0, 1);
                    } else {
                        add(3, 0);
                        add(1, 2);
                    }
                    break;
                }
                default: break;
            }
        }
    }
    // join the segments end to end (points are matched by their position to a millionth of a degree)
    const auto key = [] (const Point& p) { return std::make_pair(std::llround(p.lon * 1e6), std::llround(p.lat * 1e6)); };
    std::map<std::pair<long long, long long>, std::vector<size_t>> ends;
    for (size_t i = 0; i < segments.size(); i++) {
        ends[key(segments[i].a)].push_back(i);
        ends[key(segments[i].b)].push_back(i);
    }
    std::vector<bool> used(segments.size(), false);
    std::vector<Line> lines;
    const auto next = [&] (const Point& at) -> long long {
        for (auto i : ends[key(at)]) {
            if (!used[i]) {
                return static_cast<long long>(i);
            }
        }
        return -1;
    };
    for (size_t s = 0; s < segments.size(); s++) {
        if (used[s]) {
            continue;
        }
        used[s] = true;
        std::vector<Point> line{segments[s].a, segments[s].b};
        for (int direction = 0; direction < 2; direction++) {
            while (true) {
                const auto i = next(line.back());
                if (i < 0) {
                    break;
                }
                used[static_cast<size_t>(i)] = true;
                const auto& seg = segments[static_cast<size_t>(i)];
                line.push_back(key(seg.a) == key(line.back()) ? seg.b : seg.a);
            }
            std::reverse(line.begin(), line.end());
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

std::vector<Extreme> extremes(const Grid& g, double radius, double west, double south, double east, double north) {
    std::vector<Extreme> found;
    const int reach = std::max(1, static_cast<int>(std::lround(radius / g.step)));
    const int firstRow = std::max(reach, static_cast<int>(std::ceil((g.lat0 - north) / g.step)));
    const int lastRow = std::min(g.rows - 1 - reach, static_cast<int>(std::floor((g.lat0 - south) / g.step)));
    if (firstRow > lastRow || g.columns < 1) {
        return found;
    }
    // a place is a high when it is above everything within `reach` cells (a missing value counts as above it), a low when below everything
    const auto exact = [&g, reach] (int col, int row, float value, bool& high, bool& low) {
        high = true;
        low = true;
        for (int dr = -reach; dr <= reach && (high || low); dr++) {
            for (int dc = -reach; dc <= reach && (high || low); dc++) {
                int c = col + dc;
                if (c < 0 || c >= g.columns) {
                    if (!g.global()) {
                        continue;
                    }
                    c = (c + g.columns) % g.columns;
                }
                if (dr == 0 && dc == 0) {
                    continue;
                }
                const float other = g.at(c, row + dr);
                high = high && value > other;
                low = low && value < other;
            }
        }
    };
    // Looking at the whole square round every place took seconds (a square 267 cells wide on a 3 km chart): the largest and the smallest value of each square are found first, by a sliding
    // window along the rows and then down the columns, and only a place that is its square's largest or smallest is looked at closely (the same answer, a few places looked at)
    const bool wraps = g.global() && 2 * reach + 1 < g.columns;
    if (g.global() && !wraps) {   // (a square wider than the world: the close look at every place)
        for (int row = firstRow; row <= lastRow; row++) {
            for (int col = 0; col < g.columns; col++) {
                const double lon = wrap(g.lon0 + col * g.step, west);
                const float value = g.at(col, row);
                bool high = false, low = false;
                if (lon <= east && !std::isnan(value)) {
                    exact(col, row, value, high, low);
                }
                if (high || low) {
                    found.push_back({lon, g.lat0 - row * g.step, value, high});
                }
            }
        }
        return found;
    }
    constexpr float above = std::numeric_limits<float>::infinity();
    const int top = firstRow - reach, bottom = lastRow + reach, rows = bottom - top + 1, columns = g.columns;
    // the largest and smallest along each row, within reach of each column (a missing value: above for the largest, below for the smallest, so that no place next to one is taken)
    std::vector<float> rowMax(static_cast<size_t>(rows) * columns), rowMin(rowMax.size());
    std::vector<int> queue(static_cast<size_t>(std::max(columns, rows) + 2 * reach + 2));
    const auto slide = [&queue] (int count, int width, const auto& valueAt, bool largest, const auto& put) {
        // the extreme of each window of `width` (centred) over positions 0 .. count-1 of valueAt(-half .. count-1+half), by a queue of the positions still able to be an extreme
        const int half = width / 2;
        int head = 0, tail = 0;
        for (int i = -half; i < count + half; i++) {
            const float v = valueAt(i);
            while (tail > head && (largest ? valueAt(queue[static_cast<size_t>(tail - 1)]) <= v : valueAt(queue[static_cast<size_t>(tail - 1)]) >= v)) {
                tail--;
            }
            queue[static_cast<size_t>(tail++)] = i;
            const int centre = i - half;
            if (centre >= 0) {
                while (queue[static_cast<size_t>(head)] < centre - half) {
                    head++;
                }
                put(centre, valueAt(queue[static_cast<size_t>(head)]));
            }
        }
    };
    for (int r = 0; r < rows; r++) {
        const int row = top + r;
        for (const bool largest : {true, false}) {
            const float outside = largest ? -above : above;   // (beyond the edge of a regional grid: nothing, as the close look skips it)
            const auto valueAt = [&] (int c) {
                if (c < 0 || c >= columns) {
                    if (!wraps) {
                        return outside;
                    }
                    c = (c + columns) % columns;
                }
                const float v = g.at(c, row);
                return std::isnan(v) ? (largest ? above : -above) : v;
            };
            auto& out = largest ? rowMax : rowMin;
            slide(columns, 2 * reach + 1, valueAt, largest, [&] (int c, float v) { out[static_cast<size_t>(r) * columns + c] = v; });
        }
    }
    std::vector<float> squareMax(static_cast<size_t>(lastRow - firstRow + 1)), squareMin(squareMax.size());
    for (int col = 0; col < columns; col++) {
        const double lon = wrap(g.lon0 + col * g.step, west);
        if (lon > east) {
            continue;
        }
        for (const bool largest : {true, false}) {
            const auto& in = largest ? rowMax : rowMin;
            // rows firstRow .. lastRow are the windows' centres: r = reach .. rows - 1 - reach of the band read
            const auto valueAt = [&] (int i) { return in[static_cast<size_t>(i + reach) * columns + col]; };
            auto& out = largest ? squareMax : squareMin;
            slide(lastRow - firstRow + 1, 2 * reach + 1, valueAt, largest, [&] (int i, float v) { out[static_cast<size_t>(i)] = v; });
        }
        for (int row = firstRow; row <= lastRow; row++) {
            const float value = g.at(col, row);
            const size_t i = static_cast<size_t>(row - firstRow);
            if (std::isnan(value) || (value < squareMax[i] && value > squareMin[i])) {
                continue;
            }
            bool high = false, low = false;
            exact(col, row, value, high, low);
            if (high || low) {
                found.push_back({lon, g.lat0 - row * g.step, value, high});
            }
        }
    }
    // in the order the close look over every place gave (row by row, west to east)
    std::stable_sort(found.begin(), found.end(), [] (const Extreme& a, const Extreme& b) { return a.lat > b.lat; });
    return found;
}
}
