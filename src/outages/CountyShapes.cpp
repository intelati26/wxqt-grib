// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "outages/CountyShapes.h"
#include <mutex>
#include <vector>
#include "objects/URL.h"
#include "util/PermanentCache.h"

std::shared_ptr<const CountyShapes::Set> CountyShapes::get() {
    static std::mutex mutex;
    static std::shared_ptr<const Set> kept;
    std::lock_guard lock{mutex};
    if (kept != nullptr && kept->error.empty()) {
        return kept;
    }
    auto set = std::make_shared<Set>();
    const PermanentCache store{"drought"};   // (the drought screen's copy: one download serves both)
    const std::string name = "cb_2023_us_county_5m.zip";
    const auto zip = store.fetch(name, name, 100000, [&name] { return URL::getBytes("https://www2.census.gov/geo/tiger/GENZ2023/shp/" + name).toStdString(); }).text;
    std::vector<UtilityDrought::Area> areas;
    std::string error;
    if (zip.empty()) {
        set->error = "the Census county boundaries could not be downloaded";
    } else if (!UtilityDrought::parseAreas(zip, true, true, areas, error)) {
        set->error = error.empty() ? "the Census county boundaries could not be read" : error;
    }
    for (auto& a : areas) {
        set->byFips.emplace(a.id, std::move(a));
    }
    kept = set;
    return kept;
}

std::string CountyShapes::nameOf(const Set * set, const std::string& fips) {
    if (set != nullptr) {
        const auto found = set->byFips.find(fips);
        if (found != set->byFips.end()) {
            return found->second.name;
        }
    }
    return "county " + fips;
}
