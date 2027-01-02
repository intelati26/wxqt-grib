// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/ModelSectionViewer.h"
#include "mapkit/MarkText.h"
#include "mapkit/ModelChartLayer.h"
#include <cstdio>
#include <QElapsedTimer>
#include "gfs/ChartHours.h"
#include "gfs/BarbGrid.h"
#include "ui/AppMode.h"
#include "ui/WindBarb.h"
#include <algorithm>
#include <cmath>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QLabel>
#include <QPainter>
#include <QSlider>
#include <QTimeZone>
#include <QVBoxLayout>
#include "gfs/GfsModels.h"
#include "models/ChartBuilder.h"
#include "models/ModelBar.h"
#include "models/PaletteEditor.h"
#include "models/ChartPickers.h"
#include "models/ProductPicker.h"
#include "models/SoundingViewer.h"
#include "objects/FutureVoid.h"
#include "models/RefsPointGraph.h"
#include "spcrefs/SpcRefsLoader.h"
#include "ui/FlowBox.h"
#include "ui/MoreMenu.h"
#include "ui/Window.h"
#include "radar/MapLegend.h"
#include "radar/MapView.h"
#include "settings/UIPreferences.h"
#include "util/Utility.h"
#include "ui/UiStandards.h"

namespace {
    using ChartPickers::splitList;   // (the lists of ids kept in the preferences, as the other screens that pick a chart keep them)
    using ChartPickers::joinList;
    QDateTime runTimeOf(const string& run) {
        return QDateTime{QDate::fromString(QString::fromStdString(run.substr(0, 8)), "yyyyMMdd"), QTime{std::stoi(run.substr(8, 2)), 0}, QTimeZone::utc()};
    }
}

ModelChartLayer::ModelChartLayer() {
    model = Utility::readPref("MM_MODELCHART_MODEL", "GFS");
    param = Utility::readPref("MM_MODELCHART_PARAM", "500_wnd_ht");
    if (GfsChart::product(param, model) == nullptr) {
        model = "GFS";
        param = "500_wnd_ht";
    }
    opacity = std::clamp(Utility::readPrefInt("MM_MODELCHART_OPACITY", 90), 20, 100);
    particlesOn = Utility::readPrefInt("MM_MODELCHART_PARTICLES", 0) != 0;
    particleTimer.setInterval(33);
    QObject::connect(&particleTimer, &QTimer::timeout, [this] {
        if (!enabled() || !particlesOn || particleHost == nullptr) {
            stopParticles();
            return;
        }
        const auto * window = particleHost->hostWindow();
        if (window == nullptr || !window->isVisible() || !particleHost->viewIsShown()) {   // (a screen out of sight: no frames)
            return;
        }
        const auto shownImage = windShown();
        if (!shownImage) {
            return;
        }
        const auto& u = shownImage->probe.windU;
        const auto& v = shownImage->probe.windV;
        particles.step(particleHost->view(), [&] (double lon, double lat, double& uu, double& vv) {
            for (const double shift : {0.0, -360.0, 360.0}) {
                const double x = lon + shift;
                if (x < shownImage->west - 0.01 || x > shownImage->east + 0.01 || lat < shownImage->south || lat > shownImage->north) {
                    continue;
                }
                const float a = u.sample(x, lat), b = v.sample(x, lat);
                if (!std::isnan(a) && !std::isnan(b)) {
                    uu = a;
                    vv = b;
                    return true;
                }
            }
            return false;
        });
        particleHost->redraw();
    });
    overlays = splitList(Utility::readPref("MM_MODELCHART_OVERLAYS", ""));
    overlayModels = splitList(Utility::readPref("MM_MODELCHART_OVERLAYMODELS", ""));
    crossFill = Utility::readPref("MM_MODELCHART_CROSS", "");
    fadeFill = Utility::readPref("MM_MODELCHART_CROSSFADE", "") == "1";
    pinnedRun = Utility::readPref("MM_MODELCHART_RUN", "");   // (for the dev routes: the panel does not keep a run)
    maxDay = Utility::readPref("MM_MODELCHART_MAX", "") == "1";
}

string ModelChartLayer::runOf() const {
    return run;
}

int ModelChartLayer::runStep() const {
    const auto * def = GfsModels::find(model);
    const int step = def == nullptr ? 6 : def->hourlyRuns ? 1 : std::max(1, def->cycleStep);
    const auto * product = GfsChart::product(param, model);
    return product == nullptr ? step : std::max(step, product->mainCycleStep);
}

std::vector<int> ModelChartLayer::hoursOfRun(int cycle) const {
    return ChartHours::rules(model, param, cycle, ChartHours::modelHours(model, cycle)).hours;
}

void ModelChartLayer::selectFrame(long seconds) {
    if (runFrames.empty()) {
        return;
    }
    const auto * best = &runFrames.front();
    for (const auto& frame : runFrames) {
        if (frame.run.toSecsSinceEpoch() <= seconds) {
            best = &frame;
        }
    }
    run = best->run.toString("yyyyMMddHH").toStdString();
    frameHour = best->hour;
    hours = hoursOfRun(best->run.time().hour());
}

vector<long> ModelChartLayer::times() const {
    vector<long> out;
    if (!runFrames.empty()) {
        for (const auto& frame : runFrames) {
            out.push_back(static_cast<long>(frame.run.toSecsSinceEpoch()));
        }
        return out;
    }
    if (run.size() < 10) {
        return out;
    }
    const long start = static_cast<long>(runTimeOf(run).toSecsSinceEpoch());
    for (const int h : hours) {
        out.push_back(start + static_cast<long>(h) * 3600);
    }
    return out;
}

vector<long> ModelChartLayer::readyTimes() const {
    vector<long> out;
    if (!runFrames.empty()) {
        for (const auto& frame : runFrames) {
            const auto key = keyFor(frame.hour, frame.run.toString("yyyyMMddHH").toStdString());
            if (frames.count(key) > 0 || (current && current->key == key)) {
                out.push_back(static_cast<long>(frame.run.toSecsSinceEpoch()));
            }
        }
        return out;
    }
    if (run.size() < 10) {
        return out;
    }
    const long start = static_cast<long>(runTimeOf(run).toSecsSinceEpoch());
    for (const int h : hours) {
        const auto key = keyFor(h);
        if (frames.count(key) > 0 || (current && current->key == key)) {
            out.push_back(start + static_cast<long>(h) * 3600);
        }
    }
    return out;
}

int ModelChartLayer::hourShown() const {
    if (!runFrames.empty()) {
        return frameHour;
    }
    if (hours.empty() || run.size() < 10) {
        return 0;
    }
    if (shown == 0) {
        return hours.front();
    }
    const long start = static_cast<long>(runTimeOf(run).toSecsSinceEpoch());
    int best = hours.front();
    for (const int h : hours) {
        if (start + static_cast<long>(h) * 3600 <= shown) {
            best = h;
        }
    }
    return best;
}

string ModelChartLayer::timeText() const {
    const auto * product = GfsChart::product(param, model);
    if (run.size() < 10 || product == nullptr) {
        return {};
    }
    const int hour = hourShown();
    const string how = mode == LoadModes::Dprog ? "dProg/dt: " : mode == LoadModes::Analyses ? "Analyses: " : mode == LoadModes::Previous ? "Previous run: " : "";
    return how + model + " " + product->label + "  " + runTimeOf(run).toString("yyyy-MM-dd HH").toStdString() + "Z run, F" + std::to_string(hour) + "  valid " +
           runTimeOf(run).addSecs(hour * 3600LL).toString("ddd yyyy-MM-dd HH:mm").toStdString() + "Z";
}

ChartSelection ModelChartLayer::selection() const {
    ChartSelection s;
    s.model = model;
    s.param = param;
    s.overlays = overlays;
    s.overlayModels = overlayModels;
    s.crossFill = crossFill;
    s.fadeFill = fadeFill;
    s.member = member;
    s.sigma = sigma;
    s.changeBack = changeBack;
    s.maxDay = maxDay;
    s.valid = validTime();
    return s;
}

void ModelChartLayer::apply(const ChartSelection& chosen, MapHost& host) {
    if (!chosen.usable()) {
        return;
    }
    model = chosen.model;
    param = chosen.param;
    overlays = chosen.overlays;
    overlayModels = chosen.overlayModels;
    crossFill = chosen.crossFill;
    fadeFill = chosen.fadeFill;
    member = chosen.member;
    sigma = chosen.sigma;
    changeBack = chosen.changeBack;
    maxDay = chosen.maxDay;
    Utility::writePref("MM_MODELCHART_MODEL", model);
    Utility::writePref("MM_MODELCHART_PARAM", param);
    Utility::writePref("MM_MODELCHART_OVERLAYS", joinList(overlays));
    Utility::writePref("MM_MODELCHART_OVERLAYMODELS", joinList(overlayModels));
    Utility::writePref("MM_MODELCHART_CROSS", crossFill);
    Utility::writePref("MM_MODELCHART_CROSSFADE", fadeFill ? "1" : "");
    pinnedRun.clear();
    optionChanged(host);
}

// (a saved view's line: the selection, then the layer's own opacity)
string ModelChartLayer::settings() const {
    return selection().line() + "|" + std::to_string(opacity);
}

void ModelChartLayer::setSettings(const string& line, MapHost& host) {
    ChartSelection chosen;
    const auto last = line.rfind('|');
    if (last == string::npos || !ChartSelection::fromLine(line, chosen)) {
        return;
    }
    opacity = std::clamp(std::atoi(line.c_str() + last + 1), 20, 100);
    apply(chosen, host);
}

QDateTime ModelChartLayer::validTime() const {
    if (run.size() < 10 || hours.empty()) {
        return {};
    }
    return runTimeOf(run).addSecs(hourShown() * 3600LL);
}

bool ModelChartLayer::openSounding(Window * parent, double lat, double lon, string& why) const {
    if (run.size() < 10 || hours.empty()) {
        why = "no run is on the map yet";
        return false;
    }
    if (!GfsRender::drawsModel(model) || model == "CFS" || model == "CFS-ANL" || model == "ERA5") {   // (ERA5's files are read a field at a time, 6 s each: a column of 100 fields is minutes)
        why = model + " has no pressure level columns to make a sounding from";
        return false;
    }
    const string modelNow = model, runNow = run;
    const int hour = hourShown();
    auto * session_ = const_cast<GfsRender::Session *>(&session);
    auto profile = std::make_shared<SoundingProfile>();
    auto problem = std::make_shared<string>();
    auto ok = std::make_shared<bool>(false);
    parent->setTitle("Master map - reading the " + modelNow + " column at " + std::to_string(lat).substr(0, 5) + ", " + std::to_string(lon).substr(0, 7) + " ...");
    new FutureVoid{parent,
        [=] { *ok = GfsRender::columnProfile(*session_, modelNow, runNow, hour, lat, lon, *profile, *problem); },
        [=] {
            if (!*ok) {
                parent->setTitle("Master map - no sounding: " + *problem);
                return;
            }
            parent->setTitle("Master map");
            new SoundingViewer{parent, *profile, modelNow + " " + runNow + "Z F" + std::to_string(hour) + "  at " + std::to_string(lat).substr(0, 5) + ", " + std::to_string(lon).substr(0, 7)};
        }};
    return true;
}

bool ModelChartLayer::openSection(Window * parent, double lat, double lon, double lat2, double lon2, string& why) const {
    if (run.size() < 10 || hours.empty()) {
        why = "no run is on the map yet";
        return false;
    }
    if (!GfsRender::drawsModel(model) || model == "CFS" || model == "CFS-ANL" || model == "ERA5") {   // (as for a sounding)
        why = model + " has no pressure level columns to slice";
        return false;
    }
    const auto all = runFrames.empty() ? hours : std::vector<int>{hourShown()};
    new ModelSectionViewer{parent, model, run, all, hourShown(), {lat, lon}, {lat2, lon2}};
    return true;
}

bool ModelChartLayer::openMembers(Window * parent, double lat, double lon, string& why) const {
    const auto& id = param;
    const auto has = [&id] (const char * part) { return id.find(part) != string::npos; };
    string key;
    double threshold = std::nan("");
    if (has("refc")) {
        key = "refc";
        threshold = has("prob_refc_50") ? 50.0 : has("member") ? std::nan("") : 40.0;
    } else if (has("uphl")) {
        key = "uphl25";
        threshold = has("prob_uphl") || has("combo_uphl") ? 75.0 : std::nan("");
    } else if (has("tmp2m") || has("2m_temp") || has("temp_spread")) {
        key = "tmp2m";
    } else if (has("cape")) {
        key = "cape";
    } else if (has("gust")) {
        key = "gust";
    }
    int index = -1;
    for (size_t i = 0; i < UtilityRefs::fields.size(); i++) {
        if (UtilityRefs::fields[i].key == key + "_m1") {
            index = static_cast<int>(i);
        }
    }
    UtilityRefs::MemberBasis basis;
    if (model != "REFS" || key.empty() || index < 0 || !UtilityRefs::memberBasis(index, std::nan(""), basis)) {
        why = "the members graph is for the REFS reflectivity, temperature, CAPE, gust and updraft helicity charts";
        return false;
    }
    if (!std::isnan(threshold)) {
        basis.hasThreshold = true;
        basis.threshold = threshold;
    }
    new RefsPointGraph{parent, basis, lon, lat, run.size() >= 10 ? run : string{}};
    return true;
}

string ModelChartLayer::summary() const {
    if (!error.empty()) {
        return error;
    }
    if (run.empty()) {
        return finding ? "looking for the newest " + model + " run..." : string{};
    }
    string ready;
    if (aheadTotal > 1) {
        int have = 0;
        for (const int h : hours) {
            have += frames.count(keyFor(h)) > 0 ? 1 : 0;
        }
        if (!runFrames.empty()) {
            have = static_cast<int>(readyTimes().size());
        }
        ready += "  (" + std::to_string(have) + " of " + std::to_string(runFrames.empty() ? hours.size() : runFrames.size()) + " frames ready)";
    }
    return model + " " + run + (busy ? "  (drawing the chart for this view...)" : "") + ready;
}

void ModelChartLayer::showTime(long seconds, MapHost& host) {
    shown = seconds;
    selectFrame(seconds);
    render(host);
}

void ModelChartLayer::setAsOf(const QDateTime& utc, MapHost& host) {
    asOf = utc.toUTC();
    // the run at or before that time, on the model's own steps
    const auto * def = GfsModels::find(model);
    const int step = def == nullptr ? 6 : def->hourlyRuns ? 1 : std::max(1, def->cycleStep);
    run = QDateTime{asOf.date(), QTime{asOf.time().hour() / step * step, 0}, QTimeZone::utc()}.toString("yyyyMMddHH").toStdString();
    if (!pinnedRun.empty()) {
        run = pinnedRun;
    }
    runChosen = run;
    settle();
    shown = static_cast<long>(asOf.toSecsSinceEpoch());
    forget();
    error.clear();
    host.timesChanged();
    render(host);
}

void ModelChartLayer::refresh(MapHost& host) {
    if (finding || asOf.isValid()) {
        return;
    }
    finding = true;
    auto found = std::make_shared<std::pair<string, string>>();
    const string modelNow = model;
    host.background(
        [found, modelNow] {
            string cycle, date;
            if (GfsRender::latestCycle(modelNow, cycle, "", &date)) {
                *found = {date, cycle.substr(0, 2)};
            }
        },
        [this, &host, found, alive = alive, modelNow] {
            if (!*alive) {
                return;
            }
            finding = false;
            if (asOf.isValid()) {   // a time of the past was set while the newest run was being looked for: that stays
                return;
            }
            if (modelNow != model) {
                refresh(host);
                return;
            }
            if (found->first.empty()) {
                error = "no " + model + " run found";
            } else {
                error.clear();
                const string newest = found->first + found->second;
                newestRun = newest;
                refreshControls();
                if (!pinnedRun.empty()) {
                    runChosen = pinnedRun;
                    settle();
                } else if (newest != runChosen) {
                    runChosen = newest;
                    settle();
                    forget();
                }
            }
            host.timesChanged();
            render(host);
        });
}

void ModelChartLayer::setBarOnScreen(bool on) {
    barOnScreen = on;
    for (const auto& [widget, shared] : sharedBoxes) {
        shared->setVisible(!on);
    }
}

void ModelChartLayer::optionChanged(MapHost& host) {
    refreshControls();   // (a choice made in the bar shows in the panel, and the other way)
    forget();
    run.clear();
    runChosen.clear();
    note.clear();
    hours.clear();
    error.clear();
    if (asOf.isValid()) {
        setAsOf(asOf, host);
    } else {
        refresh(host);
    }
    host.timesChanged();
}

// The chart's rules for the run and the hours. Some charts exist only in the main runs (the blend's hourly runs make the 1 hour fields only: the 12 hour extremes and the 6 hour chances are in the
// 00, 06, 12 and 18Z runs): the run moves to the newest main run at or before the one chosen. A chart of a period that ends at the hour (6 or 12 hours) has only the hours that are multiples of
// the period (and, for a day's maximum or a night's minimum, that end at a fixed hour of the day): the time bar lists just those. The line above the map says what was done.
void ModelChartLayer::settle() {
    run = runChosen;
    note.clear();
    runFrames.clear();
    if (mode == LoadModes::Previous && run.size() >= 10) {
        run = runTimeOf(run).addSecs(-3600LL * runStep()).toString("yyyyMMddHH").toStdString();
    }
    const auto * product = GfsChart::product(param, model);
    if (product != nullptr && product->mainCycleStep > 0 && run.size() >= 10 && std::stoi(run.substr(8, 2)) % product->mainCycleStep != 0) {
        const int step = product->mainCycleStep;
        auto t = runTimeOf(run);
        while (t.time().hour() % step != 0) {
            t = t.addSecs(-3600);
        }
        const string moved = t.toString("yyyyMMddHH").toStdString();
        note = "This chart is drawn from the " + moved + " run, not the " + run + " one: " + product->label + " exists only in the " + (step == 12 ? "00 and 12Z" : "00, 06, 12 and 18Z") + " runs (the others carry 1 hour fields only).";
        run = moved;
    }
    // the hours of this run for this chart: the rules (the run's length, a period that ends at the hour) and what the run's data has: the answer of ChartHours, the same as the Model Viewer's
    hours.clear();
    if (run.size() >= 10) {
        const int cycle = std::stoi(run.substr(8, 2));
        const auto rules = ChartHours::rules(model, param, cycle, ChartHours::modelHours(model, cycle));   // (the list of this run's own length)
        hours = rules.hours;
        if (const auto * known = book.find(ChartHours::Book::key(model, run, param)); known != nullptr && !known->hours.empty()) {
            std::vector<int> kept;
            for (const int h : hours) {
                if (std::find(known->hours.begin(), known->hours.end(), h) != known->hours.end()) {
                    kept.push_back(h);
                }
            }
            if (!kept.empty()) {
                hours = kept;
            }
        }
        if (rules.periodCut) {
            note += string{note.empty() ? "" : "  "} + "This chart is of the " + std::to_string(rules.period) + " hours that end at the forecast hour: the time bar lists only the hours the " + run.substr(8, 2) + "Z run has it at" +
                    (rules.endHourUtc >= 0 ? " (those that end at " + std::to_string(rules.endHourUtc) + "Z)." : ".");
        }
    }
    if ((mode == LoadModes::Dprog || mode == LoadModes::Analyses) && run.size() >= 10) {
        const auto newest = runTimeOf(run);
        const auto valid = dprogValid.isValid() ? dprogValid : newest.addSecs(24 * 3600);
        runFrames = LoadModes::frames(mode, newest, runStep(), [this] (const QDateTime& when) { return hoursOfRun(when.time().hour()); }, valid);
        if (runFrames.empty()) {
            hours.clear();
            note = mode == LoadModes::Analyses ? "This chart has no analysis (F000): choose another, or another load." : "No recent run of this chart reaches " + valid.toString("ddd HH").toStdString() + "Z.";
        } else {
            note = mode == LoadModes::Analyses ? "Analyses: each frame is the first hour of a run." : "dProg/dt: each frame is a newer run, all for " + valid.toString("ddd yyyy-MM-dd HH").toStdString() + "Z.";
            selectFrame(shown == 0 ? runFrames.back().run.toSecsSinceEpoch() : shown);
        }
    }
}

// which of the hours the run really has the chart for, asked of the run's data in the background (the same question, and the same code, as the Model Viewer's hour list)
void ModelChartLayer::askHours(MapHost& host) {
    if (run.size() < 10 || hours.empty() || !runFrames.empty() || !GfsRender::handles(model, param)) {
        return;
    }
    const auto key = ChartHours::Book::key(model, run, param);
    if (!book.wantsAsking(key) || !book.begin(key)) {
        return;
    }
    const auto modelNow = model, paramNow = param, runNow = run;
    const auto listed = ChartHours::rules(model, param, std::stoi(run.substr(8, 2)), ChartHours::modelHours(model, std::stoi(run.substr(8, 2)))).hours;
    auto found = std::make_shared<std::vector<int>>();
    host.background([found, modelNow, paramNow, runNow, listed] {
        GfsRender::Session session;
        *found = ChartHours::present(session, modelNow, paramNow, runNow, listed);
    }, [this, found, key, listed, &host] {
        book.put(key, *found, listed.size());
        const auto before = hours;
        settle();
        if (hours != before) {
            fillAhead(aheadCount());
            host.timesChanged();
            host.redraw();
        }
    });
}

void ModelChartLayer::forget() {
    current.reset();
    previous.reset();
    frames.clear();
    ahead.clear();
    aheadTotal = 0;
}

int ModelChartLayer::aheadCount() const {
    if (model == "HRRR" && param.find("_ht_temp_wnd") != string::npos) {
        return 0;   // an analysis map: the hour looked at, nothing of the forecast ahead of it (Loop still asks for every hour)
    }
    const auto mode = Utility::readPref("MM_MODELCHART_PRELOAD", "auto");
    if (mode == "all") {
        return 100000;
    }
    if (mode == "12" || mode == "24") {
        return std::atoi(mode.c_str());
    }
    if (const auto * product = GfsChart::product(param, model); product != nullptr && GfsChart::needs(*product, 24).size() > 40) {
        return 4;   // a chart that reads every member: a few hours ahead, not the run
    }
    const auto * def = GfsModels::find(model);
    return def == nullptr ? 24 : std::max(1, def->preloadHours);
}

void ModelChartLayer::fillAhead(int count) {
    ahead.clear();
    aheadTotal = 0;
    const int now = hourShown();
    for (const auto& frame : runFrames) {   // (the other runs: the loop's frames)
        if (static_cast<int>(ahead.size()) < count) {
            ahead.emplace_back(frame.hour, frame.run.toString("yyyyMMddHH").toStdString());
        }
    }
    if (runFrames.empty()) {
        for (const int h : hours) {
            if (h >= now && static_cast<int>(ahead.size()) < count) {
                ahead.emplace_back(h, run);
            }
        }
    }
    aheadTotal = static_cast<int>(ahead.size());
}

// the next hour of `ahead` that is not drawn yet, drawn with the box and size of the picture on view
void ModelChartLayer::prefetch(MapHost& host) {
    if (busy || aheadBusy || !current || run.size() < 10) {
        return;
    }
    while (!ahead.empty() && frames.count(keyFor(ahead.front().first, ahead.front().second)) > 0) {
        ahead.erase(ahead.begin());
    }
    if (ahead.empty()) {
        return;
    }
    const auto [hour, ofRun] = ahead.front();
    ahead.erase(ahead.begin());
    aheadBusy = true;
    const string key = keyFor(hour, ofRun);
    const double w = current->west, s = current->south, e = current->east, n = current->north;
    const int width = current->widthPixels;
    auto result = std::make_shared<std::shared_ptr<Rendered>>();
    const string modelNow = model, paramNow = param, runNow = ofRun;
    const auto overlaysNow = overlays;
    const auto variantBase = variantNow(hour);
    const auto * session_ = &session;
    host.background(
        [result, key, modelNow, paramNow, runNow, overlaysNow, variantBase, hour, w, s, e, n, width, session_] {
            GfsRender::Variant variant = variantBase;
            variant.bare = true;
            variant.noBarbs = true;   // the barbs are the layer's own (vectors on a world grid)
            variant.width = width;
            auto rendered = std::make_shared<Rendered>();
            variant.vectorOut = &rendered->vectors;   // so are the lines and their numbers
            auto * picture = &rendered->image;
            variant.imageReady = [picture] (const QImage& made) { *picture = made; };   // the picture itself: making it a PNG and reading that back took longer than drawing it
            variant.imageOnly = true;
            string message;
            const auto bytes = GfsRender::png(const_cast<GfsRender::Session&>(*session_), modelNow, paramNow, GfsChart::boxId(w, s, e, n), runNow, hour, overlaysNow, message, &rendered->probe, variant);
            if (bytes.isEmpty() || (rendered->image.isNull() && !rendered->image.loadFromData(bytes, "PNG"))) {
                return;
            }
            rendered->west = w;
            rendered->south = s;
            rendered->east = e;
            rendered->north = n;
            rendered->widthPixels = rendered->image.width();
            rendered->key = key;
            *result = rendered;
        },
        [this, &host, result, key, w, s, e, n, alive = alive] {
            if (!*alive) {
                return;
            }
            aheadBusy = false;
            // kept only when the view has not moved to another box meanwhile
            if (*result && current && current->west == w && current->south == s && current->east == e && current->north == n) {
                if (frames.size() > 70) {
                    frames.erase(frames.begin());
                }
                frames[key] = *result;
                host.redraw();
            }
            prefetch(host);
        });
}

string ModelChartLayer::keyFor(int hour, const string& ofRun) const {
    return model + "|" + param + "|" + ofRun + "|" + std::to_string(hour) + variantKey();
}

// what the chart is besides model, chart, run and hour: its extra lines, one member, deviations, the change since an older run
string ModelChartLayer::variantKey() const {
    string key;
    for (const auto& id : overlays) {
        key += "|+" + id;
    }
    key += (member.empty() ? string{} : "|m" + member) + (sigma ? "|sd" : "") + (changeBack > 0 ? "|chg" + std::to_string(changeBack) : string{}) + (maxDay ? "|max" : "");
    for (const auto& other : overlayModels) {
        key += (key.find("|om=") == string::npos ? "|om=" : ",") + other;
    }
    if (!crossFill.empty()) {   // (another model's field over this chart: its own picture)
        key += "|cross=" + crossFill + (fadeFill ? "|fade" : "");
    }
    return key;
}

GfsRender::Variant ModelChartLayer::variantNow(int hour) const {
    return selection().variant(hours, hour);   // (the same request the Model Viewer would make of the same choices)
}

// the part of the world in view, as longitudes and latitudes (the map widget's corners)
bool ModelChartLayer::visibleBox(MapHost& host, double& west, double& south, double& east, double& north) const {
    auto& view = host.view();
    const auto * widget = view.map();
    if (widget == nullptr || view.pixelWidth() < 50) {
        return false;
    }
    const auto [latTop, lonLeft] = view.toLatLonRaw(QPointF{0.0, 0.0});
    const auto [latBottom, lonRight] = view.toLatLonRaw(QPointF{static_cast<double>(view.pixelWidth()), static_cast<double>(view.pixelHeight())});
    west = lonLeft;
    east = lonRight;
    north = latTop;
    south = latBottom;
    if (!(east > west && north > south)) {
        return false;
    }
    // The map may be scrolled round the world: the chart is drawn for the copy of the world the middle of the view is in, and when the view reaches over the edge of that copy (180 degrees) the box
    // is the whole world, which every copy then repeats
    const double middle = (west + east) / 2.0;
    const double shift = 360.0 * std::floor((middle + 180.0) / 360.0);
    west -= shift;
    east -= shift;
    if (west < -180.0 || east > 180.0) {
        west = -180.0;
        east = 180.0;
    }
    return true;
}

// the pixels per degree a new picture for this view would have: its box is the view and a quarter more each way and it is at most 2800 pixels wide
// (so that a view the picture cannot be made finer for is not asked for again and again)
static double achievable(double west, double east, int widthNow) {
    const double span = std::min(360.0, std::max(2.0, (east - west) * 1.5));
    const double width = std::clamp(widthNow * 1.5 * 1.2, 700.0, 2800.0);
    return width / span * 0.9;
}

void ModelChartLayer::render(MapHost& host) {
    askHours(host);   // (once for each run and chart; again while hours are still missing)
    if (!host.viewIsShown()) {
        return;
    }
    if (busy || run.size() < 10 || hours.empty()) {
        return;
    }
    double west, south, east, north;
    if (!visibleBox(host, west, south, east, north)) {
        return;
    }
    const int hour = hourShown();
    const string key = keyFor(hour);
    const int widthNow = host.view().pixelWidth();
    {   // an hour drawn ahead
        const auto ready = frames.find(key);
        const auto fits = [&] (const Rendered& r) {
            const double pixelsPerDegree = r.widthPixels / std::max(0.1, r.east - r.west), needed = std::min(widthNow / std::max(0.1, east - west) * 0.7, achievable(west, east, widthNow));
            return west >= r.west - 0.5 && east <= r.east + 0.5 && south >= r.south - 0.5 && north <= r.north + 0.5 && pixelsPerDegree >= needed;
        };
        if (ready != frames.end() && current && current->key != key && fits(*ready->second)) {
            previous = current;
            current = ready->second;
            fillAhead(aheadCount());
            prefetch(host);
            return;
        }
    }
    // is what is on hand this chart, covering the view, fine enough?
    if (current && current->key == key) {
        const double pixelsPerDegree = current->widthPixels / std::max(0.1, current->east - current->west), needed = std::min(widthNow / std::max(0.1, east - west) * 0.7, achievable(west, east, widthNow));
        const bool covers = west >= current->west - 0.5 && east <= current->east + 0.5 && south >= current->south - 0.5 && north <= current->north + 0.5;
        if (covers && pixelsPerDegree >= needed) {
            return;
        }
    }
    // the box drawn: the view and a quarter more each way (so that panning a little needs no new picture), whole world at most
    const double marginLon = (east - west) * 0.25, marginLat = (north - south) * 0.25;
    double w = std::max(-180.0, west - marginLon), e = std::min(180.0, east + marginLon), s = std::max(-85.0, south - marginLat), n = std::min(85.0, north + marginLat);
    if (e - w < 2.0) {
        w = std::max(-180.0, (w + e) / 2.0 - 1.0);
        e = std::min(180.0, w + 2.0);
    }
    if (n - s < 2.0) {
        s = std::max(-85.0, (s + n) / 2.0 - 1.0);
        n = std::min(85.0, s + 2.0);
    }
    const int width = std::clamp(static_cast<int>(widthNow * (e - w) / std::max(0.1, east - west) * 1.2), 700, 2800);
    busy = true;
    auto result = std::make_shared<std::shared_ptr<Rendered>>();
    auto problem = std::make_shared<string>();
    const string modelNow = model, paramNow = param, runNow = run;
    const auto overlaysNow = overlays;
    auto variantBase = variantNow(hour);
    const auto * session_ = &session;
    host.background(
        [result, problem, key, modelNow, paramNow, runNow, overlaysNow, variantBase, hour, w, s, e, n, width, session_] {
            GfsRender::Variant variant = variantBase;
            variant.bare = true;
            variant.noBarbs = true;   // the barbs are the layer's own (vectors on a world grid)
            variant.width = width;
            auto rendered = std::make_shared<Rendered>();
            variant.vectorOut = &rendered->vectors;   // so are the lines and their numbers
            auto * picture = &rendered->image;
            variant.imageReady = [picture] (const QImage& made) { *picture = made; };   // the picture itself: making it a PNG and reading that back took longer than drawing it
            variant.imageOnly = true;
            string message;
            const auto bytes = GfsRender::png(const_cast<GfsRender::Session&>(*session_), modelNow, paramNow, GfsChart::boxId(w, s, e, n), runNow, hour, overlaysNow, message, &rendered->probe, variant);
            if (bytes.isEmpty() || (rendered->image.isNull() && !rendered->image.loadFromData(bytes, "PNG"))) {
                *problem = message.empty() ? "the chart could not be drawn" : message;
                return;
            }
            rendered->west = w;
            rendered->south = s;
            rendered->east = e;
            rendered->north = n;
            rendered->widthPixels = rendered->image.width();
            rendered->key = key;
            *result = rendered;
        },
        [this, &host, result, problem, alive = alive, asked = std::make_shared<QElapsedTimer>([] { QElapsedTimer t; t.start(); return t; }())] {
            if (qEnvironmentVariable("WXQT_MAPTIMES") == "1") {   // (development aid: how long the picture for a new view took, asked to in hand)
                std::fprintf(stderr, "maptimes: %s drawn for the view in %lld ms\n", model.c_str(), asked->elapsed());
            }
            if (!*alive) {
                return;
            }
            busy = false;
            if (*result) {
                if (current && (current->west != (*result)->west || current->south != (*result)->south || current->east != (*result)->east || current->north != (*result)->north)) {
                    frames.clear();   // another box: the hours drawn ahead were of the old one
                }
                previous = current;
                current = *result;
                frames[current->key] = current;
                error.clear();
                fillAhead(aheadCount());
                prefetch(host);
            } else {
                error = *problem;
            }
            host.redraw();
            render(host);   // the view or the hour may have moved on while it was drawn
        });
    host.redraw();
}

void ModelChartLayer::paint(QPainter& painter, MapHost& host) {
    const auto here = frames.find(keyFor(hourShown()));
    const auto shownImage = here != frames.end() ? here->second : (current && current->key == keyFor(hourShown()) ? current : (current ? current : previous));
    if (!shownImage || shownImage->image.isNull()) {
        render(host);
        return;
    }
    const auto t = host.view().transform();
    const QPointF a = t(shownImage->north, shownImage->west), b = t(shownImage->south, shownImage->east);
    painter.save();
    painter.setOpacity(opacity / 100.0);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    // on whole pixels: the copies of a whole-world chart meet at the date line, and an edge between pixels would let the dark map show through as a line
    const double px = host.view().unitsPerPixel();
    const auto snap = [px] (double v) { return std::round(v / px) * px; };
    const QRectF drawn = QRectF{a, b}.normalized();
    painter.drawImage(QRectF{QPointF{snap(drawn.left()) - px, snap(drawn.top())}, QPointF{snap(drawn.right()) + px, snap(drawn.bottom())}}, shownImage->image);   // (a pixel wider each side: the smoothed edge of the picture is not a dark line where the world goes round)
    painter.restore();
    // the moving wind: on the screen only (not in an export or the globe's picture), once (not for each copy of the world), under the barbs and the lines
    auto * map = host.view().map();
    if (particlesOn && map->usesOpenGL() && !map->gpuParticlesFailed()) {   // the GPU surface moves them: it is given the wind of the hour on view (the processor's are not run)
        if (map->paintsOn(painter.device()) && host.viewIsShown() && (shownImage.get() != gpuWindFrame || shownImage->key != gpuWindKey)) {
            gpuWindFrame = shownImage.get();
            gpuWindKey = shownImage->key;
            std::shared_ptr<GpuParticles::Wind> wind;
            if (!shownImage->probe.windU.empty() && !shownImage->probe.windV.empty()) {
                const auto& u = shownImage->probe.windU;
                wind = std::make_shared<GpuParticles::Wind>();
                wind->columns = u.columns;
                wind->rows = u.rows;
                wind->lon0 = u.lon0;
                wind->lat0 = u.lat0;
                wind->step = u.step;
                wind->u = u.values;
                wind->v = shownImage->probe.windV.values;
            }
            gpuMap = map;
            map->setGpuWind(wind);
        }
        particleTimer.stop();
    } else if (particlesOn && map->paintsOn(painter.device()) && host.view().worldCopyNow() == 0 && host.viewIsShown()) {
        particleHost = &host;
        if (!particleTimer.isActive()) {
            particleTimer.start();
        }
        particles.paint(painter);
    }
    if (!barbsByOwner) {   // the barbs are the background: under the lines and their numbers
        if (shownImage->vectors.windSets.empty() || shownImage->vectors.ownBarbs) {   // (the first ticked wind is the chart's barbs when it has none of its own: drawn with the others, in its color)
            paintBarbs(painter, host, {this});
        }
        paintStackedBarbs(painter, host, *shownImage);
    }
    paintContours(painter, host, *shownImage);
    render(host);   // (asks only when what is on hand no longer fits the view)
}

// the chart's contour lines, their numbers and the highs and lows: vectors painted with the view (or the export), so the numbers keep their size and stay upright whatever the zoom or the projection
void ModelChartLayer::paintContours(QPainter& painter, MapHost& host, const Rendered& shown) const {
    if ((shown.vectors.lines.empty() && shown.vectors.labels.empty()) || qEnvironmentVariableIsSet("WXQT_NO_VECTORS")) {
        return;
    }
    const auto t = host.view().transform();
    const double px = host.view().unitsPerPixel();
    const double widen = std::max(1.0, host.markScale());   // (a picture made large keeps its lines visible)
    const QRectF window{-500.0, -250.0, 1000.0, 1000.0 * host.view().pixelHeight() / std::max(1, host.view().pixelWidth())};
    // the lines, in window units, with a point kept only when it is a pixel or more from the last one kept (a fine model's lines have points far closer), none of a line outside `seen`.
    // Each line has a light edge on both sides, as the numbers have, so a dark line reads over a satellite picture or radar without a solid ground under the chart; all the edges first,
    // so that none of them cuts another line
    const auto stroke = [&] (QPainter& p, const QRectF& seen) {
        std::vector<QPainterPath> paths(shown.vectors.lines.size());
        for (size_t i = 0; i < shown.vectors.lines.size(); i++) {
            const auto& line = shown.vectors.lines[i];
            QPolygonF points;
            points.reserve(static_cast<qsizetype>(line.lonLat.size()));
            for (size_t k = 0; k < line.lonLat.size(); k++) {
                const QPointF at = t(line.lonLat[k].second, line.lonLat[k].first);
                if (points.isEmpty() || k + 1 == line.lonLat.size() || std::abs(at.x() - points.back().x()) + std::abs(at.y() - points.back().y()) >= px) {
                    points << at;
                }
            }
            if (points.size() >= 2 && points.boundingRect().intersects(seen)) {
                paths[i].addPolygon(points);
            }
        }
        p.setBrush(Qt::NoBrush);
        for (const bool edge : {true, false}) {
            for (size_t i = 0; i < shown.vectors.lines.size(); i++) {
                if (paths[i].isEmpty()) {
                    continue;
                }
                const auto& line = shown.vectors.lines[i];
                const double width = line.width * px * widen, drawnWidth = edge ? width + 2.4 * px * widen : width;
                QPen pen{edge ? QColor{255, 255, 255, 190} : line.color, drawnWidth};
                if (line.dashed) {
                    pen.setCapStyle(Qt::FlatCap);
                    pen.setDashPattern({5.0 * width / drawnWidth, 3.0 * width / drawnWidth});   // (the same dashes whatever the pen's width)
                }
                p.setPen(pen);
                p.drawPath(paths[i]);
            }
        }
    };
    // On the map itself the lines are drawn once into a picture a quarter larger than the screen each way, which a drag then only moves (stroking them for each painting of a drag
    // took 35-45 ms of it): drawn again when the zoom or the chart changes, or the drag goes past that edge. A picture made for an export draws them as they are.
    const auto margin = 0.25;
    const QTransform device = painter.deviceTransform();
    const QTransform toDevice = QTransform{t.ax * t.zoom, 0.0, 0.0, t.ay * t.zoom, t.bx * t.zoom + t.xPos, t.by * t.zoom + t.yPos} * device;   // longitude, Mercator latitude -> device pixels
    const QRectF screen = device.mapRect(window);
    const bool cached = MarkText::onScreen(host, painter) && device.type() <= QTransform::TxScale && screen.width() > 10.0 && screen.width() < 8000.0;
    painter.save();
    painter.setOpacity(opacity / 100.0);
    if (!cached) {
        stroke(painter, window.adjusted(-20.0 * px, -20.0 * px, 20.0 * px, 20.0 * px));
    } else {
        const auto same = [] (double a, double b) { return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(a)); };
        LinesPicture * found = nullptr;
        QPointF moved;
        for (auto& kept : linesPictures) {
            if (kept.of == &shown && kept.key == shown.key && kept.box == QRectF{QPointF{shown.west, shown.south}, QPointF{shown.east, shown.north}} && same(kept.toDevice.m11(), toDevice.m11()) && same(kept.toDevice.m22(), toDevice.m22())) {
                const QPointF d{toDevice.dx() - kept.toDevice.dx(), toDevice.dy() - kept.toDevice.dy()};
                if (kept.area.translated(d).contains(screen.adjusted(1.0, 1.0, -1.0, -1.0))) {
                    found = &kept;
                    moved = d;
                    break;
                }
            }
        }
        if (found == nullptr) {
            if (linesPictures.size() >= 2) {   // (two: the map may show the world twice, side by side)
                linesPictures.erase(linesPictures.begin());
            }
            LinesPicture made;
            made.of = &shown;
            made.key = shown.key;
            made.box = QRectF{QPointF{shown.west, shown.south}, QPointF{shown.east, shown.north}};   // (the same chart and hour drawn for another view is another picture)
            made.toDevice = toDevice;
            made.area = screen.adjusted(-screen.width() * margin, -screen.height() * margin, screen.width() * margin, screen.height() * margin).toAlignedRect();
            made.image = QImage{made.area.size().toSize(), QImage::Format_ARGB32_Premultiplied};
            made.image.fill(Qt::transparent);
            {
                QPainter p{&made.image};
                p.setRenderHint(QPainter::Antialiasing, true);
                p.setTransform(device * QTransform::fromTranslate(-made.area.left(), -made.area.top()));
                stroke(p, device.inverted().mapRect(QRectF{made.area}));
            }
            linesPictures.push_back(std::move(made));
            found = &linesPictures.back();
        }
        // put on the device pixels it was drawn for, moved by the drag
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter.drawImage(device.inverted().mapRect(found->area.translated(moved)), found->image);
    }
    painter.restore();
    QFont font{painter.font()};
    font.setPixelSize(std::max(6, static_cast<int>(std::lround(12.0 * px))));
    font.setBold(true);
    painter.setFont(font);
    for (const auto& label : shown.vectors.labels) {
        MarkText::halo(host, painter, px, label.lat, label.lon, label.text, label.color);
    }
}

// the winds ticked onto the chart: each a set of barbs from the same points, in the color of its level, the later ones a little shorter and drawn over the first (as the picture has them)
void ModelChartLayer::paintStackedBarbs(QPainter& painter, MapHost& host, const Rendered& shown) {
    if (shown.vectors.windSets.empty()) {
        return;
    }
    auto& view = host.view();
    const auto t = view.transform();
    const double upp = view.unitsPerPixel();
    const double marksScale = std::max(0.1, host.markScale());
    const double scale = marksScale > 1.0 ? std::max(1.0, marksScale * 1300.0 / 2800.0) : marksScale;
    const double perDegree = std::abs(t(0.0, 1.0).x() - t(0.0, 0.0).x()) / std::max(1e-9, upp);
    if (perDegree <= 0.0 || view.pixelWidth() < 50) {
        return;
    }
    const double span = view.pixelWidth() / perDegree / scale;
    const auto look = BarbGrid::look(span, perDegree, scale);
    const double step = look.step;
    const double length = look.length * upp;
    const QRectF window = QRectF{painter.window()}.adjusted(-length, -length, length, length);
    painter.save();
    BarbGrid::forEachWorldNode(step, [&] (double lat, double lon) {
        const QPointF at = t(lat, lon);
        if (!window.contains(at)) {
            return;
        }
        for (const auto& set : shown.vectors.windSets) {
            float u = set.u.sample(lon, lat), v = set.v.sample(lon, lat);
            if (std::isnan(u) || std::isnan(v)) {
                continue;
            }
            const double from = std::fmod(std::atan2(-u, -v) * 180.0 / 3.14159265358979 + 360.0, 360.0);
            const double speed = std::hypot(u, v) * 1.943844;
            if (host.deferMarks()) {   // a projected world picture (the globe): upright there, the staff turned to the local north
                const double nominal = look.length / scale * (marksScale > 1.0 ? 1300.0 / 2800.0 : 1.0) * set.length, south = lat < 0.0;
                const QColor ink = set.color;
                host.deferMark(lat, lon, [from, speed, nominal, south, ink] (QPainter& p, double unit, double north) {
                    p.save();
                    p.rotate(north);
                    p.setPen(QPen{QColor{ink.red(), ink.green(), ink.blue(), 230}, std::max(1.0, unit * 0.7)});
                    p.setBrush(ink);
                    WindBarb::draw(p, QPointF{0.0, 0.0}, from, speed, nominal * unit, south);
                    p.restore();
                });
                continue;
            }
            painter.setPen(QPen{QColor{set.color.red(), set.color.green(), set.color.blue(), 230}, std::max(upp, 1.3 * scale * upp)});
            painter.setBrush(set.color);
            WindBarb::draw(painter, at, from, speed, length * set.length, lat < 0.0);
        }
    });
    painter.restore();
}

std::shared_ptr<ModelChartLayer::Rendered> ModelChartLayer::windShown() const {
    const auto here = frames.find(keyFor(hourShown()));
    const auto shownImage = here != frames.end() ? here->second : (current && current->key == keyFor(hourShown()) ? current : (current ? current : previous));
    return shownImage && !shownImage->probe.windU.empty() && !shownImage->probe.windV.empty() ? shownImage : nullptr;
}

void ModelChartLayer::stopParticles() {
    particleTimer.stop();
    particles.reset();
    if (gpuMap != nullptr) {
        gpuMap->setGpuWind(nullptr);
        gpuMap = nullptr;
    }
    gpuWindFrame = nullptr;
    gpuWindKey.clear();
}

// the wind (m/s) of the chart on view at a place; false where the chart has none (no barbs on this chart, outside its box, the picture not drawn yet)
bool ModelChartLayer::windAt(double lon, double lat, double& u, double& v) const {
    const auto here = frames.find(keyFor(hourShown()));
    const auto shownImage = here != frames.end() ? here->second : (current && current->key == keyFor(hourShown()) ? current : (current ? current : previous));
    if (!shownImage || shownImage->probe.windU.empty() || shownImage->probe.windV.empty()) {
        return false;
    }
    for (const double shift : {0.0, -360.0, 360.0}) {
        const double x = lon + shift;
        if (x < shownImage->west - 0.01 || x > shownImage->east + 0.01 || lat < shownImage->south || lat > shownImage->north) {
            continue;
        }
        const float uu = shownImage->probe.windU.sample(x, lat), vv = shownImage->probe.windV.sample(x, lat);
        if (!std::isnan(uu) && !std::isnan(vv)) {
            u = uu;
            v = vv;
            return true;
        }
    }
    return false;
}

// Wind barbs on a world grid: points of whole degrees (a step that keeps them about 44 pixels apart on a map of the whole earth, 52 and 48 as it is zoomed in), the same points whatever the
// model; each takes the wind of the first chart of the list (the finest model) that has it there. Drawn as vectors at paint time, so they are crisp at any zoom and export size. Toward the poles
// the meridians meet: the rows there keep every second, third ... point of the grid.
void ModelChartLayer::paintBarbs(QPainter& painter, MapHost& host, const std::vector<const ModelChartLayer *>& finestFirst) {
    auto& view = host.view();
    const auto t = view.transform();
    const double upp = view.unitsPerPixel();
    const double marksScale = std::max(0.1, host.markScale());
    const double scale = marksScale > 1.0 ? std::max(1.0, marksScale * 1300.0 / 2800.0) : marksScale;   // (a picture of the whole world: barbs as on a world map 2800 pixels wide)
    const double perDegree = std::abs(t(0.0, 1.0).x() - t(0.0, 0.0).x()) / std::max(1e-9, upp);   // pixels (as the screen has them) per degree of longitude
    if (perDegree <= 0.0 || view.pixelWidth() < 50) {
        return;
    }
    const double span = view.pixelWidth() / perDegree / scale;   // of the screen (or of the world map the picture is made like)
    const auto look = BarbGrid::look(span, perDegree, scale);
    const double step = look.step;
    const double length = look.length * upp;
    const QRectF window = QRectF{painter.window()}.adjusted(-length, -length, length, length);
    painter.save();
    painter.setPen(QPen{QColor{20, 20, 20, 230}, std::max(upp, 1.0 * scale * upp)});
    painter.setBrush(QColor{20, 20, 20});
    BarbGrid::forEachWorldNode(step, [&] (double lat, double lon) {
        const QPointF at = t(lat, lon);
        if (!window.contains(at)) {
            return;
        }
        for (const auto * chart : finestFirst) {
            double u, v;
            if (chart->windAt(lon, lat, u, v)) {
                const double from = std::fmod(std::atan2(-u, -v) * 180.0 / 3.14159265358979 + 360.0, 360.0);
                if (host.deferMarks()) {   // a projected world picture: upright there, the staff turned to the local north
                    const double speed = std::hypot(u, v) * 1.943844, nominal = look.length / scale * (marksScale > 1.0 ? 1300.0 / 2800.0 : 1.0), south = lat < 0.0;
                    host.deferMark(lat, lon, [from, speed, nominal, south] (QPainter& p, double unit, double north) {
                        p.save();
                        p.rotate(north);
                        p.setPen(QPen{QColor{20, 20, 20, 230}, std::max(1.0, unit * 0.6)});
                        p.setBrush(QColor{20, 20, 20});
                        WindBarb::draw(p, QPointF{0.0, 0.0}, from, speed, nominal * unit, south);
                        p.restore();
                    });
                    break;
                }
                WindBarb::draw(painter, at, from, std::hypot(u, v) * 1.943844, length, lat < 0.0);
                break;
            }
        }
    });
    painter.restore();
}

MapHit ModelChartLayer::pick(const QPointF& pixels, MapHost& host) const {
    MapHit hit;
    hit.reach = 1.0;
    hit.priority = -1;
    if (!current || !current->probe.valid()) {
        return hit;
    }
    const auto [lat, lon] = host.view().toLatLon(pixels);
    double fx = 0.0, fy = 0.0;
    if (!current->probe.place(lon, lat, fx, fy)) {
        return hit;
    }
    const auto text = current->probe.read(fx, fy);
    if (text.isEmpty() || !text.contains('\n')) {   // (just the place and no value: the point is outside the model's grid, and no hit lets the combo go on to the next model)
        return hit;
    }
    hit.distance = 0.0;
    hit.text = text;
    return hit;
}

vector<MapLegendRow> ModelChartLayer::legend() const {
    const auto * product = GfsChart::product(param, model);
    if (product == nullptr || product->linesOnly || changeBack > 0 || sigma || !overlayModels.empty() || (!crossFill.empty() && crossFill.find("@lines") == std::string::npos)) {   // (the legend of the chart's own fill: not when another model's field is over it; lines leave it)
        return {};
    }
    const bool us = UIPreferences::unitsF;
    const auto ramp = GfsChart::defaultRamp(*product, true);
    if (ramp.stops.size() < 2) {
        return {};
    }
    MapLegendRow row;
    row.title = QString::fromStdString(product->fillTitleFor ? product->fillTitleFor(hourShown()) : product->fillTitle);
    const auto unit = GfsChart::unitLabel(product->quantity, us);
    if (!unit.empty()) {
        row.title += QString::fromStdString(" (" + unit + ")");
    }
    row.title += ":";
    const size_t n = ramp.stops.size();
    const size_t step = std::max<size_t>(1, n / 9);
    for (size_t i = 0; i < n; i += step) {
        const auto& stop = ramp.stops[i];
        const double value = GfsChart::shownValue(product->quantity, stop.first, us);
        row.entries.push_back({MapLegendEntry::Square, stop.second.alpha() == 0 ? QColor{200, 200, 200} : stop.second, QString::number(value, 'f', std::abs(value) < 10 && value != std::round(value) ? 1 : 0)});
    }
    return {row};
}

// the Model Viewer's own picture of the chart for what is in view
bool ModelChartLayer::titled(MapHost& host, QImage& out, string& problem, int hourWanted, GfsChart::Probe * probe) const {
    double w, s, e, n;
    if (run.size() < 10 || !visibleBox(host, w, s, e, n)) {
        problem = "no chart is loaded yet";
        return false;
    }
    w = std::max(-180.0, w);
    e = std::min(180.0, e);
    s = std::max(-85.0, s);
    n = std::min(85.0, n);
    const int hourDrawn = hourWanted >= 0 ? hourWanted : hourShown();
    auto variant = variantNow(hourDrawn);
    variant.width = 1400;
    const auto bytes = GfsRender::png(const_cast<GfsRender::Session&>(session), model, param, GfsChart::boxId(w, s, e, n), run, hourDrawn, overlays, problem, probe, variant);
    if (bytes.isEmpty() || !out.loadFromData(bytes, "PNG")) {
        if (problem.empty()) {
            problem = "the chart could not be drawn";
        }
        return false;
    }
    return true;
}

// The same pickers as the Model Viewer's page: models in groups, charts in groups with a search box, favorites and the lines and barbs that can be ticked on, the member of an ensemble,
// deviations, the change since an older run
QWidget * ModelChartLayer::options(QWidget * parent, const std::function<void()>& changed) {
    return controls(parent, changed, false);
}

// The choices of the chart, as the panel of the layer (one under another) or as a bar (side by side, wrapped to the width). Both are the same widgets on the same handlers, so the bar and
// the panel can not come to differ.
QWidget * ModelChartLayer::controls(QWidget * parent, const std::function<void()>& changed, bool asBar) {
    auto * widget = new QWidget{parent};
    // The choices that say what chart it is (model, chart, change, colors, other models, run, member, standard deviations) are the bar's; the layer's own (how far ahead it draws, its
    // opacity) are the panel's. A panel shows the chart's choices too while there is no bar on the screen (`sharedBoxes`: hidden when there is one, so they are not there twice).
    QLayout * layout = nullptr;    // the chart's choices
    QLayout * own = nullptr;       // the layer's own (nullptr: not shown here)
    if (asBar) {
        layout = new FlowLayout{4};
        widget->setLayout(layout);
    } else {
        auto * column = new QVBoxLayout{widget};
        column->setContentsMargins(0, 0, 0, 0);
        auto * shared = new QWidget{widget};
        layout = new QVBoxLayout{shared};
        column->addWidget(shared);
        own = column;
        shared->setVisible(!barOnScreen);
        sharedBoxes[widget] = shared;
    }
    layout->setContentsMargins(0, 0, 0, 0);
    const auto ownWidget = [own, widget] (QWidget * w) {
        if (own != nullptr) {
            own->addWidget(w);
        } else {
            w->setParent(widget);
            w->setVisible(false);
        }
    };
    auto * modelButton = new QPushButton{widget};
    auto * chartButton = new QPushButton{widget};
    modelButton->setToolTip("The model of the chart: opens the list of models in groups (global, regional, convection allowing, ensembles ...), with a search box");
    chartButton->setToolTip("The chart: opens the list of the model's charts in groups, with a search box, favorites (the star) and lines and wind barbs to tick onto it");
    layout->addWidget(modelButton);
    layout->addWidget(chartButton);
    auto * changeBox = UiStandards::combo(widget);
    for (const auto& label : ModelBar::changeLabels(false)) {
        changeBox->addItem(QString::fromStdString(label));
    }
    changeBox->setToolTip("How the chart changed since an earlier run: the same valid time from the older run is subtracted (blue = lower now, red = higher now). Charts of lines only have none");
    if (!asBar) {
        layout->addWidget(changeBox);
    }
    auto * toolsRow = new QHBoxLayout;
    auto * colorsButton = UiStandards::button(widget, "Colors...");
    colorsButton->setToolTip("Edit the color scale this kind of chart is drawn with (stops, banded or smooth, transparency, import and export a file)");
    auto * buildButton = UiStandards::button(widget, "Build a chart...");
    buildButton->setToolTip("A chart made to order from a template of the model (the chance of rain over a limit in a period, of a temperature under a limit, of gusts over one)");
    if (asBar) {
        delete toolsRow;
    } else {
        toolsRow->addWidget(colorsButton);
        toolsRow->addWidget(buildButton);
        static_cast<QVBoxLayout *>(layout)->addLayout(toolsRow);
    }
    auto * overlayButton = new QPushButton{widget};
    overlayButton->setToolTip("Lines (heights, pressure) of other models drawn over this chart, for the same valid time, each in its own color (at most four); the fill is left out so the lines can be read");
    if (!asBar) {
        layout->addWidget(overlayButton);
    }
    auto * crossButton = new QPushButton{widget};
    crossButton->setToolTip("Another model's field (a probability, an ensemble maximum ...) laid over this chart as a translucent fill, for the same valid time");
    if (!asBar) {
        layout->addWidget(crossButton);
    }
    auto * aheadBox = UiStandards::combo(widget);
    aheadBox->addItem("Draw ahead: automatic", "auto");
    aheadBox->addItem("Draw ahead: 12 hours", "12");
    aheadBox->addItem("Draw ahead: 24 hours", "24");
    aheadBox->addItem("Draw ahead: the whole run", "all");
    aheadBox->setCurrentIndex(std::max(0, aheadBox->findData(QString::fromStdString(Utility::readPref("MM_MODELCHART_PRELOAD", "auto")))));
    aheadBox->setToolTip("The hours after the one shown are drawn in the background so that stepping and loops find them ready. Automatic: the model's own number (24 hours for most; the whole run when it is under a day). Every hour is a download: the whole run is a lot for the long models");
    ownWidget(aheadBox);
    QObject::connect(aheadBox, &QComboBox::currentIndexChanged, [this, aheadBox] (int) {
        Utility::writePref("MM_MODELCHART_PRELOAD", aheadBox->currentData().toString().toStdString());
        fillAhead(aheadCount());
    });
    auto * runBox = UiStandards::combo(widget);
    runBox->setToolTip("The run of the chart: the newest (or the one of the time bar's time), or one of the earlier runs of the model. The time bar then steps through that run's hours");
    layout->addWidget(runBox);
    auto * loadBox = UiStandards::combo(widget);
    loadBox->addItems({"Load: latest", "Load: previous run", "Load: dProg/dt", "Load: analyses"});
    loadBox->setToolTip("What the time bar's frames are. Latest: the run's hours. Previous run: the run before it, to set against the latest. dProg/dt: the time on view, from one run after another. Analyses: the first hour of each run");
    loadBox->setCurrentIndex(mode);
    layout->addWidget(loadBox);
    QObject::connect(loadBox, &QComboBox::currentIndexChanged, [this, changed] (int i) {
        const auto held = validTime();   // dProg/dt holds the time that was on view
        setLoadMode(static_cast<LoadModes::Mode>(i), held);
        changed();
    });
    auto * memberBox = UiStandards::combo(widget);
    memberBox->setToolTip("An ensemble's chart for one member instead of the mean");
    if (!asBar) {
        layout->addWidget(memberBox);
    }
    auto * sigmaBox = new QCheckBox{"In standard deviations from the normal", widget};
    if (!asBar) {
        layout->addWidget(sigmaBox);
    }
    auto * particleBox = new QCheckBox{"Moving wind (particles)", widget};
    particleBox->setToolTip("The chart's wind as moving particles over the map: the wind its barbs show, or the first wind ticked onto it (a chart with no wind has none)");
    particleBox->setChecked(particlesOn);
    ownWidget(particleBox);
    {
        auto * where = new QLabel{QString::fromStdString("Drawn by " + MapWidget::particleBackend()), widget};
        where->setWordWrap(true);
        where->setStyleSheet("color: gray; font-size: 9pt;");
        where->setToolTip("What OpenGL is running on in this program. A name with Software, llvmpipe, GDI Generic or WARP in it means no graphics driver is in use");
        ownWidget(where);
    }
    QObject::connect(particleBox, &QCheckBox::toggled, [this, changed] (bool on) {
        particlesOn = on;
        Utility::writePrefInt("MM_MODELCHART_PARTICLES", on ? 1 : 0);
        if (!on) {
            stopParticles();
        }
        changed();
    });
    ownWidget(new QLabel{"Opacity:", widget});
    auto * slider = new QSlider{Qt::Horizontal, widget};
    slider->setRange(20, 100);
    slider->setValue(opacity);
    if (asBar) {
        sigmaBox->setText("Std deviations");
    }
    MoreMenu * more = nullptr;
    if (asBar) {   // the bar has the model, the chart and the run; the rest is in a menu, and what is in use stands after it
        more = new MoreMenu{widget, layout, "MASTERMAP_CHART_ALL_CONTROLS", "Chart options"};
        layout->addWidget(more->button());
        const auto has = [this, here = std::weak_ptr<bool>{alive}] (const std::function<bool()>& what) {   // (the bar can outlive the layer)
            const auto still = here.lock();
            return still && *still && what();
        };
        more->add(changeBox, "Compare with an earlier run", [changeBox] { return changeBox->currentIndex() > 0; });
        more->add(memberBox, "Member of the ensemble", [memberBox] { return memberBox->currentIndex() > 0; });
        more->add(sigmaBox, "In standard deviations", [sigmaBox] { return sigmaBox->isChecked(); });
        more->add(buildButton);
        more->add(crossButton, "", [this, has] { return has([this] { return !crossFill.empty(); }); });
        more->add(overlayButton, "", [this, has] { return has([this] { return !overlayModels.empty(); }); });
        more->add(colorsButton);
        more->everyday(changeBox);
    }
    ownWidget(slider);

    // what the buttons say and which of the extra boxes the chart has
    const auto refresh = [this, modelButton, chartButton, overlayButton, crossButton, changeBox, runBox, loadBox, memberBox, sigmaBox, more] {
        const auto * product = GfsChart::product(param, model);
        modelButton->setText(QString::fromStdString("Model: " + model + "  \xE2\x96\xBE"));
        chartButton->setText(QString::fromStdString("Chart: " + (product ? product->label : param) + (overlays.empty() ? "" : "  + " + std::to_string(overlays.size()) + " more") + "  \xE2\x96\xBE"));
        {   // other models' lines go with charts that have lines, and the models that draw the same chart
            const bool lines = product != nullptr && !product->contours.empty();
            std::vector<string> kept;
            for (const auto& other : overlayModels) {
                if (lines && other != model && GfsChart::product(param, other) != nullptr) {
                    kept.push_back(other);
                }
            }
            overlayModels = kept;
            overlayButton->setVisible(lines);
            crossButton->setVisible(product != nullptr && !product->linesOnly);
            crossButton->setText(crossFill.empty() ? "Another model's field..." : QString::fromStdString("Field: " + ChartPickers::crossFillName(crossFill)) + "...");
            overlayButton->setText(overlayModels.empty() ? "Overlay models..." : QString::fromStdString("Overlay: " + std::to_string(overlayModels.size()) + " model" + (overlayModels.size() == 1 ? "" : "s") + "..."));
        }
        changeBox->blockSignals(true);
        changeBox->setCurrentIndex(std::max(0, ModelBar::changeIndex(changeBack, maxDay)));
        changeBox->setVisible(product != nullptr && !product->linesOnly);
        changeBox->blockSignals(false);
        // the runs: this one or the newest, then the earlier ones on the model's steps
        runBox->blockSignals(true);
        runBox->clear();
        runBox->addItem("Run: the newest (or the time bar's)", "");
        const auto base = !newestRun.empty() ? newestRun : run;
        if (base.size() >= 10) {
            const auto * def = GfsModels::find(model);
            const int step = def == nullptr ? 6 : def->hourlyRuns ? 1 : std::max(1, def->cycleStep);
            auto when = runTimeOf(base);
            for (int i = 0; i < 24; i++) {
                const auto id = when.toString("yyyyMMddHH");
                const auto note = GfsModels::runNote(model, id.toStdString());
                runBox->addItem(when.toString("yyyy-MM-dd HH") + "Z run" + (note.empty() ? QString{} : QString::fromStdString("  (" + note + ")")), id);
                when = when.addSecs(-3600LL * step);
            }
        }
        runBox->setCurrentIndex(std::max(0, runBox->findData(QString::fromStdString(pinnedRun))));
        runBox->blockSignals(false);
        loadBox->blockSignals(true);
        loadBox->setCurrentIndex(mode);
        loadBox->blockSignals(false);
        std::vector<GfsChart::MemberChoice> choices;
        if (product != nullptr) {
            choices = GfsChart::memberChoices(*product, run);
        }
        if (choices.empty()) {
            member.clear();
        }
        memberBox->blockSignals(true);
        memberBox->clear();
        memberBox->addItem("The ensemble's mean (or its own chart)", "");
        for (const auto& c : choices) {
            memberBox->addItem(QString::fromStdString(c.label), QString::fromStdString(c.value));
        }
        memberBox->setCurrentIndex(std::max(0, memberBox->findData(QString::fromStdString(member))));
        memberBox->setVisible(!choices.empty());
        memberBox->blockSignals(false);
        const bool offered = product != nullptr && GfsChart::hasStandardDeviations(*product);
        if (!offered) {
            sigma = false;
        }
        sigmaBox->blockSignals(true);
        sigmaBox->setChecked(sigma);
        sigmaBox->setVisible(offered);
        sigmaBox->blockSignals(false);
        if (more != nullptr) {
            more->refresh();
        }
    };
    refresh();
    refreshers[widget] = refresh;   // (the run list is filled when the newest run is found; a choice made in the bar shows in the panel, and the other way)
    // (the widgets are the screen's and can outlive the layer when the screen closes: the layer is then gone, and there is nothing of it to tidy)
    QObject::connect(widget, &QObject::destroyed, [this, widget, here = std::weak_ptr<bool>{alive}] {
        if (const auto still = here.lock(); still && *still) {   // (its destructor says so: other holders may keep the flag itself a little longer)
            refreshers.erase(widget);
            sharedBoxes.erase(widget);
        }
    });
    const auto save = [this] {
        Utility::writePref("MM_MODELCHART_CROSS", crossFill);
        Utility::writePref("MM_MODELCHART_CROSSFADE", fadeFill ? "1" : "");
        Utility::writePref("MM_MODELCHART_MODEL", model);
        Utility::writePref("MM_MODELCHART_PARAM", param);
        Utility::writePref("MM_MODELCHART_OVERLAYS", joinList(overlays));
        Utility::writePref("MM_MODELCHART_OVERLAYMODELS", joinList(overlayModels));
    };
    QObject::connect(modelButton, &QPushButton::clicked, [this, widget, refresh, save, changed] {
        std::vector<string> ids;
        for (const auto& def : GfsModels::all()) {
            if (!def.storm && GfsRender::drawsModel(def.id)) {
                ids.push_back(def.id);
            }
        }
        auto entries = ModelBar::modelEntries(ids);
        auto * picker = new ProductPicker{widget->window(), "NCEP", entries, ModelBar::entryOf(model, ids), {}, {}, {}};
        picker->setAttribute(Qt::WA_DeleteOnClose);
        picker->setWording("models", "Show this model");
        if (AppMode::simple()) {
            picker->setShort(AppMode::models());
        }
        picker->setVariants(ModelBar::modelVariants(ids), model);
        picker->resize(320, 520);
        picker->onPick = [this, refresh, save, changed] (const string& id) {
            if (id == model) {
                return;
            }
            model = id;
            overlays.clear();
            overlayModels.clear();
            crossFill.clear();
            fadeFill = false;
            member.clear();
            sigma = false;
            changeBack = 0;
            maxDay = false;
            pinnedRun.clear();
            newestRun.clear();
            // the first chart of the model (the one it opens with)
            for (const auto& product : GfsChart::products()) {
                if (product.source == model && !product.id.empty() && product.id.compare(0, 4, "gen~") != 0) {
                    param = product.id;
                    break;
                }
            }
            save();
            refresh();
            changed();
        };
        picker->show();
    });
    QObject::connect(chartButton, &QPushButton::clicked, [this, widget, refresh, save, changed] {
        std::vector<ProductPicker::Entry> entries;
        for (const auto& product : GfsChart::products()) {
            if (product.source == model && !product.id.empty() && product.id.compare(0, 4, "gen~") != 0) {
                entries.push_back({product.id, product.label, GfsChart::category(product)});
            }
        }
        const string forModel = model;
        auto * picker = ChartPickers::chartPicker(widget->window(), model, entries, param, [this, forModel, refresh, save, changed] (const string& id) {
            if (forModel != model) {
                return;
            }
            param = id;
            member.clear();
            save();
            refresh();
            changed();
        }, GfsChart::overlayChoices(model), overlays);
        picker->setAttribute(Qt::WA_DeleteOnClose);
        picker->onOverlays = [this, forModel, refresh, save, changed] (const std::vector<string>& ids) {
            if (forModel != model) {
                return;
            }
            overlays = ids;
            save();
            refresh();
            changed();
        };
        picker->show();
    });
    QObject::connect(changeBox, &QComboBox::currentIndexChanged, [this, changed] (int i) {
        ModelBar::changeFromIndex(i, changeBack, maxDay);
        changed();
    });
    QObject::connect(colorsButton, &QPushButton::clicked, [this, widget, changed] {
        ModelBar::editColors(widget->window(), model, param, changeBack, [widget] (const QString& why) { QMessageBox::information(widget->window(), "Colors", why); }, [changed] { changed(); });
    });
    QObject::connect(buildButton, &QPushButton::clicked, [this, widget, refresh, save, changed] {
        const auto templates = GfsChart::templates(model);
        if (templates.empty()) {
            QMessageBox::information(widget->window(), "Build a chart", QString::fromStdString(model + " has no templates (only models that count members can build a chance chart)."));
            return;
        }
        auto * builder = new ChartBuilder{widget->window(), model, templates};
        const string forModel = model;
        builder->onBuilt = [this, forModel, refresh, save, changed] (const string& id) {
            if (forModel != model || GfsChart::product(id, model) == nullptr) {
                return;
            }
            param = id;
            member.clear();
            save();
            refresh();
            changed();
        };
        builder->show();
    });
    QObject::connect(crossButton, &QPushButton::clicked, [this, widget, refresh, save, changed] {
        auto chosen = crossFill;
        bool fade = crossFill.empty() ? true : fadeFill;   // (the first time: faded, which is how a probability reads over a heavy fill)
        if (!ChartPickers::chooseCrossFill(widget->window(), model, chosen, fade) || (chosen == crossFill && fade == fadeFill)) {
            return;
        }
        crossFill = chosen;
        fadeFill = fade;
        save();
        refresh();
        changed();
    });
    QObject::connect(overlayButton, &QPushButton::clicked, [this, widget, refresh, changed] {
        auto chosen = overlayModels;
        if (!ChartPickers::chooseOverlayModels(widget->window(), model, param, chosen)) {
            return;
        }
        overlayModels = chosen;
        Utility::writePref("MM_MODELCHART_OVERLAYMODELS", joinList(overlayModels));
        refresh();
        changed();
    });
    QObject::connect(runBox, &QComboBox::currentIndexChanged, [this, runBox, changed] (int) {
        pinnedRun = runBox->currentData().toString().toStdString();
        changed();
    });
    QObject::connect(memberBox, &QComboBox::currentIndexChanged, [this, memberBox, changed] (int) {
        member = memberBox->currentData().toString().toStdString();
        changed();
    });
    QObject::connect(sigmaBox, &QCheckBox::toggled, [this, changed] (bool on) {
        sigma = on;
        changed();
    });
    QObject::connect(slider, &QSlider::valueChanged, [this, changed] (int value) {
        opacity = value;
        Utility::writePrefInt("MM_MODELCHART_OPACITY", value);
        changed();
    });
    return widget;
}
