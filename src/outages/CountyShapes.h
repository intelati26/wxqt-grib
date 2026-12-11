// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef COUNTYSHAPES_H
#define COUNTYSHAPES_H

#include <map>
#include <memory>
#include <string>
#include "drought/UtilityDrought.h"

// The counties of the United States (and its territories) by their FIPS code: the Census 1:5 million boundary file the drought screen reads,
// downloaded once (about 3 MB) and kept; read into shapes the first time they are asked for and kept for the rest of the run.
namespace CountyShapes {
    struct Set {
        std::map<std::string, UtilityDrought::Area> byFips;   // "40027" -> "Cleveland County, OK" and its shapes
        std::string error;
    };
    // blocking the first time (a download, then the reading): call it from a thread
    std::shared_ptr<const Set> get();
    // the county's name ("Cleveland County, OK"), or the code when the shapes are not read yet
    std::string nameOf(const Set * set, const std::string& fips);
}

#endif  // COUNTYSHAPES_H
