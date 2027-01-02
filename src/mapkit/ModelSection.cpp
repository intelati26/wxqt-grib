// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/ModelSection.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
    const double missing = -9000.0;   // (the profiles say -9999)

    double ofLevel(const SoundingProfile& c, ModelSection::Field field, size_t i) {
        const double t = c.tmpc[i];
        switch (field) {
            case ModelSection::Temperature:
                return t < missing ? std::nan("") : t;
            case ModelSection::Humidity: {   // from the dew point (Magnus)
                const double td = c.dwpc[i];
                if (t < missing || td < missing) {
                    return std::nan("");
                }
                return std::min(100.0, 100.0 * std::exp(17.625 * td / (243.04 + td) - 17.625 * t / (243.04 + t)));
            }
            case ModelSection::Wind:
                return c.wspd[i] < missing ? std::nan("") : c.wspd[i];
            case ModelSection::Theta:
                return t < missing ? std::nan("") : (t + 273.15) * std::pow(1000.0 / c.pres[i], 0.2857);
        }
        return std::nan("");
    }
}

std::vector<std::pair<double, double>> ModelSection::places(std::pair<double, double> from, std::pair<double, double> to, int count) {
    const auto mercator = [] (double lat) { return std::log(std::tan(std::numbers::pi / 4.0 + lat * std::numbers::pi / 360.0)); };
    const double y1 = mercator(from.first), y2 = mercator(to.first);
    std::vector<std::pair<double, double>> out;
    for (int i = 0; i < count; i++) {
        const double f = count > 1 ? static_cast<double>(i) / (count - 1) : 0.0;
        const double lat = (2.0 * std::atan(std::exp(y1 + (y2 - y1) * f)) - std::numbers::pi / 2.0) * 180.0 / std::numbers::pi;
        out.emplace_back(lat, from.second + (to.second - from.second) * f);
    }
    return out;
}

double ModelSection::value(const SoundingProfile& c, Field field, double hPa) {
    // the levels run from the bottom (the highest pressure) up
    for (size_t i = 0; i + 1 < c.pres.size(); i++) {
        if (hPa <= c.pres[i] && hPa >= c.pres[i + 1]) {
            const double low = ofLevel(c, field, i), high = ofLevel(c, field, i + 1);
            const double f = std::log(c.pres[i] / hPa) / std::log(c.pres[i] / c.pres[i + 1]);
            return low + (high - low) * f;   // (NaN when either has none)
        }
    }
    return std::nan("");
}

double ModelSection::at(const std::vector<SoundingProfile>& columns, double along, Field field, double hPa) {
    if (columns.empty()) {
        return std::nan("");
    }
    const double x = std::clamp(along, 0.0, 1.0) * static_cast<double>(columns.size() - 1);
    const size_t i = static_cast<size_t>(x), j = std::min(i + 1, columns.size() - 1);
    const double f = x - static_cast<double>(i);
    const double a = value(columns[i], field, hPa), b = value(columns[j], field, hPa);
    if (std::isnan(a) || std::isnan(b)) {
        return f < 0.5 ? a : b;   // at the edge of the ground the nearer column says it
    }
    return a + (b - a) * f;
}

double ModelSection::ground(const std::vector<SoundingProfile>& columns, double along) {
    if (columns.empty()) {
        return std::nan("");
    }
    const double x = std::clamp(along, 0.0, 1.0) * static_cast<double>(columns.size() - 1);
    const size_t i = static_cast<size_t>(x), j = std::min(i + 1, columns.size() - 1);
    if (columns[i].pres.empty() || columns[j].pres.empty()) {
        return std::nan("");
    }
    return columns[i].pres.front() + (columns[j].pres.front() - columns[i].pres.front()) * (x - static_cast<double>(i));
}
