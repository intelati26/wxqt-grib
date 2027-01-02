// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/D2dMenus.h"
#include <algorithm>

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

std::string D2dMenus::sectionOf(const std::string& id) {
    const auto starts = [&id] (const char * what) { return id.rfind(what, 0) == 0; };
    const auto menu = menuOf(id);
    if (menu == "MRMS") {
        if (id == "radar/mrms-hail" || id == "radar/mrms-rotation") {
            return "Hail and rotation";
        }
        if (starts("radar/mrms-lightning") || starts("radar/mrms-chance")) {
            return "Lightning";
        }
        return id == "radar/mrms-flash" ? "Flooding" : "Reflectivity and products";
    }
    if (menu == "Surface") {
        return starts("obs/") ? "Observations" : starts("rivers/") ? "Rivers and water" : starts("air/") ? "Air quality" : "Forecast";
    }
    if (menu == "NCEP/Hydro") {
        if (id == "severe/mpd" || starts("precip/")) {
            return "Precipitation (WPC, CPC)";
        }
        return starts("tropical/") ? "Tropical (NHC)" : "Severe (SPC, NWS)";
    }
    if (menu == "Models") {
        return starts("climate/") ? "Extended and seasonal" : id == "winter/ice" ? "Winter" : "Model charts";
    }
    if (menu == "Satellite") {
        return starts("space/") ? "Space" : starts("satellite/goes") || id == "satellite/lightningcast" ? "GOES" : "Polar orbiters and others";
    }
    return {};
}

std::string D2dMenus::panesText(const std::map<std::string, int>& panes) {
    std::string text;
    for (const auto& [id, pane] : panes) {
        text += id + "=" + std::to_string(pane) + ";";
    }
    return text;
}

std::map<std::string, int> D2dMenus::panesFrom(const std::string& text) {
    std::map<std::string, int> out;
    size_t at = 0;
    while (at < text.size()) {
        const auto end = std::min(text.find(';', at), text.size());
        const auto part = text.substr(at, end - at);
        if (const auto equals = part.find('='); equals != std::string::npos && equals > 0 && part.size() == equals + 2 && part.back() >= '1' && part.back() <= '4') {
            out[part.substr(0, equals)] = part.back() - '0';
        }
        at = end + 1;
    }
    return out;
}

int D2dMenus::paneShown(int pane, int count) {
    return count < 1 ? 0 : (pane - 1) % count + 1;
}
