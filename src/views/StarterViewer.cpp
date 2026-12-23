// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "views/StarterViewer.h"
#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QTimeZone>
#include <QUrl>
#include "gfs/GfsChart.h"
#include "mapkit/MasterMapViewer.h"
#include "models/ModelScreen.h"
#include "settings/Location.h"
#include "ui/UiStandards.h"
#include "util/Utility.h"

namespace {
    const std::string atStartPref{"STARTER_VIEWS_AT_START"};

    std::string areaOf(const StarterViews::View& view, bool atPlace) {
        const double km = StarterViews::placeKm(view.area);
        if (!atPlace && km == 0.0) {
            return view.area;
        }
        const auto here = Location::getLatLonCurrent();
        return GfsChart::localId(here.lat(), here.lon(), km > 0.0 ? km : 600.0, Location::getName(Location::getCurrentLocation()));
    }
}

bool StarterViewer::atStart() {
    return Utility::readPref(atStartPref, "false") == "true";
}

StarterViewer::StarterViewer(Window * parent) : Window{parent}, home{parent} {
    setAttribute(Qt::WA_DeleteOnClose);
    setTitle("Start from...");
    auto * body = new QWidget{this};
    auto * column = new QVBoxLayout{body};
    auto * top = new QHBoxLayout;
    top->addWidget(new QLabel{"Area:", body});
    area = UiStandards::combo(body);
    area->addItem("Each view's own");
    area->addItem("Round " + QString::fromStdString(Location::getName(Location::getCurrentLocation())) + " (600 km)");
    area->setToolTip("Where the map and the charts open: the area the view names, or round the location chosen on the home screen");
    top->addWidget(area);
    top->addStretch();
    auto * edit = UiStandards::button(body, "My views...", "Opens the text file of your own views (made with an example the first time)");
    top->addWidget(edit);
    auto * again = UiStandards::button(body, "Reload", "Reads your views again after a change to the file");
    top->addWidget(again);
    column->addLayout(top);
    problemsLabel = new QLabel{body};
    problemsLabel->setWordWrap(true);
    UiStandards::error(problemsLabel);
    column->addWidget(problemsLabel);
    auto * scroll = new QScrollArea{body};
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    list = new QWidget{scroll};
    listColumn = new QVBoxLayout{list};
    listColumn->setContentsMargins(0, 0, 0, 0);
    scroll->setWidget(list);
    column->addWidget(scroll, 1);
    auto * starts = new QCheckBox{"Open this window when the program starts", body};
    starts->setChecked(atStart());
    column->addWidget(starts);
    setCentralWidget(body);
    setSize(820, 760);
    QObject::connect(starts, &QCheckBox::toggled, this, [] (bool on) { Utility::writePref(atStartPref, on ? "true" : "false"); });
    QObject::connect(edit, &QPushButton::clicked, this, [this] { editOwn(); });
    QObject::connect(again, &QPushButton::clicked, this, [this] { fill(); });
    fill();
    QWidget::show();
}

void StarterViewer::fill() {
    while (auto * item = listColumn->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    std::vector<std::string> problems;
    for (const auto& view : StarterViews::all(problems)) {
        auto * card = new QFrame{list};
        UiStandards::card(card, QColor{70, 130, 180});
        auto * column = new QVBoxLayout{card};
        auto * title = new QLabel{QString::fromStdString(view.label), card};
        auto font = title->font();
        font.setBold(true);
        title->setFont(font);
        title->setTextFormat(Qt::PlainText);
        column->addWidget(title);
        if (!view.note.empty()) {
            auto * note = new QLabel{QString::fromStdString(view.note), card};
            note->setTextFormat(Qt::PlainText);
            note->setWordWrap(true);
            UiStandards::muted(note);
            column->addWidget(note);
        }
        auto * row = new QHBoxLayout;
        if (!view.layers.empty()) {
            auto * map = new QPushButton{"Map", card};
            map->setToolTip("The master map with this view's layers (your own map is left as you had it)");
            QObject::connect(map, &QPushButton::clicked, this, [this, view] { openMap(home, view, area->currentIndex() == 1); });
            row->addWidget(map);
        }
        for (size_t i = 0; i < view.charts.size(); i++) {
            QStringList tip;
            for (const auto& [model, chart] : view.charts[i].panes) {
                tip << QString::fromStdString(model + ": " + GfsChart::product(chart, model)->label);
            }
            auto * charts = new QPushButton{QString::fromStdString(view.charts[i].name).replace("&", "&&"), card};
            charts->setToolTip(tip.join('\n'));
            QObject::connect(charts, &QPushButton::clicked, this, [this, view, i] { openCharts(home, view, i, area->currentIndex() == 1); });
            row->addWidget(charts);
        }
        row->addStretch();
        column->addLayout(row);
        listColumn->addWidget(card);
    }
    listColumn->addStretch();
    QStringList lines;
    for (const auto& problem : problems) {
        lines << QString::fromStdString(problem);
    }
    problemsLabel->setText(lines.join('\n'));
    problemsLabel->setVisible(!lines.isEmpty());
}

bool StarterViewer::keepAs(const std::string& name, const StarterViews::View& part, QString& error) {
    const auto path = QString::fromStdString(StarterViews::userFile());
    std::string text;
    if (QFile file{path}; file.exists()) {
        if (!file.open(QIODevice::ReadOnly)) {   // (never written over unread)
            error = "Your views could not be read: " + file.errorString();
            return false;
        }
        text = file.readAll().toStdString();
    }
    std::vector<std::string> problems;
    const auto view = StarterViews::withPart(StarterViews::parse(text, problems), name, part);
    const auto bytes = QByteArray::fromStdString(StarterViews::put(text, view));
    QDir{}.mkpath(QFileInfo{path}.path());
    QSaveFile file{path};
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error = "Your views could not be written: " + file.errorString();
        return false;
    }
    return true;
}

bool StarterViewer::keep(QWidget * parent, const StarterViews::View& part) {
    QStringList names{""};
    if (QFile file{QString::fromStdString(StarterViews::userFile())}; file.open(QIODevice::ReadOnly)) {
        std::vector<std::string> problems;
        for (const auto& view : StarterViews::parse(file.readAll().toStdString(), problems)) {
            names << QString::fromStdString(view.label);
        }
    }
    bool ok = false;
    const auto name = QInputDialog::getItem(parent, "Keep as a starter view", "A name for the view. With the name of one of yours, this is added to it (a map takes the place of its map):",
                                            names, 0, true, &ok).simplified();
    if (!ok || name.isEmpty()) {
        return false;
    }
    QString error;
    if (!keepAs(name.toStdString(), part, error)) {
        QMessageBox::warning(parent, "Keep as a starter view", error);
        return false;
    }
    return true;
}

void StarterViewer::addMenu(QMenu * menu, Window * parent) {
    auto * sub = menu->addMenu("Starter views");
    QObject::connect(sub, &QMenu::aboutToShow, sub, [sub, parent] {
        sub->clear();   // (the person's own may have changed since)
        std::vector<std::string> problems;
        for (const auto& view : StarterViews::all(problems)) {
            auto * each = sub->addMenu(QString::fromStdString(view.label).replace('&', "&&"));
            if (!view.layers.empty()) {
                QObject::connect(each->addAction("Map"), &QAction::triggered, parent, [parent, view] { openMap(parent, view, false); });
            }
            for (size_t set = 0; set < view.charts.size(); set++) {
                QObject::connect(each->addAction(QString::fromStdString(view.charts[set].name).replace('&', "&&")), &QAction::triggered, parent, [parent, view, set] { openCharts(parent, view, set, false); });
            }
        }
    });
}

void StarterViewer::openMap(Window * parent, const StarterViews::View& view, bool atPlace) {
    auto map = view;
    if (!map.mapArea.empty()) {
        map.area = map.mapArea;
    }
    MasterMapViewer::openLayers(parent, view.layers, areaOf(map, atPlace));
}

void StarterViewer::openCharts(Window * parent, const StarterViews::View& view, size_t set, bool atPlace) {
    if (set >= view.charts.size()) {
        return;
    }
    auto valid = QDateTime::currentDateTimeUtc();
    if (view.hours > 0) {   // on a 6 hour mark, which every model has
        valid = valid.addSecs(3600LL * view.hours);
        valid.setTime(QTime{valid.time().hour() / 6 * 6, 0});
    } else {
        valid = QDateTime{};
    }
    (new ModelScreen{parent, "NCEP"})->openPanes(view.charts[set].panes, areaOf(view, atPlace), valid);
}

void StarterViewer::editOwn() {
    const auto path = QString::fromStdString(StarterViews::userFile());
    if (!QFile::exists(path)) {
        QDir{}.mkpath(QFileInfo{path}.path());
        QFile file{path};
        if (file.open(QIODevice::WriteOnly)) {
            file.write("# Your own starter views. Take the # off the lines below to try one, save, and press Reload in the \"Start from...\" window.\n"
                       "# A view with the id of one of the program's (winter, severe, quick ...) takes its place.\n"
                       "#\n"
                       "# [mine]\n"
                       "# label = My view\n"
                       "# note = One line shown with it\n"
                       "# area = place 600\n"
                       "# hours = 24\n"
                       "# layers = radar/mrms, obs/airports\n"
                       "# charts = Two charts | GFS1:500_vort_ht, GFS1:precip_type\n");
        }
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}
