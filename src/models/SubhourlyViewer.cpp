// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "models/SubhourlyViewer.h"
#include "gfs/StationPlot.h"
#include "obs/SurfaceData.h"
#include "settings/UIPreferences.h"
#include "util/Utility.h"
#include <algorithm>
#include <QTimeZone>
#include "gfs/GfsChart.h"
#include "gfs/GfsModels.h"
#include "gfs/GfsRender.h"
#include "models/ChartResolution.h"
#include "models/UtilityModelNcepInterface.h"
#include "objects/FutureVoid.h"
#include "ui/UiStandards.h"
#include "util/Utility.h"

namespace {
    QString leadText(int minutes) {
        return QString{"+%1:%2"}.arg(minutes / 60).arg(minutes % 60, 2, 10, QChar{'0'});
    }
}

SubhourlyViewer::SubhourlyViewer(Window * parent, const std::string& modelId, const std::string& area0, const std::string& run, const std::vector<std::string>& charts)
    : LoopWindow{parent, area0, charts}
    , model{modelId}
{
    setTitle(model + " 15 minute surface fields");
    enableBarbs();   // (each pane its own wind barbs, as the Model Viewer's extra panes)
    std::vector<std::string> ids, names;
    if (const auto * def = GfsModels::find(model); def != nullptr) {
        UtilityModelNcepInterface::chartList(*def, ids, names);   // (all of them until the ones with fields in the subhourly files are known)
    }
    setCharts(ids, names);
    for (const auto * id : {"sim_radar_comp", "2m_temp_10m_wnd", "10m_wnd_gust", "visibility"}) {
        if (!(analysis() && !charts.empty()) && paneCharts.size() < PaneGrid::maxPanes && std::find(paneCharts.begin(), paneCharts.end(), id) == paneCharts.end()) {
            paneCharts.push_back(id);
        }
    }
    auto * top = areaButton->parentWidget();
    runEdit = new QDateTimeEdit{QDateTime::currentDateTimeUtc().addSecs(-3 * 3600), top};
    runEdit->setDisplayFormat("yyyy-MM-dd HH 'Z'");
    runEdit->setTimeZone(QTimeZone::utc());
    runEdit->setCalendarPopup(true);
    runEdit->setToolTip("The run (UTC). The subhourly files stay on the server for a day or two");
    newestButton = UiStandards::button(top, "Newest", "The newest run that has its subhourly files");
    fromLead = new QSpinBox{top};
    fromLead->setRange(15, 1080);
    fromLead->setSingleStep(15);
    fromLead->setValue(15);
    fromLead->setSuffix(" min");
    fromLead->setToolTip("The first time of the loop, in minutes after the run's start");
    toLead = new QSpinBox{top};
    toLead->setRange(15, 1080);
    toLead->setSingleStep(15);
    toLead->setValue(180);
    toLead->setSuffix(" min");
    toLead->setToolTip("The last time of the loop (the files go to 18 hours: 1080 minutes)");
    step = UiStandards::combo(top);
    for (const int m : {15, 30, 60}) {
        step->addItem(QString{"every %1 min"}.arg(m), m);
    }
    buildButton->setEnabled(false);
    modelBox = UiStandards::combo(top);
    for (const auto& def : GfsModels::all()) {   // every model whose 15 minute files are read
        if (def.subhourly) {
            modelBox->addItem(QString::fromStdString(def.id), QString::fromStdString(def.id));
        }
    }
    modelBox->setCurrentIndex(std::max(0, modelBox->findData(QString::fromStdString(model))));
    modelBox->setToolTip("The model: the RRFS and the HRRR have 15 minute surface forecasts; the RTMA-RU is the surface analysis every 15 minutes");
    fitToModel();
    topLayout->addWidget(modelBox);
    topLayout->addWidget(new QLabel{"run", top});
    topLayout->addWidget(runEdit);
    topLayout->addWidget(newestButton);
    topLayout->addWidget(areaButton);
    topLayout->addWidget(new QLabel{"from", top});
    topLayout->addWidget(fromLead);
    topLayout->addWidget(new QLabel{"to", top});
    topLayout->addWidget(toLead);
    topLayout->addWidget(step);
    topLayout->addWidget(panes);
    topLayout->addWidget(resolution);
    stationsButton = new QPushButton{"Stations", top};
    stationsButton->setCheckable(true);
    stationsButton->setChecked(Utility::readPref("SUBHOURLY_STATIONS", "false") == "true");
    stationsButton->setToolTip("The airports on the analysis: each one's temperature over its dew point and its wind, as many as fit without touching (the coldest and warmest first, then the busiest airports), and the analysis' own wind where no airport is.\n"
                               "The values are the analysis' own at each airport, for the time of each frame, so every frame of the loop has them (the airports' own reports are only used where the analysis cannot be read).");
    QObject::connect(stationsButton, &QPushButton::toggled, this, [this] (bool on) {
        Utility::writePref("SUBHOURLY_STATIONS", on ? "true" : "false");
        if (!frames.empty()) {
            build();
        }
    });
    topLayout->addWidget(stationsButton);
    stationsButton->setVisible(analysis());
    topLayout->addWidget(buildButton);
    topLayout->addStretch(1);
    grid->setMessage("Looking for the newest run...");
    refreshAreaButton();
    QObject::connect(newestButton, &QPushButton::clicked, this, [this] { findNewestRun(); });
    QObject::connect(modelBox, &QComboBox::currentIndexChanged, this, [this] (int) {
        const auto chosen = modelBox->currentData().toString().toStdString();
        if (!chosen.empty() && chosen != model) {
            switchModel(chosen);
        }
    });
    if (!run.empty()) {
        auto t = QDateTime::fromString(QString::fromStdString(run), "yyyyMMddHH");
        t.setTimeZone(QTimeZone::utc());
        runEdit->setDateTime(t);
        runId = run;
        listCharts();
    } else {
        findNewestRun();
    }
}

// another model: its own charts and runs
void SubhourlyViewer::switchModel(const std::string& id) {
    model = id;
    invalidate("");
    setTitle(model + " 15 minute surface fields");
    std::vector<std::string> ids, names;
    if (const auto * def = GfsModels::find(model); def != nullptr) {
        UtilityModelNcepInterface::chartList(*def, ids, names);
        sector = def->sectors == GfsModels::Sectors::Conus || sector.empty() ? "CONUS" : sector;
    }
    setCharts(ids, names);
    refreshAreaButton();
    fitToModel();
    findNewestRun();
}

bool SubhourlyViewer::analysis() const {
    const auto * def = GfsModels::find(model);
    return def != nullptr && def->quarterAnalysis;
}

void SubhourlyViewer::fitToModel() {
    const bool past = analysis();
    if (stationsButton != nullptr) {
        stationsButton->setVisible(past);
    }
    fromLead->setRange(past ? 0 : 15, past ? 1440 : 1080);
    toLead->setRange(past ? 0 : 15, past ? 1440 : 1080);
    fromLead->setValue(past ? 0 : 15);
    toLead->setValue(180);
    fromLead->setToolTip(past ? "The first analysis of the loop, in minutes after the hour at the left" : "The first time of the loop, in minutes after the run's start");
    toLead->setToolTip(past ? "The last analysis of the loop, in minutes after the hour at the left (up to a day)" : "The last time of the loop (the files go to 18 hours: 1080 minutes)");
    runEdit->setToolTip(past ? "The hour the loop is counted from (UTC)" : "The run (UTC). The subhourly files stay on the server for a day or two");
}

SubhourlyViewer * SubhourlyViewer::openLatestAnalysis(Window * parent, const std::string& chart) {
    // the area the Model Viewer was last on, as the home picture shows it
    const auto sector = GfsChart::areaFor("RTMA-RU", Utility::readPref("MODELNCEPSECTORLASTUSED", "CONUS"));
    auto * viewer = new SubhourlyViewer{parent, "RTMA-RU", sector, std::string{}, {chart}};
    viewer->drawWhenReady = true;
    return viewer;
}

SubhourlyViewer * SubhourlyViewer::openNewest(Window * parent, const std::string& model) {
    return new SubhourlyViewer{parent, model, "CONUS", std::string{}, {"sim_radar_comp", "2m_temp_10m_wnd", "10m_wnd_gust", "visibility"}};
}

std::string SubhourlyViewer::summary() const {
    std::string out = model + " run " + runEdit->dateTime().toUTC().toString("yyyyMMddHH").toStdString() + " area " + sector + " leads " + std::to_string(fromLead->value()) + "-" + std::to_string(toLead->value()) + " charts";
    for (const auto& chart : paneCharts) {
        out += " " + chart;
    }
    return out;
}

std::vector<std::string> SubhourlyViewer::areaIds() const {
    const auto * def = GfsModels::find(model);
    return def != nullptr && def->sectors == GfsModels::Sectors::Conus ? UtilityModelNcepInterface::sectorsNbm : UtilityModelNcepInterface::sectorsGfs;
}

QString SubhourlyViewer::captionOf(size_t frame, size_t pane) const {
    return QString::fromStdString(chartLabel(paneCharts[pane])) + "   " + frameNames[frame];
}

std::string SubhourlyViewer::titleOf(size_t frame) const {
    return model + " 15 minute - " + frameNames[frame].toStdString();
}

// the newest run (counting back from the lag the model has) whose subhourly file of the first hour has the radar
void SubhourlyViewer::findNewestRun() {
    status->setText("Looking for the newest run with subhourly files...");
    newestButton->setEnabled(false);
    buildButton->setEnabled(false);
    const auto id = model;
    auto found = std::make_shared<std::string>();
    auto newestLead = std::make_shared<int>(0);   // (an analysis: the minutes of the newest one after the hour found)
    new FutureVoid{this, [id, found, newestLead] {
                       const auto * def = GfsModels::find(id);
                       if (def != nullptr && def->quarterAnalysis) {   // the newest analysis there is, and the three hours up to it
                           GfsRender::Session session;
                           GfsRender::newestAnalysis(session, id, "2m_temp_10m_wnd", 3, *found, *newestLead);
                           return;
                       }
                       const int lag = def != nullptr ? def->source("").lagHours : 2;
                       auto base = QDateTime::currentDateTimeUtc().addSecs(-3600LL * lag);
                       base = QDateTime{base.date(), QTime{base.time().hour(), 0}, QTimeZone::utc()};
                       GfsRender::Session session;
                       for (int back = 0; back < 14; back++) {
                           const auto run = base.addSecs(-3600LL * back).toString("yyyyMMddHH").toStdString();
                           if (!GfsRender::availableMinutes(session, id, "sim_radar_comp", run, {60}).empty()) {
                               *found = run;
                               return;
                           }
                       }
                   },
                   [this, found, newestLead] {
                       if (closed) {
                           return;
                       }
                       if (*newestLead > 0) {
                           toLead->setValue(*newestLead);
                       }
                       newestButton->setEnabled(true);
                       if (found->empty()) {
                           status->setText("No run with subhourly files was found in the last 14 hours: pick a run.");
                           grid->setMessage("No run with subhourly files was found.");
                           buildButton->setEnabled(true);
                           return;
                       }
                       auto t = QDateTime::fromString(QString::fromStdString(*found), "yyyyMMddHH");
                       t.setTimeZone(QTimeZone::utc());
                       runEdit->setDateTime(t);
                       runId = *found;
                       invalidate("");
                       listCharts();
                   }};
}

// the charts of the model that have their fields in the subhourly files of this run: the surface ones
void SubhourlyViewer::listCharts() {
    status->setText("Looking at which charts the subhourly files hold...");
    buildButton->setEnabled(false);
    const auto id = model;
    const auto run = runId;
    const auto ids = chartIds;
    const auto names = chartNames;
    auto usable = std::make_shared<std::pair<std::vector<std::string>, std::vector<std::string>>>();
    new FutureVoid{this, [id, run, ids, names, usable] {
                       GfsRender::Session session;
                       for (size_t i = 0; i < ids.size() && i < names.size(); i++) {
                           if (!GfsRender::availableMinutes(session, id, ids[i], run, {60}).empty()) {
                               usable->first.push_back(ids[i]);
                               usable->second.push_back(names[i]);
                           }
                       }
                   },
                   [this, usable] {
                       if (closed) {
                           return;
                       }
                       if (!usable->first.empty()) {
                           setCharts(usable->first, usable->second);
                       }
                       // a pane whose chart is not in the files gets the first one that is
                       for (size_t i = 0; i < paneCharts.size(); i++) {
                           if (std::find(chartIds.begin(), chartIds.end(), paneCharts[i]) == chartIds.end() && !chartIds.empty()) {
                               for (const auto& id : chartIds) {
                                   if (std::find(paneCharts.begin(), paneCharts.end(), id) == paneCharts.end()) {
                                       paneCharts[i] = id;
                                       break;
                                   }
                               }
                           }
                           grid->tile(i)->caption->setText(QString::fromStdString(chartLabel(paneCharts[i])));
                           grid->tile(i)->setMessage("Pick the times, then Draw the loop.");
                       }
                       buildButton->setEnabled(true);
                       if (drawWhenReady) {   // opened from the home picture: the last hour of analyses, drawn at once
                           drawWhenReady = false;
                           fromLead->setValue(std::max(fromLead->minimum(), toLead->value() - 60));
                           build();
                           return;
                       }
                       status->setText(QString::number(chartIds.size()) + (analysis() ? QString{" surface charts of the analysis."} : QString{" charts have their fields in the subhourly files (the surface ones: no pressure levels, no hourly maxima or amounts)."}));
                   }};
}

void SubhourlyViewer::build() {
    runId = runEdit->dateTime().toUTC().toString("yyyyMMddHH").toStdString();
    const int each = step->currentData().toInt();
    std::vector<int> leads;
    for (int m = fromLead->value(); m <= toLead->value(); m += each) {
        leads.push_back(m);
    }
    if (leads.empty()) {
        status->setText("The range is empty: from is after to.");
        return;
    }
    beginFrames(leads.size());
    const int mine = generation;
    minutes = leads;
    done = failed = 0;
    firstError.clear();
    status->setText(QString{"Drawing %1 times..."}.arg(minutes.size()));
    for (size_t index = 0; index < minutes.size(); index++) {
        renderFrame(index, mine, false);
    }
}

void SubhourlyViewer::renderFrame(size_t index, int mine, bool again) {
    const auto charts = activeCharts();
    const auto barbs = activeBarbs();
    const int lead = minutes[index];
    const auto flag = cancel;
    const auto id = model, area0 = sector, run = runId;
    const double scale = ChartResolution::scale();   // (read here, on the screen's thread)
    const bool stations = analysis() && stationsButton != nullptr && stationsButton->isChecked();
    const bool fahrenheit = UIPreferences::unitsF;
    auto result = std::make_shared<std::vector<Cell>>();
    auto error = std::make_shared<std::string>();
    new FutureVoid{this, [result, error, charts, barbs, lead, flag, id, area0, run, scale, stations, fahrenheit] {
                       if (flag->load()) {
                           return;
                       }
                       GfsRender::Session session;
                       std::vector<Cell> cells;
                       std::string problem;
                       for (size_t pane = 0; pane < charts.size(); pane++) {
                           const auto& chart = charts[pane];
                           GfsRender::Variant variant;
                           variant.minutes = lead;
                           variant.scale = scale;
                           variant.noBarbs = stations;   // (the station plot draws the analysis' wind where no airport is)
                           Cell cell;
                           cell.probe = std::make_shared<GfsChart::Probe>();
                           cell.bytes = GfsRender::png(session, id, chart, area0, run, (lead + 59) / 60, barbs[pane].empty() ? std::vector<std::string>{} : std::vector<std::string>{barbs[pane]}, problem, cell.probe.get(), variant);
                           if (cell.bytes.isEmpty()) {
                               break;
                           }
                           if (stations && cell.probe->valid()) {
                               std::vector<SurfaceStation> reports;
                               std::string ignored;
                               SurfaceData::loadMetars(reports, ignored);   // (kept two minutes: the frames share one read; it gives the airports, their places and ranks)
                               if (cell.probe->validUtc.isValid()) {   // the values are the analysis' own at each airport, for this frame's time: every frame of the loop has its stations
                                   std::string reason;
                                   if (!GfsRender::analysisReports(session, id, run, lead, static_cast<long>(cell.probe->validUtc.toSecsSinceEpoch()), reports, reason)) {
                                       qWarning("station plot from the analysis: %s", reason.c_str());
                                   }
                               }
                               StationPlot::Options options;
                               options.textPx = 13.0 * scale;   // (the window usually shows the chart a little smaller than drawn)
                               options.validTime = cell.probe->validUtc.isValid() ? cell.probe->validUtc.toSecsSinceEpoch() : 0;
                               options.toleranceSeconds = 40 * 60;
                               options.fahrenheit = fahrenheit;
                               if (auto drawn = StationPlot::drawOnPng(cell.bytes, *cell.probe, reports, options); !drawn.isEmpty()) {
                                   cell.bytes = std::move(drawn);
                               }
                           }
                           cells.push_back(std::move(cell));
                       }
                       if (cells.size() == charts.size()) {
                           *result = std::move(cells);
                       } else {
                           *error = problem;
                       }
                   },
                   [this, mine, index, result, error, again] {
                       if (closed || mine != generation) {
                           return;
                       }
                       if (again) {
                           storeAgain(index, std::move(*result));
                           return;
                       }
                       ++done;
                       if (result->empty()) {
                           ++failed;
                           if (firstError.empty()) {
                               firstError = leadText(minutes[index]).toStdString() + ": " + *error;
                           }
                       } else {
                           auto valid = QDateTime::fromString(QString::fromStdString(runId), "yyyyMMddHH");
                           valid.setTimeZone(QTimeZone::utc());
                           valid = valid.addSecs(60LL * minutes[index]);
                           storeFrame(index, std::move(*result), (analysis() ? QString{"analysis"} : QString::fromStdString(runId.substr(8, 2)) + "Z run " + leadText(minutes[index])) + "   valid " + valid.toString("ddd dd HH:mm") + "Z");
                       }
                       status->setText(QString{"%1 of %2 times drawn%3%4"}.arg(done).arg(frames.size())
                                           .arg(failed > 0 ? QString{", %1 could not be drawn"}.arg(failed) : QString{}).arg(failed > 0 && !firstError.empty() ? QString{" (first: %1)"}.arg(QString::fromStdString(firstError)) : QString{}));
                   }};
}
