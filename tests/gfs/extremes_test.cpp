// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************
// GfsGrid::extremes (sliding-window maxima and minima, then a close look) against the plain look at every place's whole square, on random and smooth fields,
// regional and global grids, with missing values and ties
#include <cmath>
#include <cstdio>
#include <random>
#include "gfs/GfsGrid.h"

namespace {
    double wrapped(double lon, double from) {
        while (lon < from) lon += 360.0;
        while (lon >= from + 360.0) lon -= 360.0;
        return lon;
    }

    // the former code: every place, its whole square
    std::vector<GfsGrid::Extreme> plain(const GfsGrid::Grid& g, double radius, double west, double south, double east, double north) {
        std::vector<GfsGrid::Extreme> found;
        const int reach = std::max(1, static_cast<int>(std::lround(radius / g.step)));
        const int firstRow = std::max(reach, static_cast<int>(std::ceil((g.lat0 - north) / g.step)));
        const int lastRow = std::min(g.rows - 1 - reach, static_cast<int>(std::floor((g.lat0 - south) / g.step)));
        for (int row = firstRow; row <= lastRow; row++) {
            const double lat = g.lat0 - row * g.step;
            for (int col = 0; col < g.columns; col++) {
                const double lon = wrapped(g.lon0 + col * g.step, west);
                if (lon > east) continue;
                const float value = g.at(col, row);
                if (std::isnan(value)) continue;
                bool high = true, low = true;
                for (int dr = -reach; dr <= reach && (high || low); dr++) {
                    for (int dc = -reach; dc <= reach; dc++) {
                        int c = col + dc;
                        if (c < 0 || c >= g.columns) {
                            if (!g.global()) continue;
                            c = (c + g.columns) % g.columns;
                        }
                        if (dr == 0 && dc == 0) continue;
                        const float other = g.at(c, row + dr);
                        high = high && value > other;
                        low = low && value < other;
                    }
                }
                if (high || low) found.push_back({lon, lat, value, high});
            }
        }
        return found;
    }
}

int main() {
    std::mt19937 random{7};
    int failures = 0, cases = 0, extremesSeen = 0;
    for (int trial = 0; trial < 400; trial++) {
        GfsGrid::Grid g;
        const bool global = trial % 4 == 0;
        g.step = global ? 2.0 : 0.5;
        g.columns = global ? 180 : 20 + static_cast<int>(random() % 90);
        g.rows = 15 + static_cast<int>(random() % 70);
        g.lon0 = global ? 0.0 : -120.0;
        g.lat0 = 60.0;
        g.values.resize(static_cast<size_t>(g.columns) * g.rows);
        const int kind = trial % 3;   // 0 noise, 1 smooth waves, 2 coarse levels (ties)
        const double fx = 0.05 + (random() % 100) / 400.0, fy = 0.05 + (random() % 100) / 400.0;
        for (int r = 0; r < g.rows; r++) {
            for (int c = 0; c < g.columns; c++) {
                double v = kind == 0 ? (random() % 10000) / 100.0 : 1000.0 + 20.0 * std::sin(c * fx) * std::cos(r * fy) + 5.0 * std::sin(c * fx * 2.7 + r * 0.3);
                if (kind == 2) v = std::round(v / 4.0) * 4.0;
                g.values[static_cast<size_t>(r) * g.columns + c] = static_cast<float>(v);
            }
        }
        if (trial % 5 == 1) {   // missing values
            for (int k = 0; k < 20; k++) g.values[random() % g.values.size()] = std::nanf("");
        }
        const double radius = g.step * (1 + static_cast<int>(random() % (global ? 30 : 12)));
        double west = g.lon0 + (random() % 10) * g.step, east = g.lon0 + (g.columns - 1 - static_cast<int>(random() % 10)) * g.step;
        double north = g.lat0 - (random() % 5) * g.step, south = g.lat0 - (g.rows - 1 - static_cast<int>(random() % 5)) * g.step;
        if (global && trial % 8 == 0) {   // a box over the date line
            west = 150.0;
            east = 250.0;
        }
        const auto want = plain(g, radius, west, south, east, north);
        const auto got = GfsGrid::extremes(g, radius, west, south, east, north);
        cases++;
        extremesSeen += static_cast<int>(want.size());
        bool same = want.size() == got.size();
        for (size_t i = 0; same && i < want.size(); i++) {
            same = want[i].lon == got[i].lon && want[i].lat == got[i].lat && want[i].high == got[i].high && want[i].value == got[i].value;
        }
        if (!same) {
            failures++;
            std::printf("FAIL trial %d (%s %dx%d, radius %.1f): %zu expected, %zu found\n", trial, global ? "global" : "regional", g.columns, g.rows, radius, want.size(), got.size());
        }
    }
    std::printf("%d of %d grids the same (%d highs and lows in all)\n", cases - failures, cases, extremesSeen);
    return failures == 0 ? 0 : 1;
}
