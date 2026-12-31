// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#include "ObjectModel.h"
#include "hurricane/HafsIntensity.h"
#include <algorithm>
#include "gfs/GfsData.h"
#include "gfs/GfsModels.h"
#include "gfs/GfsChart.h"
#include "objects/WString.h"
#include "util/To.h"
#include "util/Utility.h"
#include "util/UtilityList.h"
#include "UtilityModelNcepInterface.h"
#include "UtilityModelNsslWrfInterface.h"
#include "UtilityModelSpcHrefInterface.h"
#include "UtilityModelSpcHrrrInterface.h"
#include "UtilityModelWpcGefsInterface.h"

ObjectModel::ObjectModel(const string& prefModel)
    : prefModel{prefModel}
    , kind{prefModel == "NCEPMAG" ? string{"NCEP"} : prefModel}
    , prefSector{"MODEL" + prefModel + "SECTORLASTUSED"}
    , prefParam{"MODEL" + prefModel + "PARAMLASTUSED"}
    , prefRunPosn{prefModel + "RUNPOSN"}
    , prefRunPosnIdx{prefModel + "RUNPOSN" + "IDX"}
{
    if (prefModel == "NCARENSEMBLE") {
        run = "00Z";
        timeStr = "01";
        timeIdx = 1;
        param = "t2mean";
        sector = "CONUS";
        model = "NCARENSEMBLE";
        models = {"NCARENSEMBLE"};
    } else if (prefModel == "NSSLWRF") {
        run = "00Z";
        timeStr = "01";
        timeIdx = 1;
        param = "sfct";
        sector = "CONUS";
        model = "WRF";
        models = UtilityModelNsslWrfInterface::models;
    } else if (prefModel == "GLCFS") {
        run = "00Z";
        timeStr = "01";
        timeIdx = 0;
        param = "wv";
        model = "GLCFS";
        models = {"GLCFS"};
        sector = "All Lakes";
    } else if (kind == "NCEP") {
        run = "00Z";
        timeStr = "003";
        timeIdx = 1;
        param = "500_vort_ht";
        model = "GFS";
        sector = "NAMER";
        models = UtilityModelNcepInterface::models();
        if (prefModel == "NCEPMAG") {   // the pictures of the model guidance site, on a page of their own
            models = UtilityModelNcepInterface::pictureModels();
            model = models.empty() ? string{"RAP"} : (std::find(models.begin(), models.end(), "RAP") != models.end() ? string{"RAP"} : models.front());
            param = "500_vort_ht";
        }
    } else if (prefModel == "WPCGEFS") {
        run = "00Z";
        timeStr = "01";
        timeIdx = 1;
        param = "capegt500";
        sector = "US";
        model = "WPCGEFS";
        models = {"WPCGEFS"};
    } else if (prefModel == "SPCHRRR") {
        run = "00Z";
        timeStr = "01";
        timeIdx = 1;
        param = "sfcprec";
        model = "HRRR";
        models = {"HRRR"};
        sector = "US";
    } else if (prefModel == "SPCHREF") {
        run = "00Z";
        timeStr = "01";
        timeIdx = 1;
        param = "500wmean,500hmean";
        model = "HREF";
        models = {"HREF"};
        sector = "CONUS";
    }
    getPrefs();
    setModelVars(model);
}

void ObjectModel::getPrefs() {
    const auto standard = model;
    model = Utility::readPref(prefModel, model);
    if (!models.empty() && std::find(models.begin(), models.end(), model) == models.end()) {   // a model that is no longer offered (the SREF): the standard one
        model = standard;
    }
    param = Utility::readPref(prefParam, param);
    sector = Utility::readPref(prefSector, sector);
    timeStr = Utility::readPref(prefRunPosn, timeStr);
    timeIdx = Utility::readPrefInt(prefRunPosnIdx, static_cast<int>(timeIdx));
}

void ObjectModel::writePrefs() const {
    Utility::writePref(prefModel, model);
    Utility::writePref(prefParam, param);
    const bool ownSector = carriedSector.empty() || sector != carriedSector;   // (an area handed over by another page is not the person's choice for this one)
    if (ownSector) {
        Utility::writePref(prefSector, sector);
    }
    if (prefModel == "NCEP" && GfsModels::isForecast(model)) {   // the last forecast model looked at: the home screen's model picture keeps to it when an analysis or the PPP is on the screen
        Utility::writePref("MODEL_LAST_FORECAST", model);
        Utility::writePref("MODEL_LAST_FORECAST_PARAM", param);
        if (ownSector) {
            Utility::writePref("MODEL_LAST_FORECAST_SECTOR", sector);
        }
    }
    if (!timeCarried) {
        Utility::writePref(prefRunPosn, timeStr);
        Utility::writePrefInt(prefRunPosnIdx, static_cast<int>(timeIdx));
    }
}

void ObjectModel::loadTimeList(int from, int to, int by) {
    for (auto value : range3(from, to, by)) {
        times.push_back(WString::fixedLengthStringPad0(To::string(value), 2));
    }
}

void ObjectModel::loadTimeList3(int from, int to, int by) {
    for (auto value : range3(from, to, by)) {
        times.push_back(WString::fixedLengthStringPad0(To::string(value), 3));
    }
}

void ObjectModel::loadRunList(int from, int to, int by) {
    for (auto value : range3(from, to, by)) {
        runs.push_back(WString::fixedLengthStringPad0(To::string(value), 2) + "Z");
    }
}

void ObjectModel::setModelVars(const string& modelName) {
    modelToken = kind + ":" + modelName;
    const auto * gribModel = kind == "NCEP" ? GfsModels::find(modelName) : nullptr;   // a model drawn from GRIB: the registry says how its screen is set up
    if (gribModel != nullptr) {
        UtilityModelNcepInterface::chartList(*gribModel, params, paramLabels);
        sectors = gribModel->sectors == GfsModels::Sectors::Conus ? UtilityModelNcepInterface::sectorsNbm : UtilityModelNcepInterface::sectorsGfs;
        if (gribModel->storm) {   // the areas of a hurricane model are the storms it is running: the screen fills the list (a storm kept from before stays until it does)
            sectors.clear();
            if (Hafs::isStormId(sector)) {
                sectors.push_back(sector);
            }
        }
        times.clear();
        for (const auto& h : gribModel->hours) {
            loadTimeList3(h.from, h.to + 1, h.step);   // the registry's ranges end at an hour that is in them (the list helper stops short of its end)
        }
        if (gribModel->source("").wrf.enabled) {   // a model made on this computer: the hours of day its runs are at (newest first), not every cycle of the day
            runs.clear();
            auto found = GfsData::wrfRunsIn(gribModel->source("").wrf.folders);
            for (auto it = found.rbegin(); it != found.rend(); ++it) {
                const auto label = it->id.substr(8, 2) + "Z";
                if (std::find(runs.begin(), runs.end(), label) == runs.end()) {
                    runs.push_back(label);
                }
            }
            if (runs.empty()) {
                loadRunList(0, 24, gribModel->cycleStep);
            }
            runTimeData.listRun = runs;
        } else if (gribModel->hourlyRuns || gribModel->cycleStep != 6) {
            runs.clear();
            loadRunList(0, 24, gribModel->hourlyRuns ? 1 : gribModel->cycleStep);   // 00Z .. 23Z
            runTimeData.listRun = runs;
        } else {
            setupListRunZ();
        }
    } else if (modelToken == "NSSLWRF:WRF" || modelToken == "NSSLWRF:WRF_3KM") {
        params = UtilityModelNsslWrfInterface::paramsNsslWrf;
        paramLabels = UtilityModelNsslWrfInterface::labelsNsslWrf;
        sectors = UtilityModelNsslWrfInterface::sectorsLong;
        times.clear();
        loadTimeList(1, 36, 1);
    } else if (modelToken == "NSSLWRF:FV3") {
        params = UtilityModelNsslWrfInterface::paramsNsslFv3;
        paramLabels = UtilityModelNsslWrfInterface::labelsNsslFv3;
        sectors = UtilityModelNsslWrfInterface::sectorsLong;
        times.clear();
        loadTimeList(1, 60, 1);
    } else if (modelToken == "NSSLWRF:HRRRV3") {
        params = UtilityModelNsslWrfInterface::paramsNsslHrrrv3;
        paramLabels = UtilityModelNsslWrfInterface::labelsNsslHrrrv3;
        sectors = UtilityModelNsslWrfInterface::sectorsLong;
        times.clear();
        loadTimeList(1, 36, 1);
    } else if (modelToken == "NCEP:RAP") {
        params = UtilityModelNcepInterface::paramsRap;
        paramLabels = UtilityModelNcepInterface::labelsRap;
        sectors = UtilityModelNcepInterface::sectorsRap;
        times.clear();
        loadTimeList3(0, 21, 1);
        runs.clear();
        loadRunList(0, 22, 1);
        runTimeData.listRun = runs;
    } else if (modelToken == "NCEP:NAM-HIRES") {
        params = UtilityModelNcepInterface::paramsNamHires;
        paramLabels = UtilityModelNcepInterface::labelsNamHires;
        sectors = UtilityModelNcepInterface::sectorsNamHires;
        times.clear();
        loadTimeList3(1, 61, 1);
        setupListRunZ();
    } else if (modelToken == "NCEP:NAM") {
        params = UtilityModelNcepInterface::paramsNam;
        paramLabels = UtilityModelNcepInterface::labelsNam;
        sectors = UtilityModelNcepInterface::sectorsNam;
        times.clear();
        loadTimeList3(0, 85, 3);
        setupListRunZ();
    } else if (modelToken == "NCEP:HRW-FV3") {
        params = UtilityModelNcepInterface::modelHrwFv3Params;
        paramLabels = UtilityModelNcepInterface::modelHrwFv3Labels;
        sectors = UtilityModelNcepInterface::sectorsHrwNmm;
        times.clear();
        loadTimeList3(1, 49, 1);
        loadTimeList3(51, 61, 3);
        runs.clear();
        runs.emplace_back("00Z");
        runs.emplace_back("12Z");
        runTimeData.listRun = runs;
    } else if (modelToken == "NCEP:HRW-ARW") {
        params = UtilityModelNcepInterface::paramsHrwNmm;
        paramLabels = UtilityModelNcepInterface::labelsHrwNmm;
        sectors = UtilityModelNcepInterface::sectorsHrwNmm;
        times.clear();
        loadTimeList3(1, 49, 1);
        runs.clear();
        runs.emplace_back("00Z");
        runs.emplace_back("12Z");
        runTimeData.listRun = runs;
    } else if (modelToken == "NCEP:HRW-ARW2") {
        params = UtilityModelNcepInterface::paramsHrwArw2;
        paramLabels = UtilityModelNcepInterface::labelsHrwArw2;
        sectors = UtilityModelNcepInterface::sectorsHrwArw2;
        times.clear();
        loadTimeList3(1, 49, 1);
        runs.clear();
        runs.emplace_back("00Z");
        runs.emplace_back("12Z");
        runTimeData.listRun = runs;
    } else if (modelToken == "NCEP:GEFS-SPAG") {
        params = UtilityModelNcepInterface::paramsGefsSpag;
        paramLabels = UtilityModelNcepInterface::labelsGefsSpag;
        sectors = UtilityModelNcepInterface::sectorsGefsSpag;
        times.clear();
        loadTimeList3(0, 180, 6);
        loadTimeList3(192, 384, 12);
        setupListRunZ();
    } else if (modelToken == "NCEP:GEFS-MEAN-SPRD") {
        params = UtilityModelNcepInterface::paramsGefsMnsprd;
        paramLabels = UtilityModelNcepInterface::labelsGefsMnsprd;
        sectors = UtilityModelNcepInterface::sectorsGefsMnsprd;
        times.clear();
        loadTimeList3(0, 180, 6);
        loadTimeList3(192, 384, 12);
        setupListRunZ();
    } else if (modelToken == "NCEP:NAEFS") {
        params = UtilityModelNcepInterface::paramsNaefs;
        paramLabels = UtilityModelNcepInterface::labelsNaefs;
        sectors = UtilityModelNcepInterface::sectorsNaefs;
        times.clear();
        loadTimeList3(0, 384, 6);
        setupListRunZ();
    } else if (modelToken == "NCEP:POLAR") {
        params = UtilityModelNcepInterface::paramsPolar;
        paramLabels = UtilityModelNcepInterface::labelsPolar;
        sectors = UtilityModelNcepInterface::sectorsPolar;
        times.clear();
        loadTimeList3(0, 384, 24);
        runs.clear();
        runs.emplace_back("00Z");
        runTimeData.listRun = runs;
    } else if (modelToken == "NCEP:WW3") {
        params = UtilityModelNcepInterface::paramsWw3;
        paramLabels = UtilityModelNcepInterface::labelsWw3;
        sectors = UtilityModelNcepInterface::sectorsWw3;
        times.clear();
        loadTimeList3(0, 126, 6);
        setupListRunZ();
    } else if (modelToken == "NCEP:ESTOFS") {
        params = UtilityModelNcepInterface::paramsEstofs;
        paramLabels = UtilityModelNcepInterface::labelsEstofs;
        sectors = UtilityModelNcepInterface::sectorsEstofs;
        times.clear();
        loadTimeList3(0, 180, 1);
        setupListRunZ();
    } else if (modelToken == "NCEP:FIREWX") {
        params = UtilityModelNcepInterface::paramsFirefx;
        paramLabels = UtilityModelNcepInterface::labelsFirefx;
        sectors = UtilityModelNcepInterface::sectorsFirewx;
        times.clear();
        loadTimeList3(0, 37, 1);
        setupListRunZ();
    } else if (modelToken == "WPCGEFS:WPCGEFS") {
        params = UtilityModelWpcGefsInterface::params;
        paramLabels = UtilityModelWpcGefsInterface::labels;
        sectors = UtilityModelWpcGefsInterface::sectors;
        times.clear();
        loadTimeList3(0, 240, 6);
        runs = runTimeData.listRun;
    } else if (modelToken == "SPCHRRR:HRRR") {
        params = UtilityModelSpcHrrrInterface::params;
        paramLabels = UtilityModelSpcHrrrInterface::labels;
        sectors = UtilityModelSpcHrrrInterface::sectors;
        times.clear();
        loadTimeList(2, 15, 1);
        runs = runTimeData.listRun;
    } else if (modelToken == "SPCHREF:HREF") {
        params = UtilityModelSpcHrefInterface::params;
        paramLabels = UtilityModelSpcHrefInterface::labels;
        sectors = UtilityModelSpcHrefInterface::sectorsLong;
        times.clear();
        loadTimeList(1, 49, 1);
        runs = runTimeData.listRun;
    }
    if (!sectors.empty()) {
        if (!contains(sectors, sector) && sector.compare(0, 6, "LOCAL:") != 0) {   // an area round a saved location is added to the list later (the model screen)
            sector = sectors[0];
        }
    }
    // (a chart made to order, "gen~...", is not in the model's list: the screen puts it there; it is kept when the model can make it)
    const bool madeToOrder = kind == "NCEP" && param.compare(0, 4, "gen~") == 0 && GfsChart::product(param, modelName) != nullptr;
    if (!contains(params, param) && !madeToOrder) {
        if (!params.empty()) {
            param = params[0];
        }
    }
    // the hour kept from the last time may not be one of this model's (a model with a single hour, a shorter run, another model's steps): the same hour where there is one, else the nearest
    if (!times.empty()) {
        const auto first = [] (const string& text) { return WString::contains(text, " ") ? WString::split(text, " ")[0] : text; };
        const auto numeric = [] (const string& text) { return !text.empty() && std::all_of(text.begin(), text.end(), [] (unsigned char c) { return std::isdigit(c) != 0; }); };
        const auto wanted = getTime();
        size_t found = times.size();
        for (size_t i = 0; i < times.size(); i++) {
            if (first(times[i]) == wanted) {
                found = i;
                break;
            }
        }
        if (found == times.size() && numeric(wanted)) {   // the nearest hour of the list
            int bestDiff = 1 << 30;
            for (size_t i = 0; i < times.size(); i++) {
                const auto token = first(times[i]);
                if (!numeric(token)) {
                    continue;
                }
                const int diff = std::abs(std::atoi(token.c_str()) - std::atoi(wanted.c_str()));
                if (diff < bestDiff) {
                    bestDiff = diff;
                    found = i;
                }
            }
        }
        if (found < times.size()) {
            timeIdx = found;
            timeStr = times[found];
        } else if (timeIdx >= times.size()) {
            timeIdx = times.size() - 1;
            timeStr = times[timeIdx];
        }
    }
}

void ObjectModel::setupListRunZ() {
    runs.clear();
    runs.emplace_back("00Z");
    runs.emplace_back("06Z");
    runs.emplace_back("12Z");
    runs.emplace_back("18Z");
    runTimeData.listRun = runs;
}

void ObjectModel::setupListRunZWithStart([[maybe_unused]] const string& start) {
    runs.clear();
    runs.emplace_back("03Z");
    runs.emplace_back("09Z");
    runs.emplace_back("15Z");
    runs.emplace_back("21Z");
    runTimeData.listRun = runs;
}

void ObjectModel::setTimeIdx(int timeIdxF) {
    if (timeIdxF > -2 && timeIdxF < static_cast<int>(times.size())) {
        timeIdx = timeIdxF;
        timeStr = times[timeIdx];
    }
}

void ObjectModel::timeIdxIncr() {
    timeIdx += 1;
    timeStr = Utility::safeGet(times, timeIdx);
}

void ObjectModel::timeIdxDecr() {
    timeIdx -= 1;
    timeStr = Utility::safeGet(times, timeIdx);
}

void ObjectModel::leftClick() {
    if (timeIdx == 0) {
        setTimeIdx(static_cast<int>(times.size()) - 1);
    } else {
        timeIdxDecr();
    }
}

void ObjectModel::rightClick() {
    if (timeIdx == times.size() - 1) {
        setTimeIdx(0);
    } else {
        timeIdxIncr();
    }
}

void ObjectModel::setTimeArr(int idx, const string& time) {
    times[idx] = time;
}

string ObjectModel::getTime() const {
    if (WString::contains(timeStr, " ")) {
        return WString::split(timeStr, " ")[0];
    } else {
        return timeStr;
    }
}
