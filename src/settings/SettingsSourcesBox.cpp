// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "settings/SettingsSourcesBox.h"
#include <functional>
#include <future>
#include "objects/FutureVoid.h"
#include <set>
#include <thread>
#include <QBrush>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDateTime>
#include <QDir>
#include <QUrl>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMetaObject>
#include <QPushButton>
#include <QTableWidget>
#include <QThread>
#include <QVBoxLayout>
#include <QTimer>
#include "cfs/EnsemblePercentiles.h"
#include "gfs/GfsChart.h"
#include "gfs/GfsClimate.h"
#include "gfs/UserCharts.h"
#include "gfs/GfsModels.h"
#include "gfs/Servers.h"
#include "gfs/ServerStatus.h"
#include "misc/HelpViewer.h"
#include "mrms/UtilityMrms.h"
#include "objects/URL.h"
#include "util/Utility.h"
#include "models/UtilityGrib.h"
#include "ui/UiStandards.h"

namespace {
    // the fields the standard-deviation charts (anomalies in deviations, the chance of an anomaly of so many) use, and what for
    struct ClimateField {
        const char * name;
        GfsClimate::Field field;
        const char * usedBy;
        bool isStat{false};
        GfsClimate::Stat stat{};
    };
    std::vector<ClimateField> climateFields() {
        return {{"500 mb height", GfsClimate::height(500), "Height anomaly in std dev; chance of a 500 mb height anomaly"},
                {"700 mb height", GfsClimate::height(700), "Height anomaly in std dev; chance of a 700 mb height anomaly"},
                {"Sea level pressure", GfsClimate::seaLevelPressure(), "MSLP anomaly in std dev"},
                {"700 mb temperature", GfsClimate::temperature(700), "Chance of a 700 mb temperature anomaly"},
                {"850 mb temperature", GfsClimate::temperature(850), "Chance of an 850 mb temperature anomaly"},
                {"Precipitable water", GfsClimate::precipitableWater(), "Chance of a precipitable water anomaly"},
                {"Near-surface temperature", {}, "Chance of a 2 m temperature anomaly (daily means of the reanalysis)", true, GfsClimate::nearSurfaceTemperature()},
                {"Near-surface wind speed", {}, "Chance of a 10 m wind speed anomaly", true, GfsClimate::nearSurfaceWind()},
                {"Sea level pressure (daily)", {}, "Chance of a sea level pressure anomaly", true, GfsClimate::seaLevelPressureStat()}};
    }
    const GfsClimate& climate() {
        static const GfsClimate instance{UtilityGrib::gdalBinDir()};
        return instance;
    }

    // the key a server's own check is kept under in ServerStatus (beside the models')
    std::string serverKey(const std::string& name) {
        return "@" + name;
    }

    // the servers none of the models' checks reads from (MRMS is read by code of its own; a server may have only models that are not checked): they are asked themselves
    std::vector<std::string> unreadServers() {
        std::set<std::string> read;
        for (const auto& def : GfsModels::all()) {
            if (const auto server = ServerStatus::entry(def.id).server; !server.empty()) {
                read.insert(server);
            }
        }
        std::vector<std::string> out;
        for (const auto& [name, entry] : Servers::table()) {
            if (read.count(name) == 0 && !entry.bases.empty()) {
                out.push_back(name);
            }
        }
        return out;
    }

    // one small request to a server itself, and the answer kept. MRMS: its newest composite reflectivity (so that it can be Late, not only there); others: a one-line listing of a bucket,
    // a THREDDS server's catalogue, or the base address
    bool checkServer(const std::string& name, bool again) {
        const auto table = Servers::table();
        const auto found = table.find(name);
        if (found == table.end() || found->second.bases.empty()) {
            return false;
        }
        bool ok = false;
        std::string run, detail;
        const bool mrms = name == "mrms-aws";
        if (mrms) {
            std::vector<UtilityMrms::Scan> scans;
            ok = UtilityMrms::scansAws(UtilityMrms::products().front(), "00.50", scans, detail) && !scans.empty();
            if (ok) {
                run = scans.back().utc.toString("yyyyMMddHH").toStdString();
                detail = "newest composite reflectivity scan " + scans.back().utc.toString("yyyy-MM-dd HH:mm").toStdString() + "Z";
            }
        } else {
            auto base = QString::fromStdString(found->second.bases.front());
            QString url = base + "/";
            if (base.contains(".s3.") || base.contains("storage.googleapis.com")) {
                const QUrl parts{base};
                const auto bucket = base.contains("storage.googleapis.com") ? "/" + parts.path().section('/', 1, 1) : QString{};
                url = parts.scheme() + "://" + parts.host() + bucket + "/?list-type=2&max-keys=1";
            } else if (base.contains("/thredds/")) {
                url = base.section("/thredds/", 0, 0) + "/thredds/catalog.html";
            }
            int status = 0;
            URL::getBytesWithStatus(url.toStdString(), status);
            ok = status >= 200 && status < 300;
            detail = ok ? "the server answers (its files are not checked)" : status == 0 ? "no answer" : "answered " + std::to_string(status);
        }
        ServerStatus::record(serverKey(name), ok, false, run, detail, 1, 0, mrms, QDateTime::currentDateTimeUtc(), again);
        return ok;
    }

    // what the first look found is looked at a second time when it is not right: failed, late, down or retired
    bool wantsSecondLook(const std::string& key, bool ok) {
        using State = ServerStatus::State;
        const auto state = ServerStatus::stateOf(ServerStatus::entry(key), QDateTime::currentDateTimeUtc());
        return !ok || state == State::Late || state == State::Failing || state == State::Down || state == State::Retired;
    }
}

SettingsSourcesBox::SettingsSourcesBox(QWidget * parent)
    : QWidget{parent}
    , session{std::make_shared<GfsRender::Session>()}
    , generation{std::make_shared<std::atomic<int>>(0)}
{
    auto * layout = new QVBoxLayout{this};
    auto * about = new QLabel{"Where the Model Viewer's data comes from, and whether it is still there. Each model's server is asked for its newest run and whether that run lists the "
                              "fields of the model's first chart (nothing is downloaded). Whatever fails or is late is looked at a second time, and a server that no model reads from is asked itself. This looks when you open the tab, or press Check again.", this};
    about->setWordWrap(true);
    layout->addWidget(about);
    {   // the servers by name (section 20 of the plan): a model's url begins with {@name}; where each name points, from which layer, and the project's file that can move them without a release
        auto * heading = new QLabel{"<b>Servers</b>: the places the models read from, by name. The program has its own list; the project publishes a newer one that is read once a day "
                                    "(so a server that moves is fixed without a new version); a <code>servers.json</code> in your models folder, or a base typed here, goes over both.", this};
        heading->setWordWrap(true);
        layout->addWidget(heading);
        serversTable = new QTableWidget{0, 5, this};
        serversTable->setHorizontalHeaderLabels({"Server", "Places (the first is tried first)", "State", "From", "What it is"});
        serversTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        serversTable->horizontalHeader()->setStretchLastSection(true);
        serversTable->verticalHeader()->setVisible(false);
        serversTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        serversTable->setToolTip("Double-click a Places cell to type a base of your own for that server (kept in the settings; empty puts the usual back).");
        layout->addWidget(serversTable);
        QObject::connect(serversTable, &QTableWidget::cellChanged, this, [this] (int r, int c) {
            if (c != 1 || serversTable->signalsBlocked()) {
                return;
            }
            const auto name = serversTable->item(r, 0)->text().toStdString();
            auto text = serversTable->item(r, 1)->text().trimmed();
            text = text.section('\n', 0, 0).section(" | ", 0, 0).trimmed();
            const auto now = Servers::table();
            const auto found = now.find(name);
            if (found != now.end() && !found->second.bases.empty() && text.toStdString() == found->second.bases.front()) {
                return;   // (unchanged)
            }
            Utility::writePref("SERVER_" + name, text.startsWith("https://") ? text.toStdString() : std::string{});
            Servers::reload();
            refreshServers();
        });
        auto * serversRow = new QHBoxLayout;
        auto * fetchBox = new QCheckBox{"Read server updates from the project (once a day)", this};
        fetchBox->setChecked(Utility::readPref("SERVERS_FETCH", "on") == "on");
        fetchBox->setToolTip("One request a day to the project's repository for a short list of server names and addresses. Nothing about you is sent. Off: only the program's list and yours.");
        QObject::connect(fetchBox, &QCheckBox::toggled, this, [] (bool on) { Utility::writePref("SERVERS_FETCH", on ? "on" : "off"); });
        auto * anyBox = new QCheckBox{"Allow other hosts in the project's file", this};
        anyBox->setChecked(Utility::readPref("SERVERS_ANY_HOST", "off") == "on");
        anyBox->setToolTip("Off: the project's file may only name hosts the program reads from today (NOAA, AWS, Google, NASA, DWD, ECCC, Open-Meteo ...). On: any https host.");
        QObject::connect(anyBox, &QCheckBox::toggled, this, [this] (bool on) { Utility::writePref("SERVERS_ANY_HOST", on ? "on" : "off"); Servers::reload(); refreshServers(); });
        auto * fetchNow = UiStandards::button(this, "Fetch now");
        QObject::connect(fetchNow, &QPushButton::clicked, this, [this, fetchNow] {
            fetchNow->setEnabled(false);
            serversStatus->setText("Fetching...");
            const QPointer<SettingsSourcesBox> self{this};   // (the screen may be closed while the fetch is out: postToGui looks for it on its own thread)
            std::thread{[self, fetchNow] {
                Servers::refreshFromProject(nullptr);
                postToGui(self, [self, fetchNow] { fetchNow->setEnabled(true); self->refreshServers(); });
            }}.detach();
        });
        auto * openFolder = UiStandards::button(this, "Your file...");
        openFolder->setToolTip("Opens the folder of your own models: a servers.json there (the same format as the project's) goes over the project's.");
        QObject::connect(openFolder, &QPushButton::clicked, this, [] {
            const auto folder = QString::fromStdString(Servers::userFile()).section('/', 0, -2);
            QDir{}.mkpath(folder);
            QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
        });
        auto * reloadButton = UiStandards::button(this, "Reload your files");
        reloadButton->setToolTip("Reads your own files again without a restart: servers.json, your chart files (*.chart.json) and ensembles.json. The models' own files (.model) are read when the program starts.");
        QObject::connect(reloadButton, &QPushButton::clicked, this, [this] {
            Servers::reload();
            EnsemblePercentiles::reload();
            const bool charts = GfsChart::refreshUserCharts(true);
            refreshServers();
            QStringList notes;
            for (const auto& problem : UserCharts::problems()) {
                notes << QString::fromStdString(problem);
            }
            if (const auto bad = Servers::lastFetch(); false && bad.ok) {
                notes << "";
            }
            if (const auto why = EnsemblePercentiles::problem(); !why.empty()) {
                notes << QString::fromStdString("ensembles.json was not used: " + why);
            }
            serversStatus->setText(QString{"Your files were read again%1. %2"}.arg(charts ? " (charts too)" : "").arg(notes.isEmpty() ? QString{"No problem in them."} : notes.join("  |  ")));
        });
        auto * helpButton = UiStandards::button(this, "Help...");
        helpButton->setToolTip("How to change a server, a model's layout or a map yourself, without waiting for a new version: the rules, and the format of each.");
        QObject::connect(helpButton, &QPushButton::clicked, this, [this] { new HelpViewer{this->window(), "guide:server-file"}; });
        serversStatus = new QLabel{this};
        serversRow->addWidget(reloadButton);
        serversRow->addWidget(helpButton);
        serversRow->addWidget(fetchBox);
        serversRow->addWidget(anyBox);
        serversRow->addStretch(1);
        serversRow->addWidget(fetchNow);
        serversRow->addWidget(openFolder);
        layout->addLayout(serversRow);
        layout->addWidget(serversStatus);
        refreshServers();
    }
    table = new QTableWidget{0, 7, this};
    table->setHorizontalHeaderLabels({"Model", "Status", "State", "Newest run (UTC)", "Seconds", "Last OK", "What was found"});
    table->horizontalHeaderItem(2)->setToolTip("OK: the newest run is as recent as this model's runs should be. Late: found, but behind. Failing: the last check failed. Down: two checks or more failed over ten minutes or more. Retired: down for over a week (the files moved, or the product was retired).");
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->setVisible(false);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(table, 1);
    auto * row = new QHBoxLayout;
    summary = new QLabel{"Not looked at yet.", this};
    again = UiStandards::button(this, "Check again");
    QObject::connect(again, &QPushButton::clicked, this, [this] { start(); });
    row->addWidget(summary, 1);
    row->addWidget(again);
    layout->addLayout(row);
    {   // the 1991-2020 reanalysis the anomaly charts compare with: its daily means come a slice at a time, the standard deviations are worked out once from 30 years of daily values
        auto * heading = new QLabel{"<b>Climatology (NOAA PSL, NCEP/NCAR reanalysis 1991-2020)</b><br>The anomaly charts in standard deviations need each field's daily spread, worked out once "
                                    "from 30 years of the reanalysis (about a thousand small downloads a field, a few hundred MB in all). Nothing is downloaded until you press Download all; a chart that needs "
                                    "a field not stored yet says so. It is kept for good.", this};
        heading->setWordWrap(true);
        layout->addWidget(heading);
        climateTable = new QTableWidget{0, 3, this};
        climateTable->setHorizontalHeaderLabels({"Field", "Standard deviations", "Used by"});
        climateTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        climateTable->horizontalHeader()->setStretchLastSection(true);
        climateTable->verticalHeader()->setVisible(false);
        climateTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        climateTable->setSelectionMode(QAbstractItemView::NoSelection);
        int r = 0;
        for (const auto& f : climateFields()) {
            climateTable->insertRow(r);
            climateTable->setItem(r, 0, new QTableWidgetItem{f.name});
            climateTable->setItem(r, 1, new QTableWidgetItem{"-"});
            climateTable->setItem(r, 2, new QTableWidgetItem{f.usedBy});
            r++;
        }
        climateTable->setMaximumHeight(climateTable->horizontalHeader()->height() + r * 28 + 6);
        layout->addWidget(climateTable);
        auto * climateRow = new QHBoxLayout;
        climateSummary = new QLabel{this};
        climateButton = UiStandards::button(this, "Download all");
        climateButton->setToolTip("Works out the standard deviations of every field above that is not stored yet, a few at a time, in the background. Safe to leave; it carries on while the app is open.");
        QObject::connect(climateButton, &QPushButton::clicked, this, [this] {
            for (const auto& f : climateFields()) {
                if (f.isStat) {
                    climate().prepareStatistics(f.stat);
                } else {
                    climate().prepareDeviation(f.field);
                }
            }
            refreshClimate();
        });
        climateRow->addWidget(climateSummary, 1);
        climateRow->addWidget(climateButton);
        layout->addLayout(climateRow);
        climateTimer = new QTimer{this};
        climateTimer->setInterval(1500);
        QObject::connect(climateTimer, &QTimer::timeout, this, [this] { refreshClimate(); });
        refreshClimate();
    }
    int index = 0;
    for (const auto& def : GfsModels::all()) {
        table->insertRow(index);
        table->setItem(index, 0, new QTableWidgetItem{QString::fromStdString(def.id)});
        table->setItem(index, 1, new QTableWidgetItem{"-"});
        table->setItem(index, 2, new QTableWidgetItem);
        table->setItem(index, 3, new QTableWidgetItem);
        table->setItem(index, 4, new QTableWidgetItem);
        table->setItem(index, 5, new QTableWidgetItem);
        table->setItem(index, 6, new QTableWidgetItem{QString::fromStdString(def.label + (def.overriddenBy.empty() ? std::string{} : "  [read with your file " + def.overriddenBy + "]"))});
        showState(index, def.id);   // (what the last checks found, before this one)
        index++;
    }
}

SettingsSourcesBox::~SettingsSourcesBox() {
    generation->fetch_add(1);   // answers of a look in progress go nowhere
}

namespace {
    QColor colorOf(ServerStatus::State state) {
        switch (state) {
            case ServerStatus::State::Ok: return QColor{30, 140, 60};
            case ServerStatus::State::Late:
            case ServerStatus::State::Failing:
            case ServerStatus::State::Moved:
            case ServerStatus::State::Changed: return QColor{200, 130, 20};
            case ServerStatus::State::Down:
            case ServerStatus::State::Retired: return QColor{200, 40, 40};
            default: return QColor{Qt::gray};
        }
    }
    int severity(ServerStatus::State state) {
        switch (state) {
            case ServerStatus::State::Retired: return 7;
            case ServerStatus::State::Down: return 6;
            case ServerStatus::State::Failing: return 5;
            case ServerStatus::State::Moved: return 4;
            case ServerStatus::State::Changed: return 3;
            case ServerStatus::State::Late: return 2;
            case ServerStatus::State::Ok: return 1;
            default: return 0;
        }
    }
}

// The state of a server by name: the worst of the models that read from it, from what the checks of Model Sources kept (a server none of the checked models read from has none).
QTableWidgetItem * SettingsSourcesBox::serverState(const std::string& name) {
    auto * item = new QTableWidgetItem;
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    const auto now = QDateTime::currentDateTimeUtc();
    auto worst = ServerStatus::State::Unknown;
    int models = 0, bad = 0;
    QStringList notes;
    for (const auto& def : GfsModels::all()) {
        const auto entry = ServerStatus::entry(def.id);
        if (entry.server != name) {
            continue;
        }
        const auto state = ServerStatus::stateOf(entry, now);
        models++;
        if (severity(state) > 1) {
            bad++;
            notes << QString::fromStdString(def.id + ": " + ServerStatus::name(state) + (entry.movedTo.empty() ? "" : " (answered by " + entry.movedTo + ")") + (entry.goneList.empty() ? "" : " (gone: " + entry.goneList + ")"));
        }
        if (severity(state) > severity(worst)) {
            worst = state;
        }
    }
    if (models == 0) {   // no model reads it: what its own check found
        const auto entry = ServerStatus::entry(serverKey(name));
        const auto state = ServerStatus::stateOf(entry, now);
        if (state == ServerStatus::State::Unknown) {
            item->setText("-");
            item->setToolTip("Not checked yet (Check again, below).");
            return item;
        }
        item->setText(QString::fromStdString(ServerStatus::name(state)));
        item->setForeground(QBrush{colorOf(state)});
        item->setToolTip(QString::fromStdString("Asked directly (no checked model reads from it): " + entry.detail + "."));
        return item;
    }
    item->setText(QString::fromStdString(ServerStatus::name(worst)) + QString{" (%1 model%2)"}.arg(models).arg(models == 1 ? "" : "s"));
    item->setForeground(QBrush{colorOf(worst)});
    item->setToolTip(notes.isEmpty() ? "Every model that reads from it was found at its first place." : notes.join('\n'));
    return item;
}

void SettingsSourcesBox::refreshServers() {
    const QSignalBlocker blocker{serversTable};
    serversTable->setRowCount(0);
    int r = 0;
    for (const auto& [name, entry] : Servers::table()) {
        serversTable->insertRow(r);
        auto * nameItem = new QTableWidgetItem{QString::fromStdString(name)};
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        QString places;
        for (const auto& base : entry.bases) {
            places += (places.isEmpty() ? "" : " | ") + QString::fromStdString(base);
        }
        auto * from = new QTableWidgetItem{QString::fromStdString(entry.origin)};
        from->setFlags(from->flags() & ~Qt::ItemIsEditable);
        auto * note = new QTableWidgetItem{QString::fromStdString(entry.note)};
        note->setFlags(note->flags() & ~Qt::ItemIsEditable);
        serversTable->setItem(r, 0, nameItem);
        serversTable->setItem(r, 1, new QTableWidgetItem{places});
        serversTable->setItem(r, 2, serverState(name));
        serversTable->setItem(r, 3, from);
        serversTable->setItem(r, 4, note);
        r++;
    }
    serversTable->setMinimumHeight(serversTable->horizontalHeader()->height() + std::max(r, 1) * 28 + 6);
    serversTable->setMaximumHeight(serversTable->minimumHeight());
    const auto last = Servers::lastFetch();
    serversStatus->setText(last.when.empty() ? "The project's file has not been read yet." : QString::fromStdString("The project's file, " + last.when + ": " + (last.ok ? "read (" : "not used (") + last.result + ")"));
}

void SettingsSourcesBox::entered() {
    refreshClimate();
    if (!looked) {
        start();
    }
}

void SettingsSourcesBox::refreshClimate() {
    const auto fields = climateFields();
    int ready = 0, working = 0, failed = 0;
    for (size_t i = 0; i < fields.size(); i++) {
        const auto state = fields[i].isStat ? climate().statisticsState(fields[i].stat) : climate().deviationState(fields[i].field);
        auto * item = climateTable->item(static_cast<int>(i), 1);
        if (state.ready) {
            item->setText("stored");
            item->setForeground(QBrush{QColor{30, 140, 60}});
            ready++;
        } else if (state.building) {
            item->setText("working out: " + QString::number(state.percent) + " %");
            item->setForeground(QBrush{});
            working++;
        } else if (!state.failed.empty()) {
            item->setText("failed: " + QString::fromStdString(state.failed));
            item->setForeground(QBrush{QColor{200, 40, 40}});
            failed++;
        } else {
            item->setText("not yet");
            item->setForeground(QBrush{Qt::gray});
        }
    }
    const int total = static_cast<int>(fields.size());
    climateSummary->setText(QString::number(ready) + " of " + QString::number(total) + " stored" + (working ? ", " + QString::number(working) + " being worked out" : QString{}) +
                            (failed ? ", " + QString::number(failed) + " failed (Download all tries again)" : QString{}) + ".");
    climateButton->setEnabled(ready + working < total);
    if (working > 0 && !climateTimer->isActive()) {
        climateTimer->start();
    } else if (working == 0) {
        climateTimer->stop();
    }
}

void SettingsSourcesBox::setRow(int row, const GfsRender::SourceCheck& check) {
    const bool good = check.ok;
    auto * status = table->item(row, 1);
    status->setText(check.skipped ? "skipped" : good ? "OK" : "PROBLEM");
    status->setForeground(check.skipped ? QBrush{Qt::gray} : good ? QBrush{QColor{30, 140, 60}} : QBrush{QColor{200, 40, 40}});
    table->item(row, 3)->setText(QString::fromStdString(check.run));
    table->item(row, 4)->setText(QString::number(check.seconds, 'f', 1));
    table->item(row, 6)->setText(QString::fromStdString(check.detail));
    showState(row, check.model);   // (the check has just been recorded)
}

void SettingsSourcesBox::showState(int row, const std::string& model) {
    const auto entry = ServerStatus::entry(model);
    const auto state = ServerStatus::stateOf(entry, QDateTime::currentDateTimeUtc());
    auto * item = table->item(row, 2);
    item->setText(QString::fromStdString(ServerStatus::name(state)));
    item->setForeground(QBrush{colorOf(state)});
    item->setToolTip(state == ServerStatus::State::Moved ? QString::fromStdString("The first place did not answer; " + entry.movedTo + " did (a fallback of the server).")
                     : state == ServerStatus::State::Changed ? QString::fromStdString("Fields the charts ask for that were in the files and are gone: " + entry.goneList) : QString{});
    table->item(row, 5)->setText(QString::fromStdString(ServerStatus::ago(entry.lastOk)));
    if (table->item(row, 3)->text().isEmpty() && !entry.newestRun.empty()) {
        table->item(row, 3)->setText(QString::fromStdString(entry.newestRun) + " (last check)");
    }
}

void SettingsSourcesBox::start() {
    if (running) {
        return;
    }
    running = true;
    looked = true;
    again->setEnabled(false);
    summary->setText("Looking...");
    const int mine = generation->fetch_add(1) + 1;
    std::vector<std::string> models;
    for (int row = 0; row < table->rowCount(); row++) {
        table->item(row, 1)->setText("looking...");
        table->item(row, 1)->setForeground(QBrush{});
        models.push_back(table->item(row, 0)->text().toStdString());
    }
    QPointer<SettingsSourcesBox> self{this};
    auto gen = generation;
    auto shared = session;
    std::thread{[self, gen, shared, models, mine] {
        // a few at a time (the servers are not hammered): `job` for each of 0 .. count - 1
        const auto each = [&gen, mine] (size_t count, const std::function<void(size_t)>& job) {
            std::atomic<size_t> next{0};
            std::vector<std::future<void>> workers;
            for (int w = 0; w < 4; w++) {
                workers.push_back(std::async(std::launch::async, [&] {
                    for (size_t i = next++; i < count && gen->load() == mine; i = next++) {
                        job(i);
                    }
                }));
            }
            for (auto& w : workers) {
                w.get();
            }
        };
        const auto say = [self, gen, mine] (const QString& text) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, gen, mine, text] {
                if (self && gen->load() == mine) {
                    self->summary->setText(text);
                }
            }, Qt::QueuedConnection);
        };
        std::vector<GfsRender::SourceCheck> checks(models.size());
        const auto look = [&] (size_t i, bool again) {
            GfsRender::SourceCheck check;
            try {
                check = GfsRender::checkSource(*shared, models[i], again);
            } catch (const std::exception& e) {
                check.model = models[i];
                check.detail = std::string{"failed: "} + e.what();
            }
            checks[i] = check;
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, gen, mine, i, check, again] {
                if (self && gen->load() == mine) {
                    self->setRow(static_cast<int>(i), check);
                    if (again) {
                        auto * status = self->table->item(static_cast<int>(i), 1);
                        status->setText(status->text() + " (2nd check)");
                    }
                }
            }, Qt::QueuedConnection);
        };
        // the first look: every model, then every server no model reads from
        each(models.size(), [&] (size_t i) { look(i, false); });
        const auto servers = gen->load() == mine ? unreadServers() : std::vector<std::string>{};
        std::vector<char> serverOk(servers.size(), 0);
        each(servers.size(), [&] (size_t i) { serverOk[i] = checkServer(servers[i], false) ? 1 : 0; });
        // the second: those that failed or are late, down or retired, after a short wait (a passing fault of the connection or a file just being posted)
        std::vector<size_t> models2, servers2;
        for (size_t i = 0; i < models.size() && gen->load() == mine; i++) {
            if (!checks[i].skipped && wantsSecondLook(models[i], checks[i].ok)) {
                models2.push_back(i);
            }
        }
        for (size_t i = 0; i < servers.size() && gen->load() == mine; i++) {
            if (wantsSecondLook(serverKey(servers[i]), serverOk[i] != 0)) {
                servers2.push_back(i);
            }
        }
        if (!models2.empty() || !servers2.empty()) {
            say("Checking " + QString::number(models2.size() + servers2.size()) + " late or failing sources a second time...");
            for (int tenth = 0; tenth < 100 && gen->load() == mine; tenth++) {
                QThread::msleep(100);
            }
            each(models2.size(), [&] (size_t k) { look(models2[k], true); });
            each(servers2.size(), [&] (size_t k) { serverOk[servers2[k]] = checkServer(servers[servers2[k]], true) ? 1 : 0; });
        }
        int ok = 0, bad = 0, cleared = 0;
        for (const auto& check : checks) {
            ok += !check.skipped && check.ok ? 1 : 0;
            bad += !check.skipped && !check.ok ? 1 : 0;
        }
        for (const size_t i : models2) {
            cleared += wantsSecondLook(models[i], checks[i].ok) ? 0 : 1;
        }
        for (const size_t i : servers2) {
            cleared += wantsSecondLook(serverKey(servers[i]), serverOk[i] != 0) ? 0 : 1;
        }
        const auto twice = models2.size() + servers2.size();
        QString text = QString::number(ok) + " models answer, " + QString::number(bad) + (bad == 1 ? " has a problem." : " have problems.");
        if (twice > 0) {
            text += " " + QString::number(twice) + " checked a second time, " + QString::number(cleared) + " of them then OK.";
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, gen, mine, text] {
            if (self && gen->load() == mine) {
                self->running = false;
                self->again->setEnabled(true);
                self->refreshServers();   // (the states of the servers by name come from the checks just made)
                self->summary->setText(text);
            }
        }, Qt::QueuedConnection);
    }}.detach();
}
