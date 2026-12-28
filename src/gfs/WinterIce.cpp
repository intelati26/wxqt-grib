// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/WinterIce.h"
#include <algorithm>
#include <cmath>
#include <sstream>

int WinterIce::Field::cellOf(double lat, double lon) const {
    if (step <= 0.0) {
        return -1;
    }
    const int column = static_cast<int>(std::floor((lon - lon0) / step + 0.5));
    const int row = static_cast<int>(std::floor((lat0 - lat) / step + 0.5));
    return column >= 0 && column < columns && row >= 0 && row < rows ? row * columns + column : -1;
}

bool WinterIce::Field::any(Mark mark) const {
    return std::any_of(marks.begin(), marks.end(), [mark] (std::uint8_t m) { return (m & mark) != 0; });
}

bool WinterIce::make(const GfsGrid::Grid& freezingRain, const GfsGrid::Grid& sleet, const GfsGrid::Grid& precip, Field& out) {
    const auto size = freezingRain.values.size();
    if (size == 0 || sleet.values.size() != size || precip.values.size() != size || sleet.columns != freezingRain.columns || precip.columns != freezingRain.columns) {
        return false;
    }
    out.columns = freezingRain.columns;
    out.rows = freezingRain.rows;
    out.lon0 = freezingRain.lon0;
    out.lat0 = freezingRain.lat0;
    out.step = freezingRain.step;
    const auto percent = [] (float v) -> std::uint8_t { return std::isnan(v) || v < 0.0F || v > 100.5F ? 255 : static_cast<std::uint8_t>(std::lround(v)); };
    out.freezingRain.resize(size);
    out.sleet.resize(size);
    out.precip.resize(size);
    out.marks.assign(size, 0);
    for (size_t i = 0; i < size; i++) {
        const auto z = out.freezingRain[i] = percent(freezingRain.values[i]);
        const auto s = out.sleet[i] = percent(sleet.values[i]);
        const auto p = out.precip[i] = percent(precip.values[i]);
        if (p != 255 && p >= precipPercent) {
            out.marks[i] = static_cast<std::uint8_t>((z != 255 && z >= typePercent ? FreezingRain : 0) | (s != 255 && s >= typePercent ? Sleet : 0));
        }
    }
    return true;
}

int WinterIce::reported(const std::string& weather, std::string * group) {
    std::istringstream in{weather};
    std::string word, sleet;
    while (in >> word) {
        if (word.rfind("RE", 0) == 0) {
            continue;
        }
        if (word.find("FZRA") != std::string::npos || word.find("FZDZ") != std::string::npos) {
            if (group != nullptr) {
                *group = word;
            }
            return FreezingRain;
        }
        if (sleet.empty() && word.find("PL") != std::string::npos) {
            sleet = word;
        }
    }
    if (sleet.empty()) {
        return 0;
    }
    if (group != nullptr) {
        *group = sleet;
    }
    return Sleet;
}
