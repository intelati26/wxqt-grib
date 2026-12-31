// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "models/PageLink.h"
#include <cctype>
#include <cstdlib>
#include <map>

namespace {
    // one word for an area, whatever a page calls it
    std::string areaKey(const std::string& name) {
        std::string key;
        for (const char c : name) {
            if (std::isalnum(static_cast<unsigned char>(c))) {
                key += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
        }
        static const std::map<std::string, std::string> same{
            {"US", "CONUS"}, {"NATIONAL", "CONUS"},
            {"NORTHEASTUS", "NORTHEAST"}, {"USNE", "NORTHEAST"},
            {"SOUTHEASTUS", "SOUTHEAST"}, {"USSE", "SOUTHEAST"},
            {"SOUTHWESTUS", "SOUTHWEST"}, {"USSW", "SOUTHWEST"},
            {"PACIFICNW", "NORTHWEST"}, {"NORTHWESTUS", "NORTHWEST"}, {"USNW", "NORTHWEST"},
            {"SOUTHERNPLAINS", "SPLAINS"}, {"SOUTHCENTRAL", "SPLAINS"}, {"USSC", "SPLAINS"},
            {"CENTRALPLAINS", "CPLAINS"}, {"CENTRAL", "CPLAINS"},
            {"NORTHERNPLAINS", "NPLAINS"}, {"NORTHCENTRAL", "NPLAINS"}, {"USNC", "NPLAINS"},
            {"INTERMOUNTAINWEST", "ROCKIES"},
            {"WNATL", "WESTATL"}, {"ARTIC", "ARCTIC"}, {"AK", "ALASKA"}, {"PR", "PUERTORICO"},
        };
        const auto found = same.find(key);
        return found != same.end() ? found->second : key;
    }
}

PageLink PageLink::with(const PageLink& chosen) const {
    return {chosen.valid.isValid() ? chosen.valid.toUTC() : valid, chosen.sector.empty() ? sector : chosen.sector};
}

int PageLink::areaIn(const std::string& wanted, const std::vector<std::string>& ids, const std::vector<std::string>& names) {
    if (wanted.empty()) {
        return -1;
    }
    for (size_t i = 0; i < ids.size(); i++) {
        if (ids[i] == wanted) {
            return static_cast<int>(i);
        }
    }
    if (wanted.find(':') != std::string::npos) {   // a square round a place or a box: no page has it under another name
        return -1;
    }
    const auto key = areaKey(wanted);
    for (const auto * list : {&ids, &names}) {
        for (size_t i = 0; i < list->size() && i < ids.size(); i++) {
            if (!key.empty() && areaKey((*list)[i]) == key) {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

int PageLink::timeIn(const QDateTime& wanted, const QDateTime& runStart, const std::vector<int>& seconds) {
    if (!wanted.isValid() || !runStart.isValid()) {
        return -1;
    }
    const long long target = runStart.secsTo(wanted);
    long long nearest = 5400;
    int index = -1;
    for (size_t i = 0; i < seconds.size(); i++) {
        const long long away = std::llabs(seconds[i] - target);
        if (away < nearest || (index < 0 && away == nearest)) {
            nearest = away;
            index = static_cast<int>(i);
        }
    }
    return index;
}
