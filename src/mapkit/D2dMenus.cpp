// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/D2dMenus.h"

const std::vector<std::string>& D2dMenus::names() {
    static const std::vector<std::string> all{"Models", "Surface", "NCEP/Hydro", "Upper Air", "Satellite", "Radar", "MRMS", "Maps"};
    return all;
}

std::string D2dMenus::menuOf(const std::string& id) {
    const auto starts = [&id] (const char * what) { return id.rfind(what, 0) == 0; };
    if (starts("radar/mrms")) {
        return "MRMS";
    }
    if (starts("radar/")) {
        return "Radar";
    }
    if (id == "obs/upper-air" || id == "model/stations") {
        return "Upper Air";
    }
    if (starts("model/") || starts("climate/") || id == "winter/ice") {
        return "Models";
    }
    if (starts("obs/") || starts("rivers/") || starts("air/") || starts("forecast/")) {
        return "Surface";
    }
    if (starts("severe/") || starts("tropical/") || starts("precip/")) {
        return "NCEP/Hydro";
    }
    if (starts("satellite/") || starts("space/")) {
        return "Satellite";
    }
    if (starts("background/") || starts("power/")) {
        return "Maps";
    }
    return {};
}
