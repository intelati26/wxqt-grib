// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/IconGrid.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>

namespace {
    constexpr double toRadians = 3.14159265358979323846 / 180.0;

    struct Vec { double x, y, z; };
    Vec unit(double lat, double lon) {
        const double a = lat * toRadians, b = lon * toRadians;
        return {std::cos(a) * std::cos(b), std::cos(a) * std::sin(b), std::sin(a)};
    }
}

std::shared_ptr<const IconGrid::Map> IconGrid::mapFor(const std::string& key, const Coordinates& c, const Box& box, double reach) {
    static std::mutex lock;
    static std::map<std::string, std::shared_ptr<const Map>> made;
    const std::string full = key + "|" + std::to_string(c.lat.size()) + "|" + std::to_string(box.west) + "|" + std::to_string(box.south) + "|" + std::to_string(box.east) + "|" + std::to_string(box.north) + "|" + std::to_string(box.step);
    {
        std::lock_guard<std::mutex> guard{lock};
        const auto found = made.find(full);
        if (found != made.end()) {
            return found->second;
        }
    }
    auto out = std::make_shared<Map>();
    out->columns = static_cast<int>(std::lround((box.east - box.west) / box.step));
    out->rows = static_cast<int>(std::lround((box.north - box.south) / box.step));
    out->point.assign(static_cast<size_t>(out->columns) * static_cast<size_t>(out->rows), -1);
    if (c.lat.empty() || c.lat.size() != c.lon.size() || out->columns <= 0 || out->rows <= 0) {
        return out;
    }
    // the points in cells of 1 degree of latitude and longitude (the longitude cells as wide as their latitude allows: a degree of longitude is short near a pole, so those rows are searched wider)
    const int bucketRows = 180, bucketColumns = 360;
    std::vector<std::vector<int>> bucket(static_cast<size_t>(bucketRows) * bucketColumns);
    const auto bucketOf = [&] (double lat, double lon, int& r, int& q) {
        r = std::clamp(static_cast<int>(std::floor(lat + 90.0)), 0, bucketRows - 1);
        double l = std::fmod(lon + 180.0, 360.0);
        if (l < 0) l += 360.0;
        q = std::clamp(static_cast<int>(std::floor(l)), 0, bucketColumns - 1);
    };
    for (size_t i = 0; i < c.lat.size(); i++) {
        int r, q;
        bucketOf(c.lat[i], c.lon[i], r, q);
        bucket[static_cast<size_t>(r) * bucketColumns + q].push_back(static_cast<int>(i));
    }
    std::vector<Vec> vectors(c.lat.size());
    for (size_t i = 0; i < c.lat.size(); i++) {
        vectors[i] = unit(c.lat[i], c.lon[i]);
    }
    const double reachChord = 2.0 * std::sin(reach * toRadians / 2.0);
    for (int r = 0; r < out->rows; r++) {
        const double lat = box.north - (r + 0.5) * box.step;
        const double widen = 1.0 / std::max(0.05, std::cos(std::min(89.0, std::fabs(lat)) * toRadians));   // the columns of buckets to search to either side, at least the ones a point's reach spans
        for (int col = 0; col < out->columns; col++) {
            const double lon = box.west + (col + 0.5) * box.step;
            const Vec v = unit(lat, lon);
            int br, bq;
            bucketOf(lat, lon, br, bq);
            double best = std::numeric_limits<double>::max();
            int bestPoint = -1;
            for (int ring = 1; ring <= 4 && bestPoint < 0; ring++) {   // (a ring wider only when the nearer ones had no point: the ICON points are all within a bucket or two)
                const int across = static_cast<int>(std::ceil(ring * widen));
                for (int dr = -ring; dr <= ring; dr++) {
                    const int rr = br + dr;
                    if (rr < 0 || rr >= bucketRows) continue;
                    for (int dq = -across; dq <= across; dq++) {
                        const int qq = ((bq + dq) % bucketColumns + bucketColumns) % bucketColumns;
                        for (const int i : bucket[static_cast<size_t>(rr) * bucketColumns + qq]) {
                            const double dx = vectors[static_cast<size_t>(i)].x - v.x, dy = vectors[static_cast<size_t>(i)].y - v.y, dz = vectors[static_cast<size_t>(i)].z - v.z;
                            const double dist = dx * dx + dy * dy + dz * dz;
                            if (dist < best) {
                                best = dist;
                                bestPoint = i;
                            }
                        }
                    }
                }
            }
            if (bestPoint >= 0 && std::sqrt(best) <= reachChord) {
                out->point[static_cast<size_t>(r) * out->columns + col] = bestPoint;
            }
        }
    }
    std::lock_guard<std::mutex> guard{lock};
    made[full] = out;
    return out;
}

bool IconGrid::toGrid(const std::vector<float>& values, const Map& map, const Box& box, GfsGrid::Grid& out) {
    if (map.point.empty()) {
        return false;
    }
    out.columns = map.columns;
    out.rows = map.rows;
    out.step = box.step;
    out.lon0 = box.west + box.step / 2.0;
    out.lat0 = box.north - box.step / 2.0;
    out.values.assign(map.point.size(), std::numeric_limits<float>::quiet_NaN());
    for (size_t k = 0; k < map.point.size(); k++) {
        const int p = map.point[k];
        if (p >= 0 && static_cast<size_t>(p) < values.size()) {
            out.values[k] = values[static_cast<size_t>(p)];
        }
    }
    return true;
}
