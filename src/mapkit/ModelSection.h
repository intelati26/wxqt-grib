// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// A vertical slice of a model along a line: the places of the line, and the value of a field at any height between the model's levels and the columns.

#ifndef MODELSECTION_H
#define MODELSECTION_H

#include <utility>
#include <vector>
#include "sounding/SoundingProfile.h"

namespace ModelSection {

    enum Field {
        Temperature = 0,   // C
        Humidity = 1,      // %
        Wind = 2,          // knots
        Theta = 3          // potential temperature, K
    };

    // `count` places from `from` to `to` ({latitude, longitude}), along the line as the map draws it (straight on Mercator)
    std::vector<std::pair<double, double>> places(std::pair<double, double> from, std::pair<double, double> to, int count);

    // the value of a column at a pressure, between its levels by the logarithm of pressure; NaN under the ground (below the lowest level), above the top, or where the levels have no value
    double value(const SoundingProfile& column, Field field, double hPa);

    // the same a fraction (0 to 1) of the way along the columns
    double at(const std::vector<SoundingProfile>& columns, double along, Field field, double hPa);

    // the ground (the lowest pressure level of the columns' bottoms) a fraction of the way along, hPa; NaN where nothing was read
    double ground(const std::vector<SoundingProfile>& columns, double along);

}

#endif  // MODELSECTION_H
