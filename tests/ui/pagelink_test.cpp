// The time and the area handed from one page of model charts to the next (models/PageLink), and that they are not saved as the person's own choices (models/ObjectModel).
#include <cstdio>
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include "models/ObjectModel.h"
#include "models/PageLink.h"
#include "models/UtilityModelNcepInterface.h"
#include "models/UtilityModelNsslWrfInterface.h"
#include "models/UtilityModelSpcHrrrInterface.h"
#include "models/UtilitySpcPost.h"
#include "util/MyApplication.h"
#include "util/Utility.h"

namespace {
    int failed = 0;
    void check(bool ok, const char * what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        failed += ok ? 0 : 1;
    }
    std::string area(const std::string& wanted, const std::vector<std::string>& ids, const std::vector<std::string>& names = {}) {
        const int at = PageLink::areaIn(wanted, ids, names);
        return at < 0 ? "" : ids[static_cast<size_t>(at)];
    }
    QDateTime at(int day, int hour, int minute = 0) { return {QDate{2026, 12, day}, QTime{hour, minute}, QTimeZone::utc()}; }
}

int main(int argc, char ** argv) {
    QCoreApplication app{argc, argv};
    QTemporaryDir folder;
    MyApplication::preferences = new QSettings{folder.filePath("prefs.ini"), QSettings::IniFormat};   // (never the person's own)

    // one area, the name each page has for it
    const auto& gfs = UtilityModelNcepInterface::sectorsGfs;
    const std::vector<std::string> cams{"spc_conus", "spc_se", "spc_cp", "spc_sp", "spc_nw"}, camsNames{"CONUS", "Southeast", "Central Plains", "Southern Plains", "Northwest"};
    check(area("S-PLAINS", cams, camsNames) == "spc_sp", "S-PLAINS is NSSL's Southern Plains");
    check(area("Southern Plains", gfs) == "S-PLAINS", "and back");
    check(area("PACIFIC-NW", cams, camsNames) == "spc_nw", "PACIFIC-NW is NSSL's Northwest");
    check(area("C-PLAINS", UtilityModelNsslWrfInterface::sectorsLong) == "Central Plains", "C-PLAINS is the WRF page's Central Plains");
    check(area("CONUS", UtilityModelSpcHrrrInterface::sectors) == "National", "CONUS is the SPC HRRR page's National");
    check(area("N-PLAINS", UtilitySpcPost::domainLabels()) == "North Central", "N-PLAINS is SPC Post's North Central");
    check(area("GREAT-LAKES", UtilitySpcPost::domainLabels()) == "Great Lakes", "GREAT-LAKES is SPC Post's Great Lakes, not its Midwest");
    check(area("EUROPE", cams, camsNames).empty(), "an area the page does not have: none");
    check(area("LOCAL:39.0,-98.0,600,US", cams, camsNames).empty(), "a square round a place is no named area");
    check(area("", gfs).empty(), "no area: none");

    // the hour
    const std::vector<int> hourly{0, 3600, 7200, 10800, 14400}, three{0, 10800, 21600, 32400};
    check(PageLink::timeIn(at(20, 15), at(20, 12), hourly) == 3, "the hour of the valid time");
    check(PageLink::timeIn(at(20, 15), at(20, 0), three) == -1, "a run that ends before it: none");
    check(PageLink::timeIn(at(20, 16), at(20, 12), three) == 1, "a 3 hourly model: 15Z for 16Z");
    check(PageLink::timeIn(at(20, 17), at(20, 12), three) == 2, "and 18Z for 17Z");
    check(PageLink::timeIn(at(20, 11), at(20, 12), hourly) == 0 && PageLink::timeIn(at(20, 9), at(20, 12), hourly) == -1, "an hour before the run: its first; three hours: none");
    check(PageLink::timeIn({}, at(20, 12), hourly) == -1 && PageLink::timeIn(at(20, 12), {}, hourly) == -1, "no time or no run: none");

    // what is handed on: only what was chosen replaces it
    const PageLink link{at(20, 15), "S-PLAINS"};
    check(link.with({}).valid == at(20, 15) && link.with({}).sector == "S-PLAINS", "a page where nothing was chosen hands on what it was given");
    check(link.with({at(20, 18), ""}).valid == at(20, 18) && link.with({at(20, 18), ""}).sector == "S-PLAINS", "another hour, the same area");
    check(link.with({{}, "CONUS"}).valid == at(20, 15) && link.with({{}, "CONUS"}).sector == "CONUS", "another area, the same hour");

    // not saved as the person's choices
    Utility::writePref("MODELNCEPSECTORLASTUSED", "NAMER");
    Utility::writePref("MODEL_LAST_FORECAST_SECTOR", "NAMER");
    Utility::writePref("NCEPRUNPOSN", "012");
    Utility::writePref("NCEP", "GFS");
    ObjectModel model{"NCEP"};
    model.sector = model.carriedSector = "S-PLAINS";
    model.timeStr = "048";
    model.timeCarried = true;
    model.writePrefs();
    check(Utility::readPref("MODELNCEPSECTORLASTUSED", "") == "NAMER" && Utility::readPref("MODEL_LAST_FORECAST_SECTOR", "") == "NAMER", "the area handed over is not saved");
    check(Utility::readPref("NCEPRUNPOSN", "") == "012", "nor the hour");
    model.sector = "ALASKA";
    model.timeCarried = false;
    model.writePrefs();
    check(Utility::readPref("MODELNCEPSECTORLASTUSED", "") == "ALASKA" && Utility::readPref("NCEPRUNPOSN", "") == "048", "an area and an hour chosen here are");

    std::printf(failed == 0 ? "all ok\n" : "%d FAILED\n", failed);
    return failed == 0 ? 0 : 1;
}
