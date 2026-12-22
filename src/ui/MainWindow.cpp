// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#include "models/SubhourlyViewer.h"
#include "misc/UtilityForecastPoint.h"
#include "MainWindow.h"
#include "gfs/ChartSelection.h"
#include "models/ModelScreen.h"
#include "gfs/GfsModels.h"
#include "misc/FeedViewer.h"
#include "misc/WeatherStory.h"
#include "misc/OutlookScreen.h"
#include "misc/UtilityOpenMeteoPressure.h"
#include "vis/GoesViewer.h"
#include "objects/WString.h"
#include <QTimer>
#include "ui/UiStandards.h"
#include "severe/SevereHazardMatrixWidget.h"
#include <QApplication>
#include <QGridLayout>
#include <algorithm>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QPalette>
#include <QVBoxLayout>
#include "common/GlobalVariables.h"
#include "mapkit/MasterMapViewer.h"
#include "objects/FutureBytes.h"
#include "objects/FutureText.h"
#include "objects/FutureVoid.h"
#include "objects/PolygonWatch.h"
#include "settings/HomeLayout.h"
#include "ui/CaptionedTile.h"
#include "util/HomeThumbnails.h"
#include <memory>
#include "objects/Route.h"
#include "misc/TextViewerStatic.h"
#include "misc/UsAlerts.h"
#include "spc/SpcMcdWatchMpdViewer.h"
#include "spc/SpcStormReports.h"
#include "settings/Location.h"
#include "util/DownloadImage.h"
#include "util/UtilityIO.h"
#include "util/UtilityList.h"
#include "util/UtilityUI.h"

MainWindow::MainWindow(QWidget * parent)
    : Window{parent}
    , sw{this, box}
    , comboBox{this, Location::listOfNames()}
    , toolbar{this, [this] { reload(); }}
    , cardCurrentConditions{this, currentConditions}
    , sevenDayCollection{this, &boxSevenDay, &sevenDay}
    , cardHazards{this, hazards}
    , hourlyGraph{this}   // Initialize the hourly weather graph widget
    , timer{"DOWNLOAD_TIMER_MAIN_WINDOW"}
    , shortcutClose{{"Q"}, this}
    , shortcutVis{{"C"}, this}  // was QKeySequence("Ctrl+C")
    , shortcutWfoText{{"A"}, this}
    , shortcutHourly{{"H"}, this}
    , shortcutRadar{{"R"}, this}
    , shortcutSevereDash{{"D"}, this}
    , shortcutNcep{{"N"}, this}
    , shortRadarMosaic{{"M"}, this}
    , shortcutNhc{{"O"}, this}
    , shortcutSettings{{"P"}, this}
    , shortcutSwo{{"S"}, this}
    , shortcutNationalImages{{"I"}, this}
    , shortcutSpcMeso{{"Z"}, this}
    , shortcutSpcFire{{"F"}, this}
    , shortcutLightning{{"L"}, this}
    , shortcutReload{{"U"}, this}
    , shortcutRefreshNow{{"F5"}, this}
    , shortcutKeyboard{{"/"}, this}
    , shortcutWpcText{{"T"}, this}
    , shortcutRainfallOutlook{{"G"}, this}
    , shortcutRtma{{"B"}, this}
    , shortcutUsAlerts{{"K"}, this}
{
    fitTimer.setSingleShot(true);
    QObject::connect(&fitTimer, &QTimer::timeout, this, [this] { fitThumbnails(); });
    QFont font{};
    font.setPointSize(UIPreferences::fontSize);
    QApplication::setFont(font);

    watchesByType.insert({Watch, SevereNotice{Watch}});
    watchesByType.insert({Mcd, SevereNotice{Mcd}});
    watchesByType.insert({Mpd, SevereNotice{Mpd}});

    comboBox.setIndex(Location::getCurrentLocation());
    comboBox.connect([this] { locationChange(); });
    Location::comboBox = &comboBox;

    boxSevenDay.setSpacing(0);

    box.addLayout(boxH);
    boxH.addLayout(toolbar);
    boxH.addLayout(boxZones);

    // each large section lives in a holder widget so arrangeColumns can put it in any zone
    severeHolder = new QWidget{this};
    boxSevereDashboard.setEqualRowHeights(true);
    severeHolder->setLayout(boxSevereDashboard.getView());
    imagesHolder = new QWidget{this};
    imagesHolder->setLayout(imageLayout.getView());
    forecastHolder = new QWidget{this};
    forecastHolder->setLayout(forecastLayout.getView());
    {   // the column's width decides whether the graph and the forecast point stand side by side: placed again when it crosses that width
        class Watcher : public QObject {
        public:
            Watcher(QObject * parent, std::function<void()> call) : QObject{parent}, call{std::move(call)} {}
            bool eventFilter(QObject *, QEvent * event) override {
                if (event->type() == QEvent::Resize) {
                    call();
                }
                return false;
            }
            std::function<void()> call;
        };
        auto wasWide = std::make_shared<bool>(false);
        forecastHolder->installEventFilter(new Watcher{forecastHolder, [this, wasWide] {
            if (wideColumn() != *wasWide) {
                *wasWide = wideColumn();
                QTimer::singleShot(0, this, [this] { placeForecastColumn(); });
            }
        }});
    }
    textHolder = new QWidget{this};
    textHolder->setLayout(rightMostLayout.getView());

    forecastLayout.addWidget(comboBox);
    forecastLayout.addLayout(boxCc);
    boxCc.addLayout(cardCurrentConditions);
    forecastLayout.addLayout(boxHazards);
    // the hourly graph sits above the long day list, where it is seen (H shows / hides it). It takes the width of its column (to 1600 px) instead of its smallest size, so a wide window (a maximized 2560 px
    // screen) has no empty space beside it; its plot is drawn to whatever width it has
    hourlyGraph.setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    hourlyGraph.setMaximumWidth(1600);
    boxHourlyGraph.addWidget(hourlyGraph, 0, Qt::Alignment{});
    forecastLayout.addLayout(boxSevenDay);
    forecastLayout.addLayout(boxHourlyGraph);
    forecastPointCard = new CardForecastPoint{this};
    forecastPointCard->onOpen = [this] {
        if (pointData && pointData->ok) {
            new ForecastPointViewer{this, pointData};
        }
    };
    boxForecastPoint.addWidgetReal(forecastPointCard, 1, Qt::Alignment{});
    forecastLayout.addLayout(boxForecastPoint);
    forecastLayout.addStretch();

    addWidgets();   // also places the columns right of the toolbar, in the user's order

    reload();

    sw.enableMiddleDrag();
    shortcutClose.connect([this] { close(); });
    shortcutVis.connect([this] { Route::vis(this); });
    shortcutWfoText.connect([this] { toolbar.launchWfoText(); });
    shortcutHourly.connect([this] { showHourlyGraph(); });   // Show/hide hourly graph
    shortcutRadar.connect([this] { MasterMapViewer::openRadar(this); });
    shortcutSevereDash.connect([this] { toolbar.launchSevereDashboard(); });
    shortcutNcep.connect([this] { toolbar.launchModelViewerGeneric("NCEP"); });
    shortRadarMosaic.connect([this] { toolbar.launchRadarMosaicViewer(); });
    shortcutNhc.connect([this] { toolbar.launchNhc(); });
    shortcutSettings.connect([this] { toolbar.launchSettings(); });
    shortcutSwo.connect([this] { toolbar.launchSpcSwoSummary(); });
    shortcutNationalImages.connect([this] { toolbar.launchNationalImages(); });
    shortcutSpcMeso.connect([this] { toolbar.launchSpcMeso(); });
    shortcutSpcFire.connect([this] { toolbar.launchSpcFireWeatherOutlookSummary(); });
    shortcutLightning.connect([this] { Route::lightning(this); });
    shortcutReload.connect([this] { toolbar.autoUpdate.toggleAutoUpdate(); });
    shortcutRefreshNow.connect([this] { reload(); });
    shortcutKeyboard.connect([this] { new TextViewerStatic{this, GlobalVariables::mainScreenShortcuts, "Shortcuts", 700, 600}; });
    shortcutWpcText.connect([this] { toolbar.launchNationalText(); });
    shortcutRainfallOutlook.connect([this] { toolbar.launchRainfallOutlookSummary(); });
    shortcutRtma.connect([this] { toolbar.launchRtma(); });
    shortcutUsAlerts.connect([this] { toolbar.launchUsAlerts(); });
}

// bool MainWindow::event(QEvent * event) {
//     switch (event->type()) {
//         case QEvent::WindowActivate:
//             qDebug() << "Widget gained focus";
//             reload();
//             break;
//         case QEvent::WindowDeactivate:
//             break;
//     };
//     return QMainWindow::event(event);
// }

void MainWindow::reload() {
    // if (timer.isRefreshNeeded()) {
        toolbar.autoUpdate.syncWithSettings();   // the settings may have changed the interval or the automatic refresh itself
        setTitle("wX " + toolbar.autoUpdate.titleAdd);
        configChangeCheck();

        new FutureVoid{this, [this] { getCc(); }, [this] { updateCc(); }};
        new FutureVoid{this, [this] { getHazards(); }, [this] { updateHazards(); }};
        new FutureVoid{this, [this] { get7day(); }, [this] { update7day(); }};
        new FutureVoid{this, [this] { getHourlyGraphData(); }, [this] { updateHourlyGraph(); }};
        if (UIPreferences::forecastPoint) {
            const auto where = Location::getLatLonCurrent();
            auto fetched = std::make_shared<UtilityForecastPoint::Data>();
            new FutureVoid{this, [where, fetched] { *fetched = UtilityForecastPoint::fetch(where.lat(), where.lon()); }, [this, fetched] {
                               pointData = fetched;
                               forecastPointCard->setData(fetched);
                               placeForecastColumn();   // (beside the graph when the column is wide enough and the card has something to show)
                           }};
        } else {
            forecastPointCard->setVisible(false);
        }

        for (const auto& item : UIPreferences::homeScreenItemsText) {
            if (item.isEnabled()) {
                const auto t = item.getPrefToken();
                new FutureText{this, item.getPrefToken(), [this, t] (const auto& s) { textWidgets.at(t).setText(s); }};
            }
        }
        const auto generation = ++stageGeneration;
        if (UIPreferences::mainScreenSevereDashboard) {
            new FutureVoid{this, [this] { downloadWatch(); }, [this, generation] {
                               updateWatch();
                               startStage(generation, 1);
                           }};
            QTimer::singleShot(25000, this, [this, generation] { startStage(generation, 1); });   // (a dashboard that does not come must not hold the pictures back)
        } else {
            boxSevereDashboard.removeChildren();
            startStage(generation, 1);
        }
    // }
}

namespace {
    // 1 the pictures that are a download, 2 MRMS, 3 the model charts, 4 the Nice weather day
    int stageOf(const string& token) {
        if (token.compare(0, 5, "MRMS_") == 0) {
            return 2;
        }
        if (token == "NICE_DAY1") {
            return 4;
        }
        if (token == "RTMA_AREA" || token == "RTMA_SECOND" || token == "GRIB_LATEST" || token == "CFS_30DAY" || token.compare(0, 8, "WPC_PPP_") == 0 || token.compare(0, 7, "VORTEX_") == 0) {
            return 3;
        }
        return 1;
    }
}

void MainWindow::startStage(unsigned generation, int stage) {
    static int started = 0;   // (per generation: the stage the pictures are at; the dashboard's callback and its timer both call, the second is ignored)
    static unsigned startedGeneration = 0;
    if (generation != stageGeneration) {
        return;   // the screen was reloaded meanwhile: this chain is the old one
    }
    if (startedGeneration != generation) {
        startedGeneration = generation;
        started = 0;
    }
    if (stage <= started) {
        return;
    }
    started = stage;
    for (; stage <= 4; stage++) {
        started = stage;
        std::vector<string> tokens;
        for (const auto& token : UIPreferences::homeScreenImageOrder.getTokens()) {   // the order of the home screen: the person's own
            for (const auto& item : UIPreferences::homeScreenItemsImage) {
                if (item.getPrefToken() == token && item.isEnabled() && stageOf(token) == stage) {
                    tokens.push_back(token);
                }
            }
        }
        if (tokens.empty()) {
            continue;
        }
        const auto waiting = std::make_shared<int>(static_cast<int>(tokens.size()));
        const auto advance = [this, generation, stage, waiting] {
            if (--*waiting == 0) {
                startStage(generation, stage + 1);
            }
        };
        for (const auto& token : tokens) {
            loadThumbnail(token, advance);
        }
        QTimer::singleShot(25000, this, [this, generation, stage] { startStage(generation, stage + 1); });   // (a stage that is slow does not hold the next one for more than that)
        return;
    }
}

void MainWindow::loadThumbnail(const string& token, std::function<void()> done) {
    if (const auto kept = HomeThumbnails::keptPicture(token); !kept.isEmpty()) {   // the picture of last time at once; the newest replaces it when drawn
        const auto found = imageWidgets.find(token);
        if (found != imageWidgets.end() && imageBytes.find(token) == imageBytes.end()) {
            const auto * entry = HomeThumbnails::find(token);
            imageBytes[token] = kept;
            found->second.setToWidth(kept, thumbnailSize(), entry != nullptr && entry->white);
        }
    }
    const auto bytes = std::make_shared<QByteArray>();
    new FutureVoid{this,
        [token, bytes] { *bytes = HomeThumbnails::fetch(token); },
        [this, token, bytes, done] {
            if (done) {
                done();
            }
            const auto found = imageWidgets.find(token);   // the layout may have been rebuilt meanwhile
            const auto * entry = HomeThumbnails::find(token);
            if (found != imageWidgets.end() && !bytes->isEmpty()) {
                imageBytes[token] = *bytes;
                found->second.setToWidth(*bytes, thumbnailSize(), entry != nullptr && entry->white);
            }
        }};
}

void MainWindow::downloadWatch() {
    bytesList.clear();
    urls.clear();
    captionsList.clear();
    urls.push_back(DownloadImage::byProduct("USWARN"));
    captionsList.push_back("Warnings");
    urls.push_back(DownloadImage::byProduct("STRPT"));
    captionsList.push_back("Storm reports");
    for (auto type : {Watch, Mcd, Mpd}) {
        PolygonWatch::byType[type]->download();
        watchesByType.at(type).getBitmaps();
        addAll(urls, watchesByType.at(type).urls);
        for ([[maybe_unused]] const auto& url : watchesByType.at(type).urls) {
            captionsList.push_back(type == Watch ? "Watch" : type == Mcd ? "Meso discussion" : "Precip discussion");
        }
    }
    for (auto index : range(urls.size())) {
        bytesList.push_back(UtilityIO::downloadAsByteArray(urls[index]));
    }
}

void MainWindow::updateWatch() {
    boxSevereDashboard.removeChildren();
    images.clear();
    {   // the Day 1-8 hazard outlooks (the highest of each in the country) first in the row, as tall as the pictures beside it
        auto * matrix = new SevereHazardMatrixWidget{this};
        hazardMatrix = matrix;
        matrix->fitToHeight(UiStandards::thumbnailImage, false);
        matrix->reload();
        auto * tile = CaptionedTile::make(this, matrix, UIPreferences::homeCaptions ? "Hazard outlooks (US highest)" : QString{}, "SPC tornado, wind, hail and any-severe outlooks (days 1-8) and WPC excessive rainfall, snow and ice outlooks: the highest level of each anywhere in the country. Hover a cell for the details. Darker gray: not issued for that day.", matrix->width(), false, matrix->width());
        boxSevereDashboard.addWidgetReal(tile);
        QTimer::singleShot(0, this, [this] { fitHazardMatrix(); });
    }
    for (auto index : range(urls.size())) {
        images.emplace_back(this);
        images.back().imageSize = UiStandards::thumbnailImage;
        images.back().setBytes(bytesList[index]);
        images.back().connect([this, index] { launch(index); });
        const auto caption = UIPreferences::homeCaptions && index < captionsList.size() ? QString::fromStdString(captionsList[index]) : QString{};
        boxSevereDashboard.addWidgetReal(CaptionedTile::make(this, images.back().getView(), caption, caption, UiStandards::thumbnailImage));
    }
}

// the labels in the cells when the zone is wide enough for the wider matrix and still some tiles beside it (the whole row on one line); the fill alone otherwise
void MainWindow::fitHazardMatrix() {
    if (hazardMatrix.isNull() || severeHolder == nullptr) {
        return;
    }
    const bool wide = severeHolder->width() >= 530 + 3 * UiStandards::thumbnailImage + 40;
    if (wide == hazardMatrix->showsText()) {
        return;
    }
    hazardMatrix->fitToHeight(UiStandards::thumbnailImage, wide);
    if (auto * tile = hazardMatrix->parentWidget()) {
        tile->setFixedWidth(hazardMatrix->width());
        tile->updateGeometry();
    }
}

void MainWindow::resizeEventCustom() {
    QTimer::singleShot(0, this, [this] { fitHazardMatrix(); });
    fitTimer.start(250);   // the thumbnails follow once the window has stopped changing
}

// The thumbnails as wide as lets whole ones fill each row of their zone: as many across as fit at the set size, each stretched to share the row (at most half as wide again; beyond that
// another one fits), so a window that grows or shrinks changes the count and the size in step and no row ends in a gap.
void MainWindow::fitThumbnails() {
    if (Utility::readPref("FIT_THUMBNAILS", "true").compare(0, 1, "t") != 0 || imageTiles.empty()) {
        if (fitSize != 0) {
            fitSize = 0;
        }
        return;
    }
    const auto * flow = imageLayout.getView();
    const int width = flow->geometry().width() - flow->contentsMargins().left() - flow->contentsMargins().right();
    const int gap = UIPreferences::boxPadding;
    const int least = UIPreferences::mainScreenImageSize;
    if (width < least) {
        return;
    }
    const int across = std::max(1, (width + gap) / (least + gap));
    const int size = std::clamp((width - (across - 1) * gap) / across, least, least * 3 / 2);
    if (size == fitSize) {
        return;
    }
    fitSize = size;
    for (auto& [token, tile] : imageTiles) {
        tile->setFixedWidth(size);
        if (auto * label = tile->findChild<QLabel *>("caption")) {
            label->setMaximumWidth(size);
            label->setMinimumHeight(label->heightForWidth(size));
        }
        const auto bytes = imageBytes.find(token);
        const auto image = imageWidgets.find(token);
        if (bytes != imageBytes.end() && image != imageWidgets.end() && !bytes->second.isEmpty()) {
            const auto * entry = HomeThumbnails::find(token);
            image->second.setToWidth(bytes->second, size, entry != nullptr && entry->white);
        }
    }
}

bool MainWindow::launch(int indexFinal) {
    if (indexFinal == 0) {
        new UsAlerts{this};
    } else if (indexFinal == 1) {
        new SpcStormReports{this, "today"};
    } else if (indexFinal > 1) {
        new SpcMcdWatchMpdViewer{this, urls[indexFinal]};
    }
    return true;
}

void MainWindow::configChangeCheck() {
    if (tokenString != computeTokenString() || UIPreferences::mainScreenImageSize != imageSize) {
        addWidgets();
    }
    toolbar.refresh();
}

void MainWindow::locationChange() {
    auto index = comboBox.getIndex();
    Location::setCurrentLocation(index);
    reload();
}

void MainWindow::updateCc() {
    cardCurrentConditions.update(currentConditions);
}

void MainWindow::update7day() {
    sevenDayCollection.update();
}

void MainWindow::updateHazards() {
    cardHazards.removeLabels();
    cardHazards = CardHazards{this, hazards};
    boxHazards.addLayout(cardHazards);
}

void MainWindow::getCc() {
    currentConditions.process(Location::getLatLonCurrent(), 0);
    currentConditions.timeCheck();
}

void MainWindow::get7day() {
    sevenDay.process(Location::getLatLonCurrent());
}

void MainWindow::getHazards() {
    hazards.process(Location::getLatLonCurrent());
}

void MainWindow::addWidgets() {
    placeForecastColumn();
    imageLayout.removeChildren();
    imageLayout.setEqualRowHeights(true);   // the captions of a row line up along its bottom
    rightMostLayout.removeChildren();
    imageWidgets.clear();
    imageTiles.clear();
    imageBytes.clear();
    fitSize = 0;
    textWidgets.clear();
    boxSevereDashboard.removeChildren();
    //
    // image setup
    //
    for (const auto& token : UIPreferences::homeScreenImageOrder.getTokens()) {
        for (const auto& item : UIPreferences::homeScreenItemsImage) {
            if (item.getPrefToken() == token && item.isEnabled()) {
                imageWidgets.insert({token, Image{this}});
                imageWidgets.at(token).connect([this, token] { launchImageScreen(token); });
                // the picture over its short caption (when captions are on); the longer description is the tooltip either way
                const auto caption = UIPreferences::homeCaptions ? QString::fromStdString(HomeThumbnails::caption(token)) : QString{};
                auto * tile = CaptionedTile::make(this, imageWidgets.at(token).getView(), caption,
                                                  QString::fromStdString(HomeThumbnails::tip(token)), UIPreferences::mainScreenImageSize, true, UIPreferences::mainScreenImageSize);   // a long caption ("Temperature now: your area") wraps inside the tile instead of running past it
                if (token == "RTMA_SECOND" && Utility::readPref("RTMA_SECOND_BUTTON", "true").compare(0, 1, "t") == 0) {   // one button picks which RTMA product this tile shows (it can be turned off in Settings, which then holds the choice)
                    auto * pick = new QPushButton{"Set product...", tile};
                    pick->setToolTip("Choose which RTMA product this picture shows: dew point, wind gust, visibility, cloud cover or temperature (also in Settings)");
                    tile->layout()->addWidget(pick);
                    QObject::connect(pick, &QPushButton::clicked, this, [this, pick, tile] {
                        QMenu menu{pick};
                        const auto current = HomeThumbnails::rtmaSecondChart();
                        for (const auto& value : HomeThumbnails::rtmaValues()) {
                            auto * action = menu.addAction(QString::fromStdString(value.label));
                            action->setCheckable(true);
                            action->setChecked(value.chart == current);
                            action->setData(QString::fromStdString(value.chart));
                        }
                        if (const auto * chosen = menu.exec(pick->mapToGlobal(QPoint{0, pick->height()})); chosen != nullptr) {
                            Utility::writePref("RTMA_SECOND_CHART", chosen->data().toString().toStdString());
                            if (auto * label = tile->findChild<QLabel *>("caption")) {
                                label->setText(QString::fromStdString(HomeThumbnails::caption("RTMA_SECOND")));
                            }
                            loadThumbnail("RTMA_SECOND");
                        }
                    });
                }
                imageTiles[token] = tile;
                imageLayout.addWidgetReal(tile);
            }
        }
    }
    imageSize = UIPreferences::mainScreenImageSize;
    imageLayout.addStretch();
    fitTimer.start(250);   // fitted to the rows once the layout has its width
    //
    // Textual right sidebar (hourly)
    //
    for (const auto& token : UIPreferences::homeScreenTextOrder.getTokens()) {
        for (const auto& item : UIPreferences::homeScreenItemsText) {
            if (item.getPrefToken() == token && item.isEnabled()) {
                textWidgets.insert({token, Text{this}});
                textWidgets.at(token).setFixedWidth();
                rightMostLayout.addWidget(textWidgets.at(token));
            }
        }
    }
    rightMostLayout.addStretch();
    tokenString = computeTokenString();
    arrangeColumns();
}

// (re)builds the zone grid right of the toolbar from the template and assignments saved by HomeLayout (Settings >
// Home Screen Order): each zone stacks its sections top to bottom. The section holders are moved, not rebuilt, so
// their contents are kept.
void MainWindow::arrangeColumns() {
    const auto holderFor = [this] (const string& section) -> QWidget * {
        if (section == HomeLayout::sectionSevere) {
            return severeHolder;
        }
        if (section == HomeLayout::sectionImages) {
            return imagesHolder;
        }
        if (section == HomeLayout::sectionForecast) {
            return forecastHolder;
        }
        return textHolder;
    };
    for (const auto& section : HomeLayout::sections()) {
        holderFor(section)->setParent(this);   // out of the old grid before it is deleted
    }
    if (zonesWidget != nullptr) {
        boxZones.getView()->removeWidget(zonesWidget);
        delete zonesWidget;
    }
    zonesWidget = new QWidget{this};
    auto * grid = new QGridLayout{zonesWidget};
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(UIPreferences::boxPadding * 4);
    const auto& layoutTemplate = HomeLayout::templates()[HomeLayout::templateIndex()];
    for (size_t column = 0; column < layoutTemplate.columnStretch.size(); column += 1) {
        grid->setColumnStretch(static_cast<int>(column), layoutTemplate.columnStretch[column]);
    }
    grid->setRowStretch(layoutTemplate.rows, 1);   // free height goes below the zones, not between them
    for (size_t zone = 0; zone < layoutTemplate.zones.size(); zone += 1) {
        const auto& place = layoutTemplate.zones[zone];
        auto * zoneWidget = new QWidget{zonesWidget};
        auto * stack = new QVBoxLayout{zoneWidget};
        stack->setContentsMargins(0, 0, 0, 0);
        stack->setSpacing(UIPreferences::boxPadding * 4);
        for (const auto& section : HomeLayout::sectionsIn(static_cast<int>(zone))) {
            stack->addWidget(holderFor(section), 0, Qt::AlignTop);
            holderFor(section)->show();
        }
        stack->addStretch();
        grid->addWidget(zoneWidget, place.row, place.col, place.rowSpan, place.colSpan, Qt::AlignTop);
    }
    boxZones.addWidgetReal(zonesWidget, 0, Qt::AlignTop);   // the whole width of the window, shared by the template's columns (a zone of thumbnails then wraps to its share, not to one picture)
}

string MainWindow::computeTokenString() {
    string tokenString;
    tokenString += string{UIPreferences::hourlyGraph ? "graph," : ""} + (UIPreferences::forecastPoint ? "point," : "") + WString::join(UIPreferences::homeScreenForecastOrder.getTokens(), ",") + ",";
    tokenString += HomeLayout::signature() + (UIPreferences::homeCaptions ? ",captions," : ",") + Utility::readPref("RTMA_SECOND_CHART", "") + Utility::readPref("RTMA_SECOND_BUTTON", "true") + Utility::readPref("FIT_THUMBNAILS", "true") + ",";   // the RTMA picture's product and its button are part of the layout
    for (const auto& token : UIPreferences::homeScreenImageOrder.getTokens()) {
        for (const auto& item : UIPreferences::homeScreenItemsImage) {
            if (item.getPrefToken() == token && item.isEnabled()) {
                tokenString += token + ",";
            }
        }
    }
    for (const auto& token : UIPreferences::homeScreenTextOrder.getTokens()) {
        for (const auto& item : UIPreferences::homeScreenItemsText) {
            if (item.getPrefToken() == token && item.isEnabled()) {
                tokenString += token + ",";
            }
        }
    }
    return tokenString;
}

void MainWindow::launchImageScreen(const string& token) {
    if (token == "VISIBLE_SATELLITE") {
        auto * viewer = new GoesViewer{this, ""};   // from the thumbnail: the picture at 1200 pixels (or the size of the sector nearest it), not the thumbnail's size
        viewer->preferWidth(1200);
    } else if (token == "RADAR_MOSAIC") {
        toolbar.launchRadarMosaicViewer();
    } else if (token == "ANALYSIS_RADAR_AND_WARNINGS") {
        toolbar.launchNationalImages();
    } else if (token == "USWARN") {
        toolbar.launchUsAlerts();
    } else if (token == "RTMA_TEMP") {
        toolbar.launchRtma();
    } else if (token == "SPC_SOUNDING") {
        Route::spcSoundingBySector(this, "");   // the native sounding viewer, at the nearest site
    } else if (token == "SPC_MESO_MSLP") {
        toolbar.launchSpcMeso("pmsl");
    } else if (token == "SPC_MESO_500MB") {
        toolbar.launchSpcMeso("500mb");
    } else if (token == "CFS_30DAY") {
        ChartSelection chosen;
        chosen.model = "CFS30";
        chosen.param = "cfs30_t2m_precip";
        chosen.sector = "CONUS";
        toolbar.launchModelViewer()->applySelection(chosen);   // the Model Viewer on the CFS 30 day chart
    } else if (token == "AIRNOW") {
        auto * map = new MasterMapViewer{this};   // the master map on the AirNow layer, over the country, live (the time bar has the forecast days)
        map->openAt(QDateTime::currentDateTimeUtc(), 38.0, -96.0, 2500.0, {"air/airnow"}, true);
    } else if (token == "WX_STORY") {
        new WeatherStoryViewer{this};   // the office's stories: a preview of each, the text, and the buttons for its page and its packet
    } else if (token == "IEM_FEATURE") {
        new FeedViewer{this, FeedViewer::iem()};   // the feed: the notes of the last weeks, with the links to the site that makes them
    } else if (token == "NICE_DAY1") {
        OutlookScreen::open(this, OutlookNav::NiceDay, 0);   // the outlook window's page of the nice weather outlook, on day 1
    } else if (token.compare(0, 8, "WPC_PPP_") == 0) {
        ChartSelection chosen;
        chosen.model = "WPC-PPP";
        chosen.param = "ppp_" + token.substr(8) + "h_median";
        chosen.sector = "CONUS";
        toolbar.launchModelViewer()->applySelection(chosen);   // the Model Viewer on the portal's median chart of that period
    } else if (token == "VORTEX_10MB" || token == "VORTEX_THETA") {
        // the master map with the same chart of the GFS, over the pole (the polar area); its Export has the history and the section of the vortex
        MasterMapViewer::openModels(this, "GFS", token == "VORTEX_10MB" ? "10_wnd_ht" : "850K_pv", "NPOLE");
    } else if (token == "RTMA_SECOND" || token == "RTMA_AREA") {
        // the 15 minute viewer on the chart of the picture, in the area last used: the last hour of Rapid Update analyses (the hourly RTMA / URMA loop is the Model Viewer's Range button)
        SubhourlyViewer::openLatestAnalysis(this, token == "RTMA_AREA" ? string{"2m_temp_10m_wnd"} : HomeThumbnails::rtmaSecondChart());
    } else if (token == "GRIB_LATEST") {
        if (const auto last = Utility::readPref("MODEL_LAST_FORECAST", ""); !GfsModels::isForecast(Utility::readPref("NCEP", "RRFS")) && GfsModels::isForecast(last)) {   // the picture shows the last forecast model, not the analysis on the screen
            Utility::writePref("NCEP", last);
            Utility::writePref("MODELNCEPPARAMLASTUSED", Utility::readPref("MODEL_LAST_FORECAST_PARAM", "500_wnd_ht"));
            Utility::writePref("MODELNCEPSECTORLASTUSED", Utility::readPref("MODEL_LAST_FORECAST_SECTOR", "CONUS"));
        }
        toolbar.launchModelViewer();   // the Model Viewer opens on the model, chart and area the thumbnail shows (the same saved choices)
    } else if (const auto * entry = HomeThumbnails::find(token); entry != nullptr && !entry->routeId.empty()) {
        toolbar.launchRoute(entry->routeId);   // any other thumbnail opens its own tool
    }
}

// the seven day forecast, the hourly graph and the forecast point, in the order of Settings > Home Screen Order (the graph and the point may be switched off)
// wide enough for the hourly graph and the forecast point side by side: the graph's smallest width and the card's, with the room between them
bool MainWindow::wideColumn() const {
    return forecastHolder != nullptr && forecastHolder->width() >= 1180;
}

void MainWindow::placeForecastColumn() {
    auto * column = forecastLayout.getView();
    column->removeItem(boxSevenDay.getView());
    column->removeItem(boxHourlyGraph.getView());
    column->removeItem(boxForecastPoint.getView());
    if (graphPoint != nullptr) {
        column->removeItem(graphPoint);
        if (sideBySide) {   // back to each in its own box
            graphPoint->removeWidget(&hourlyGraph);
            graphPoint->removeWidget(forecastPointCard);
            boxHourlyGraph.addWidget(hourlyGraph, 0, Qt::Alignment{});
            boxForecastPoint.addWidgetReal(forecastPointCard, 1, Qt::Alignment{});
        }
    }
    sideBySide = false;
    const auto tokens = UIPreferences::homeScreenForecastOrder.getTokens();
    const auto graphAt = std::find(tokens.begin(), tokens.end(), "HOURLY_GRAPH"), pointAt = std::find(tokens.begin(), tokens.end(), "HOME_FORECAST_POINT");
    // where the column has the room (a maximized wide screen) the card goes beside the graph, in the gap the graph would leave: the pair stands where the first of the two is in the order
    const bool pair = UIPreferences::hourlyGraph && forecastPointCard->shown() && graphAt != tokens.end() && pointAt != tokens.end() && wideColumn();
    int at = column->indexOf(boxHazards.getView()) + 1;
    for (const auto& token : tokens) {
        if (token == "HOME_SEVEN_DAY") {
            column->insertLayout(at++, boxSevenDay.getView());
        } else if (pair && (token == "HOURLY_GRAPH" || token == "HOME_FORECAST_POINT")) {
            if (!sideBySide) {   // (the first of the two places the pair)
                if (graphPoint == nullptr) {
                    graphPoint = new QBoxLayout{QBoxLayout::LeftToRight};
                    graphPoint->setContentsMargins(0, 0, 0, 0);
                }
                boxHourlyGraph.getView()->removeWidget(&hourlyGraph);
                boxForecastPoint.getView()->removeWidget(forecastPointCard);
                const bool graphFirst = graphAt < pointAt;
                graphPoint->addWidget(graphFirst ? static_cast<QWidget *>(&hourlyGraph) : forecastPointCard, 1, Qt::AlignTop);
                graphPoint->addWidget(graphFirst ? forecastPointCard : static_cast<QWidget *>(&hourlyGraph), 1, Qt::AlignTop);
                column->insertLayout(at++, graphPoint);
                sideBySide = true;
            }
        } else if (token == "HOURLY_GRAPH") {
            column->insertLayout(at++, boxHourlyGraph.getView());
        } else if (token == "HOME_FORECAST_POINT") {
            column->insertLayout(at++, boxForecastPoint.getView());
        }
    }
    hourlyGraph.setVisible(UIPreferences::hourlyGraph);
    forecastPointCard->setAllowed(UIPreferences::forecastPoint);
}

void MainWindow::getHourlyGraphData() {
    hourlyGraphJson = UtilityHourly::getGraphJson(Location::getCurrentLocation());
    hourlyPressureJson.clear();
    if (Utility::readPref("HOURLY_GRAPH_PRESSURE", "true").compare(0, 1, "t") == 0) {   // the sea level pressure at the point, from Open-Meteo (the NWS forecast has none)
        const auto point = Location::getLatLon(Location::getCurrentLocation());
        hourlyPressureJson = UtilityOpenMeteoPressure::get(point.lat(), point.lon());
    }
    hourlyCloud.clear();
    hourlyRain.clear();
    if (Utility::readPref("HOURLY_GRAPH_CLOUD_RAIN", "true").compare(0, 1, "t") == 0) {   // the NWS gridded forecast's sky cover and rain amount at the point
        const auto point = Location::getLatLon(Location::getCurrentLocation());
        const auto grid = UtilityForecastPoint::fetch(point.lat(), point.lon(), false, true);
        for (const auto& [key, target] : {std::pair<const char *, std::vector<std::pair<long long, double>> *>{"skyCover", &hourlyCloud}, {"quantitativePrecipitation", &hourlyRain}}) {
            if (const auto found = grid.hourly.find(key); found != grid.hourly.end()) {
                for (const auto& [t, v] : found->second) {
                    target->emplace_back(t, v);
                }
            }
        }
    }
}

void MainWindow::updateHourlyGraph() {
    UtilityHourly::fillGraph(hourlyGraphJson, Location::getCurrentLocation(), &hourlyGraph);
    hourlyGraph.setPressure(UtilityOpenMeteoPressure::parse(hourlyPressureJson));
    hourlyGraph.setCloudAndRain(hourlyCloud, hourlyRain);
}

void MainWindow::showHourlyGraph() {
    hourlyGraph.setVisible(!hourlyGraph.isVisible());
}
