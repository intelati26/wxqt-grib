// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef WINTERICE_H
#define WINTERICE_H

#include <cstdint>
#include <string>
#include <vector>
#include "gfs/GfsGrid.h"

// Forecast ice from the National Blend of Models' chances: freezing rain or sleet is marked where that type's chance is at least 30% and the hour's chance of precipitation at least 20%
// (the type's chance alone says what would fall if anything did, and would mark a dry cold day).
namespace WinterIce {
    const int typePercent = 30;
    const int precipPercent = 20;
    enum Mark : std::uint8_t { FreezingRain = 1, Sleet = 2 };
    inline unsigned color(int mark) { return mark == FreezingRain ? 0xffff3fa4U : 0xffa855f7U; }   // pink, purple (ARGB), for the forecast and the stations' reports alike

    // the hour's three chances (percent, 255: none there) and the marks made of them, cell for cell
    struct Field {
        int columns{0}, rows{0};
        double lon0{0.0}, lat0{0.0}, step{0.0};   // the middle of the first cell (the north-western), and the spacing in degrees
        long valid{0};                            // seconds since 1970
        std::string run;                          // "yyyyMMddHH"
        std::vector<std::uint8_t> freezingRain, sleet, precip, marks;
        int cellOf(double lat, double lon) const;   // -1 outside the grid
        bool any(Mark) const;
    };
    // false when the grids do not match
    bool make(const GfsGrid::Grid& freezingRain, const GfsGrid::Grid& sleet, const GfsGrid::Grid& precip, Field& out);

    // What a METAR's present weather says of ice: freezing rain or drizzle, else ice pellets (sleet); `group` is the group that says so ("-FZRA" of "-SN -FZRA BR"). Freezing fog is not
    // counted, nor what has ended (RE...). 0: none.
    int reported(const std::string& weather, std::string * group = nullptr);
}

#endif  // WINTERICE_H
