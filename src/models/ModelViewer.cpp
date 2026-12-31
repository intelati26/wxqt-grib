// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#include "ModelViewer.h"
#include "models/AnalysisLoop.h"
#include "models/ChartPickers.h"
#include "models/ChartResolution.h"
#include "models/PaneGrid.h"
#include "models/SubhourlyViewer.h"
#include "objects/AnimationRenderer.h"
#include "spcrefs/SpcRefsLoader.h"
#include "ui/AppMode.h"
#include "ui/MoreMenu.h"
#include "ui/ActivityLabel.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QTimeZone>
#include <QFile>
#include <QImage>
#include <QInputDialog>
#include <QPainter>
#include <QDateTime>
#include <QRegularExpression>
#include <QTimer>
#include <QMenu>
#include <QWidgetAction>
#include <QMessageBox>
#include "misc/ImageViewer.h"
#include "objects/UtilityAnimationExport.h"
#include "objects/NetManager.h"
#include <QDateTimeEdit>
#include <QSplitter>
#include <QPushButton>
#include "models/CamsViewer.h"
#include "models/MrmsVerifyViewer.h"
#include "mapkit/MasterMapViewer.h"
#include "models/ChartBuilder.h"
#include "models/ModelBar.h"
#include "tropical/CiraStorm.h"
#include <algorithm>
#include <map>
#include <memory>
#include "gfs/GfsData.h"
#include "gfs/GfsModels.h"
#include "gfs/ChartHours.h"
#include "hurricane/HafsIntensity.h"
#include "gfs/GfsRender.h"
#include "gfs/RunSchedule.h"
#include "settings/Location.h"
#include "models/ObjectModelGet.h"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QComboBox>
#include <QLabel>
#include <QVBoxLayout>
#include "models/PaletteEditor.h"
#include "settings/SettingsMain.h"
#include "settings/UIPreferences.h"
#include "models/PaletteStore.h"
#include "models/RefsPointGraph.h"
#include "models/UtilityModels.h"
#include "objects/FutureBytes.h"
#include "objects/FutureVoid.h"
#include "gfs/GfsChart.h"
#include "cfs/CfsPlumeViewer.h"
#include "history/HistoryCursor.h"
#include "models/HodographGlyph.h"
#include "models/SoundingViewer.h"
#include "objects/NetManager.h"
#include "sounding/UtilityBufkit.h"
#include "util/NetPriority.h"
#include "objects/WString.h"
#include "util/Utility.h"
#include "util/UtilityList.h"
#include "util/UtilityString.h"
#include "ui/UiStandards.h"
#include "views/StarterViewer.h"

namespace {
// a chart drawn for the screen's frames: the picture packed (PackedPicture), no PNG made (the renderer stops at the picture). An early hand-off of the picture, if the variant has one, still comes.
PackedPicture drawFrame(GfsRender::Session& session, const string& model, const string& param, const string& sector, const string& cycle, int hour, const std::vector<string>& overlays, string& error,
                        GfsChart::Probe * probe, GfsRender::Variant variant) {
    QImage picture;
    const auto early = variant.imageReady;
    variant.imageReady = [&picture, early] (const QImage& drawn) {
        picture = drawn;
        if (early) {
            early(drawn);
        }
    };
    variant.imageOnly = true;
    if (GfsRender::png(session, model, param, sector, cycle, hour, overlays, error, probe, variant).isEmpty() || picture.isNull()) {
        return {};
    }
    return PackedPicture::pack(picture);
}
}  // namespace

namespace {
    // calls back when a caption's width changes (its text wraps differently)
    class WidthWatcher : public QObject {
    public:
        WidthWatcher(QObject * parent, std::function<void()> changed) : QObject{parent}, changed{std::move(changed)} {}
        bool eventFilter(QObject *, QEvent * event) override {
            if (event->type() == QEvent::Resize && static_cast<QResizeEvent *>(event)->size().width() != static_cast<QResizeEvent *>(event)->oldSize().width()) {
                QTimer::singleShot(0, this, changed);
            }
            return false;
        }
    private:
        std::function<void()> changed;
    };
}

namespace {
    std::string sectorLabel(const std::string& id);   // defined with the sector picker below
}

ModelViewer::ModelViewer(Window * parent, const string& modelType)
    : Window{(GfsChart::refreshUserCharts(), parent)}   // (the person's own chart files read again first when they changed: a new one is in the lists below without a restart)
    , mainPane{new CompareTile{this}}
    , image{*mainPane->image}
    , objectModel{modelType}
    , comboboxRun{this}
    , comboboxModel{this, objectModel.models}
    , comboboxSector{this, objectModel.sectors}
    , comboboxProduct{this, objectModel.paramLabels}
    , comboboxTime{this, objectModel.times}
    , backForward{this, [this] { moveBack(); }, [this] { moveForward(); }}
    , hover{mainPane->hover}
    , buttonProducts{this, None, "Charts..."}
    , buttonChecks{this, None, "Checks..."}
    , comboPreload{this, {"Preload: the neighbouring hours", "Preload: off", "Preload: automatic", "Preload: next 12 hours", "Preload: next 24 hours", "Preload: the whole run"}}
    , comboCompare{this, ModelBar::changeLabels(true)}
    , comboTiles{this, {"One chart", "Two charts (1 x 2)", "Three charts (1 x 3)", "Four charts (2 x 2)"}}
    , comboTilesShow{this, {"Compare: charts", "Compare: models (same hour)", "Compare: runs", "Compare: members", "Compare: models (same valid time)", "Compare: ensemble parts", "Compare: ENS-ALL, REFS, PPP vs deterministic", "Compare: seasonal models (same dates)", "Compare: difference from the main model (same valid time)"}}
    , comboMember{this, {"Ensemble mean"}}
    , soundingPick{this, [this] { return shownProbe ? shownProbe->validUtc : QDateTime{}; }, "Model screen"}
    , buttonSector{this, None, "Area..."}
    , buttonModel{this, None, "Model..."}
{
    comboboxModel.setIndexByValue(objectModel.model);
    comboboxModel.connect([this] { changeModelCb(); });
    comboboxRun.connect([this] { changeRunCb(); });

    comboboxSector.setIndexByValue(objectModel.sector);
    comboboxSector.connect([this] { changeSectorCb(); });

    comboboxProduct.setIndexByValue(objectModel.param);
    comboboxProduct.connect([this] { changeProductCb(); });

    comboboxTime.connect([this] { changeTimeCb(); });

    boxH.addWidget(comboboxModel);
    boxH.addWidget(buttonModel);
    buttonModel.connect([this] { showModelPicker(); });
    boxH.addWidget(comboboxRun);
    {   // any time of the past: its date and clock (UTC) open the run at or before it, at the hour that lands on it
        auto * holder = new QWidget{this};
        auto * row = new QHBoxLayout{holder};
        row->setContentsMargins(0, 0, 0, 0);
        timePick = new QDateTimeEdit{QDateTime::currentDateTimeUtc(), holder};
        timePick->setDisplayFormat("yyyy-MM-dd HH:mm 'Z'");
        timePick->setTimeZone(QTimeZone::utc());
        timePick->setCalendarPopup(true);
        timePick->setToolTip("A day and time (UTC): Go opens the run at or before it, at the hour that is that time. The other open history screens follow");
        auto * go = UiStandards::button(holder, "Go");
        go->setFixedWidth(40);
        pickKind = UiStandards::combo(holder);
        pickKind->addItem("valid time", 0);
        pickKind->addItem("run time", 1);
        pickKind->setToolTip("Valid time: the run at or before the time, at the hour that is that time. Run time: the run (cycle) at or before the time, at its first hour, to step through from there");
        row->addWidget(pickKind);
        row->addWidget(timePick);
        row->addWidget(go);
        dateHolder = holder;
        QObject::connect(go, &QPushButton::clicked, this, [this] {
            const auto at = timePick->dateTime().toUTC();
            openAt(objectModel.model, at, pickKind->currentData().toInt() == 1);
            HistoryCursor::get().setTime(pinnedValid.isValid() ? pinnedValid : at, this);
        });
    }
    boxH.addWidget(comboboxSector);
    boxH.addWidget(buttonSector);
    buttonSector.connect([this] { showSectorPicker(); });
    boxH.addWidget(comboboxProduct);
    boxH.addWidget(buttonProducts);
    buttonProducts.connect([this] { showPicker(); });
    buttonChecks.connect([this] { showChecks(); });
    boxH.addWidget(comboboxTime);
    {   // a flow holds widgets, not layouts
        auto * stepper = new QWidget{this};
        stepper->setLayout(backForward.getView());
        boxH.addWidgetReal(stepper);
    }
    {   // the models that are fetched as pictures, in a second menu beside the GRIB ones: each opens its own screen
        auto * more = UiStandards::button(this, "Image models  \xE2\x96\xBE", "Image models (some pending)");
        auto * menu = new QMenu{more};
        const auto add = [this, menu] (const QString& text, std::function<void()> open) {
            QObject::connect(menu->addAction(text), &QAction::triggered, this, [open] { open(); });
        };
        Window * opener = parent;
        // a page of the model screen changes the page; on its own it opens a window
        const auto screen = [this, opener] (const string& type) { return [this, opener, type] { openSource ? openSource(type) : (void) new ModelViewer{opener ? opener : this, type}; }; };
        add("NSSL CAMs (MPAS, WRF, HRRR, RRFS)", [this, opener] { openSource ? openSource("CAMS") : (void) new CamsViewer{opener ? opener : this}; });
        add("NCEP MAG pictures (RAP, NAM, HiResW, WAVEWATCH ...)", screen("NCEPMAG"));
        menu->addSeparator();
        menu->addSection("Pending discontinuation (pictures from MAG / SPC)");
        add("NSSL WRF (WRF, FV3, HRRRv3)", screen("NSSLWRF"));
        add("SPC HRRR", screen("SPCHRRR"));
        add("SPC HREF (retired 3 Nov 2026)", screen("SPCHREF"));
        add("WPC GEFS", screen("WPCGEFS"));
        more->setMenu(menu);
        more->setVisible(!isEmbedded());   // in the model screen its Source box offers them
        imageModels = more;
    }
    box.addLayout(boxH);
    {   // the rest: sounding and save on the first row, the others in the More menu (compare, maxima, saved views ...)
        comboCompare.getView()->setToolTip("Show how the chart changed since an earlier run: the same valid time from the run 6, 12 or 24 hours older is subtracted (blue = lower now, red = higher now). Charts of lines only have none.");
        comboCompare.connect([this] {
            GfsRender::Variant v;
            const auto i = comboCompare.getIndex();
            if (i > 0) {
                v.kind = GfsRender::Variant::Kind::Change;
                v.hoursBack = i == 4 ? comboCompare.getView()->itemData(4).toInt() : i * 6 + (i == 3 ? 6 : 0);   // 6, 12, 24 (the fifth item is a change handed over from the map)
            }
            setVariant(v);
        });
        comboMember.getView()->setToolTip("An ensemble's charts for one member instead of the mean: the GEFS control and its 30 members, the 5 REFS members. Charts that are made from all the members (spread, chances, percentiles) have no single member.");
        comboMember.connect([this] {
            const auto i = static_cast<size_t>(std::max(comboMember.getIndex(), 0));
            picked.member = i < memberValues.size() ? memberValues[i] : string{};
            startPlaying(false);
            strip->stop();
            reload();
        });
        comboMember.setVisible(false);
        auto * barbs = ModelBar::barbDensityBox(this, "Barbs: ", [this] { reload(); });   // (one setting for every chart: the master map's box and the Settings page are the same)
        // the less used controls are entries of two menus; a menu button is there while one of its entries is (syncMenus)
        const auto menuButton = [this] (const char * label, QMenu *& menu, QPushButton *& button) {
            button = UiStandards::button(this, label);
            menu = new QMenu{button};
            menu->setToolTipsVisible(true);
            button->setMenu(menu);
            button->setVisible(false);
        };
        menuButton("Map  \xE2\x96\xBE", menuMap, buttonMapMenu);
        menuButton("Analysis  \xE2\x96\xBE", menuAnalysis, buttonAnalysisMenu);
        const auto entry = [this] (QMenu * menu, const char * label, const char * tip, bool checkable) {
            auto * action = new QAction{label, this};
            action->setToolTip(tip);
            action->setCheckable(checkable);
            menu->addAction(action);
            QObject::connect(action, &QAction::changed, this, [this] { syncMenus(); });
            return action;
        };
        buttonPlace = entry(menuMap, "Mark the place", "The ring and the name of the saved location an area is centered on. Off leaves the map clean, in the window and in what is saved or exported.", true);
        buttonPlace->setChecked(Utility::readPref("MODEL_PLACE_MARK", "true").compare(0, 1, "t") == 0);
        buttonPlace->setVisible(false);
        QObject::connect(buttonPlace, &QAction::toggled, this, [this] (bool on) {
            Utility::writePref("MODEL_PLACE_MARK", on ? "true" : "false");
            frames.clear();   // every picture drawn so far has the mark (or has not)
            frameOrder.clear();
            frameBytes = 0;
            failedAhead.clear();
            refreshLoaded();
            reload();
        });
        buttonMaxMark = entry(menuMap, "Mark the maximum", "A ring and the number at the largest value on view: the place of the one the color bar marks. Off leaves the map clean, in the window and in what is saved or exported.", true);
        buttonMaxMark->setChecked(Utility::readPref("MODEL_MAX_MARK", "false").compare(0, 1, "t") == 0);
        QObject::connect(buttonMaxMark, &QAction::toggled, this, [this] (bool on) {
            Utility::writePref("MODEL_MAX_MARK", on ? "true" : "false");
            frames.clear();   // every picture drawn so far has the mark (or has not)
            frameOrder.clear();
            frameBytes = 0;
            failedAhead.clear();
            refreshLoaded();
            reload();
        });
        buttonOutline = entry(menuMap, "Outline the model's area", "A dark line round the edge of the data of a regional model (a nest, the HRRR, the RRFS), so the area it covers can be told from the empty map. Off leaves the map as it was, in the window and in what is saved or exported.", true);
        buttonOutline->setChecked(Utility::readPref("MODEL_OUTLINE_AREA", "true").compare(0, 1, "t") == 0);
        QObject::connect(buttonOutline, &QAction::toggled, this, [this] (bool on) {
            Utility::writePref("MODEL_OUTLINE_AREA", on ? "true" : "false");
            frames.clear();   // every picture drawn so far has the line (or has not)
            frameOrder.clear();
            frameBytes = 0;
            failedAhead.clear();
            refreshLoaded();
            reload();
        });
        buttonOnMap = entry(menuMap, "On the map...", "This chart on the master map (scroll and zoom it, put radar, satellite, storms or rivers with it): the same model, chart, area and valid time", false);
        QObject::connect(buttonOnMap, &QAction::triggered, this, [this] {
            if (GfsRender::drawsModel(objectModel.model) && openMap) {
                openMap(selection());
            } else if (GfsRender::drawsModel(objectModel.model)) {
                MasterMapViewer::openModels(this, objectModel.model, objectModel.param, objectModel.sector, shownProbe ? shownProbe->validUtc : QDateTime{}, selection());
            }
        });
        // the hurricane models (HAFS-A, HAFS-B): the wind field of the chart, and the intensity forecast of the storm
        checkRadii = entry(menuMap, "Wind field (34 / 50 / 64 kt)", "The model's own wind radii (34, 50 and 64 kt, by quadrant) round the storm on the chart.", true);
        checkRadii->setChecked(Utility::readPref("HAFS_RADII", "true").compare(0, 1, "t") == 0);
        checkRadii->setVisible(false);
        QObject::connect(checkRadii, &QAction::toggled, this, [this] (bool on) {
            Utility::writePref("HAFS_RADII", on ? "true" : "false");
            frames.clear();   // every picture drawn so far has the field (or has not)
            frameOrder.clear();
            frameBytes = 0;
            failedAhead.clear();
            refreshLoaded();
            reload();
        });
        buttonIntensity = entry(menuMap, "Intensity...", "The forecast maximum wind and minimum pressure of this storm against forecast hour, from HAFS-A and HAFS-B together.", false);
        buttonIntensity->setVisible(false);
        QObject::connect(buttonIntensity, &QAction::triggered, this, [this] {
            if (Hafs::isStormId(objectModel.sector)) {
                HafsIntensityViewer::open(this, objectModel.sector, [this] (const string& text) { setTitle(text.empty() ? objectModel.model + " " + sectorLabel(objectModel.sector) : text); });
            }
        });
        buttonStormPage = entry(menuMap, "Storm page...", "The hurricane screen's page of this storm: loops, the JTWC and JMA text and the SAR winds", false);
        buttonStormPage->setVisible(false);
        QObject::connect(buttonStormPage, &QAction::triggered, this, [this] {
            const auto id = Hafs::nhcId(objectModel.sector, QDate::currentDate().year());
            if (!id.empty()) {
                new CiraStorm{this, id, sectorLabel(objectModel.sector)};
            }
        });
        buttonStations = entry(menuMap, "Stations", "A button on the map at each station of the BUFKIT model soundings (airports and sounding sites): click one for that station's RRFS sounding, every forecast hour "
                                   "from one small file (about 0.4 MB). The buttons are not part of the map, so saved and exported pictures do not have them.", true);
        buttonStations->setChecked(Utility::readPref("MODEL_BUFKIT_STATIONS", "false").compare(0, 1, "t") == 0);
        QObject::connect(buttonStations, &QAction::toggled, this, [this] (bool on) {
            Utility::writePref("MODEL_BUFKIT_STATIONS", on ? "true" : "false");
            stationPinKey.clear();
            refreshStationPins();
        });
        image.setSaveMenu(false);   // the Save button here is the one that adds the glyphs and names the file
        QObject::connect(&image, &ZoomImage::pinClicked, this, [this] (const QString& id) {
            new SoundingViewer{this, "RRFS", id.toStdString(), shownProbe ? shownProbe->validUtc : QDateTime{}};
        });
        buttonHodos = entry(menuMap, "Hodographs", "A small hodograph of the RRFS sounding at each station in view, for the hour on the map: wind from the surface to 9 km (pink 0-1 km, red to 3, green to 6, yellow above), "
                                "rings at 20 and 40 kt and the right-mover storm motion (orange dot); the 0-3 km helicity is in the tooltip. Pictures you save or open full size have them too. Each station is one small file (about 0.4 MB, every hour), read as it comes "
                                "into view; zoom in for more stations. Click one for its sounding. Not part of saved pictures.", true);
        buttonHodos->setChecked(Utility::readPref("MODEL_BUFKIT_HODOS", "false").compare(0, 1, "t") == 0);
        QObject::connect(this, &QObject::destroyed, [owner = static_cast<const void *>(&bufkitOwner)] { NetManager::cancelOwner(owner); });   // the screen closes: its station files stop too
        hodoTimer.setSingleShot(true);
        QObject::connect(&hodoTimer, &QTimer::timeout, this, [this] { refreshHodographs(); });
        QObject::connect(buttonHodos, &QAction::toggled, this, [this] (bool on) {
            Utility::writePref("MODEL_BUFKIT_HODOS", on ? "true" : "false");
            refreshHodographs();
        });
        QObject::connect(&image, &ZoomImage::viewChanged, this, [this] { hodoTimer.start(250); });
        comboLocalKm = UiStandards::combo(this);
        for (const int km : {150, 300, 600, 1200, 2400}) {
            comboLocalKm->addItem(QString::number(km) + " km square", km);
        }
        comboLocalKm->setToolTip("How big the area round the saved location is (the area list has one entry for each place)");
        actionLocalKm = new QWidgetAction{this};   // (the combo is an entry of the Map menu)
        actionLocalKm->setDefaultWidget(comboLocalKm);
        actionLocalKm->setVisible(false);
        menuMap->addAction(actionLocalKm);
        QObject::connect(actionLocalKm, &QAction::changed, this, [this] { syncMenus(); });
        QObject::connect(comboLocalKm, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] (int index) {
            double lat = 0, lon = 0, km = 0;
            string name;
            if (index < 0) {
                return;
            }
            const int wanted = comboLocalKm->itemData(index).toInt();
            if (!GfsChart::parseLocalId(objectModel.sector, lat, lon, km, name)) {   // not an area round a place yet: the size is for the button beside it (the area round the clicked point)
                Utility::writePrefInt("MODEL_LOCAL_KM", wanted);
                return;
            }
            if (static_cast<int>(km) == wanted) {
                return;
            }
            Utility::writePrefInt("MODEL_LOCAL_KM", wanted);
            objectModel.sector = GfsChart::localId(lat, lon, wanted, name);
            refreshSectorList();
            reload();
        });
        buttonAroundPoint = entry(menuMap, "Area around point", "Draws an area of the size above it (a square of that many kilometers a side) centered on the point clicked on the chart, as a saved location's area is, without saving the point.", false);
        buttonAroundPoint->setVisible(false);
        QObject::connect(buttonAroundPoint, &QAction::triggered, this, [this] {
            if (!haveClicked) {
                return;
            }
            const int km = comboLocalKm != nullptr && comboLocalKm->currentData().isValid() ? comboLocalKm->currentData().toInt() : Utility::readPrefInt("MODEL_LOCAL_KM", 600);
            Utility::writePrefInt("MODEL_LOCAL_KM", km);
            objectModel.sector = GfsChart::localId(clickedLat, clickedLon, km, "Point " + QString::number(clickedLat, 'f', 2).toStdString() + " " + QString::number(clickedLon, 'f', 2).toStdString());
            refreshSectorList();
            refreshProductButton();
            reload();
        });
        buttonSigma = entry(menuAnalysis, "Std deviations", "The anomaly in standard deviations from the 1991-2020 mean (the day's own spread of the reanalysis) instead of in decameters or millibars. The legend says how big one deviation is over the map (it differs by place), and the read-out shows both values at the point. The deviations are downloaded once, from Settings, Model Sources, Climatology.", true);
        buttonSigma->setVisible(false);
        QObject::connect(buttonSigma, &QAction::toggled, this, [this] (bool on) {
            picked.sigma = on;
            startPlaying(false);
            strip->stop();
            reload();
        });
        comboTiles.getView()->setToolTip("Several charts of the same hour side by side. They zoom, pan and read out together.");
        comboTilesShow.getView()->setToolTip("What the other tiles show: other charts of this model, the same chart from other models, or the same valid time from older runs. 'Ensemble parts' (with the ENS-ALL pool): the same chart from the members of the ECMWF, the GEFS and the GEPS alone. 'Seasonal models': the EC46, SEAS5 and CFS30 side by side, each in the period that overlaps the main one most. 'ENS-ALL, REFS, PPP vs deterministic': the pooled chart beside the matching chart of GFS, the IFS and the AIFS (precipitation of the same period, the model's own sea level pressure, heights or temperature); the REFS beside the RRFS, the HRRR and the NSSL MPAS (echoes, updraft helicity, temperature); the WPC portal's rain amount beside the global models' precipitation of the same period.");
        comboTiles.setIndex(static_cast<size_t>(std::clamp(Utility::readPrefInt("MODEL_TILES", 0), 0, 3)));
        comboTilesShow.setIndex(static_cast<size_t>(std::clamp(Utility::readPrefInt("MODEL_TILES_SHOW", 0), 0, 8)));
        comboTiles.connect([this] {
            Utility::writePref("MODEL_TILES", std::to_string(comboTiles.getIndex()));
            applyTileLayout();
            resetTileSpecs();
            renderTiles();
            prefetch(prefetchGeneration);
        });
        comboTilesShow.connect([this] {
            Utility::writePref("MODEL_TILES_SHOW", std::to_string(comboTilesShow.getIndex()));
            givenPanes.clear();
            resetTileSpecs();
            renderTiles();
            prefetch(prefetchGeneration);
        });
        buttonBuild = UiStandards::button(this, "Build a chart \xE2\x96\xBE");
        buttonBuild->setToolTip("Maps made to order: the chance of rain over a limit in a period of your choosing, of a temperature under or over a limit, of gusts over one.");
        menuBuild = new QMenu{buttonBuild};
        buttonBuild->setMenu(menuBuild);
        {   // how far ahead the hours are drawn on their own
            const auto mode = Utility::readPref("MODEL_PRELOAD", "around");
            comboPreload.setIndex(mode == "off" ? 1 : mode == "auto" ? 2 : mode == "12" ? 3 : mode == "24" ? 4 : mode == "all" ? 5 : 0);
            comboPreload.getView()->setToolTip("The hours round the one shown are drawn in the background so that stepping finds them ready. The neighbouring hours (the default): the next two and the one before. Off: nothing is drawn "
                                               "until you ask for it (stepping and play wait for each hour). Automatic: 24 hours for the GFS, 12 for the 84 hour RRFS runs, the whole run when it is under a day (the 18 hour hourly RRFS runs).");
            comboPreload.connect([this] {
                static const char * modes[] = {"around", "off", "auto", "12", "24", "all"};
                Utility::writePref("MODEL_PRELOAD", modes[std::clamp(comboPreload.getIndex(), 0, 5)]);
                prefetch(prefetchGeneration);
                refreshLoaded();
            });
        }
        {   // the largest value of the chart's fill over a day (hail, gusts, rain rate ...): choosing another hour goes back to the plain chart
            auto * maxOfDay = entry(menuAnalysis, "Maximum of the 24 hours ending at this hour", "The largest value of the chart's fill over the 24 hours (hail, gusts, rain rate ...). Choosing another hour goes back to the plain chart.", false);
            QObject::connect(maxOfDay, &QAction::triggered, this, [this] { showMax(false); });
            auto * maxDayOne = entry(menuAnalysis, "Maximum of Day 1 (12z to 12z)", "The largest value of the chart's fill from 12z to 12z (hail, gusts, rain rate ...). Choosing another hour goes back to the plain chart.", false);
            QObject::connect(maxDayOne, &QAction::triggered, this, [this] { showMax(true); });
        }
        buttonViews = UiStandards::button(this, "Saved views \xE2\x96\xBE");
        menuViews = new QMenu{buttonViews};
        buttonViews->setMenu(menuViews);
        loadViews();
        boxH.addWidget(soundingPick.button());
        soundingPick.setOwnOpener([this] (double lon, double lat) { return openModelSounding(lon, lat); });
        soundingPick.button().getView()->setToolTip(soundingPick.button().getView()->toolTip() + "\n\nOn a global model (the GFS, IFS, AIFS ...) the sounding is read from that model's own pressure levels at the point, for the run and hour on show, to the end of its run (the long range, at its resolution).");
        buttonMembers = entry(menuAnalysis, "Members graph...", "REFS charts: each of the 5 members' value at the clicked point over the forecast hours, with the ensemble mean (and the threshold of a probability chart)", false);
        QObject::connect(buttonMembers, &QAction::triggered, this, [this] { openMemberGraph(); });
        buttonVerify = entry(menuAnalysis, "Verify against MRMS...", "Reflectivity charts: score the model's runs that have a forecast for a time on the hour against the MRMS composite reflectivity of that time (hits, misses, false alarms and the Fractions Skill Score), with the three pictures side by side", false);
        QObject::connect(buttonVerify, &QAction::triggered, this, [this] {
            const auto run = runTime(objectModel.run);
            const auto valid = run.isValid() ? run.addSecs(3600LL * std::atoi(objectModel.getTime().c_str())) : QDateTime{};
            new MrmsVerifyViewer{this, objectModel.model, objectModel.param, objectModel.sector, valid};
        });
        buttonVerify->setVisible(false);
        buttonLayers = UiStandards::button(this, "Layers...");
        buttonLayers->setToolTip("Which members, runs and models the paintball draws. The lines of the chance are worked out again from the ones left in.");
        QObject::connect(buttonLayers, &QPushButton::clicked, this, [this] { chooseLayers(); });
        buttonLayers->setVisible(false);
        buttonPlume = entry(menuAnalysis, "Plume...", "A second pane beside the chart with the forecast plume at the point clicked (or the first saved location): the CFSv2 runs for the CFS, the 31 members for the GEFS, the GFS runs for the others. It has all the plume window's choices", true);
        QObject::connect(buttonPlume, &QAction::triggered, this, [this] (bool on) {
            Utility::writePref("MODEL_PLUME_PANE", on ? "on" : "off");
            updatePlumePanel();
        });
        buttonCross = UiStandards::button(this, "Another model's field...");
        buttonCross->setToolTip("Lay a chart of another model (the SPC REFS updraft helicity, a probability) over this one as a translucent fill, for the same valid time. A time the other model has no field for leaves this chart as it is, and its title says so.");
        QObject::connect(buttonCross, &QPushButton::clicked, this, [this] { chooseCrossFill(); });
        buttonOverlay = UiStandards::button(this, "Overlay models...");
        buttonOverlay->setToolTip("Draw the lines (heights, pressure) of other models over this chart's for the same valid time, each model in its own color. Save... writes it as a loop.");
        QObject::connect(buttonOverlay, &QPushButton::clicked, this, [this] { chooseOverlays(); });
        buttonRange = UiStandards::button(this, "Loop a range...");
        buttonRange->setToolTip("A loop of the surface analyses from one date-time to another (UTC), one to four charts at once: each hour from the URMA when it is there, from the RTMA for the newest hours");
        QObject::connect(buttonRange, &QPushButton::clicked, this, [this] {
            const auto last = QDateTime::currentDateTimeUtc().addSecs(-3600);
            const auto to = QDateTime{last.date(), QTime{last.time().hour(), 0}, QTimeZone::utc()};
            std::vector<string> charts{objectModel.param};
            for (const auto * more : {"2m_dewp_10m_wnd", "10m_wnd_gust", "total_cloud_cover", "visibility", "2m_temp_10m_wnd"}) {
                if (static_cast<int>(charts.size()) < std::clamp(tileCount() + 1, 1, 4) && std::find(charts.begin(), charts.end(), more) == charts.end()) {
                    charts.push_back(more);
                }
            }
            new AnalysisLoop{this, objectModel.sector, charts, to.addDays(-1), to, objectModel.model.size() > 4 ? objectModel.model.substr(4) : string{}};
        });
        buttonRange->setVisible(false);
        buttonSubhourly = UiStandards::button(this, "15 minute fields...");
        buttonSubhourly->setToolTip("The surface fields of this model every 15 minutes (the radar, 2 m temperature and dew point, wind and gust, visibility, precipitation rate ...), a loop of one run, one to four charts at once");
        QObject::connect(buttonSubhourly, &QPushButton::clicked, this, [this] { openSubhourly(); });
        buttonSubhourly->setVisible(false);
        buttonColors = UiStandards::button(this, "Colors...");
        buttonColors->setToolTip("Edit the color scale of this kind of chart: the stops, their colors and transparency, flat bands or smooth. Kept for every chart that uses the same scale.");
        QObject::connect(buttonColors, &QPushButton::clicked, this, [this] { editColors(); });
        {
            auto * save = UiStandards::button(this, "Save  \xE2\x96\xBE");
            auto * saveMenu = new QMenu{save};
            saveMenu->setToolTipsVisible(true);
            auto * picture = saveMenu->addAction("Save...");
            picture->setToolTip("Save the picture, or the hours drawn so far as a loop");
            QObject::connect(picture, &QAction::triggered, this, [this] { saveLoop(); });
            auto * big = saveMenu->addAction("Hi-res...");
            big->setToolTip("Draw what is on view again at a larger size (2200 to 6600 pixels wide), the compare tiles with it, the whole chart or just the part you have zoomed to, and save it");
            QObject::connect(big, &QAction::triggered, this, [this] { saveHighRes(); });
            save->setMenu(saveMenu);
            boxH.addWidgetReal(save);
        }
        // everything else is in the More menu; what is in use stands on the second row
        more = new MoreMenu{this, boxH2.getView(), "MODEL_ALL_CONTROLS"};
        boxH.addWidgetReal(more->button());
        more->section("The chart");
        more->add(buttonChecks.getView());
        more->add(comboCompare.getView(), "Compare with an earlier run", [this] { return comboCompare.getIndex() > 0; });
        more->add(comboMember.getView(), "Member of the ensemble", [this] { return comboMember.getIndex() > 0; });
        more->add(buttonBuild);
        more->add(buttonCross, "", [this] { return !picked.crossFill.empty(); });
        more->add(buttonOverlay, "", [this] { return !picked.overlayModels.empty(); });
        more->add(buttonLayers, "", [this] { return !hiddenLayers.empty(); });
        more->add(buttonAnalysisMenu);
        more->section("The screen");
        more->add(comboTiles.getView(), "Charts side by side", [this] { return comboTiles.getIndex() > 0; });
        more->add(comboTilesShow.getView(), "What the charts beside it show", [this] { return comboTiles.getIndex() > 0; });
        more->add(buttonViews);
        more->add(buttonMapMenu);
        more->add(barbs, "Wind barbs");
        more->add(buttonColors);
        more->section("Other times and models");
        more->addTick(dateHolder, "Go to a date and time", "MODEL_SHOW_DATE");
        more->add(buttonRange);
        more->add(buttonSubhourly);
        more->add(imageModels);
        for (auto * control : std::initializer_list<QWidget *>{comboCompare.getView(), buttonViews, buttonMapMenu, barbs, dateHolder}) {
            more->everyday(control);
        }
        box.addLayout(boxH2);
    }
    image.setCrosshairMode(true);   // click a point, then Sounding
    image.setSaveLoopHandler([this] { saveLoop(); });   // right-click > more formats, or the loop: the same save as the Save... button
    QObject::connect(&image, &ZoomImage::doubleClicked, this, [this] {
        if (!shownPicture.isNull()) {
            new ImageViewer{this, withGlyphs(shownPng(), shownProbe), objectModel.model + " " + objectModel.param};
        }
    });
    QObject::connect(&image, &ZoomImage::clicked, this, [this] (double fx, double fy) {
        double lon = 0.0, lat = 0.0;
        if (shownProbe && shownProbe->locate(fx, fy, lon, lat)) {
            image.setMarker(fx, fy);
            for (auto * tile : tiles) {
                tile->image->setMarker(fx, fy);
            }
            soundingPick.pick(lon, lat);
            clickedLat = lat;
            clickedLon = lon;
            haveClicked = true;
            if (buttonAroundPoint != nullptr && !buttonAroundPoint->isVisible() && GfsRender::drawsModel(objectModel.model) && !GfsModels::isStormModel(objectModel.model)) {
                actionLocalKm->setVisible(true);
                buttonAroundPoint->setVisible(true);
            }
            if (plumePanel != nullptr && plumePanel->isVisible()) {
                plumePanel->setPoint(lat, lon);   // the plume follows the point clicked
            }
        }
    });
    {   // the tiles: the first is the screen's own chart (with everything it does), the others are compared with it
        compareArea = new QWidget{this};
        grid = new QGridLayout{compareArea};
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(4);
        mainTile = mainPane;   // the chart's own pane is a tile like the others (it has no Change... button: the screen's own pickers choose its chart)
        mainPane->setParent(compareArea);
        mainPane->change->hide();
        mainPane->barbs->hide();   // (the main chart's barbs are the Analysis menu's ticks)
        mainCaption = mainPane->caption;
        mainCaption->installEventFilter(new WidthWatcher{this, [this] { alignCaptions(); }});
        for (size_t i = 0; i < tiles.size(); i++) {
            tiles[i] = new CompareTile{compareArea};
            tiles[i]->caption->installEventFilter(new WidthWatcher{this, [this] { alignCaptions(); }});
            const int index = static_cast<int>(i) + 1;
            QObject::connect(tiles[i]->change, &QPushButton::clicked, this, [this, index] { changeTile(index); });
            QObject::connect(tiles[i]->barbs, &QPushButton::clicked, this, [this, index] { chooseTileBarbs(index); });
            QObject::connect(tiles[i]->image, &ZoomImage::clicked, this, [this, index] (double fx, double fy) { pickFromTiles(index, fx, fy); });
            QObject::connect(tiles[i]->image, &ZoomImage::doubleClicked, this, [this, i] {
                if (!tiles[i]->shownPicture.isNull()) {
                    new ImageViewer{this, tiles[i]->shownPicture.png(), tiles[i]->caption->text().toStdString()};
                }
            });
        }
        // one view for all: the zoom and place of the tile touched go to the others, and the read-out of the point under the pointer shows in each (the same rule as every screen of panes)
        std::vector<PaneLink::Member> members{{&image, [this] { return hover.get(); }}};
        for (auto * tile : tiles) {
            members.push_back({tile->image, [tile] { return tile->hover.get(); }});
        }
        paneLink = new PaneLink{this, members, [this] { return static_cast<size_t>(tileCount()) + 1; }};
        applyTileLayout();
    }
    {   // the chart and, beside it when it is asked for, the plume: one splitter, so that the person gives each the room it wants
        panes = new QSplitter{Qt::Horizontal, this};
        panes->setChildrenCollapsible(false);
        panes->addWidget(compareArea);
        box.addWidgetReal(panes, 1, Qt::Alignment{});
    }
    strip = new TimeStrip{this};
    strip->onSelect = [this] (int index) { selectHour(index); };
    strip->onPlay = [this] (bool on) { startPlaying(on); };
    strip->addControl(comboPreload.getView());
    strip->addControl(ChartResolution::makeBox(this, [this] { reload(); }));   // the size the charts are drawn at: the pictures drawn at another size are other keys
    box.addWidgetReal(strip);
    plumePanel = new CfsPlumePanel{this, panes, 0.0, 0.0, "gefs", false};   // (shown, and reading, only while the pane is on)
    plumePanel->setCompact(true);   // (the GEFS pane begins with the mean and spread: all the members are a choice, 600 reads the first time)
    plumePanel->setMinimumWidth(520);
    compareArea->setMinimumWidth(420);
    plumePanel->setVisible(false);
    panes->addWidget(plumePanel);
    panes->setStretchFactor(0, 3);
    panes->setStretchFactor(1, 2);
    playTimer.setSingleShot(false);
    QObject::connect(&playTimer, &QTimer::timeout, this, [this] {
        const int n = strip->count();
        if (n < 2) {
            return;
        }
        // the next hour whose charts are all drawn, in every tile: the loop plays what is rendered (and the tiles stay on the same hour); it waits where nothing else is ready yet
        for (int step = 1; step <= n; step++) {
            const int next = (strip->current() + step) % n;
            if (hourReady(std::atoi(objectModel.times[static_cast<size_t>(next)].c_str()))) {
                if (next != strip->current()) {
                    strip->setCurrent(next);
                    selectHour(next);
                }
                break;
            }
        }
        playTimer.setInterval(strip->intervalMs());
    });
    {
        auto * foot = new QWidget{this};
        auto * row = new QHBoxLayout{foot};
        row->setContentsMargins(0, 0, 6, 0);
        row->addWidget(new ActivityLabel{foot}, 1);
        nextRunLabel = new QLabel{foot};
        nextRunLabel->setToolTip("When the model's next run is usually there, learned from when its past runs were posted (your computer's clock). A run is called late when it has not begun 15 minutes after the time by which nine runs in ten have.");
        row->addWidget(nextRunLabel);
        box.addWidgetReal(foot);
    }
    box.getAndShow(this);
    syncMenus();
    refreshProductButton();

    startRun();
    // a screen left open sees a run that is published later: the newest run is looked for again every 15 minutes
    recheckTimer.setInterval(qEnvironmentVariableIntValue("WXQT_RECHECK_SECONDS") > 0 ? qEnvironmentVariableIntValue("WXQT_RECHECK_SECONDS") * 1000 : 15 * 60 * 1000);   // (the variable is for testing)
    QObject::connect(&recheckTimer, &QTimer::timeout, this, [this] { recheckRuns(); });
    recheckTimer.start();
    nextRunTimer.setInterval(20 * 1000);
    QObject::connect(&nextRunTimer, &QTimer::timeout, this, [this] { updateNextRun(); });
    nextRunTimer.start();
}

void ModelViewer::updateNextRun() {
    const auto * def = GfsModels::find(objectModel.model);
    const auto newest = runTime(objectModel.runTimeData.mostRecentRun);
    if (def == nullptr || pinnedValid.isValid() || !newest.isValid() || !GfsRender::drawsModel(objectModel.model) || GfsModels::isStormModel(objectModel.model)) {
        nextRunLabel->clear();
        return;
    }
    const auto now = QDateTime::currentSecsSinceEpoch();
    const auto next = RunSchedule::next(objectModel.model, def->source("").cycleHours, newest.toSecsSinceEpoch(), now);
    const auto text = RunSchedule::text(next, now, [] (long long t) { return QLocale{}.toString(QDateTime::fromSecsSinceEpoch(t).time(), QLocale::ShortFormat).toStdString(); });
    nextRunLabel->setText(QString::fromStdString(text));
    const bool late = next.isLate(now);
    nextRunLabel->setForegroundRole(late ? QPalette::WindowText : QPalette::PlaceholderText);
    nextRunLabel->setStyleSheet(late ? "font-weight: bold;" : "");
    if (next.run != 0 && now >= next.expected - 120) {   // it is due: looked for now, not at the next quarter of an hour (the lookup itself asks the server once a minute at most)
        recheckRuns();
    }
}

void ModelViewer::recheckRuns() {
    if (rechecking || pinnedValid.isValid() || !GfsRender::drawsModel(objectModel.model) || (GfsModels::isStormModel(objectModel.model) && !Hafs::isStormId(objectModel.sector))) {
        return;
    }
    rechecking = true;
    const auto model = objectModel.model, storm = objectModel.sector;
    auto cycle = std::make_shared<string>();
    auto date = std::make_shared<string>();
    auto found = std::make_shared<bool>(false);
    new FutureVoid{this, [model, storm, cycle, date, found] { *found = GfsRender::latestCycle(model, *cycle, GfsModels::isStormModel(model) ? storm : string{}, date.get()); }, [this, model, cycle, date, found] {
        rechecking = false;
        if (!*found || model != objectModel.model || cycle->empty()) {
            return;
        }
        auto& known = objectModel.runTimeData;
        if (known.mostRecentRun == *cycle && known.newestDate == *date) {
            return;   // nothing newer
        }
        const bool following = objectModel.run == known.mostRecentRun;   // the newest run was the one on show
        if (following) {
            frames.clear();   // the pictures drawn so far are of the run before
            frameOrder.clear();
            frameBytes = 0;
            failedAhead.clear();
            getRun();         // the list, the hours and the chart of the new run
            return;
        }
        known.mostRecentRun = *cycle;   // another run was chosen on purpose: it stays, and the list marks the new newest
        known.newestDate = *date;
        comboboxRun.block();
        comboboxRun.setList(objectModel.runs);
        comboboxRun.setIndexByValue(objectModel.run);
        comboboxRun.setLabels(runLabels());
        comboboxRun.unblock();
    }};
}

// the hour chosen by the person is the cursor's new time (the run's time plus the hour)
void ModelViewer::announceTime() {
    if (!following || !pinnedValid.isValid()) {
        return;
    }
    const auto run = runTime(objectModel.run);
    if (run.isValid()) {
        HistoryCursor::get().setTime(run.addSecs(3600LL * std::atoi(objectModel.getTime().c_str())), this);
    }
}

// the cursor moved (another screen, or the History page): the run and hour of that time, a moment after the last move (a loop on another screen moves it often)
void ModelViewer::followCursor(QObject * origin) {
    if (!following || origin == this) {
        return;
    }
    cursorTimer.start(500);
}

void ModelViewer::openAt(const string& model, const QDateTime& validUtc, bool runStart) {
    pinnedRunStart = runStart;
    if (!following) {
        following = true;
        cursorTimer.setSingleShot(true);
        QObject::connect(&cursorTimer, &QTimer::timeout, this, [this] {
            const auto at = HistoryCursor::get().time();
            if (at.isValid() && at != pinnedValid) {
                const auto model = pinnedModel;
                if (!model.empty()) {
                    pinnedValid = at;   // the same model, the run and hour of the new time
                    openAt(model, at);
                }
            }
        });
        QObject::connect(&HistoryCursor::get(), &HistoryCursor::moved, this, [this] (QObject * origin) { followCursor(origin); });
    }
    pinnedValid = validUtc.toUTC();
    pinnedModel = model;
    if (runStart) {   // the cycle at or before it, whose first hour is the time of the run
        const QDateTime run{pinnedValid.date(), QTime{pinnedRunHour(), 0}, QTimeZone::utc()};
        pinnedValid = run;
    }
    if (timePick != nullptr) {
        timePick->setDateTime(pinnedValid);
    }
    pinnedModel = model;
    pinnedApply = true;
    for (size_t i = 0; i < objectModel.models.size(); i++) {
        if (objectModel.models[i] == model) {
            comboboxModel.block();
            comboboxModel.setIndex(i);
            comboboxModel.unblock();
            objectModel.model = model;
            objectModel.setModelVars(model);
            getRun();   // getRunStatus puts the run of the past in place of the newest
            return;
        }
    }
}

void ModelViewer::selectModel(const string& id) {
    for (size_t i = 0; i < objectModel.models.size(); i++) {
        if (objectModel.models[i] == id) {
            comboboxModel.setIndex(i);   // its handler changes the model
            return;
        }
    }
}

void ModelViewer::changeModelCb() {
    changeModel(comboboxModel.getIndex());
}

void ModelViewer::changeRunCb() {
    changeRun(comboboxRun.getIndex());
}

void ModelViewer::changeSectorCb() {
    changeSector(comboboxSector.getIndex());
}

void ModelViewer::changeProductCb() {
    changeParam(comboboxProduct.getIndex());
}

void ModelViewer::changeTimeCb() {
    changeTime(comboboxTime.getIndex());
}

QDateTime ModelViewer::shownValid() const {
    const auto start = runTime(objectModel.run);
    const auto text = objectModel.getTime();
    if (!start.isValid() || text.empty() || !std::isdigit(static_cast<unsigned char>(text[0]))) {
        return {};
    }
    return start.addSecs(3600LL * std::atoi(text.c_str()));
}

void ModelViewer::runSwitchTest(int timeIndex, int runIndex) {
    changeTime(static_cast<size_t>(timeIndex));
    std::fprintf(stderr, "RUNSWITCH before: run %s hour %s valid %s\n", objectModel.run.c_str(), objectModel.getTime().c_str(), shownValid().toString("yyyy-MM-dd HH").toStdString().c_str());
    changeRun(runIndex);
    QTimer::singleShot(4000, this, [this] { std::fprintf(stderr, "RUNSWITCH after: run %s hour %s valid %s\n", objectModel.run.c_str(), objectModel.getTime().c_str(), shownValid().toString("yyyy-MM-dd HH").toStdString().c_str()); });
}

void ModelViewer::changeModel(int index) {
    wantValid = shownValid();
    if (objectModel.models[index] != pinnedModel) {
        pinnedValid = QDateTime{};   // another model: back to the newest runs
    }
    runSwappedFrom.clear();
    objectModel.model = objectModel.models[index];
    objectModel.setModelVars(objectModel.model);
    startRun();
}

void ModelViewer::changeParam(int index) {
    objectModel.param = objectModel.params[index];
    refreshProductButton();
    reload();
}

void ModelViewer::changeSector(int index) {
    objectModel.sector = objectModel.sectors[index];
    reload();
}

void ModelViewer::changeRun(int index) {
    wantValid = shownValid();
    objectModel.run = objectModel.runs[index];
    runSwappedFrom.clear();   // the person chose: that is the run, whatever the chart
    reload();
}

void ModelViewer::changeTime(size_t index) {
    wantValid = QDateTime{};   // a time was picked: it is what is wanted now
    objectModel.timeCarried = false;
    if (variant.kind == GfsRender::Variant::Kind::Max) {
        variant = {};
        variantKey.clear();
    }
    objectModel.setTimeIdx(index);
    reload();
    announceTime();
}

void ModelViewer::moveBack() {
    objectModel.leftClick();
    comboboxTime.block();
    comboboxTime.setIndex(objectModel.timeIdx);
    comboboxTime.unblock();
    changeTime(objectModel.timeIdx);
}

void ModelViewer::moveForward() {
    objectModel.rightClick();
    comboboxTime.block();
    comboboxTime.setIndex(objectModel.timeIdx);
    comboboxTime.unblock();
    changeTime(objectModel.timeIdx);
}

bool ModelViewer::hourReady(int hour) const {
    int drawn = 0;
    for (int spec = 0; spec <= tileCount(); spec++) {
        const auto job = makeJob(spec, hour, false);
        if (!job.ok || failedAhead.count(job.key)) {   // (a tile that cannot draw the hour does not hold the others back)
            continue;
        }
        if (!frames.count(job.key)) {
            return false;
        }
        drawn++;
    }
    return drawn > 0;   // (an hour no tile could draw is not ready: the bar does not mark it, and play goes past it)
}

string ModelViewer::frameKey(int hour) const {
    // a run of the past carries its date (the same "18Z" of another day is another run)
    string run = objectModel.run;
    if (pinnedValid.isValid() && objectModel.model == pinnedModel) {
        const auto t = runTime(objectModel.run);
        if (t.isValid()) {
            run = t.toString("yyyyMMddHH").toStdString();
        }
    }
    string key = objectModel.model + "|" + objectModel.param + "|" + objectModel.sector + "|" + run + "|" + std::to_string(hour) + "|bs" + std::to_string(Utility::readPrefInt("BARB_SPACING", 100)) + (GfsModels::isStormModel(objectModel.model) ? "|rad" + Utility::readPref("HAFS_RADII", "true").substr(0, 1) : string{});   // (the barbs are in the picture: another spacing, another picture)
    for (const auto& id : picked.overlays) {
        key += "|" + id;
    }
    string overlay;
    for (const auto& other : picked.overlayModels) {
        overlay += (overlay.empty() ? "|overlay=" : ",") + other;
    }
    for (const auto& layer : hiddenLayers) {
        key += "|hide=" + layer;
    }
    return key + ChartResolution::keyPart() + variantKey + (picked.member.empty() ? string{} : "|member=" + picked.member) + (picked.sigma ? "|sd" : "") + (picked.crossFill.empty() ? string{} : "|cross=" + picked.crossFill + (picked.fadeFill ? "|fade" : "")) + overlay + (overlayKeepFill && !overlay.empty() ? "|keepfill" : "");
}

void ModelViewer::setVariant(GfsRender::Variant v) {
    variant = std::move(v);
    variantKey.clear();
    if (variant.kind == GfsRender::Variant::Kind::Change) {
        variantKey = "|change" + std::to_string(variant.hoursBack);
    } else if (variant.kind == GfsRender::Variant::Kind::Max && !variant.hours.empty()) {
        variantKey = "|max" + std::to_string(variant.hours.front()) + "-" + std::to_string(variant.hours.back());
    }
    startPlaying(false);
    strip->stop();
    reload();
}

// the 24 hours ending at the hour shown, or the model's Day 1 (12z to 12z): the chart's fill, largest of those hours
void ModelViewer::showMax(bool day1) {
    GfsRender::Variant v;
    v.kind = GfsRender::Variant::Kind::Max;
    const int now = std::atoi(objectModel.getTime().c_str());
    const int cycle = std::atoi(objectModel.run.c_str());
    int from = now - 24, to = now;
    if (day1) {
        const int start = ((12 - cycle) % 24 + 24) % 24;   // the first 12z after the run
        from = start;
        to = start + 24;
    }
    for (const auto& t : objectModel.times) {
        const int h = std::atoi(t.c_str());
        if (h >= from && h <= to) {
            v.hours.push_back(h);
        }
    }
    if (v.hours.size() < 2) {
        setTitle(objectModel.model + " - not enough hours in that range for a maximum");
        return;
    }
    comboCompare.block();
    comboCompare.setIndex(0);
    comboCompare.unblock();
    setVariant(v);
}

namespace {
    const string viewsPref{"MODEL_SAVED_VIEWS"};   // one view per line: name|model|chart|area|extras|tiles (the last since 2026-12-23)
}

void ModelViewer::loadViews() {
    views.clear();
    const auto text = QString::fromStdString(Utility::readPref(viewsPref, ""));
    for (const auto& line : text.split('\n', Qt::SkipEmptyParts)) {
        const auto parts = line.split('|');
        if (parts.size() == 5 || parts.size() == 6) {
            views.push_back({parts[0].toStdString(), parts[1].toStdString(), parts[2].toStdString(), parts[3].toStdString(), parts[4].toStdString(), parts.value(5).toStdString()});
        }
    }
    rebuildViewsMenu();
}

void ModelViewer::storeViews() {
    QStringList lines;
    for (const auto& v : views) {
        lines << QString::fromStdString(v[0] + "|" + v[1] + "|" + v[2] + "|" + v[3] + "|" + v[4] + "|" + v[5]);
    }
    Utility::writePref(viewsPref, lines.join('\n').toStdString());
    rebuildViewsMenu();
}

string ModelViewer::tilesText() const {
    const int count = std::clamp(static_cast<int>(comboTiles.getIndex()), 0, 3), show = comboTilesShow.getIndex();
    if (count == 0) {
        return "0";
    }
    auto text = std::to_string(count) + ";" + std::to_string(show);
    for (int k = 0; k < count && (show == 0 || show == 1 || show == 4); k++) {   // (charts and models are picked one by one; runs, members and the rest follow from the first chart)
        const auto& spec = tileSpecs[static_cast<size_t>(k)];
        text += ";" + spec.model + ":" + spec.param;
    }
    return text;
}

void ModelViewer::setTiles(const string& text) {
    const auto parts = QString::fromStdString(text).split(';', Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return;
    }
    givenPanes.clear();
    if (parts.size() > 2) {
        givenPanes.emplace_back(objectModel.model, objectModel.param);
        for (const auto& part : parts.mid(2)) {
            givenPanes.emplace_back(part.section(':', 0, 0).toStdString(), part.section(':', 1).toStdString());
        }
    }
    comboTiles.block();
    comboTiles.setIndex(static_cast<size_t>(std::clamp(parts[0].toInt(), 0, 3)));
    comboTiles.unblock();
    if (parts.size() > 1) {
        comboTilesShow.block();
        comboTilesShow.setIndex(static_cast<size_t>(std::clamp(parts[1].toInt(), 0, 8)));
        comboTilesShow.unblock();
    }
    applyTileLayout();
    resetTileSpecs();
}

void ModelViewer::rebuildViewsMenu() {
    menuViews->clear();
    QObject::connect(menuViews->addAction("Save this view..."), &QAction::triggered, this, [this] { saveView(); });
    auto * starter = menuViews->addAction("Keep as a starter view...");
    QObject::connect(starter, &QAction::triggered, this, [this] {
        const auto part = starterPart();
        if (part.charts.empty()) {
            QMessageBox::information(this, "Keep as a starter view", "This chart is a picture of another site; a starter view holds charts drawn here.");
        } else {
            StarterViewer::keep(this, part);
        }
    });
    StarterViewer::addMenu(menuViews, this);
    if (!views.empty()) {
        menuViews->addSeparator();
    }
    for (const auto& view : views) {
        auto * sub = menuViews->addMenu(QString::fromStdString(view[0]));
        const auto copy = view;
        QObject::connect(sub->addAction("Show"), &QAction::triggered, this, [this, copy] { applyView(copy); });
        QObject::connect(sub->addAction("Delete"), &QAction::triggered, this, [this, copy] {
            views.erase(std::remove_if(views.begin(), views.end(), [&copy] (const auto& v) { return v[0] == copy[0]; }), views.end());
            storeViews();
        });
    }
}

StarterViews::View ModelViewer::starterPart() const {
    StarterViews::View part;
    part.area = objectModel.sector;
    if (const auto valid = shownValid(); valid.isValid()) {   // (the last hour counted whole: the same hour comes back when it is opened at once)
        const auto seconds = QDateTime::currentDateTimeUtc().secsTo(valid);
        part.hours = static_cast<int>(std::clamp<qint64>((seconds + 3599) / 3600, 0, 384));
    }
    StarterViews::ChartSet set;
    set.panes.emplace_back(objectModel.model, objectModel.param);
    const auto show = comboTilesShow.getIndex();
    for (int k = 0; k < std::clamp(static_cast<int>(comboTiles.getIndex()), 0, 3) && (show == 0 || show == 1 || show == 4); k++) {   // (other charts or other models: runs and members are not kept)
        const auto& spec = tileSpecs[static_cast<size_t>(k)];
        const std::pair<string, string> pane{spec.model.empty() ? objectModel.model : spec.model, spec.param};
        if (std::find(set.panes.begin(), set.panes.end(), pane) == set.panes.end()) {
            set.panes.push_back(pane);
        }
    }
    std::erase_if(set.panes, [] (const auto& pane) { return GfsChart::product(pane.second, pane.first) == nullptr; });
    if (!set.panes.empty()) {
        const bool oneModel = std::all_of(set.panes.begin(), set.panes.end(), [&set] (const auto& pane) { return pane.first == set.panes[0].first; });
        set.name = set.panes.size() == 1 ? GfsChart::product(set.panes[0].second, set.panes[0].first)->label + " (" + set.panes[0].first + ")" : oneModel ? "Charts (" + set.panes[0].first + ")" : "By model";
        part.charts.push_back(set);
    }
    return part;
}

void ModelViewer::saveView() {
    bool ok = false;
    auto name = QInputDialog::getText(this, "Save view", "Name for this view (model, chart, area, extras and the charts beside it):", QLineEdit::Normal,
                                      QString::fromStdString(objectModel.model + " " + objectModel.param), &ok).trimmed();
    name.remove('|').remove('\n');
    if (ok && !name.isEmpty()) {
        saveViewAs(name.toStdString());
    }
}

bool ModelViewer::showView(const string& name) {
    const auto found = std::find_if(views.begin(), views.end(), [&name] (const auto& v) { return v[0] == name; });
    if (found != views.end()) {
        const auto copy = *found;
        applyView(copy);
        return true;
    }
    return false;
}

void ModelViewer::saveViewAs(const string& name) {
    string extras;
    for (const auto& id : picked.overlays) {
        extras += (extras.empty() ? "" : ",") + id;
    }
    const std::array<string, 6> view{name, objectModel.model, objectModel.param, objectModel.sector, extras, tilesText()};
    const auto existing = std::find_if(views.begin(), views.end(), [&view] (const auto& v) { return v[0] == view[0]; });
    if (existing != views.end()) {
        *existing = view;
    } else {
        views.push_back(view);
    }
    storeViews();
}

void ModelViewer::applyView(const std::array<string, 6>& view) {
    const auto items = comboboxModel.getItems();
    const auto found = std::find(items.begin(), items.end(), view[1]);
    if (found == items.end()) {
        return;
    }
    pendingView = view;
    if (view[1] != objectModel.model) {   // another model: its runs come first, then the rest of the view is put in
        comboboxModel.block();
        comboboxModel.setIndex(static_cast<size_t>(found - items.begin()));
        comboboxModel.unblock();
        changeModel(static_cast<int>(found - items.begin()));
        return;
    }
    objectModel.param = view[2];
    objectModel.sector = view[3];
    picked.overlays.clear();
    for (const auto& id : QString::fromStdString(view[4]).split(',', Qt::SkipEmptyParts)) {
        picked.overlays.push_back(id.toStdString());
    }
    pendingView = {};
    comboboxProduct.block();
    comboboxProduct.setIndexByValue(objectModel.param);
    comboboxProduct.unblock();
    comboboxSector.block();
    comboboxSector.setIndexByValue(objectModel.sector);
    comboboxSector.unblock();
    setTiles(view[5]);
    refreshProductButton();
    reload();
}

// the hours drawn so far of the chart on view, as a loop; or the picture
void ModelViewer::saveLoop() {
    if (shownPicture.isNull()) {
        return;
    }
    if (tileCount() > 0) {   // the tiles side by side, as one picture
        const auto stem = QString::fromStdString(objectModel.model + "_compare_" + objectModel.sector + "_" + objectModel.run);
        // tiles of the same chart (models, runs, members of one chart) are drawn again with one color bar for all, holding the full range seen across them; tiles of different charts keep their own
        const int shownHour = std::atoi(objectModel.getTime().c_str());
        std::vector<std::tuple<string, string, string, string, int, std::vector<string>>> jobs;
        std::vector<GfsRender::Variant> variants;
        bool shared = shownProbe && shownProbe->hasRange;
        double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
        string chart;
        for (int spec = 0; spec <= tileCount() && shared; spec++) {
            const auto job = makeJob(spec, shownHour, false);
            const auto& probe = spec == 0 ? shownProbe : tiles[static_cast<size_t>(spec - 1)]->probe;
            if (!job.ok || !probe || !probe->hasRange || (spec > 0 && job.param != chart)) {
                shared = false;
                break;
            }
            chart = job.param;
            low = std::min(low, probe->fillMin);
            high = std::max(high, probe->fillMax);
            auto variant = job.variant;
            variant.legendRange = true;
            variants.push_back(variant);
            jobs.emplace_back(job.model, job.param, job.sector, job.cycle, job.hour, job.overlays);
        }
        if (shared && high > low) {
            if (!gfsSession) {
                gfsSession = std::make_shared<GfsRender::Session>();
            }
            auto session = gfsSession;
            for (auto& variant : variants) {
                variant.legendLow = low;
                variant.legendHigh = high;
            }
            const auto render = [session, jobs, variants, compose = compositor(900)] (bool, std::vector<QByteArray>&, QByteArray& still) {
                std::vector<QByteArray> out;
                for (size_t i = 0; i < jobs.size(); i++) {
                    const auto& [model, param, sector, cycle, hour, overlays] = jobs[i];
                    string error;
                    out.push_back(GfsRender::png(*session, model, param, sector, cycle, hour, overlays, error, nullptr, variants[i]));
                }
                still = compose(out);
            };
            UtilityAnimationExport::saveWithDialog(this, std::vector<QByteArray>{}, strip->intervalMs(), QByteArray{"to draw"}, stem, QByteArray{}, false, stem, render);
            return;
        }
        const auto picture = compositePicture();   // (the tiles' pictures go as they are)
        UtilityAnimationExport::saveWithDialog(this, std::vector<QByteArray>{}, strip->intervalMs(), picture, stem, QByteArray{}, false, stem);
        return;
    }
    size_t drawnCount = 0;
    for (const auto& t : objectModel.times) {
        drawnCount += frames.count(frameKey(std::atoi(t.c_str())));
    }
    string versus;
    for (const auto& other : picked.overlayModels) {
        versus += "_" + other;
    }
    const auto name = QString::fromStdString(objectModel.model + (versus.empty() ? "" : "_vs" + versus) + "_" + objectModel.param + "_" + objectModel.sector + "_" + objectModel.run);
    // The color bar of an export holds only the values of what is saved: the picture's, or the whole loop's, every hour of it, the smallest at the left and the largest at the right.
    // The pictures are drawn again with that bar; a chart with no fill to range over, or that cannot be drawn again, is saved as it is on view.
    {
        const bool single = drawnCount < 2;
        const int shownHour = std::atoi(objectModel.getTime().c_str());
        std::vector<int> hours;
        if (single) {
            hours.push_back(shownHour);
        } else {
            for (const auto& t : objectModel.times) {   // every hour of the loop, the ones not drawn yet too (they are drawn here, for their values and their place in the loop)
                hours.push_back(std::atoi(t.c_str()));
            }
        }
        bool ranged = shownProbe && shownProbe->hasRange;
        double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
        std::vector<char> known;   // the hours whose range is already known from the picture on view
        for (const int hour : hours) {
            const auto found = frames.find(frameKey(hour));
            const bool has = found != frames.end() && found->second.probe && found->second.probe->hasRange;
            known.push_back(has ? 1 : 0);
            if (has) {
                low = std::min(low, found->second.probe->fillMin);
                high = std::max(high, found->second.probe->fillMax);
            }
        }
        std::vector<GfsRender::Variant> plain;
        std::vector<std::tuple<string, string, string, string, int, std::vector<string>>> jobs;
        for (const int hour : hours) {
            const auto job = makeJob(0, hour, false);
            if (!job.ok || !ranged) {
                ranged = false;
                break;
            }
            plain.push_back(job.variant);
            jobs.emplace_back(job.model, job.param, job.sector, job.cycle, job.hour, job.overlays);
        }
        if (ranged && !jobs.empty()) {
            if (!gfsSession) {
                gfsSession = std::make_shared<GfsRender::Session>();
            }
            auto session = gfsSession;
            const double shownLow = shownProbe->fillMin, shownHigh = shownProbe->fillMax;
            // drawn by the renderer: the one picture, or every hour of the loop
            const auto render = [session, jobs, plain, known, hours, shownHour, low, high, shownLow, shownHigh, glyphs = glyphPainter()] (bool animated, std::vector<QByteArray>& loop, QByteArray& still) {
                std::vector<size_t> wanted;
                for (size_t i = 0; i < hours.size(); i++) {
                    if (animated || hours[i] == shownHour) {
                        wanted.push_back(i);
                    }
                }
                double lo = animated ? low : shownLow, hi = animated ? high : shownHigh;
                if (animated) {
                    for (const size_t i : wanted) {   // an hour not drawn yet: drawn for its values
                        if (!known[i]) {
                            const auto& [model, param, sector, cycle, hour, overlays] = jobs[i];
                            string error;
                            GfsChart::Probe probe;
                            GfsRender::png(*session, model, param, sector, cycle, hour, overlays, error, &probe, plain[i]);
                            if (probe.hasRange) {
                                lo = std::min(lo, probe.fillMin);
                                hi = std::max(hi, probe.fillMax);
                            }
                        }
                    }
                }
                loop.clear();
                still.clear();
                for (const size_t i : wanted) {
                    const auto& [model, param, sector, cycle, hour, overlays] = jobs[i];
                    string error;
                    auto probe = std::make_shared<GfsChart::Probe>();
                    auto variant = plain[i];
                    variant.legendFit = !animated;
                    variant.legendRange = animated;
                    variant.legendLow = lo;
                    variant.legendHigh = hi;
                    const auto bytes = GfsRender::png(*session, model, param, sector, cycle, hour, overlays, error, probe.get(), variant);
                    if (bytes.isEmpty()) {   // one that would not draw: the loop goes without it
                        continue;
                    }
                    const auto picture = glyphs(bytes, probe);
                    if (animated) {
                        loop.push_back(picture);
                    }
                    if (hours[i] == shownHour || still.isEmpty()) {
                        still = picture;
                    }
                }
            };
            UtilityAnimationExport::saveWithDialog(this, std::vector<QByteArray>(single ? 0 : hours.size()), strip->intervalMs(), QByteArray{"to draw"}, name, QByteArray{}, false, name, render);
            return;
        }
    }
    std::vector<QByteArray> loop;
    for (const auto& t : objectModel.times) {
        const auto found = frames.find(frameKey(std::atoi(t.c_str())));
        if (found != frames.end()) {
            loop.push_back(withGlyphs(found->second.picture.png(), found->second.probe));
        }
    }
    UtilityAnimationExport::saveWithDialog(this, loop.size() >= 2 ? loop : std::vector<QByteArray>{}, strip->intervalMs(), withGlyphs(shownPng(), shownProbe), name, QByteArray{}, false, name);
}

// The chart on view drawn again at a larger size: the whole chart, or the box of the part in view (the sector is then that exact box, so the map is drawn for it and not enlarged)
void ModelViewer::saveHighRes() {
    if (shownPicture.isNull() || !shownProbe || !shownProbe->valid()) {
        return;
    }
    // dev aid: WXQT_HIRES=<area 0|1>:<size index 0-3>:<out.png> goes through the same steps without the dialogs, and says how long the screen stayed deaf meanwhile
    const auto devSpec = qEnvironmentVariable("WXQT_HIRES").split(':');
    const bool dev = devSpec.size() >= 3;
    std::shared_ptr<qint64> longestGap;
    if (dev) {
        longestGap = std::make_shared<qint64>(0);
        auto last = std::make_shared<qint64>(QDateTime::currentMSecsSinceEpoch());
        auto * ticker = new QTimer{this};
        ticker->setInterval(50);
        QObject::connect(ticker, &QTimer::timeout, this, [last, longestGap] {
            const auto now = QDateTime::currentMSecsSinceEpoch();
            *longestGap = std::max(*longestGap, now - *last);
            *last = now;
        });
        ticker->start();
    }
    QDialog dialog{this};
    dialog.setWindowTitle("Hi-res picture");
    auto * form = new QFormLayout{&dialog};
    auto * area = new QComboBox{&dialog};
    area->addItems({"The part in view", "The whole chart"});
    area->setCurrentIndex(std::clamp(Utility::readPrefInt("HIRES_AREA", 0), 0, 1));
    auto * size = new QComboBox{&dialog};
    const std::vector<int> widths{2200, 3300, 4400, 6600};
    for (const int w : widths) {
        size->addItem(QString{"%1 pixels wide"}.arg(w), w);
    }
    size->setCurrentIndex(std::clamp(Utility::readPrefInt("HIRES_SIZE", 1), 0, static_cast<int>(widths.size()) - 1));
    form->addRow("Area", area);
    form->addRow("Size", size);
    auto * note = new QLabel{tileCount() > 0 ? "All the tiles are saved, laid out as on the screen. The size is the whole picture's, with each chart at least 1100 pixels wide."
                                           : "A tall area is made smaller than asked: a picture is at most about 40 million pixels.", &dialog};
    note->setWordWrap(true);
    UiStandards::muted(note);
    form->addRow(note);
    auto * buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dev) {
        area->setCurrentIndex(std::clamp(devSpec[0].toInt(), 0, 1));
        size->setCurrentIndex(std::clamp(devSpec[1].toInt(), 0, static_cast<int>(widths.size()) - 1));
    } else if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (!dev) {
        Utility::writePref("HIRES_AREA", std::to_string(area->currentIndex()));
        Utility::writePref("HIRES_SIZE", std::to_string(size->currentIndex()));
    }
    auto job = makeJob(0, std::atoi(objectModel.getTime().c_str()), false);
    job.variant.scale = widths[static_cast<size_t>(size->currentIndex())] / 1100.0;
    job.variant.legendFit = true;   // the color bar holds the values of this picture only
    if (area->currentIndex() == 0) {
        const auto& p = *shownProbe;
        const auto view = image.visibleFraction();
        // the part of the view that is map: the margins (title, legend) are not
        const double left = std::max(view.left(), p.areaLeft / p.imageWidth), right = std::min(view.right(), (p.areaLeft + p.areaWidth) / p.imageWidth);
        const double top = std::max(view.top(), p.areaTop / p.imageHeight), bottom = std::min(view.bottom(), (p.areaTop + p.areaHeight) / p.imageHeight);
        double west = 0, north = 0, east = 0, south = 0;
        if (right > left && bottom > top && p.locate(left, top, west, north) && p.locate(right, bottom, east, south) && east > west && north > south) {
            job.sector = GfsChart::boxId(west, std::max(-85.0, south), east, std::min(85.0, north));
        }
    }
    if (tileCount() > 0) {
        saveHighResTiles(widths[static_cast<size_t>(size->currentIndex())], area->currentIndex() == 0 ? job.sector : string{}, dev ? devSpec[2] : QString{});
        return;
    }
    if (!gfsSession) {
        gfsSession = std::make_shared<GfsRender::Session>();
    }
    auto session = gfsSession;
    const auto render = [session, job, glyphs = glyphPainter()] (bool, std::vector<QByteArray>&, QByteArray& still) {
        string error;
        auto probe = std::make_shared<GfsChart::Probe>();
        still = glyphs(GfsRender::png(*session, job.model, job.param, job.sector, job.cycle, job.hour, job.overlays, error, probe.get(), job.variant), probe);
    };
    if (dev) {   // the save as the dialog would start it, in the format named last (PNG, WEBP, AVIF, JXL ...)
        const auto wanted = devSpec.value(3, "png");
        for (const auto& format : UtilityAnimationExport::formats(false)) {
            if (format.id == wanted) {
                AnimationRenderer::submit(this, format, {}, 100, {}, devSpec[2] + "." + format.ext, UtilityAnimationExport::webpOptionsInUse(),
                                          [render] (std::vector<QByteArray>& frames, QByteArray& still) { render(false, frames, still); });
                break;
            }
        }
        QTimer::singleShot(25000, qApp, [longestGap] {
            qWarning("HIRES: the main thread's longest gap %lld ms", static_cast<long long>(*longestGap));
            QCoreApplication::quit();
        });
        return;
    }
    const auto name = QString::fromStdString(objectModel.model + "_" + objectModel.param + "_" + objectModel.run + "_hires" + std::to_string(static_cast<int>(std::lround(job.variant.scale * 1100.0))));
    UtilityAnimationExport::saveWithDialog(this, std::vector<QByteArray>{}, strip->intervalMs(), QByteArray{"to draw"}, name, QByteArray{}, false, name, render);
}

// Hi-res with the comparison tiles on: every tile drawn again, larger, and put together as on the screen. box: the part in view (all the tiles show the same place), "" for each tile's whole chart.
// totalWidth is the whole picture's, but no chart is drawn narrower than 1100. devOut: the development aid's file, instead of the save dialog.
void ModelViewer::saveHighResTiles(int totalWidth, const string& box, const QString& devOut) {
    const int columns = tileCount() == 3 ? 2 : tileCount() + 1;
    const int cellWidth = std::max(1100, totalWidth / columns);
    const int shownHour = std::atoi(objectModel.getTime().c_str());
    std::vector<Job> jobs;
    std::vector<string> valid;   // for a tile that may fall back on its model's newest run
    // tiles of one chart get one color bar, as in the plain Save
    bool shared = shownProbe && shownProbe->hasRange;
    double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
    string chart;
    for (int spec = 0; spec <= tileCount(); spec++) {
        auto job = makeJob(spec, shownHour, false);
        const auto start = runTime(objectModel.run);
        valid.push_back(job.latestIfMissing && start.isValid() ? start.addSecs(3600LL * shownHour).toString("yyyyMMddHH").toStdString() : string{});
        const auto& probe = spec == 0 ? shownProbe : tiles[static_cast<size_t>(spec - 1)]->probe;
        if (spec == 0) {
            chart = job.param;
        }
        if (!job.ok || !probe || !probe->hasRange || job.param != chart) {
            shared = false;
        } else {
            low = std::min(low, probe->fillMin);
            high = std::max(high, probe->fillMax);
        }
        if (!box.empty()) {
            job.sector = box;
        }
        job.variant.scale = cellWidth / 1100.0;
        jobs.push_back(job);
    }
    for (auto& job : jobs) {
        job.variant.legendFit = !(shared && high > low);
        job.variant.legendRange = !job.variant.legendFit;
        if (job.variant.legendRange) {
            job.variant.legendLow = low;
            job.variant.legendHigh = high;
        }
    }
    if (!gfsSession) {
        gfsSession = std::make_shared<GfsRender::Session>();
    }
    auto session = gfsSession;
    const auto render = [session, jobs, valid, cellWidth, glyphs = glyphPainter(), compose = compositor(cellWidth)] (bool, std::vector<QByteArray>&, QByteArray& still) {
        std::vector<QByteArray> drawn;
        for (size_t i = 0; i < jobs.size(); i++) {
            const auto& job = jobs[i];
            auto probe = std::make_shared<GfsChart::Probe>();
            QByteArray bytes;
            string error;
            if (job.ok) {
                bytes = GfsRender::png(*session, job.model, job.param, job.sector, job.cycle, job.hour, job.overlays, error, probe.get(), job.variant);
                if (bytes.isEmpty() && !valid[i].empty()) {
                    auto variant = job.variant;
                    variant.validTime = valid[i];
                    bytes = GfsRender::png(*session, job.model, job.param, job.sector, string{}, job.hour, job.overlays, error, probe.get(), variant);
                }
            }
            if (i == 0) {
                if (bytes.isEmpty()) {   // the main chart: no picture without it
                    return;
                }
                bytes = glyphs(bytes, probe);
            }
            if (bytes.isEmpty()) {   // said in its place: the picture on the tile may be another chart's
                QImage blank{cellWidth, cellWidth * 2 / 3, QImage::Format_RGB32};
                blank.fill(QColor{225, 225, 225});
                QPainter painter{&blank};
                auto font = painter.font();
                font.setPixelSize(cellWidth / 40);
                painter.setFont(font);
                painter.drawText(blank.rect(), Qt::AlignCenter, "This chart could not be drawn.");
                painter.end();
                QBuffer buffer{&bytes};
                buffer.open(QIODevice::WriteOnly);
                blank.save(&buffer, "PNG");
            }
            drawn.push_back(bytes);
        }
        still = compose(drawn);
    };
    if (!devOut.isEmpty()) {
        std::vector<QByteArray> frames;
        QByteArray picture;
        render(false, frames, picture);
        QFile file{devOut + ".png"};
        if (file.open(QIODevice::WriteOnly)) {
            file.write(picture);
        }
        file.close();
        QCoreApplication::quit();
        return;
    }
    const auto name = QString::fromStdString(objectModel.model + "_compare_" + objectModel.sector + "_" + objectModel.run + "_hires");
    UtilityAnimationExport::saveWithDialog(this, std::vector<QByteArray>{}, strip->intervalMs(), QByteArray{"to draw"}, name, QByteArray{}, false, name, render);
}

// a card over the picture for why the chart is not there (a run that has not posted an hour, a lost connection): plain sentences, not file names
void ModelViewer::showNotice(const string& text) {
    if (mainNotice == nullptr) {
        mainNotice = new QLabel{&image};
        mainNotice->setWordWrap(true);
        mainNotice->setAlignment(Qt::AlignCenter);
        mainNotice->setAttribute(Qt::WA_TransparentForMouseEvents);
        mainNotice->setStyleSheet("QLabel { background-color: rgba(30, 30, 30, 225); color: #f4f4f4; padding: 14px 18px; border-radius: 6px; font-size: 15px; }");
    }
    mainNotice->setText(QString::fromStdString(text));
    const int width = std::clamp(image.width() - 40, 160, 520);
    mainNotice->setFixedWidth(width);
    mainNotice->setFixedHeight(mainNotice->heightForWidth(width) + 4);
    mainNotice->move(std::max(0, (image.width() - mainNotice->width()) / 2), std::max(0, (image.height() - mainNotice->height()) / 3));
    mainNotice->show();
    mainNotice->raise();
    // a model with no run: the one button is the status page, where each model's server and what it answers are
    if (text.find(" run on its server.") != string::npos) {
        if (mainNoticeButton == nullptr) {
            mainNoticeButton = new QPushButton{"Open the model sources status", &image};
            connect(mainNoticeButton, &QPushButton::clicked, this, [this] {
                auto * settings = new SettingsMain{this, [] {}, false, false, nullptr};
                settings->showModelSources();
            });
        }
        mainNoticeButton->adjustSize();
        mainNoticeButton->move(std::max(0, (image.width() - mainNoticeButton->width()) / 2), mainNotice->y() + mainNotice->height() + 8);
        mainNoticeButton->show();
        mainNoticeButton->raise();
    } else if (mainNoticeButton != nullptr) {
        mainNoticeButton->hide();
    }
}

void ModelViewer::hideNotice() {
    if (mainNotice != nullptr) {
        mainNotice->hide();
    }
    if (mainNoticeButton != nullptr) {
        mainNoticeButton->hide();
    }
}

void ModelViewer::showFrame(const Frame& frame) {
    hideNotice();
    if (objectModel.model == "SPCREFS") {
        refreshMembers();   // the members' names are known once a run has been read
    }
    shownPicture = frame.picture;
    shownProbe = frame.probe;
    string chart = objectModel.model + "|" + objectModel.param + "|" + objectModel.sector;
    for (const auto& id : picked.overlays) {
        chart += "|" + id;
    }
    if (frame.picture.isNull()) {   // drawn a moment ago and not yet packed: shown as it is
        image.setPicture(frame.early, chart == lastChart && image.hasImage());
    } else {   // (another hour of the chart on view: the zoom and the place stay)
        image.setPicture(frame.picture, chart == lastChart && image.hasImage());
    }
    lastChart = chart;
    hover->set(frame.probe);
    refreshStationPins();
    hodoTimer.start(120);
    mainCaption->setText(QString::fromStdString(caption(makeJob(0, std::atoi(objectModel.getTime().c_str()), false))));
    QTimer::singleShot(0, this, [this] { alignCaptions(); });
    renderTiles();
}

// the station buttons for the map on view: placed again only when the map itself changed (not for another hour of it)
void ModelViewer::refreshStationPins() {
    if (buttonStations == nullptr || !buttonStations->isChecked() || !shownProbe || !shownProbe->valid()) {
        image.clearPins();
        stationPinKey.clear();
        return;
    }
    const auto& p = *shownProbe;
    const string key = QString{"%1|%2|%3|%4|%5|%6|%7|%8|%9|%10"}.arg(p.west).arg(p.east).arg(p.south).arg(p.north).arg(p.areaLeft).arg(p.areaTop).arg(p.areaWidth)
                           .arg(p.areaHeight).arg(p.imageWidth).arg(p.imageHeight).toStdString();
    if (key == stationPinKey) {
        return;
    }
    stationPinKey = key;
    std::vector<ZoomImage::Pin> pins;
    for (const auto& station : UtilityBufkit::stations()) {
        double fx = 0.0, fy = 0.0;
        if (p.place(station.longitude, station.latitude, fx, fy)) {
            pins.push_back({fx, fy, QString::fromStdString(station.id), QString::fromStdString(station.id) + "  RRFS sounding"});
        }
    }
    image.setPins(pins);
}

// the stations that get a glyph: those in `visible` (fractions of the picture of width x height pixels), the NWS offices' first, then the other US airports, then the rest, none nearer than
// `spacing` pixels to another (up to 150); every station of the feed is a candidate
std::vector<ModelViewer::GlyphPick> ModelViewer::glyphStations(const GfsChart::Probe& probe, const QRectF& visible, double width, double height, double spacing) {
    std::vector<GlyphPick> inView, picks;
    const auto& offices = UtilityBufkit::officeStations();
    for (const auto& station : UtilityBufkit::stations()) {
        double fx = 0.0, fy = 0.0;
        if (probe.place(station.longitude, station.latitude, fx, fy) && visible.contains(QPointF{fx, fy})) {
            inView.push_back({station.id, fx, fy});
        }
    }
    const auto rank = [&offices] (const GlyphPick& pick) {
        return offices.count(pick.id) > 0 ? 0 : (pick.id.size() == 4 && pick.id[0] == 'K' ? 1 : 2);
    };
    std::stable_sort(inView.begin(), inView.end(), [&rank] (const GlyphPick& a, const GlyphPick& b) { return rank(a) < rank(b); });
    for (const auto& pick : inView) {
        if (picks.size() >= 150) {
            break;
        }
        const double x = pick.fx * width, y = pick.fy * height;
        const bool free = std::none_of(picks.begin(), picks.end(), [&] (const GlyphPick& other) {
            return std::hypot(other.fx * width - x, other.fy * height - y) < spacing;
        });
        if (free) {
            picks.push_back(pick);
        }
    }
    return picks;
}

// a picture of the map with the hodographs drawn on it (when the Hodographs button is on): those of the stations whose files have been read, for the picture's own hour
QByteArray ModelViewer::withGlyphs(const QByteArray& bytes, const std::shared_ptr<GfsChart::Probe>& probe) const {
    return glyphPainter()(bytes, probe);
}

std::function<QByteArray(const QByteArray&, const std::shared_ptr<GfsChart::Probe>&)> ModelViewer::glyphPainter() const {
    const bool on = buttonHodos != nullptr && buttonHodos->isChecked();
    return [on, runs = on ? bufkitRuns : decltype(bufkitRuns){}] (const QByteArray& bytes, const std::shared_ptr<GfsChart::Probe>& probe) -> QByteArray {
    if (!on || !probe || !probe->valid() || bytes.isEmpty()) {
        return bytes;
    }
    QImage picture = QImage::fromData(bytes);
    if (picture.isNull()) {
        return bytes;
    }
    const double size = picture.width() * 60.0 / 1100.0;   // as large, against the picture, as on a screen showing it 1100 pixels wide
    const string valid = probe->validUtc.isValid() ? probe->validUtc.toUTC().toString("yyMMdd/HHmm").toStdString() : string{};
    QPainter painter{&picture};
    // inside the chart's frame only (the same mask as on screen)
    painter.setClipRect(QRectF{probe->areaLeft / probe->imageWidth * picture.width(), probe->areaTop / probe->imageHeight * picture.height(),
                               probe->areaWidth / probe->imageWidth * picture.width(), probe->areaWidth > 0.0 ? probe->areaHeight / probe->imageHeight * picture.height() : 0.0});
    int drawn = 0;
    for (const auto& pick : glyphStations(*probe, QRectF{0, 0, 1, 1}, 1100.0, 1100.0 * probe->imageHeight / std::max(1.0, probe->imageWidth), 64.0)) {
        const auto run = runs.find(pick.id);
        if (run == runs.end()) {
            continue;
        }
        const auto& times = run->second->validTimes;
        const auto at = std::find(times.begin(), times.end(), valid);
        std::vector<QPointF> tips;
        QPointF storm;
        double srh = 0.0;
        if (at == times.end() || !HodographGlyph::measure(run->second->profiles[static_cast<size_t>(at - times.begin())], tips, storm, srh)) {
            continue;
        }
        const double x = pick.fx * picture.width(), y = pick.fy * picture.height();
        HodographGlyph::paint(painter, QRectF{x - size / 2.0, y - size / 2.0, size, size}, tips, storm);
        drawn++;
    }
    painter.end();
    if (drawn == 0) {
        return bytes;
    }
    QByteArray out;
    QBuffer buffer{&out};
    buffer.open(QIODevice::WriteOnly);
    picture.save(&buffer, "PNG");
    return out;
    };
}

// the hodograph glyphs: the NWS offices' stations first, then the other airports, none closer than a glyph to another (up to 150); each station's file is read the first time it
// is wanted, four at a time, and the glyph appears when it is in
void ModelViewer::refreshHodographs() {
    const auto clear = [this] {
        for (auto& [id, glyph] : hodoGlyphs) {
            image.removeOverlay(glyph);
        }
        hodoGlyphs.clear();
    };
    if (buttonHodos == nullptr || !buttonHodos->isChecked()) {
        cancelBufkit();
    }
    if (buttonHodos == nullptr || !buttonHodos->isChecked() || !shownProbe || !shownProbe->valid() || !image.hasImage()) {
        clear();
        return;
    }
    const auto& probe = *shownProbe;
    // the glyphs stay inside the chart's own frame: not over the title, the legend or the credits
    image.setOverlayClip(QRectF{probe.areaLeft / probe.imageWidth, probe.areaTop / probe.imageHeight, probe.areaWidth / probe.imageWidth, probe.areaHeight / probe.imageHeight});
    const QRectF visible = image.visibleFraction();
    const QSize size = image.pictureSize();
    const auto picks = glyphStations(probe, visible, size.width(), size.height(), 64.0);
    // what a saved picture of the whole map will need is read too, so it has its glyphs when saved
    for (const auto& pick : glyphStations(probe, QRectF{0, 0, 1, 1}, 1100.0, 1100.0 * probe.imageHeight / std::max(1.0, probe.imageWidth), 64.0)) {
        if (bufkitRuns.count(pick.id) == 0 && bufkitAsked.insert(pick.id).second) {
            bufkitQueue.push_back(pick.id);
        }
    }
    // the picture's hour as BUFKIT writes it: yymmdd/hhmm UTC
    const string valid = probe.validUtc.isValid() ? probe.validUtc.toUTC().toString("yyMMdd/HHmm").toStdString() : string{};
    std::set<string> wanted;
    for (const auto& pick : picks) {
        const string& id = pick.id;
        wanted.insert(id);
        const auto run = bufkitRuns.find(id);
        if (run == bufkitRuns.end()) {
            if (bufkitAsked.insert(id).second) {
                bufkitQueue.push_back(id);
            }
            continue;
        }
        const auto& times = run->second->validTimes;
        const auto at = std::find(times.begin(), times.end(), valid);
        std::vector<QPointF> tips;
        QPointF storm;
        double srh = -9999.0;
        const bool have = at != times.end() &&
            HodographGlyph::measure(run->second->profiles[static_cast<size_t>(at - times.begin())], tips, storm, srh);
        auto glyph = hodoGlyphs.find(id);
        if (!have) {
            if (glyph != hodoGlyphs.end()) {
                image.removeOverlay(glyph->second);
                hodoGlyphs.erase(glyph);
            }
            continue;
        }
        if (glyph == hodoGlyphs.end()) {
            auto * created = new HodographGlyph{nullptr, QString::fromStdString(id)};
            QObject::connect(created, &HodographGlyph::clicked, this, [this] (const QString& station) {
                new SoundingViewer{this, "RRFS", station.toStdString(), shownProbe ? shownProbe->validUtc : QDateTime{}};
            });
            image.addOverlay(created, pick.fx, pick.fy);
            glyph = hodoGlyphs.emplace(id, created).first;
        } else {
            image.moveOverlay(glyph->second, pick.fx, pick.fy);
        }
        glyph->second->set(tips, storm, srh);
    }
    for (auto it = hodoGlyphs.begin(); it != hodoGlyphs.end();) {   // the stations no longer in view
        if (wanted.count(it->first) == 0) {
            image.removeOverlay(it->second);
            it = hodoGlyphs.erase(it);
        } else {
            ++it;
        }
    }
    pumpBufkit();
}

void ModelViewer::cancelBufkit() {
    if (bufkitQueue.empty() && bufkitRunning == 0) {
        return;
    }
    for (const auto& id : bufkitQueue) {
        bufkitAsked.erase(id);   // never started: asked for again when the button goes on
    }
    bufkitQueue.clear();
    if (bufkitRunning > 0) {
        NetManager::cancelOwner(&bufkitOwner);   // the files on their way: their callers get an empty answer, the tasks end, and the stations are asked for again next time
        for (auto it = bufkitAsked.begin(); it != bufkitAsked.end();) {
            it = bufkitRuns.count(*it) == 0 ? bufkitAsked.erase(it) : std::next(it);
        }
    }
}

void ModelViewer::pumpBufkit() {
    while (bufkitRunning < 4 && !bufkitQueue.empty()) {
        const string id = bufkitQueue.front();
        bufkitQueue.pop_front();
        bufkitRunning++;
        auto run = std::make_shared<UtilityBufkit::Run>();
        auto ok = std::make_shared<bool>(false);
        new FutureVoid{this,
            [run, ok, id, owner = static_cast<const void *>(&bufkitOwner)] {
                const NetPriority::Carry station{2, owner};   // background, and the Hodographs button's own: cancelOwner(owner) stops these and nothing else
                string error;
                *ok = UtilityBufkit::fetchLatest("RRFS", id, *run, error);
            },
            [this, run, ok, id] {
                bufkitRunning--;
                if (buttonHodos == nullptr || !buttonHodos->isChecked()) {
                    bufkitAsked.erase(id);
                    if (*ok) {
                        bufkitRuns[id] = run;   // it did arrive: kept for when the button goes on again
                    }
                    return;
                }
                if (*ok) {
                    bufkitRuns[id] = run;
                    hodoTimer.start(150);
                }
                pumpBufkit();
            }};
    }
}

// a time chosen on the timeline: the same as choosing it in the list
void ModelViewer::selectHour(int index) {
    if (index < 0 || index >= static_cast<int>(objectModel.times.size())) {
        return;
    }
    if (variant.kind == GfsRender::Variant::Kind::Max) {   // another hour: the plain chart again
        variant = {};
        variantKey.clear();
    }
    comboboxTime.block();
    comboboxTime.setIndex(static_cast<size_t>(index));
    comboboxTime.unblock();
    changeTime(static_cast<size_t>(index));
}

void ModelViewer::startPlaying(bool on) {
    playing = on;
    ++prefetchGeneration;
    if (on) {
        playTimer.start(strip->intervalMs());
        prefetch(prefetchGeneration);
    } else {
        playTimer.stop();
    }
}

// Draws the hours ahead of the one shown, one at a time, so that play runs from drawn frames; it stops when everything is drawn or the chart changes.
void ModelViewer::storeFrame(const string& key, const Frame& frame) {
    const auto size = [] (const Frame& f) { return f.picture.memory() + (f.probe ? f.probe->memory() : 0); };
    if (const auto old = frames.find(key); old != frames.end()) {
        frameBytes -= std::min(frameBytes, size(old->second));
    } else {
        frameOrder.push_back(key);
    }
    frames[key] = frame;
    frameBytes += size(frame);
    // a loop of a whole run has to fit: the frames may hold 300 MB (a few hundred for a regional chart, fewer for a global one); the oldest go first
    while (frameBytes > 300u * 1024 * 1024 && frameOrder.size() > 1) {
        if (const auto oldest = frames.find(frameOrder.front()); oldest != frames.end()) {
            frameBytes -= std::min(frameBytes, size(oldest->second));
            frames.erase(oldest);
        }
        frameOrder.pop_front();
    }
}

// How many hours ahead of the one shown to draw without being asked, from the setting: nothing but the neighbours (the default: the next two hours and the one before) or not even those ("off"),
// 12 or 24 hours, the whole run, or "auto": what suits the model: the registry says how far it goes (24 for the GFS, 12 for the 84 hour RRFS) and how long the run is (a run under a day is drawn whole).
int ModelViewer::preloadAhead() const {
    const auto mode = Utility::readPref("MODEL_PRELOAD", "around");
    if (mode == "around" || mode == "off") return 0;
    if (mode == "12") return 12;
    if (mode == "24") return 24;
    if (mode == "all") return 100000;
    const auto * def = GfsModels::find(objectModel.model);
    const int cycle = std::atoi(objectModel.run.c_str());
    if (const auto * product = GfsChart::product(objectModel.param, objectModel.model); product != nullptr && GfsChart::needs(*product, 24).size() > 40) {
        return 4;   // a chart that reads every member (31 of them, several fields each): a few hours ahead, not the run (an hour is some seconds of work, hundreds of requests)
    }
    if (def && def->runLength && def->runLength(cycle) <= 24) {
        return 100000;
    }
    return def ? def->preloadHours : 24;
}

void ModelViewer::refreshLoaded() {
    if (!strip || strip->count() < 2 || !GfsRender::handles(objectModel.model, objectModel.param)) {
        return;
    }
    std::vector<bool> ready;
    int have = 0, wanted = 0;
    const int now = std::atoi(objectModel.getTime().c_str());
    const int ahead = preloadAhead();
    int last = now;
    for (const auto& t : objectModel.times) {
        const int hour = std::atoi(t.c_str());
        const bool isReady = hourReady(hour);
        ready.push_back(isReady);
        have += isReady;
        if (hour >= now && hour <= now + ahead) {
            wanted++;
            last = hour;
        }
    }
    int windowReady = 0;
    for (size_t i = 0; i < objectModel.times.size(); i++) {
        const int hour = std::atoi(objectModel.times[i].c_str());
        if (ready[i] && hour >= now && hour <= last) {
            windowReady++;
        }
    }
    strip->setLoaded(ready, windowReady < wanted && ahead > 0 ? QString{"Drawing %1 of %2"}.arg(windowReady).arg(wanted) : QString{"%1 of %2 frames ready"}.arg(have).arg(objectModel.times.size()));
}

// Draws the hours after the one shown (and the one before it) without being asked, a few at a time, with the network's "ahead" priority: what is on screen is always served first. While playing,
// every hour of the loop as far as it gets; otherwise the neighbours first and then as far ahead as the setting says. It stops when they are drawn or the chart changes.
void ModelViewer::prefetch(int generation) {
    if (generation != prefetchGeneration || !strip->isVisible() || variant.kind == GfsRender::Variant::Kind::Max || !GfsRender::handles(objectModel.model, objectModel.param)) {
        return;
    }
    if (Utility::readPref("MODEL_PRELOAD", "around") == "off") {   // nothing is drawn but what is asked for
        refreshLoaded();
        return;
    }
    const int n = strip->count();
    if (n < 2) {
        return;
    }
    std::vector<int> candidates;
    if (playing) {
        for (int i = 1; i <= n; i++) {
            candidates.push_back((strip->current() + i) % n);
        }
    } else {
        for (const int d : {1, -1, 2}) {
            const int index = strip->current() + d;
            if (index >= 0 && index < n) {
                candidates.push_back(index);
            }
        }
        const int ahead = preloadAhead();
        const int now = std::atoi(objectModel.getTime().c_str());
        for (int index = strip->current() + 3; index < n && ahead > 0; index++) {
            if (std::atoi(objectModel.times[static_cast<size_t>(index)].c_str()) - now > ahead) {
                break;
            }
            candidates.push_back(index);
        }
    }
    const int specs = 1 + tileCount();
    const size_t limit = std::min<size_t>(6, (playing || preloadAhead() > 0 ? 3 : 1) * static_cast<size_t>(specs));
    for (const int index : candidates) {
        const int mainHour = std::atoi(objectModel.times[static_cast<size_t>(index)].c_str());
        for (int spec = 0; spec < specs; spec++) {   // the chart of each tile
            if (inFlight.size() >= limit) {
                break;
            }
            const auto job = makeJob(spec, mainHour, true);
            const auto key = job.key;
            if (!job.ok || frames.count(key) || failedAhead.count(key) || inFlight.count(key)) {
                continue;
            }
            inFlight.insert(key);
            if (!gfsSession) {
                gfsSession = std::make_shared<GfsRender::Session>();
            }
            auto session = gfsSession;
            auto result = std::make_shared<std::pair<PackedPicture, string>>();
            auto probe = std::make_shared<GfsChart::Probe>();
            new FutureVoid{this, [=, this] {
                               const NetManager::Scope aheadScope{NetManager::Priority::Ahead};   // behind whatever the user is waiting for
                               result->first = drawFrame(*session, job.model, job.param, job.sector, job.cycle, job.hour, job.overlays, result->second, probe.get(), job.variant);
                           },
                           [this, result, probe, key, generation] {
                               inFlight.erase(key);
                               if (result->first.isNull()) {   // no chart at this hour (or the request was dropped as the view changed): not asked for again until the view changes
                                   failedAhead.insert(key);
                                   if (playing && generation == prefetchGeneration && inFlight.empty()) {
                                       startPlaying(false);
                                       strip->stop();
                                   }
                               } else {
                                   storeFrame(key, {result->first, probe, {}});
                               }
                               refreshLoaded();
                               prefetch(prefetchGeneration);
                           }};
        }
    }
    refreshLoaded();
}

// A run longer than ten days (the CFS: 6984 hours) is labelled by the date of each hour, MM-DD, in the strip and the list: the hours mean nothing at that length. The list also has the weekday and
// the clock, and the day of the run.
std::string ModelViewer::hourText(const std::string& timeItem, bool forList) const {
    const int hour = std::atoi(timeItem.c_str());
    const bool longRun = !objectModel.times.empty() && std::atoi(objectModel.times.back().c_str()) > 240;
    if (!longRun) {
        return forList ? timeItem : WString::split(timeItem, " ")[0];
    }
    const auto run = runTime(objectModel.run);
    if (!run.isValid()) {
        return WString::split(timeItem, " ")[0];
    }
    // the valid time as the program writes times elsewhere: UTC, "10-28-00z"; the list also gives the day of the week, the local time and the days from the run
    const auto utc = run.addSecs(3600LL * hour).toUTC();
    const auto date = utc.toString("MM-dd-HH").toStdString() + "z";
    if (!forList) {
        return date;
    }
    const auto local = utc.toLocalTime();
    return date + "  " + utc.toString("ddd").toStdString() + "  (" + std::to_string(local.time().hour() % 12 == 0 ? 12 : local.time().hour() % 12) + (local.time().hour() >= 12 ? "pm" : "am") + " local)   day " + QString::number(hour / 24.0, 'f', hour % 24 == 0 ? 0 : 2).toStdString();
}

// The plume under the chart of the CFS and GEFS pages: at the point clicked, or the first saved location; the model of the page picks the plume's (CFS: the nine month runs, GEFS: the members).
void ModelViewer::updatePlumePanel() {
    if (plumePanel == nullptr || buttonPlume == nullptr) {
        return;
    }
    const auto& id = objectModel.model;
    const bool analysis = id == "CFS-ANL";   // (an analysis has no forecast to plume)
    const string setting = Utility::readPref("MODEL_PLUME_PANE", "auto");   // "on", "off", or "auto": on for the CFS, CFS30, GEFS, EC46 and SEAS5 pages
    const bool wanted = !analysis && (setting == "on" || (setting == "auto" && (id == "CFS" || id == "CFS30" || id == "GEFS" || id == "EC46" || id == "SEAS5")));
    buttonPlume->setEnabled(!analysis);
    buttonPlume->setChecked(wanted);
    const bool first = wanted && !plumePanel->isVisible();
    plumePanel->setVisible(wanted);
    if (first) {   // the chart keeps its room: half and half to begin with, the person moves the bar
        QTimer::singleShot(0, this, [this] { panes->setSizes({std::max(480, panes->width() / 2), std::max(520, panes->width() / 2)}); });
    }
    if (!wanted) {
        return;
    }
    if (first) {
        const auto places = Location::getListLatLons();
        const double lat = haveClicked ? clickedLat : (places.empty() ? 39.1 : places.front().lat()), lon = haveClicked ? clickedLon : (places.empty() ? -94.6 : places.front().lon());
        plumePanel->setPoint(lat, lon);
    }
    plumePanel->setModel(id == "CFS" || id == "CFS30" ? "cfs" : id == "EC46" ? "ec46" : id == "SEAS5" ? "seas5" : id.compare(0, 4, "GEFS") == 0 ? "gefs" : "gfs");
    const auto run = runTime(objectModel.run);   // the chart's run: the plume follows it unless the person has it take the newest
    if (run.isValid()) {
        plumePanel->setPageRun(run.toString("yyyyMMdd").toStdString(), run.toString("HH").toStdString(), id == "CFS" || id == "CFS30" || id == "GEFS");
    }
}

void ModelViewer::refreshTimeStrip() {
    frames.clear();   // a refreshed run: draw the frames again
    frameOrder.clear();
    frameBytes = 0;
    failedAhead.clear();
    std::vector<string> labels;
    for (const auto& t : objectModel.times) {
        labels.push_back(hourText(t, false));
    }
    strip->setTimes(labels, static_cast<int>(comboboxTime.getIndex()));
    updatePlumePanel();
    strip->setVisible(GfsRender::drawsModel(objectModel.model));
    refreshLoaded();
}

// The NBM's hourly runs (01Z, 13Z ...) make only the 1 hour fields: the 12 hour extremes and the 6 / 12 hour chances are in the 00, 06, 12 and 18Z runs. A chart of those moves the run to
// the newest main run at or before the one chosen, and the amber line above the timeline says what happened and how to undo it; another chart puts the run back.
void ModelViewer::applyMainRunRule() {
    if (!strip) {
        return;
    }
    const auto * product = GfsRender::drawsModel(objectModel.model) ? GfsChart::product(objectModel.param, objectModel.model) : nullptr;
    const auto hourOf = [] (const string& run) { return run.size() >= 2 ? std::atoi(run.substr(0, 2).c_str()) : -1; };
    const auto select = [this] (const string& run) {
        objectModel.run = run;
        comboboxRun.block();
        comboboxRun.setIndexByValue(run);
        comboboxRun.unblock();
    };
    const int step = product != nullptr ? product->mainCycleStep : 0;
    const string chosen = runSwappedFrom.empty() ? objectModel.run : runSwappedFrom;   // the run the person has, whatever a chart moved the screen to
    QStringList notes;
    if (step > 0 && hourOf(chosen) >= 0 && hourOf(chosen) % step != 0) {
        const auto chosenTime = runTime(chosen);
        string best;
        QDateTime bestTime;
        for (const auto& run : objectModel.runs) {
            const auto t = runTime(run);
            if (hourOf(run) % step == 0 && t.isValid() && chosenTime.isValid() && t <= chosenTime && (!bestTime.isValid() || t > bestTime)) {
                best = run;
                bestTime = t;
            }
        }
        const QString only = step == 12 ? "00 and 12Z" : "00, 06, 12 and 18Z";
        if (!best.empty()) {
            runSwappedFrom = chosen;
            select(best);
            notes << QString::fromStdString("This chart is drawn from the " + best + " run, not the " + chosen + " one: " + product->label + " exists only in the ") + only +
                         QString::fromStdString(" runs (the others carry 1 hour fields only). Choose another chart and the run goes back to " + chosen + ".");
        } else {
            notes << QString::fromStdString("No ") + (step == 12 ? "00 or 12Z" : "00, 06, 12 or 18Z") + QString::fromStdString(" run is in the list: " + product->label + " exists only in those runs.");
        }
    } else if (!runSwappedFrom.empty()) {   // a chart that does not need it: the run the person had
        if (std::find(objectModel.runs.begin(), objectModel.runs.end(), runSwappedFrom) != objectModel.runs.end()) {
            select(runSwappedFrom);
        }
        runSwappedFrom.clear();
    }
    // a chart of a period that ends at the hour has it only at some hours: the timeline moves to the next one
    const int period = product != nullptr ? product->periodHours : 0;
    if (period > 0) {
        const int shown = std::atoi(objectModel.getTime().c_str());
        const int cycle = std::max(hourOf(objectModel.run), 0);
        const int endHour = product->periodEndHourUtc;
        const auto has = [&] (int hour) { return hour >= period && hour % period == 0 && (endHour < 0 || (cycle + hour) % 24 == endHour); };
        if (!has(shown)) {
            int target = -1;   // the next hour that has it, else the last one before
            int bestBefore = -1;
            for (const auto& t : objectModel.times) {
                const int h = std::atoi(t.c_str());
                if (has(h) && h >= shown && (target < 0 || h < target)) {
                    target = h;
                }
                if (has(h) && h < shown && h > bestBefore) {
                    bestBefore = h;
                }
            }
            if (target < 0) {
                target = bestBefore;
            }
            for (size_t i = 0; target >= 0 && i < objectModel.times.size(); i++) {
                if (std::atoi(objectModel.times[i].c_str()) == target) {
                    comboboxTime.block();
                    comboboxTime.setIndex(i);
                    comboboxTime.unblock();
                    objectModel.setTimeIdx(i);
                    QString every = QString{"every %1 hours"}.arg(period);
                    if (endHour >= 0) {
                        every = QString{"the forecast hours that end at %1Z (every %2 hours)"}.arg(endHour, 2, 10, QChar{'0'}).arg(24);
                    }
                    notes << QString{"This chart is of the %1 hours that end at the forecast hour, and the %2Z run has it at %3: the timeline moved from F%4 to F%5."}
                                 .arg(period).arg(cycle, 2, 10, QChar{'0'}).arg(every).arg(shown, 3, 10, QChar{'0'}).arg(target, 3, 10, QChar{'0'});
                    break;
                }
            }
        }
    }
    strip->setNotice(notes.join("\n"));
}

// The hours of the list as far as the run on show goes: a model whose runs differ in length (the RRFS: 84 hours from 00, 06, 12 and 18Z, 18 from the others) lists only the hours
// the run has; an hour past its end moves to its last hour
void ModelViewer::fitHoursToRun() {
    const bool grib = GfsRender::drawsModel(objectModel.model);
    if (allTimes.empty()) {
        return;
    }
    std::vector<string> wanted = allTimes;
    if (grib && objectModel.run.size() >= 2 && std::isdigit(static_cast<unsigned char>(objectModel.run[0]))) {
        // the rules of the model and the chart (the length of this run, a period that ends at the hour), then what the run's data has: the same answer as the map's chart layer (ChartHours)
        std::vector<int> listed;
        for (const auto& t : allTimes) {
            listed.push_back(std::atoi(t.c_str()));
        }
        const auto rules = ChartHours::rules(objectModel.model, objectModel.param, std::atoi(objectModel.run.substr(0, 2).c_str()), listed);
        wanted.clear();
        for (const auto& t : allTimes) {
            if (std::find(rules.hours.begin(), rules.hours.end(), std::atoi(t.c_str())) != rules.hours.end()) {
                wanted.push_back(t);
            }
        }
        if (wanted.empty()) {
            wanted = allTimes;
        }
        if (runTime(objectModel.run).isValid() && GfsRender::handles(objectModel.model, objectModel.param)) {
            const auto key = hoursKey();
            if (hourBook.wantsAsking(key)) {
                askHours(wanted);
            }
            if (const auto * known = hourBook.find(key); known != nullptr && !known->hours.empty()) {
                std::vector<string> kept;
                for (const auto& t : wanted) {
                    if (std::find(known->hours.begin(), known->hours.end(), std::atoi(t.c_str())) != known->hours.end()) {
                        kept.push_back(t);
                    }
                }
                if (!kept.empty()) {
                    wanted = kept;
                }
            }
        }
    }
    if (tilesShow() == TilesShow::Models) {   // the same hour on every tile: only the hours that every model on show has (an hourly RRFS beside a 3 hourly GFS steps F000, F003, F006 ...)
        std::vector<string> common;
        for (const auto& t : wanted) {
            const int hour = std::atoi(t.c_str());
            bool all = true;
            for (int i = 0; i < tileCount() && all; i++) {
                const auto * def = tileSpecs[static_cast<size_t>(i)].model.empty() ? nullptr : GfsModels::find(tileSpecs[static_cast<size_t>(i)].model);
                if (def == nullptr || def->hours.empty()) {
                    continue;
                }
                all = std::any_of(def->hours.begin(), def->hours.end(), [hour] (const auto& range) { return hour >= range.from && hour <= range.to && (hour - range.from) % std::max(1, range.step) == 0; });
            }
            if (all) {
                common.push_back(t);
            }
        }
        if (!common.empty()) {
            wanted = common;
        }
    }
    const int shown = std::atoi(objectModel.getTime().c_str());
    size_t index = 0;
    for (size_t i = 0; i < wanted.size(); i++) {
        if (std::atoi(wanted[i].c_str()) <= shown) {
            index = i;   // the same hour, else the last one the run has
        }
    }
    bool sameTime = false;   // the run or the model was changed: the hour of this run that is the valid time that was on show
    if (wantValid.isValid()) {
        if (const auto start = runTime(objectModel.run); start.isValid() && start.secsTo(wantValid) % 3600 == 0) {
            const long target = static_cast<long>(start.secsTo(wantValid) / 3600);
            for (size_t i = 0; i < wanted.size(); i++) {
                if (std::atoi(wanted[i].c_str()) == target) {
                    index = i;
                    sameTime = true;
                }
            }
        }
        if (!sameTime && objectModel.timeCarried) {   // a time from another page: the nearest hour, when this model has none at that very time
            std::vector<int> seconds;
            for (const auto& t : wanted) {
                seconds.push_back(3600 * std::atoi(t.c_str()));
            }
            if (const int near = PageLink::timeIn(wantValid, runTime(objectModel.run), seconds); near >= 0) {
                index = static_cast<size_t>(near);
                sameTime = true;
            }
        }
    }
    if (wanted == objectModel.times) {
        if (sameTime && static_cast<int>(index) != objectModel.timeIdx) {
            objectModel.setTimeIdx(static_cast<int>(index));
            comboboxTime.block();
            comboboxTime.setIndex(index);
            comboboxTime.unblock();
        }
        return;
    }
    objectModel.times = wanted;
    objectModel.setTimeIdx(static_cast<int>(index));
    comboboxTime.block();
    comboboxTime.setList(objectModel.times);
    {
        vector<string> shown;
        for (const auto& t : objectModel.times) {
            shown.push_back(hourText(t, true));
        }
        comboboxTime.setLabels(shown);
    }
    comboboxTime.setIndex(index);
    comboboxTime.unblock();
    if (strip) {
        refreshTimeStrip();
    }
    if (pendingMax) {   // the day's maximum handed over before the hours were known
        pendingMax = false;
        QTimer::singleShot(0, this, [this] { showMax(false); });
    }
}

string ModelViewer::hoursKey() const {
    const auto when = runTime(objectModel.run);
    return ChartHours::Book::key(objectModel.model, when.isValid() ? when.toString("yyyyMMddHH").toStdString() : objectModel.run, objectModel.param, GfsModels::isStormModel(objectModel.model) ? objectModel.sector : string{});
}

// which of the hours the run has the chart on show for (SPC's store: its time axes; the other models: the run's indexes), asked in the background and kept in the book; the list is fitted to the
// answer when it comes, and asked again every five minutes while hours are still missing (a run being uploaded). The map's chart layer asks the same question of the same code.
void ModelViewer::askHours(const std::vector<string>& hourList) {
    const auto when = runTime(objectModel.run);
    if (!when.isValid()) {
        return;
    }
    const auto key = hoursKey();
    if (!hourBook.begin(key)) {
        return;
    }
    if (!gfsSession) {
        gfsSession = std::make_shared<GfsRender::Session>();
    }
    const auto session = gfsSession;
    const auto model = objectModel.model, param = objectModel.param, storm = GfsModels::isStormModel(model) ? objectModel.sector : string{};
    const auto runId = when.toString("yyyyMMddHH").toStdString();
    auto hours = std::make_shared<std::vector<int>>();
    std::vector<int> asked;
    for (const auto& t : hourList) {
        asked.push_back(std::atoi(t.c_str()));
    }
    new FutureVoid{this, [session, model, param, runId, storm, asked, hours] { *hours = ChartHours::present(*session, model, param, runId, asked, storm); }, [this, key, hours, asked] {
        hourBook.put(key, *hours, asked.size());
        const auto before = objectModel.getTime();
        fitHoursToRun();
        if (objectModel.getTime() != before) {
            reload();
        }
    }};
}

// The charts the newest run of the model does not have (the list of a model is what it can be drawn for, which is not always what the run carries: a field a model leaves out, a model whose run
// lacks a variable): asked of the run's index once per run, and left out of the pickers when the answer comes
void ModelViewer::askAbsent() {
    const auto when = runTime(objectModel.run);
    if (!when.isValid() || !GfsRender::drawsModel(objectModel.model)) {
        return;
    }
    const auto model = objectModel.model;
    const auto runId = when.toString("yyyyMMddHH").toStdString();
    const auto key = model + "|" + runId;
    if (absentCharts.find(key) != absentCharts.end()) {
        return;
    }
    absentCharts[key];   // (asked: not asked again while this runs)
    if (!gfsSession) {
        gfsSession = std::make_shared<GfsRender::Session>();
    }
    const auto session = gfsSession;
    const auto charts = objectModel.params;
    auto found = std::make_shared<std::set<string>>();
    new FutureVoid{this, [session, model, runId, charts, found] { *found = ChartHours::absent(*session, model, runId, charts); }, [this, key, found] {
        absentCharts[key] = *found;
        if (qEnvironmentVariableIsSet("WXQT_DEBUG_ABSENT")) {   // (a development aid)
            std::string list;
            for (const auto& id : *found) {
                list += " " + id;
            }
            std::fprintf(stderr, "ABSENT %s: %d charts left out:%s\n", key.c_str(), static_cast<int>(found->size()), list.c_str());
        }
    }};
}

bool ModelViewer::chartAbsent(const string& id) const {
    const auto when = runTime(objectModel.run);
    if (!when.isValid() || id == objectModel.param) {
        return false;
    }
    const auto found = absentCharts.find(objectModel.model + "|" + when.toString("yyyyMMddHH").toStdString());
    return found != absentCharts.end() && found->second.count(id) > 0;
}

void ModelViewer::reload() {
    if (objectModel.sector != objectModel.carriedSector) {
        objectModel.carriedSector.clear();   // the person chose another area
    }
    applyMainRunRule();
    askAbsent();
    fitHoursToRun();
    if (buttonPlace != nullptr) {
        buttonPlace->setVisible(objectModel.sector.compare(0, 6, "LOCAL:") == 0);
    }
    if (buttonSubhourly != nullptr) {
        {   // the models whose 15 minute files are read
            const auto * def = GfsModels::find(objectModel.model);
            buttonSubhourly->setVisible(def != nullptr && def->subhourly);
        }
    }
    if (buttonRange != nullptr) {
        buttonRange->setVisible((objectModel.model.compare(0, 4, "RTMA") == 0 && objectModel.model != "RTMA-RU") || objectModel.model.compare(0, 4, "URMA") == 0);   // (the 15 minute analyses have the 15 minute viewer)
    }
    if (buttonOnMap != nullptr) {
        buttonOnMap->setVisible(GfsRender::drawsModel(objectModel.model) && GfsRender::handles(objectModel.model, objectModel.param));
    }
    if (checkRadii != nullptr) {
        const bool storm = GfsModels::isStormModel(objectModel.model);
        checkRadii->setVisible(storm);
        buttonIntensity->setVisible(storm && Hafs::isStormId(objectModel.sector));
        buttonStormPage->setVisible(storm && !Hafs::nhcId(objectModel.sector, 2000).empty());
    }
    if (comboLocalKm != nullptr) {   // the size of an area round a saved location, beside it
        double lat = 0, lon = 0, km = 0;
        string name;
        const bool local = GfsChart::parseLocalId(objectModel.sector, lat, lon, km, name);
        const bool pointArea = haveClicked && GfsRender::drawsModel(objectModel.model) && !GfsModels::isStormModel(objectModel.model);   // (a clicked point can be the center of an area too)
        actionLocalKm->setVisible(local || pointArea);
        if (buttonAroundPoint != nullptr) {
            buttonAroundPoint->setVisible(pointArea);
        }
        if (!local) {
            const int at = comboLocalKm->findData(std::clamp(Utility::readPrefInt("MODEL_LOCAL_KM", 600), 100, 5000));
            comboLocalKm->blockSignals(true);
            comboLocalKm->setCurrentIndex(at >= 0 ? at : comboLocalKm->findData(600));
            comboLocalKm->blockSignals(false);
        }
        if (local) {
            const int at = comboLocalKm->findData(static_cast<int>(km));
            comboLocalKm->blockSignals(true);
            if (at >= 0) {
                comboLocalKm->setCurrentIndex(at);
            } else {
                comboLocalKm->addItem(QString::number(static_cast<int>(km)) + " km square", static_cast<int>(km));
                comboLocalKm->setCurrentIndex(comboLocalKm->count() - 1);
            }
            comboLocalKm->blockSignals(false);
        }
    }
    if (strip) {
        strip->setCurrent(static_cast<int>(comboboxTime.getIndex()));
    }
    objectModel.writePrefs();
    refreshLoaded();   // the bar of drawn hours is of what is asked for now (another chart, run or area has its own frames: until this, it showed the last one's)
    const auto shownIndex = comboboxTime.getIndex();
    setTitle(objectModel.model + " - " + sectorLabel(objectModel.sector) + (shownIndex >= 0 && static_cast<size_t>(shownIndex) < objectModel.times.size() ? " " + objectModel.times[static_cast<size_t>(shownIndex)] : string{}) +
             (runSwappedFrom.empty() ? string{} : "  (shown from the " + objectModel.run + " run: the " + runSwappedFrom + " run does not have this chart)"));
    if (GfsRender::handles(objectModel.model, objectModel.param)) {
        // the GFS charts are drawn here from the GRIB data
        const int mine = ++drawing;
        hideNotice();
        NetManager::cancelQueued(NetManager::Priority::Ahead);   // the hours being read ahead for the view that was: dropped, so what is wanted now is not behind them
        failedAhead.clear();
        if (!gfsSession) {
            gfsSession = std::make_shared<GfsRender::Session>();   // its folder goes when this screen does
        }
        auto session = gfsSession;
        string runToDraw = objectModel.run;
        if (pinnedValid.isValid() && objectModel.model == pinnedModel) {   // a run of the past: its date as well, not "the newest 18Z"
            const auto t = runTime(objectModel.run);
            if (t.isValid()) {
                runToDraw = t.toString("yyyyMMddHH").toStdString();
            }
        }
        const auto model = objectModel.model, param = objectModel.param, sector = objectModel.sector, run = runToDraw;
        const auto overlayIds = picked.overlays;
        auto shownVariant = variant;
        shownVariant.scale = ChartResolution::scale();   // the size the charts are drawn at (the key of this frame has it)
        if (const auto colon = picked.crossFill.find(':'); colon != string::npos && shownVariant.kind == GfsRender::Variant::Kind::None) {   // another model's field over the chart: the
            shownVariant.crossModel = picked.crossFill.substr(0, colon);   // frame key has it (frameKey), so the picture must too (it was drawn without it, 16 Nov 2026, though the button named the field)
            shownVariant.crossChart = picked.crossFill.substr(colon + 1);
            shownVariant.fadeFill = picked.fadeFill;
        }
        const int hour = std::atoi(objectModel.getTime().c_str());
        if (const auto cached = frames.find(frameKey(hour)); cached != frames.end()) {   // drawn already (play, or a visit before)
            showFrame(cached->second);
            prefetch(prefetchGeneration);
            return;
        }
        const auto key = frameKey(hour);
        auto result = std::make_shared<std::pair<PackedPicture, string>>();
        auto probe = std::make_shared<GfsChart::Probe>();
        // the picture is shown as soon as it is drawn; it is packed (the frame kept for play, saves and the other screens) on the same thread without holding it up
        auto shownEarly = std::make_shared<bool>(false);
        // (this runs on the drawing thread, which a closed screen does not wait for: postToGui looks for the screen on its own thread)
        QPointer<ModelViewer> self{this};
        shownVariant.imageReady = [self, mine, probe, shownEarly] (const QImage& picture) {
            postToGui(self, [self, mine, probe, shownEarly, picture] {
                if (mine == self->drawing) {
                    *shownEarly = true;
                    Frame early;
                    early.probe = probe;
                    early.early = picture;
                    self->showFrame(early);
                }
            });
        };
        new FutureVoid{this, [=, this] { result->first = drawFrame(*session, model, param, sector, run, hour, overlayIds, result->second, probe.get(), shownVariant); },
                       [this, result, mine, probe, key, shownEarly] {
                           if (mine == drawing && !result->first.isNull()) {
                               storeFrame(key, {result->first, probe, {}});
                               if (*shownEarly) {   // already on screen: it only gets its packed picture (the save menu, the exports)
                                   shownPicture = result->first;
                                   image.setSourcePicture(result->first);
                               } else {
                                   showFrame(frames[key]);
                               }
                               prefetch(prefetchGeneration);
                           } else if (mine == drawing) {
                               const auto text = result->second.empty() ? string{"The chart could not be drawn."} : result->second;
                               setTitle(objectModel.model + " - " + text.substr(0, text.find('\n')));   // (the title has the first line: the card over the picture has the rest)
                               showNotice(text);
                           }
                       }, true};
        return;
    }
    new FutureBytes{this, ObjectModelGet::imageUrl(objectModel), [this] (const auto& ba) {
        image.setBytes(ba);
        if (hover) {
            hover->set(nullptr);
        }
    }};
}

// A hurricane model has a run for each storm it is running: the storms are looked for first (they are the areas of the screen), then the run of the one on show
void ModelViewer::startRun() {
    runsLoading = true;
    if (!GfsModels::isStormModel(objectModel.model)) {
        getRun();
        return;
    }
    const int mine = ++stormLoading;
    const auto model = objectModel.model;
    setTitle(model + " - looking for the storms the model is running...");
    auto found = std::make_shared<std::pair<std::vector<string>, string>>();
    new FutureVoid{this, [model, found] { found->first = GfsRender::hafsStorms(model, found->second); }, [this, model, found, mine] {
        if (mine != stormLoading || model != objectModel.model) {
            return;
        }
        objectModel.sectors = found->first;
        if (objectModel.sectors.empty()) {
            objectModel.sector.clear();
            refreshSectorList();
            buttonSector.setText("No storm  \xE2\x96\xBE");
            if (buttonIntensity != nullptr) {
                buttonIntensity->setVisible(false);
                buttonStormPage->setVisible(false);
            }
            setTitle(model + " has no storm in its newest cycle (it runs only for active storms and invests).");
            return;
        }
        if (std::find(objectModel.sectors.begin(), objectModel.sectors.end(), objectModel.sector) == objectModel.sectors.end()) {
            objectModel.sector = objectModel.sectors.front();
        }
        getRun();
    }};
}

void ModelViewer::getRun() {
    new FutureVoid{this, [this] { getRunStatus(); }, [this] { updateRunStatus(); }};
}

void ModelViewer::getRunStatus() {
    ObjectModelGet::runStatus(objectModel);
    objectModel.run = objectModel.runTimeData.mostRecentRun;
    applyPinnedRun();   // (a run of the past: the date and the cycle are given, not looked for)
}

// The run list says which runs are today's: a run later in the day than the newest one is the one from the day before (the list alone shows "14Z" with no hint that it is yesterday's)
vector<string> ModelViewer::runLabels() const {
    vector<string> labels;
    const auto newest = QDateTime::fromString(QString::fromStdString(objectModel.runTimeData.newestDate + objectModel.runTimeData.mostRecentRun.substr(0, 2)), "yyyyMMddHH");
    if (!newest.isValid() || objectModel.runTimeData.mostRecentRun.size() < 2) {
        return labels;
    }
    auto utc = newest;
    utc.setTimeZone(QTimeZone::utc());
    if (const auto * def = GfsModels::find(objectModel.model); def != nullptr && def->source("").wrf.enabled) {   // a model made on this computer: each entry is the newest run it has at that hour, with its date
        const auto found = GfsData::wrfRunsIn(def->source("").wrf.folders);
        for (const auto& run : objectModel.runs) {
            string newestOfHour, newestOverall = found.empty() ? string{} : found.back().id;
            for (auto it = found.rbegin(); it != found.rend(); ++it) {
                if (it->id.compare(8, 2, run, 0, 2) == 0) {
                    newestOfHour = it->id;
                    break;
                }
            }
            const auto t = QDateTime::fromString(QString::fromStdString(newestOfHour), "yyyyMMddHH");
            labels.push_back(newestOfHour.empty() ? run : run + "  " + (newestOfHour == newestOverall ? string{"newest"} : t.toString("MMM d").toStdString()));
        }
        return labels;
    }
    for (const auto& run : objectModel.runs) {
        bool ok = false;
        const int hour = run.size() >= 2 ? QString::fromStdString(run.substr(0, 2)).toInt(&ok) : 0;
        if (!ok) {
            labels.push_back(run);
            continue;
        }
        auto t = QDateTime{utc.date(), QTime{hour, 0}, QTimeZone::utc()};
        if (t > utc) {
            t = t.addDays(-1);
        }
        const int days = static_cast<int>(t.date().daysTo(utc.date()));
        const auto note = GfsModels::runNote(objectModel.model, t.toString("yyyyMMddHH").toStdString());   // (a model whose runs differ in resolution: "(0.25 degree)")
        const string text = pinnedValid.isValid() && t == utc ? run + "  " + t.toString("yyyy-MM-dd").toStdString() + " (history)" : t == utc ? run + "  newest" : days == 0 ? run : days == 1 ? run + "  yesterday" : run + "  " + t.toString("MMM d").toStdString();
        labels.push_back(note.empty() ? text : text + "  (" + note + ")");
    }
    return labels;
}

// The saved locations as areas of the model's own: a square of 300, 600 and 1200 kilometers a side centered on each (moved in from the edge of a regional grid), for the models drawn from GRIB
void ModelViewer::addLocalSectors() {
    auto& sectors = objectModel.sectors;
    sectors.erase(std::remove_if(sectors.begin(), sectors.end(), [] (const string& id) { return id.compare(0, 6, "LOCAL:") == 0; }), sectors.end());
    if (!GfsRender::drawsModel(objectModel.model) || GfsModels::isStormModel(objectModel.model)) {
        return;
    }
    // one entry per place, at the size chosen beside the area box (the size of the area on show, when it is one of these)
    double km = std::clamp(Utility::readPrefInt("MODEL_LOCAL_KM", 600), 100, 5000);
    {
        double lat = 0, lon = 0, shownKm = 0;
        string name;
        if (GfsChart::parseLocalId(objectModel.sector, lat, lon, shownKm, name) && shownKm > 0) {
            km = shownKm;
        }
    }
    // a model made on this computer covers a region of its own: its first area is that box, and the other models' charts in the compare tiles are drawn for it too
    sectors.erase(std::remove_if(sectors.begin(), sectors.end(), [] (const string& id) { return id.compare(0, 4, "BOX:") == 0; }), sectors.end());
    if (const auto * def = GfsModels::find(objectModel.model); def != nullptr && def->source("").wrf.enabled) {
        const auto source = def->source("");
        const auto runs = GfsData::wrfRunsIn(source.wrf.folders);
        double west = 0, south = 0, east = 0, north = 0;
        if (!runs.empty() && GfsData::wrfDomain(UtilityGrib::gdalBinDir(), source.wrf.folders, runs.back().id, west, south, east, north)) {
            const auto domain = GfsChart::boxId(west, south, east, north);
            sectors.insert(sectors.begin(), domain);
            if (domainOfferedFor != objectModel.model) {   // the first time this model is shown: its own area, not the whole country
                domainOfferedFor = objectModel.model;
                objectModel.sector = domain;
            }
        }
    }
    const auto places = Location::getListLatLons();
    const auto names = Location::listOfNames();
    for (size_t i = 0; i < places.size(); i++) {
        const string name = i < names.size() ? names[i] : string{};
        sectors.push_back(GfsChart::localId(places[i].lat(), places[i].lon(), km, name));
    }
    if (objectModel.sector.compare(0, 6, "LOCAL:") == 0 && std::find(sectors.begin(), sectors.end(), objectModel.sector) == sectors.end()) {
        sectors.push_back(objectModel.sector);   // an area kept from before (a place since renamed or moved, a saved view): still in the list
    }
}

void ModelViewer::refreshSectorList() {
    addLocalSectors();
    comboboxSector.block();
    comboboxSector.setList(objectModel.sectors);
    vector<string> labels;
    for (const auto& id : objectModel.sectors) {
        labels.push_back(sectorLabel(id));
    }
    comboboxSector.setLabels(labels);
    comboboxSector.setIndexByValue(objectModel.sector);
    comboboxSector.unblock();
}

// the hour of the run a past time is looked at from: the same hour for a model with a run every hour (its analysis), else the run before it (00 / 06 / 12 / 18Z, or the model's own step)
int ModelViewer::pinnedRunHour() const {
    const auto * def = GfsModels::find(pinnedModel);
    const int step = def == nullptr ? 6 : def->hourlyRuns ? 1 : std::max(1, def->cycleStep);
    return pinnedValid.time().hour() / step * step;
}

// the run of the past (openAt) in place of the newest one in the run data; done again when the data comes in, whichever search of the newest run finished last
void ModelViewer::applyPinnedRun() {
    if (!pinnedValid.isValid() || objectModel.model != pinnedModel) {
        return;
    }
    const QDateTime run{pinnedValid.date(), QTime{pinnedRunHour(), 0}, QTimeZone::utc()};
    objectModel.runTimeData.newestDate = run.toString("yyyyMMdd").toStdString();
    objectModel.runTimeData.mostRecentRun = run.toString("HH").toStdString() + "Z";
    objectModel.runTimeData.timeStringConversion = objectModel.runTimeData.mostRecentRun;
    objectModel.run = objectModel.runTimeData.mostRecentRun;
}

void ModelViewer::updateRunStatus() {
    runsLoading = false;
    applyPinnedRun();
    comboboxTime.block();
    comboboxRun.block();
    comboboxSector.block();
    comboboxProduct.block();
    comboboxModel.block();
    comboboxTime.setList(objectModel.times);
    {
        vector<string> shown;
        for (const auto& t : objectModel.times) {
            shown.push_back(hourText(t, true));
        }
        comboboxTime.setLabels(shown);
    }
    if (objectModel.model == "GLCFS") {
        // pass
    } else if (objectModel.model != "HRRR" && objectModel.model != "HREF") {
        const auto runStart = runTime(objectModel.run);   // the run's own date: a run of the past (the History page) is not today's
        for (auto index : range(objectModel.times.size())) {
            auto timeStr = objectModel.times[index];
            const auto hourText = WString::split(timeStr, " ")[0];
            string text = UtilityModels::convertTimeRuntoTimeString(WString::replace(objectModel.runTimeData.timeStringConversion, "Z", ""), hourText);
            if (runStart.isValid() && pinnedValid.isValid()) {
                const auto local = runStart.addSecs(3600LL * std::atoi(hourText.c_str())).toLocalTime();
                text = local.toString("ddd").toStdString() + "  " + std::to_string(local.time().hour() % 12 == 0 ? 12 : local.time().hour() % 12) + (local.time().hour() >= 12 ? "pm" : "am");
            }
            objectModel.setTimeArr(index, hourText + " " + text);
        }
    } else if (objectModel.prefModel == "SPCHRRR") {
        objectModel.runs = objectModel.runTimeData.listRun;
        objectModel.times = UtilityModels::updateTime(UtilityString::getLastXChars(objectModel.run, 2), objectModel.run, objectModel.times, "");
    } else {
        objectModel.runs = objectModel.runTimeData.listRun;
        objectModel.times = UtilityModels::updateTime(UtilityString::getLastXChars(objectModel.run, 3), objectModel.run, objectModel.times, "");
    }
    if (pinnedValid.isValid() && objectModel.model == pinnedModel && GfsRender::drawsModel(objectModel.model)) {   // a run of the past: the weekday and hour of each of its hours from its own date (the labels above count from today)
        const auto runStart = runTime(objectModel.run);
        if (runStart.isValid()) {
            for (auto index : range(objectModel.times.size())) {
                const auto hourText = WString::split(objectModel.times[index], " ")[0];
                const auto local = runStart.addSecs(3600LL * std::atoi(hourText.c_str())).toLocalTime();
                objectModel.setTimeArr(index, hourText + " " + local.toString("ddd").toStdString() + "  " + std::to_string(local.time().hour() % 12 == 0 ? 12 : local.time().hour() % 12) + (local.time().hour() >= 12 ? "pm" : "am"));
            }
        }
    }
    comboboxModel.setIndexByValue(objectModel.model);

    addLocalSectors();
    comboboxSector.setList(objectModel.sectors);
    {
        vector<string> labels;
        for (const auto& id : objectModel.sectors) {
            labels.push_back(sectorLabel(id));
        }
        comboboxSector.setLabels(labels);
    }
    comboboxSector.setIndexByValue(objectModel.sector);

    comboboxRun.setList(objectModel.runs);
    comboboxRun.setIndexByValue(objectModel.run);
    comboboxRun.setLabels(runLabels());

    {   // the charts made to order (the recent ones, and the one on view) are in the list with the rest
        QStringList built = QString::fromStdString(Utility::readPref("MODEL_BUILT_" + objectModel.model, "")).split(',', Qt::SkipEmptyParts);
        if (objectModel.param.compare(0, 4, "gen~") == 0) {
            built << QString::fromStdString(objectModel.param);
        }
        for (const auto& id : built) {
            const auto name = id.toStdString();
            if (std::find(objectModel.params.begin(), objectModel.params.end(), name) == objectModel.params.end()) {
                if (const auto * product = GfsChart::product(name, objectModel.model)) {
                    objectModel.params.push_back(name);
                    objectModel.paramLabels.push_back(product->label);
                }
            }
        }
    }
    comboboxProduct.setList(objectModel.paramLabels);
    auto paramIndex = findex(objectModel.param, objectModel.params);
    comboboxProduct.setIndex(paramIndex);

    allTimes = objectModel.times;
    comboboxTime.setList(objectModel.times);
    {
        vector<string> shown;
        for (const auto& t : objectModel.times) {
            shown.push_back(hourText(t, true));
        }
        comboboxTime.setLabels(shown);
    }
    comboboxTime.setIndexByValue(objectModel.getTime());
    if (pinnedApply && pinnedValid.isValid()) {   // the hour of the valid time within the run
        pinnedApply = false;
        const QDateTime run{pinnedValid.date(), QTime{pinnedRunHour(), 0}, QTimeZone::utc()};
        const int hour = pinnedRunStart && !objectModel.times.empty() ? std::atoi(objectModel.times.front().c_str()) : static_cast<int>(run.secsTo(pinnedValid) / 3600);   // a run: its first hour
        for (size_t i = 0; i < objectModel.times.size(); i++) {
            if (std::atoi(objectModel.times[i].c_str()) == hour) {
                objectModel.setTimeIdx(i);
                comboboxTime.setIndex(i);
                break;
            }
        }
    }

    comboboxTime.unblock();
    comboboxRun.unblock();
    comboboxSector.unblock();
    comboboxProduct.unblock();
    comboboxModel.unblock();

    updateNextRun();
    refreshProductButton();
    refreshTimeStrip();
    resetTileSpecs();
    if (!pendingView[0].empty() && pendingView[1] == objectModel.model) {   // a saved view of this model, waiting for its runs
        const auto view = pendingView;
        applyView(view);
        return;
    }
    reload();
}

// The charts of a model drawn from GRIB are many: they are chosen in the grouped picker, and the plain list is for the models still fetched as pictures.
void ModelViewer::refreshProductButton() {
    buttonMembers->setVisible(objectModel.model == "REFS");
    {   // a chart whose fill is reflectivity in dBZ (not a chance or a paintball): it can be scored against MRMS
        const auto& id = objectModel.param;
        const auto has = [&id] (const char * part) { return id.find(part) != string::npos; };
        buttonVerify->setVisible(GfsRender::drawsModel(objectModel.model) && (has("refc") || has("refd") || has("reflectivity") || has("cref") || has("maxref") || has("sim_radar")) &&
                                 !has("prob") && !has("paintball") && !has("nmep") && !has("member"));
    }
    const bool ncep = objectModel.kind == "NCEP";   // the model guidance site's list is long: the grouped picker
    comboboxModel.setVisible(!ncep);
    buttonModel.setVisible(ncep);
    buttonModel.setText(objectModel.model + "  \xE2\x96\xBE");
    const bool grib = GfsRender::drawsModel(objectModel.model);
    comboboxProduct.setVisible(!grib);
    comboboxSector.setVisible(!grib);   // the areas are many too: the grouped picker
    buttonSector.setVisible(grib);
    buttonSector.setText(sectorLabel(objectModel.sector) + "  \xE2\x96\xBE");
    buttonProducts.setVisible(grib);
    buttonChecks.setVisible(grib);
    if (buttonColors != nullptr) {
        buttonColors->setVisible(grib);   // (the color scale is the program's: a picture has its own)
    }
    soundingPick.button().setVisible(grib);
    refreshBuildMenu();
    refreshMembers();
    refreshLayersButton();
    refreshOverlays();
    syncMenus();
    if (!grib) {
        return;
    }
    string label = objectModel.param;
    for (size_t i = 0; i < objectModel.params.size() && i < objectModel.paramLabels.size(); i++) {
        if (objectModel.params[i] == objectModel.param) {
            label = objectModel.paramLabels[i];
        }
    }
    const string chartName = label + (picked.overlays.empty() ? "" : " + " + std::to_string(picked.overlays.size())) + "  \xE2\x96\xBE";
    buttonProducts.getView()->setText(UiStandards::fitLabel(QString::fromStdString(chartName), nullptr, 44));   // (the chart's name whole, nearly always)
    if (checks) {   // the checks follow the chart (another model: its list is another one, so the window goes)
        if (checks->modelId() != objectModel.model) {
            checks->close();
        } else {
            checks->setState(objectModel.param, picked.overlays);
        }
    }
}

namespace {
    string sectorGroup(const string& id) {
        return ProductPicker::sectorGroup(id);
    }

    // what a sector is called in a list (shared with the other screens that pick an area)
    string sectorLabel(const string& id) {
        return ChartPickers::areaLabel(id);
    }
}

void ModelViewer::showModelPicker() {
    if (modelPicker) {
        modelPicker->raise();
        modelPicker->activateWindow();
        return;
    }
    auto entries = ModelBar::modelEntries(objectModel.models);
    if (qEnvironmentVariableIsSet("WXQT_MODEL_LIST")) {   // (a development aid: the list as the picker has it)
        for (const auto& e : entries) {
            std::fprintf(stdout, "%s | %s\n", e.group.c_str(), e.label.c_str());
        }
        std::fflush(stdout);
    }
    modelPicker = new ProductPicker{this, "NCEP", entries, ModelBar::entryOf(objectModel.model, objectModel.models), {}, {}, {}};
    modelPicker->setWording("models", "Show this model");
    if (AppMode::simple()) {
        modelPicker->setShort(AppMode::models());
    }
    modelPicker->setVariants(ModelBar::modelVariants(objectModel.models), objectModel.model);
    modelPicker->resize(480, 560);
    modelPicker->onPick = [this] (const string& id) {
        const auto items = comboboxModel.getItems();
        const auto found = std::find(items.begin(), items.end(), id);
        if (found != items.end()) {
            comboboxModel.block();
            comboboxModel.setIndex(static_cast<size_t>(found - items.begin()));
            comboboxModel.unblock();
            changeModel(static_cast<int>(found - items.begin()));
        }
    };
    modelPicker->show();
}

void ModelViewer::showSectorPicker() {
    if (sectorPicker) {
        sectorPicker->raise();
        sectorPicker->activateWindow();
        return;
    }
    const auto model = objectModel.model;
    sectorPicker = ChartPickers::areaPicker(this, model, ChartPickers::areaEntries(objectModel.sectors), objectModel.sector, [this] (const string& id) {
        objectModel.sector = id;
        comboboxSector.block();
        comboboxSector.setIndexByValue(id);
        comboboxSector.unblock();
        refreshProductButton();
        reload();
    });
    sectorPicker->show();
}

void ModelViewer::showPicker() {
    if (picker) {
        picker->raise();
        picker->activateWindow();
        return;
    }
    const auto model = objectModel.model;
    std::vector<string> ids, labels;
    int hidden = 0;
    for (size_t i = 0; i < objectModel.params.size() && i < objectModel.paramLabels.size(); i++) {
        if (chartAbsent(objectModel.params[i])) {
            hidden++;
            continue;
        }
        ids.push_back(objectModel.params[i]);
        labels.push_back(objectModel.paramLabels[i]);
    }
    picker = ChartPickers::chartPicker(this, model, ChartPickers::chartEntries(model, ids, labels), objectModel.param, [this] (const string& id) { chooseChart(id); }, GfsChart::overlayChoices(model), picked.overlays);
    if (hidden > 0) {
        picker->setNote(QString::number(hidden) + (hidden == 1 ? " chart is" : " charts are") + " not listed: the newest run of " + QString::fromStdString(model) + " has no data for " + (hidden == 1 ? "it." : "them."));
    }
    picker->onOverlays = [this] (const std::vector<string>& ids) { setOverlays(ids); };
    if (GfsRender::drawsModel(model)) {   // a folded product's dropdowns grey what the hour on view cannot show
        picker->available = [this, model] (const string& id) {
            const auto * product = GfsChart::product(id, model);
            return product == nullptr || !GfsChart::needs(*product, std::max(std::atoi(objectModel.getTime().c_str()), 0)).empty();
        };
        picker->refreshAvailability();
    }
    picker->show();
}

void ModelViewer::showChecks() {
    if (checks) {
        checks->raise();
        checks->activateWindow();
        return;
    }
    const auto model = objectModel.model;
    std::vector<string> ids, labels;
    for (size_t i = 0; i < objectModel.params.size() && i < objectModel.paramLabels.size(); i++) {
        if (!chartAbsent(objectModel.params[i])) {
            ids.push_back(objectModel.params[i]);
            labels.push_back(objectModel.paramLabels[i]);
        }
    }
    checks = new ChecksPicker{this, model, ChartPickers::chartEntries(model, ids, labels), objectModel.param, GfsChart::overlayChoices(model), picked.overlays};
    checks->setAttribute(Qt::WA_DeleteOnClose);
    checks->onPick = [this] (const string& id) { chooseChart(id); };
    checks->onOverlays = [this] (const std::vector<string>& ids) { setOverlays(ids); };
    checks->show();
}

// ---- the comparison tiles ----

int ModelViewer::tileCount() const {
    return std::clamp(comboTiles.getIndex(), 0, 3);
}

// the 15 minute viewer on what is on view: the run, the area, the panes' charts, the hours round the one shown
void ModelViewer::openSubhourly() {
    std::vector<string> charts{objectModel.param};
    if (tilesShow() == TilesShow::Charts) {
        for (int i = 0; i < tileCount(); i++) {
            if (const auto& chart = tiles[static_cast<size_t>(i)]->shownChart; !chart.empty() && std::find(charts.begin(), charts.end(), chart) == charts.end()) {
                charts.push_back(chart);
            }
        }
    }
    const auto run = runTime(objectModel.run);
    const auto index = comboboxTime.getIndex();
    const int hour = index >= 0 && static_cast<size_t>(index) < objectModel.times.size() ? std::atoi(objectModel.times[static_cast<size_t>(index)].c_str()) : 1;
    auto * viewer = new SubhourlyViewer{this, objectModel.model, objectModel.sector, run.isValid() ? run.toString("yyyyMMddHH").toStdString() : string{}, charts};
    viewer->setLeads(std::max(15, hour * 60 - 60), std::min(1080, std::max(60, hour * 60 + 120)));
}

ChartSelection ModelViewer::selection() const {
    ChartSelection s = picked;
    s.model = objectModel.model;
    s.param = objectModel.param;
    s.sector = objectModel.sector;
    s.changeBack = variant.kind == GfsRender::Variant::Kind::Change ? variant.hoursBack : 0;
    s.maxDay = variant.kind == GfsRender::Variant::Kind::Max;
    if (shownProbe) {
        s.valid = shownProbe->validUtc;
    }
    return s;
}

// A chart handed over whole: its model, chart and area as well as its lines, member, deviations, change and time. (What a screen that opens a model used to do by writing the preferences the viewer
// reads when it starts.)
PageLink ModelViewer::chosen() const {
    PageLink link;
    if (!objectModel.timeCarried) {
        link.valid = shownValid();
    }
    if (objectModel.sector != objectModel.carriedSector && !GfsModels::isStormModel(objectModel.model)) {   // (the areas of a hurricane model are its storms)
        link.sector = objectModel.sector;
    }
    return link;
}

void ModelViewer::takeLink(const PageLink& link) {
    bool changed = false;
    if (!link.sector.empty() && link.sector != objectModel.sector && !GfsModels::isStormModel(objectModel.model)) {
        const bool square = GfsRender::drawsModel(objectModel.model) && link.sector.compare(0, 6, "LOCAL:") == 0;   // (the charts drawn here are drawn for any square)
        const int at = PageLink::areaIn(link.sector, objectModel.sectors);
        const auto here = square ? link.sector : (at >= 0 ? objectModel.sectors[static_cast<size_t>(at)] : objectModel.sector);
        if (here != objectModel.sector) {
            objectModel.sector = here;
            objectModel.carriedSector = here;
            changed = true;
        }
    }
    if (link.valid.isValid() && link.valid != shownValid()) {
        wantValid = link.valid.toUTC();
        objectModel.timeCarried = true;
        changed = true;
    }
    if (changed && !runsLoading) {
        refreshSectorList();
        refreshProductButton();
        reload();
    }
}

void ModelViewer::applySelection(const ChartSelection& chosen) {
    objectModel.carriedSector.clear();
    objectModel.timeCarried = false;
    const bool known = std::find(objectModel.models.begin(), objectModel.models.end(), chosen.model) != objectModel.models.end();
    if (known) {
        objectModel.param = chosen.param;   // (setModelVars keeps them when the model has them, else takes the model's first)
        if (!chosen.sector.empty()) {
            objectModel.sector = chosen.sector;
        }
        if (chosen.valid.isValid() && chosen.valid.toUTC() <= QDateTime::currentDateTimeUtc()) {
            openAt(chosen.model, chosen.valid);   // the run at or before that time, at the hour that lands on it
        } else if (chosen.valid.isValid()) {   // a time still to come: the newest run, at the hour that lands on it (openAt would look for a run of that day, which does not exist yet)
            pinnedValid = QDateTime{};
            if (chosen.model != objectModel.model) {
                selectModel(chosen.model);
            } else {
                objectModel.setModelVars(chosen.model);
                reload();
            }
            wantValid = chosen.valid.toUTC();   // (after the change above, which sets it from what was on show)
        } else if (chosen.model != objectModel.model) {
            selectModel(chosen.model);
        } else {
            objectModel.setModelVars(chosen.model);
            reload();
        }
    }
    applyVariants(chosen);
}

void ModelViewer::openPanes(const std::vector<std::pair<string, string>>& panes, const string& sector, const QDateTime& valid) {
    if (panes.empty()) {
        return;
    }
    const bool oneModel = std::all_of(panes.begin(), panes.end(), [&panes] (const auto& pane) { return pane.first == panes[0].first; });
    givenPanes = panes;
    comboTiles.block();
    comboTiles.setIndex(std::min<size_t>(panes.size(), 4) - 1);
    comboTiles.unblock();
    comboTilesShow.block();
    comboTilesShow.setIndex(oneModel ? 0 : 4);   // charts of one model, or models at the same valid time
    comboTilesShow.unblock();
    applyTileLayout();
    ChartSelection chosen;
    chosen.model = panes[0].first;
    chosen.param = panes[0].second;
    chosen.sector = sector;
    chosen.valid = valid;
    const bool sameModel = objectModel.model == chosen.model;
    applySelection(chosen);
    if (sameModel) {   // (another model sets its tiles once its runs are known)
        resetTileSpecs();
        renderTiles();
    }
}

void ModelViewer::applyVariants(const ChartSelection& chosen) {
    picked.overlays = chosen.overlays;
    picked.overlayModels = chosen.overlayModels;
    picked.crossFill = chosen.crossFill;
    picked.fadeFill = chosen.fadeFill;
    refreshOverlays();
    pendingMember = chosen.member;
    if (const auto found = std::find(memberValues.begin(), memberValues.end(), chosen.member); !chosen.member.empty() && found != memberValues.end()) {
        picked.member = chosen.member;
        pendingMember.clear();
        comboMember.block();
        comboMember.setIndex(static_cast<size_t>(found - memberValues.begin()));
        comboMember.unblock();
    }
    if (buttonSigma != nullptr) {
        picked.sigma = chosen.sigma;
        buttonSigma->blockSignals(true);
        buttonSigma->setChecked(chosen.sigma);
        buttonSigma->blockSignals(false);
    }
    GfsRender::Variant v;
    int index = chosen.changeBack == 6 ? 1 : chosen.changeBack == 12 ? 2 : chosen.changeBack == 24 ? 3 : 0;   // (the changes the box offers)
    if (index == 0 && chosen.changeBack > 0) {   // another change: the box gets an item for it
        auto * box = comboCompare.getView();
        if (box->count() < 5) {
            box->addItem({});
        }
        box->setItemText(4, QString{"Change since run %1 h earlier"}.arg(chosen.changeBack));
        box->setItemData(4, chosen.changeBack);
        index = 4;
    }
    if (index > 0) {
        v.kind = GfsRender::Variant::Kind::Change;
        v.hoursBack = chosen.changeBack;
    }
    comboCompare.block();
    comboCompare.setIndex(static_cast<size_t>(index));
    comboCompare.unblock();
    refreshProductButton();
    pendingMax = chosen.maxDay && index == 0;
    if (pendingMax && !objectModel.times.empty()) {
        pendingMax = false;
        showMax(false);   // (draws again)
        return;
    }
    setVariant(v);   // (draws again)
}

void ModelViewer::setOverlays(const std::vector<string>& ids) {
    picked.overlays = ids;
    refreshProductButton();
    reload();
}

void ModelViewer::clickAt(double fx, double fy, bool areaButton) {
    emit image.clicked(fx, fy);
    if (areaButton && buttonAroundPoint != nullptr) {
        buttonAroundPoint->trigger();
    }
}

void ModelViewer::hoverAt(double fx, double fy) {
    if (hover) {
        hover->show(fx, fy, 12, 12);
    }
    for (int i = 0; i < tileCount(); i++) {
        if (tiles[static_cast<size_t>(i)]->hover) {
            tiles[static_cast<size_t>(i)]->hover->show(fx, fy, 12, 12);
        }
    }
}

void ModelViewer::setTileModel(int index, const string& model, const string& run) {
    if (index >= 1 && index <= tileCount()) {
        tileSpecs[static_cast<size_t>(index) - 1].model = model;
        tileSpecs[static_cast<size_t>(index) - 1].run = run;
        tileSpecs[static_cast<size_t>(index) - 1].picked = true;
        renderTile(index);
    }
}

void ModelViewer::setTileBarbs(int index, const string& value) {
    tileSpecs[static_cast<size_t>(index) - 1].barbs = value;
    renderTile(index);
    prefetch(prefetchGeneration);
}

void ModelViewer::setTileRun(int index, const string& run) {
    if (index >= 1 && index <= tileCount()) {
        tileSpecs[static_cast<size_t>(index) - 1].run = run;
        tileSpecs[static_cast<size_t>(index) - 1].picked = true;
        renderTile(index);
    }
}

void ModelViewer::chooseChart(const string& id) {
    objectModel.param = id;
    comboboxProduct.block();
    comboboxProduct.setIndexByValue(id);
    comboboxProduct.unblock();
    refreshProductButton();
    reload();
}

string ModelViewer::tileCaptions() const {
    string out;
    for (int i = 0; i < tileCount(); i++) {
        out += (out.empty() ? "" : " | ") + tiles[static_cast<size_t>(i)]->caption->text().toStdString();
    }
    return out;
}

string ModelViewer::chartListing() const {
    string out;
    for (size_t i = 0; i < objectModel.params.size() && i < objectModel.paramLabels.size(); i++) {
        if (chartAbsent(objectModel.params[i])) {
            continue;
        }
        const auto * product = GfsChart::product(objectModel.params[i], objectModel.model);
        out += objectModel.params[i] + " | " + (product ? GfsChart::category(*product) : string{"Other"}) + " | " + objectModel.paramLabels[i] + "\n";
    }
    return out;
}

// the ensembles the pooled model is made of, in the order the tiles show them
const std::vector<string>& ModelViewer::partsOfPool() {
    static const std::vector<string> parts{"IFS-ENS", "GEFS", "GEPS"};
    return parts;
}

const std::vector<string>& ModelViewer::deterministicDefaults(const string& model) {
    static const std::vector<string> global{"GFS", "IFS", "AIFS"}, convection{"RRFS", "HRRR", "MPAS-HT"}, mpas{"RRFS", "HRRR", "REFS"};   // (the REFS has three tiles: the MPAS-RN is one pick of the tile menu)
    return model == "REFS" ? convection : model == "MPAS-HT" || model == "MPAS-RN" ? mpas : global;
}

bool ModelViewer::hasPartners(const string& model) {
    return model == "ENS-ALL" || model == "REFS" || model == "MPAS-HT" || model == "MPAS-RN" || model == "WPC-PPP";
}

// What a deterministic model draws that goes with a pooled chart: the amount of precipitation of the same period beside the chance of an amount, and the model's own field beside the mean and spread of the
// members (or the contours of the members)
string ModelViewer::partnerChart(const string& pooled, const string& model) {
    std::vector<string> candidates;
    const auto starts = [&pooled] (const char * prefix) { return pooled.compare(0, std::char_traits<char>::length(prefix), prefix) == 0; };
    if (model == "REFS") {   // (the MPAS's charts beside a REFS member: the RRFS control is the RRFS)
        static const std::map<string, string> member{{"sim_radar_comp", "member_refc"}, {"2m_temp_10m_wnd", "member_tmp2m"}, {"sfc_cape_cin", "member_cape"}, {"10m_wnd_sfc_gust", "member_gust"}, {"max_updraft_hlcy", "member_uphl"}};
        if (const auto it = member.find(pooled); it != member.end()) {
            candidates = {it->second};
        }
    } else if (model == "MPAS-HT" || model == "MPAS-RN" || model == "RRFS" || model == "HRRR") {   // (the REFS charts beside the RRFS, the HRRR and the NSSL MPAS; the MPAS's own charts beside the RRFS and the HRRR)
        static const std::map<string, string> ofMember{{"member_refc", "sim_radar_comp"}, {"member_tmp2m", "2m_temp_10m_wnd"}, {"member_cape", "sfc_cape_cin"}, {"member_gust", "10m_wnd_sfc_gust"}, {"member_uphl", "max_updraft_hlcy"}};
        if (const auto it = ofMember.find(pooled); it != ofMember.end()) {   // (a REFS member's chart: the same field of the deterministic model)
            candidates = {it->second};
        }
        if (pooled == "sim_radar_comp" || pooled == "2m_temp_10m_wnd" || pooled == "sfc_cape_cin" || pooled == "10m_wnd_sfc_gust" || pooled == "max_updraft_hlcy") {
            candidates = {pooled};
        }
        if (candidates.empty() && (starts("prob_refc_") || starts("refc_paintball"))) {
            candidates = {"sim_radar_comp"};
        } else if (starts("prob_uphl_") || starts("max_uphl")) {
            candidates = {"max_updraft_hlcy"};
        } else if (starts("mean_2m_temp") || starts("spread_2m_temp")) {
            candidates = {"2m_temp_10m_wnd"};
        }
    } else if (starts("ppp_")) {   // ppp_<hours>h_qpf_<expected|pNN>: the model's precipitation of the same period, ending at the same time
        const auto parts = QString::fromStdString(pooled).split('_');
        if (parts.size() == 4 && parts[2] == "qpf" && parts[1].endsWith('h')) {
            candidates = {"precip_p" + parts[1].chopped(1).toStdString()};
        }
    } else if (starts("all_prob_24h_")) {
        candidates = {"precip_p24"};
    } else if (starts("gen~all_period~")) {   // gen~all_period~<inches>~<hours>
        const int hours = QString::fromStdString(pooled).section('~', 3, 3).toInt();
        int best = 24;
        for (const int period : {1, 3, 6, 12, 24, 36, 48, 60}) {   // the periods the precipitation charts are made for: the nearest
            if (std::abs(period - hours) < std::abs(best - hours)) {
                best = period;
            }
        }
        candidates = {"precip_p" + string{best < 10 ? "0" : ""} + std::to_string(best)};
    } else if (starts("all_spread_500_ht") || starts("all_spag_500_")) {
        candidates = {"500_wnd_ht"};
    } else if (starts("all_spread_mslp") || starts("all_spag_mslp_")) {
        candidates = {"mslp"};
    } else if (starts("all_spread_850_temp")) {
        candidates = {"850_temp_mslp", "850_temp_wnd", "850_temp"};
    } else if (starts("all_spread_2m_temp")) {
        candidates = {"2m_temp"};
    }
    for (const auto& id : candidates) {
        if (GfsRender::handles(model, id)) {
            return id;
        }
    }
    return {};
}

std::vector<string> ModelViewer::recentRuns(const string& model) {
    std::vector<string> out;
    const auto * def = GfsModels::find(model);
    if (def == nullptr) {
        return out;
    }
    const auto source = def->source("");
    if (source.wrf.enabled) {   // a model made on this computer: the runs it has, newest first (its runs are at no regular hours)
        auto runs = GfsData::wrfRunsIn(source.wrf.folders);
        for (auto it = runs.rbegin(); it != runs.rend() && out.size() < 16; ++it) {
            out.push_back(it->id);
        }
        return out;
    }
    const int step = std::max(1, source.cycleHours);
    auto t = QDateTime::currentDateTimeUtc().addSecs(-3600LL * source.lagHours);   // (a run is looked for from its lag after its time)
    t.setTime(QTime{t.time().hour() / step * step, 0});
    for (int i = 0; i < 16; i++) {
        out.push_back(t.addSecs(-3600LL * step * i).toString("yyyyMMddHH").toStdString());
    }
    return out;
}

const std::vector<string>& ModelViewer::seasonalModels() {
    static const std::vector<string> models{"EC46", "SEAS5", "CFS30"};
    return models;
}

namespace {
    // the days a chart of a long-range model covers at a forecast hour: the EC46's week (Monday to Sunday, the first that of the run), the SEAS5's calendar month, the CFS30's stretch from tomorrow
    bool seasonalDays(const string& model, int hour, QDate& first, QDate& last) {
        const auto today = QDateTime::currentDateTimeUtc().date();
        if (model == "EC46") {
            first = today.addDays(-(today.dayOfWeek() - 1) + 7 * (hour / 168));
            last = first.addDays(6);
        } else if (model == "SEAS5") {
            first = QDate{today.year(), today.month(), 1}.addMonths(hour / 720);
            last = first.addMonths(1).addDays(-1);
        } else if (model == "CFS30") {
            first = today.addDays(1);
            last = first.addDays(std::max(1, hour / 24) - 1);
        } else {
            return false;
        }
        return true;
    }
}

// What goes with a chart of one long-range model in another: the departure of the temperature or of the precipitation (the CFS30's chart of the temperature carries the precipitation lines)
string ModelViewer::seasonalPartner(const string& param, const string& model) {
    string key;
    if (param.compare(0, 5, "ec46_") == 0) {
        key = param.substr(5);
    } else if (param.compare(0, 6, "seas5_") == 0) {
        key = param.substr(6);
    } else if (param.compare(0, 6, "cfs30_") == 0) {
        key = param == "cfs30_precip" ? "precip_departure" : param == "cfs30_precip_value" ? "precip" : param == "cfs30_t2m_value" ? "t2m" : param == "cfs30_mslp_departure" ? "mslp_departure" : param == "cfs30_mslp" ? "mslp" : "t2m_departure";
    } else {
        return {};
    }
    if (model == "EC46") {
        return "ec46_" + key;
    }
    if (model == "SEAS5") {
        return "seas5_" + key;
    }
    return key == "t2m_departure" ? "cfs30_t2m_precip" : key == "precip_departure" ? "cfs30_precip" : key == "t2m" ? "cfs30_t2m_value" : key == "precip" ? "cfs30_precip_value" : key == "mslp_departure" ? "cfs30_mslp_departure" : key == "mslp" ? "cfs30_mslp" : string{};
}

ModelViewer::TilesShow ModelViewer::tilesShow() const {
    const auto i = comboTilesShow.getIndex();
    return i == 1 ? TilesShow::Models : i == 2 ? TilesShow::Runs : i == 3 ? TilesShow::Members : i == 4 ? TilesShow::ModelsByTime : i == 5 ? TilesShow::Parts : i == 6 ? TilesShow::Deterministic : i == 7 ? TilesShow::Seasonal : i == 8 ? TilesShow::Difference : TilesShow::Charts;
}

void ModelViewer::applyTileLayout() {
    const int n = tileCount();
    mainCaption->setVisible(n > 0);
    mainTile->setFrameShape(n > 0 ? QFrame::StyledPanel : QFrame::NoFrame);
    PaneLayout::apply(grid, {mainTile, tiles[0], tiles[1], tiles[2]}, n + 1);   // 1, 1 x 2, 1 x 3 or 2 x 2: the rule of every screen of panes
    mainTile->setVisible(true);
    QTimer::singleShot(0, this, [this] { alignCaptions(); });
}

// what the other tiles show to begin with: the next charts of the list (favorites first), the other models that draw this chart, or the older runs 6, 12 and 18 hours back
void ModelViewer::resetTileSpecs(bool keepPicked) {
    const auto show = tilesShow();
    std::vector<string> others;
    if (show == TilesShow::Charts) {
        const auto stored = Utility::readPref("MODELFAV_" + objectModel.model, "");
        for (const auto& id : QString::fromStdString(stored).split(',', Qt::SkipEmptyParts)) {
            const auto name = id.toStdString();
            if (name != objectModel.param && !chartAbsent(name) && std::find(objectModel.params.begin(), objectModel.params.end(), name) != objectModel.params.end()) {
                others.push_back(name);
            }
        }
        const auto at = std::find(objectModel.params.begin(), objectModel.params.end(), objectModel.param);
        const size_t start = at == objectModel.params.end() ? 0 : static_cast<size_t>(at - objectModel.params.begin()) + 1;
        for (size_t i = 0; i < objectModel.params.size(); i++) {
            const auto& name = objectModel.params[(start + i) % objectModel.params.size()];
            if (name != objectModel.param && !chartAbsent(name) && std::find(others.begin(), others.end(), name) == others.end()) {
                others.push_back(name);
            }
        }
    } else if (show == TilesShow::Models || show == TilesShow::ModelsByTime || show == TilesShow::Difference) {
        for (const auto& id : {"GFS", "IFS", "AIFS"}) {   // the global models first, so that a regional model (the RRFS) is set beside the GFS and the IFS, not the first regional models of the registry
            if (id != objectModel.model && GfsRender::handles(id, objectModel.param)) {
                others.push_back(id);
            }
        }
        for (const auto& def : GfsModels::all()) {
            if (!def.storm && def.id != objectModel.model && GfsRender::handles(def.id, objectModel.param) && std::find(others.begin(), others.end(), def.id) == others.end()) {
                others.push_back(def.id);
            }
        }
    }
    for (size_t k = 0; k < tileSpecs.size(); k++) {
        if (keepPicked && tileSpecs[k].picked) {
            continue;   // (what the person chose with the tile's button stays)
        }
        Spec spec{objectModel.model, objectModel.param, objectModel.sector, 0};
        if (show == TilesShow::Charts) {
            spec.param = k < others.size() ? others[k] : objectModel.param;
        } else if (show == TilesShow::Models || show == TilesShow::ModelsByTime || show == TilesShow::Difference) {
            spec.model = k < others.size() ? others[k] : string{};
        } else if (show == TilesShow::Members) {
            spec.member.clear();   // the next members after the first tile's (tileMember)
        } else if (show == TilesShow::Parts) {
            spec.member = k < partsOfPool().size() ? partsOfPool()[k] : string{};
        } else if (show == TilesShow::Deterministic) {
            spec.model = k < deterministicDefaults(objectModel.model).size() ? deterministicDefaults(objectModel.model)[k] : string{};
        } else if (show == TilesShow::Seasonal) {
            std::vector<string> others;
            for (const auto& id : seasonalModels()) {
                if (id != objectModel.model) {
                    others.push_back(id);
                }
            }
            spec.model = k < others.size() ? others[k] : string{};
        } else {
            spec.shift = 6 * static_cast<int>(k + 1);
        }
        tileSpecs[k] = spec;
    }
    if (!givenPanes.empty() && givenPanes[0].first == objectModel.model) {
        for (size_t k = 0; k + 1 < givenPanes.size() && k < tileSpecs.size(); k++) {
            tileSpecs[k] = Spec{givenPanes[k + 1].first, givenPanes[k + 1].second, objectModel.sector, 0};
            tileSpecs[k].picked = true;
        }
    }
    fitTimesToTiles();
}

// the hour list follows the models on the tiles (the common hours); the picture is drawn again when the hour shown had to move
void ModelViewer::fitTimesToTiles() {
    const auto before = objectModel.getTime();
    fitHoursToRun();
    if (objectModel.getTime() != before) {
        reload();
    }
}

// the actual date and hour of a run of the list (the list gives only the hour: a later hour than the newest run's is the day before)
QDateTime ModelViewer::runTime(const string& run) const {
    const auto& data = objectModel.runTimeData;
    if (data.newestDate.empty() || data.mostRecentRun.size() < 2 || run.size() < 2) {
        return {};
    }
    auto newest = QDateTime::fromString(QString::fromStdString(data.newestDate + data.mostRecentRun.substr(0, 2)), "yyyyMMddHH");
    bool ok = false;
    const int hour = QString::fromStdString(run.substr(0, 2)).toInt(&ok);
    if (!newest.isValid() || !ok) {
        return {};
    }
    newest.setTimeZone(QTimeZone::utc());
    auto t = QDateTime{newest.date(), QTime{hour, 0}, QTimeZone::utc()};
    return t > newest ? t.addDays(-1) : t;
}

// The REFS members have the NSSL MPAS runs to be set beside them (the REFS members are the RRFS with different physics; the MPAS is another core): the MPAS-HT and MPAS-RN as two more choices of a tile of the
// members compare, for the REFS charts the MPAS draws too. A tile of one of them draws the MPAS's own chart (the partner of the REFS member chart) and no member.
static const std::vector<std::pair<string, string>>& mpasMemberChoices(const string& model, const string& chart) {
    static const std::vector<std::pair<string, string>> both{{"MPAS-HT", "MPAS-HT (NSSL, experimental)"}, {"MPAS-RN", "MPAS-RN (NSSL, experimental)"}}, none;
    static const std::map<string, string> partner{{"member_refc", "sim_radar_comp"}, {"member_tmp2m", "2m_temp_10m_wnd"}, {"member_cape", "sfc_cape_cin"}, {"member_gust", "10m_wnd_sfc_gust"}, {"member_uphl", "max_updraft_hlcy"}};
    return model == "REFS" && partner.count(chart) != 0 ? both : none;
}

static string mpasChartOf(const string& memberChart) {
    static const std::map<string, string> partner{{"member_refc", "sim_radar_comp"}, {"member_tmp2m", "2m_temp_10m_wnd"}, {"member_cape", "sfc_cape_cin"}, {"member_gust", "10m_wnd_sfc_gust"}, {"member_uphl", "max_updraft_hlcy"}};
    const auto it = partner.find(memberChart);
    return it == partner.end() ? string{} : it->second;
}

static bool isMpasMember(const string& value) {
    return value == "MPAS-HT" || value == "MPAS-RN";
}

string ModelViewer::tileMember(int index) const {
    const auto& spec = tileSpecs[static_cast<size_t>(index) - 1];
    if (spec.memberPicked && isMpasMember(spec.member)) {
        const auto& extra = mpasMemberChoices(objectModel.model, objectModel.param);
        if (std::any_of(extra.begin(), extra.end(), [&spec] (const auto& c) { return c.first == spec.member; })) {
            return spec.member;
        }
    }
    if (spec.memberPicked && std::find(memberValues.begin(), memberValues.end(), spec.member) != memberValues.end()) {
        return spec.member;
    }
    if (memberValues.empty()) {
        return {};
    }
    const auto at = std::find(memberValues.begin(), memberValues.end(), picked.member);
    const size_t base = at == memberValues.end() ? 0 : static_cast<size_t>(at - memberValues.begin());
    return memberValues[(base + static_cast<size_t>(index)) % memberValues.size()];
}

string ModelViewer::memberLabel(const string& value) const {
    if (isMpasMember(value)) {
        return value;
    }
    const auto at = std::find(memberValues.begin(), memberValues.end(), value);
    return at != memberValues.end() && static_cast<size_t>(at - memberValues.begin()) < memberLabels.size() ? memberLabels[static_cast<size_t>(at - memberValues.begin())] : value;
}

// what the tile at `index` (0 the screen's own chart) draws at the hour shown by the first tile
void ModelViewer::alignCaptions() {
    if (aligningCaptions) {
        return;
    }
    aligningCaptions = true;
    std::vector<CompareTile *> panes{mainPane, tiles[0], tiles[1], tiles[2]};
    int tallest = 0;
    for (auto * pane : panes) {
        if (pane == nullptr || pane->isHidden() || pane->caption->isHidden()) {
            continue;
        }
        pane->caption->setMinimumHeight(0);
        tallest = std::max({tallest, pane->caption->heightForWidth(pane->caption->width()), pane->change->isHidden() ? 0 : pane->change->sizeHint().height()});
    }
    for (auto * pane : panes) {
        if (pane != nullptr && !pane->isHidden() && !pane->caption->isHidden()) {
            pane->caption->setMinimumHeight(tallest);
        }
    }
    aligningCaptions = false;
}

ModelViewer::Job ModelViewer::makeJob(int index, int mainHour, bool ahead) const {
    Job job;
    job.hour = mainHour;
    if (index == 0) {
        job.model = objectModel.model;
        job.param = objectModel.param;
        job.sector = objectModel.sector;
        job.cycle = objectModel.run;
        if (pinnedValid.isValid() && objectModel.model == pinnedModel) {   // a run of the past: its date as well, not "the newest 18Z"
            const auto t = runTime(objectModel.run);
            if (t.isValid()) {
                job.cycle = t.toString("yyyyMMddHH").toStdString();
            }
        }
            job.overlays = picked.overlays;
        if (variant.kind == GfsRender::Variant::Kind::Max) {   // (the hours of a maximum are the viewer's: Day 1 as well as the 24 hours ending now)
            job.variant = ahead ? GfsRender::Variant{} : variant;
            job.variant.member = picked.member;
            job.variant.standardDeviations = picked.sigma;
        } else {   // the request the master map makes of the same selection
            job.variant = selection().variant({}, 0);
        }
        job.variant.overlayKeepFill = overlayKeepFill;
        job.variant.hideKeys = hiddenLayers;
        job.variant.scale = ChartResolution::scale();
        job.key = frameKey(mainHour);
    } else {
        const auto& spec = tileSpecs[static_cast<size_t>(index) - 1];
        const auto show = tilesShow();
        job.model = show == TilesShow::Members ? objectModel.model : spec.model;
        job.param = show == TilesShow::Members ? objectModel.param : spec.param;
        if (show == TilesShow::Members && memberValues.size() >= 2 && isMpasMember(tileMember(index))) {   // a tile of an MPAS run: that model's own chart of the same field
            job.model = tileMember(index);
            job.param = mpasChartOf(objectModel.param);
        }
        if (show == TilesShow::Deterministic) {
            job.param = hasPartners(objectModel.model) && !spec.model.empty() ? partnerChart(objectModel.param, spec.model) : string{};
        }
        if (show == TilesShow::Seasonal) {
            job.param = spec.model.empty() ? string{} : seasonalPartner(objectModel.param, spec.model);
        }
        job.sector = objectModel.sector;
        job.cycle = objectModel.run;
        if (show == TilesShow::Members && memberValues.size() < 2) {
            job.ok = false;
            job.why = "This chart has no single members to compare: pick an ensemble chart made of one member (a GEFS chart, a REFS or SPC REFS 'Member' chart).";
        } else if (show == TilesShow::Parts && (objectModel.model != "ENS-ALL" || spec.member.empty())) {
            job.ok = false;
            job.why = "Pick the ENS-ALL model (the pool of the ECMWF, GEFS and GEPS members) to compare it with its parts.";
        } else if (show == TilesShow::Deterministic && !hasPartners(objectModel.model)) {
            job.ok = false;
            job.why = "Pick the ENS-ALL model, the REFS or the WPC probabilistic precipitation portal to compare its chart with a deterministic model.";
        } else if (show == TilesShow::Deterministic && job.param.empty()) {
            job.ok = false;
            job.why = (spec.model.empty() ? string{"This model"} : spec.model) + " has no chart to put beside this one (for the pool: the chance of precipitation, the spread and the contours have partners in the precipitation, pressure, height and temperature charts; for the REFS: the echoes, the updraft helicity and the temperature; for the portal: the rain amount of a period).";
        } else if (show == TilesShow::Seasonal && std::find(seasonalModels().begin(), seasonalModels().end(), objectModel.model) == seasonalModels().end()) {
            job.ok = false;
            job.why = "Pick the EC46, the SEAS5 or the CFS30 (the CFSv2's next days against its normal) to compare the long-range models.";
        } else if (show == TilesShow::Seasonal && job.param.empty()) {
            job.ok = false;
            job.why = spec.model.empty() ? string{"No other long-range model."} : spec.model + " has no chart to put beside this one.";
        } else if (show == TilesShow::Seasonal) {   // each model's period that overlaps the days of the main chart most
            QDate first, last;
            const auto * def = GfsModels::find(spec.model);
            bool found = false;
            if (seasonalDays(objectModel.model, mainHour, first, last) && def != nullptr) {
                qint64 best = 0;
                for (const auto& range : def->hours) {
                    for (int h = range.from; h <= range.to; h += std::max(1, range.step)) {
                        QDate a, b;
                        if (!seasonalDays(spec.model, h, a, b)) {
                            continue;
                        }
                        const qint64 overlap = std::max<qint64>(0, std::max(first, a).daysTo(std::min(last, b)) + 1);
                        if (overlap > best) {
                            best = overlap;
                            job.hour = h;
                            found = true;
                        }
                    }
                }
            }
            job.cycle = string{};   // the newest run
            if (!found) {
                job.ok = false;
                job.why = spec.model + " has no period that covers these dates.";
            }
        } else if (job.model.empty()) {
            job.ok = false;
            job.why = "No other model draws this chart.";
        } else if (show == TilesShow::Runs) {
            const auto t = runTime(objectModel.run);
            if (!t.isValid()) {
                job.ok = false;
                job.why = "The date of the run is not known yet.";
            } else {
                job.cycle = t.addSecs(-3600LL * spec.shift).toString("yyyyMMddHH").toStdString();
                job.hour = mainHour + spec.shift;   // the same valid time
            }
        } else if (show == TilesShow::Deterministic && objectModel.model == "WPC-PPP") {   // the portal's run is any hour: each model's own newest run, at the valid time (below)
            job.cycle.clear();
        } else if (show == TilesShow::Deterministic) {   // the same initialization as the pool's run (the ECMWF's 00Z or 12Z): the same hour is then the same valid time
            const auto t = runTime(objectModel.run);
            if (!t.isValid()) {
                job.ok = false;
                job.why = "The date of the run is not known yet.";
            } else {
                job.cycle = t.toString("yyyyMMddHH").toStdString();
                job.latestIfMissing = index > 0;
            }
        } else if (show == TilesShow::Models || show == TilesShow::ModelsByTime || show == TilesShow::Difference) {
            job.cycle = !spec.run.empty() ? spec.run : spec.model == objectModel.model ? objectModel.run : string{};   // the run chosen with the tile's button; else the main chart's run (the same model) or the newest
        }
        if (job.ok && !GfsRender::handles(job.model, job.param)) {
            job.ok = false;
            job.why = job.model + " does not draw " + job.param + ".";
        }
        const bool byClock = show == TilesShow::ModelsByTime || show == TilesShow::Difference || (show == TilesShow::Deterministic && objectModel.model == "WPC-PPP");
        if (job.ok && index > 0 && show != TilesShow::Seasonal && !byClock) {   // a model with no forecast for that hour: say which hours it has (the run that is too short, the model that stops earlier, the hour between its steps)
            const auto * def = GfsModels::find(job.model);
            if (def != nullptr && !def->hours.empty()) {
                int last = 0;
                bool offered = false;
                for (const auto& range : def->hours) {
                    last = std::max(last, range.to);
                    offered = offered || (job.hour >= range.from && job.hour <= range.to && (job.hour - range.from) % std::max(1, range.step) == 0);
                }
                int runLast = last;
                if (job.cycle.size() == 10 && def->runLength) {
                    const int length = def->runLength(std::atoi(job.cycle.substr(8, 2).c_str()));
                    if (length >= 0) {
                        runLast = std::min(last, length);
                    }
                }
                const string hourText = "F" + string(job.hour < 100 ? (job.hour < 10 ? "00" : "0") : "") + std::to_string(job.hour);
                if (job.hour > runLast) {
                    job.ok = false;
                    job.why = job.model + " has no " + hourText + (job.cycle.size() == 10 ? " in the " + job.cycle.substr(8, 2) + "Z run" : string{}) + ": " + (runLast < last ? "this run only goes to F" : "the model only goes to F") + std::to_string(runLast) +
                              ". Choose an earlier hour" + (runLast < last ? ", or a run that goes further." : ".");
                } else if (!offered) {
                    job.ok = false;
                    job.why = job.model + " has no " + hourText + " (its hours do not include that valid time). Choose an hour it has.";
                }
            }
        }
        {   // the lines and barbs ticked on the main chart go on the tiles too, on every tile whose model has them (another model's tile drew without them)
            const auto offered = GfsChart::overlayChoices(job.model);
            const auto isBarbs = [&offered] (const string& id) {
                return std::any_of(offered.begin(), offered.end(), [&id] (const GfsChart::OverlayChoice& choice) { return choice.id == id && choice.group == "Wind barbs"; });
            };
            const auto has = [&offered] (const string& id) { return std::any_of(offered.begin(), offered.end(), [&id] (const GfsChart::OverlayChoice& choice) { return choice.id == id; }); };
            for (const auto& id : picked.overlays) {
                if (has(id) && (spec.barbs == "main" || !isBarbs(id))) {   // (the lines go on every pane; the barbs as this pane's own button says)
                    job.overlays.push_back(id);
                }
            }
            if (spec.barbs != "main" && spec.barbs != "none" && has(spec.barbs)) {
                job.overlays.push_back(spec.barbs);
            }
        }
        auto v = variant;
        if (v.kind == GfsRender::Variant::Kind::Max && !ahead) {   // the maximum of the same period on every tile: the hours that model has (another model), or the same valid times of the older run
            std::vector<int> hours;
            const auto * def = GfsModels::find(job.model);
            for (const int h : v.hours) {
                const int hourHere = show == TilesShow::Runs ? h + spec.shift : h;
                bool offered = def == nullptr;
                for (const auto& range : def ? def->hours : std::vector<GfsModels::Hours>{}) {
                    offered = offered || (hourHere >= range.from && hourHere <= range.to && (hourHere - range.from) % range.step == 0);
                }
                if (offered) {
                    hours.push_back(hourHere);
                }
            }
            if (hours.size() < 2 && job.ok) {
                job.ok = false;
                job.why = "Not enough hours of " + job.model + " in the range of the maximum.";
            }
            v.hours = hours;
        }
        if (ahead && v.kind != GfsRender::Variant::Kind::Change) {
            v = {};
        }
        if (show == TilesShow::Parts) {   // the same pooled chart from the members of one ensemble
            v.poolOnly = spec.member;
        }
        if (show == TilesShow::Members && isMpasMember(tileMember(index))) {   // (an MPAS run has no member: its own chart as it is)
            v.hideKeys = hiddenLayers;
        } else if (show == TilesShow::Members) {   // each tile its own member of the same chart
            v.member = tileMember(index);
            v.standardDeviations = picked.sigma;
        } else if (show == TilesShow::Deterministic && spec.model == "REFS" && (objectModel.model == "MPAS-HT" || objectModel.model == "MPAS-RN")) {   // the RRFS control is the RRFS tile; the REFS tile is its second member
            v.member = spec.member.empty() ? "m002" : spec.member;
        } else if (spec.model == objectModel.model) {   // the same model's tiles show the member too (another model's charts have none)
            v.member = picked.member;
            v.hideKeys = hiddenLayers;
            v.standardDeviations = picked.sigma;
        }
        if (byClock && job.ok) {   // by the clock: each model's own hour for the first tile's valid time
            const auto start = runTime(objectModel.run);
            if (!start.isValid()) {
                job.ok = false;
                job.why = "The date of the run is not known yet.";
            } else {
                v.validTime = start.addSecs(3600LL * mainHour).toString("yyyyMMddHH").toStdString();
                if (show == TilesShow::Difference) {   // this tile's chart minus the main one's
                    v.kind = GfsRender::Variant::Kind::Difference;
                    v.otherModel = objectModel.model;
                    v.otherRun = start.toString("yyyyMMddHH").toStdString();   // the main chart's own run (it may be an old one), not the newest of its model
                }
            }
        }
        const bool crossHere = !picked.crossFill.empty() && !ahead && v.kind == GfsRender::Variant::Kind::None && picked.crossFill.find(':') != string::npos;
        if (crossHere) {   // the main chart's second field on every tile of a plain chart (section 10 of the plan: the compare tiles), each tile's own valid time
            v.crossModel = picked.crossFill.substr(0, picked.crossFill.find(':'));
            v.crossChart = picked.crossFill.substr(picked.crossFill.find(':') + 1);
            v.fadeFill = picked.fadeFill;
        }
        job.variant = v;
        string vk = crossHere ? "|cross=" + picked.crossFill + (picked.fadeFill ? "|fade" : "") : string{};
        if (v.kind == GfsRender::Variant::Kind::Change) {
            vk += "|change" + std::to_string(v.hoursBack);
        } else if (v.kind == GfsRender::Variant::Kind::Difference) {
            vk += "|diff" + v.otherModel + v.otherRun;
        } else if (v.kind == GfsRender::Variant::Kind::Max && !v.hours.empty()) {
            vk += "|max" + std::to_string(v.hours.front()) + "-" + std::to_string(v.hours.back());
        }
        job.variant.scale = ChartResolution::scale();
        job.key = job.model + "|" + job.param + "|" + job.sector + "|" + job.cycle + "|" + std::to_string(job.hour) + ChartResolution::keyPart();
        for (const auto& id : job.overlays) {
            job.key += "|" + id;
        }
        job.key += vk;
        if (!v.member.empty()) {
            job.key += "|member=" + v.member;
        }
        if (v.standardDeviations) {
            job.key += "|sd";
        }
        if (!v.poolOnly.empty()) {
            job.key += "|only=" + v.poolOnly;
        }
        if (!v.validTime.empty()) {
            job.key += "|vt=" + v.validTime;
        }
    }
    job.chart = job.model + "|" + job.param + "|" + job.sector;
    for (const auto& id : job.overlays) {
        job.chart += "|" + id;
    }
    return job;
}

string ModelViewer::caption(const Job& job) const {
    const auto * product = GfsChart::product(job.param, job.model);
    string run;
    if (job.cycle.size() == 10) {
        const auto t = QDateTime::fromString(QString::fromStdString(job.cycle), "yyyyMMddHH");
        run = t.toString("HH").toStdString() + "Z " + t.toString("MMM d").toStdString();
    } else {
        run = job.cycle.empty() ? string{"newest run"} : job.cycle;
    }
    return (job.variant.poolOnly.empty() ? job.model : (job.variant.poolOnly == "IFS-ENS" ? string{"ECMWF"} : job.variant.poolOnly) + " only") + "   " + (product ? product->label : job.param) + "   " + run + (job.variant.member.empty() ? string{} : "   " + memberLabel(job.variant.member)) +
        (job.variant.kind == GfsRender::Variant::Kind::Change ? "   (change)" : job.variant.kind == GfsRender::Variant::Kind::Difference ? "   (minus " + job.variant.otherModel + ")" : "");
}

void ModelViewer::renderTiles() {
    const auto base = objectModel.model + "|" + objectModel.param;
    if (base != tileBase) {   // another chart on the main tile: the tiles that were not picked by hand go with it (the next charts of the list, the models that draw this one ...)
        tileBase = base;
        resetTileSpecs(true);
    }
    for (int i = 1; i <= tileCount(); i++) {
        renderTile(i);
    }
}

void ModelViewer::renderTile(int index) {
    if (!GfsRender::handles(objectModel.model, objectModel.param)) {
        return;
    }
    auto * tile = tiles[static_cast<size_t>(index) - 1];
    const int mainHour = std::atoi(objectModel.getTime().c_str());
    const auto job = makeJob(index, mainHour, false);
    tile->caption->setText(QString::fromStdString(caption(job)));
    QTimer::singleShot(0, this, [this] { alignCaptions(); });
    const int mine = ++tileGeneration[static_cast<size_t>(index) - 1];
    if (!job.ok) {
        tile->setMessage(QString::fromStdString(job.why));
        return;
    }
    if (const auto cached = frames.find(job.key); cached != frames.end()) {
        showTile(index, job, cached->second);
        return;
    }
    if (!gfsSession) {
        gfsSession = std::make_shared<GfsRender::Session>();
    }
    auto session = gfsSession;
    auto result = std::make_shared<std::pair<PackedPicture, string>>();
    auto probe = std::make_shared<GfsChart::Probe>();
    auto latest = std::make_shared<bool>(false);
    const auto start = runTime(objectModel.run);
    const auto valid = job.latestIfMissing && start.isValid() ? start.addSecs(3600LL * mainHour).toString("yyyyMMddHH").toStdString() : string{};
    new FutureVoid{this, [=, this] {
                       result->first = drawFrame(*session, job.model, job.param, job.sector, job.cycle, job.hour, job.overlays, result->second, probe.get(), job.variant);
                       if (result->first.isNull() && !valid.empty()) {   // no run of that time (the MPAS-RN is 00Z and 12Z only), or not posted yet: the newest, at the same valid time
                           auto variant = job.variant;
                           variant.validTime = valid;
                           string why;   // (the first reason stays when this fails too)
                           result->first = drawFrame(*session, job.model, job.param, job.sector, string{}, job.hour, job.overlays, why, probe.get(), variant);
                           *latest = !result->first.isNull();
                       }
                   },
                   [this, result, probe, job, index, mine, latest] {
                       if (mine != tileGeneration[static_cast<size_t>(index) - 1] || index > tileCount()) {
                           return;
                       }
                       if (result->first.isNull()) {
                           tiles[static_cast<size_t>(index) - 1]->setMessage(QString::fromStdString(result->second.empty() ? string{"Could not draw this chart."} : result->second));
                           return;
                       }
                       if (*latest) {
                           fromLatestRun.insert(job.key);
                       } else {
                           fromLatestRun.erase(job.key);
                       }
                       storeFrame(job.key, {result->first, probe, {}});
                       showTile(index, job, frames[job.key]);
                       prefetch(prefetchGeneration);
                   }, true};
}

void ModelViewer::showTile(int index, const Job& job, const Frame& frame) {
    auto * tile = tiles[static_cast<size_t>(index) - 1];
    tile->setChart(frame.picture, frame.probe, job.chart);
    if (fromLatestRun.count(job.key) > 0) {   // (the picture's own heading has the run and the hour)
        auto other = job;
        other.cycle.clear();
        tile->caption->setText(QString::fromStdString(caption(other)));
    }
    const auto v = image.view();
    if (!v.fitted) {
        paneLink->block(true);
        tile->image->setView(v);
        paneLink->block(false);
    }
}

// the button of a tile: another chart, another model or another run, as the comparison is set
void ModelViewer::chooseTileBarbs(int index) {
    auto& spec = tileSpecs[static_cast<size_t>(index) - 1];
    QMenu menu;
    const auto add = [&] (const QString& text, const string& value) {
        auto * action = menu.addAction(text);
        action->setCheckable(true);
        action->setChecked(spec.barbs == value);
        QObject::connect(action, &QAction::triggered, this, [this, index, value] {
            tileSpecs[static_cast<size_t>(index) - 1].barbs = value;
            renderTile(index);
            prefetch(prefetchGeneration);
        });
    };
    add("Same as the main chart", "main");
    add("None", "none");
    menu.addSeparator();
    const auto model = spec.model.empty() ? objectModel.model : spec.model;
    for (const auto& choice : GfsChart::overlayChoices(tilesShow() == TilesShow::Members || tilesShow() == TilesShow::Runs || tilesShow() == TilesShow::Charts ? objectModel.model : model)) {
        if (choice.group == "Wind barbs") {
            add(QString::fromStdString(choice.label), choice.id);
        }
    }
    menu.exec(tiles[static_cast<size_t>(index) - 1]->barbs->mapToGlobal(QPoint{0, tiles[static_cast<size_t>(index) - 1]->barbs->height()}));
}

void ModelViewer::changeTile(int index) {
    auto& spec = tileSpecs[static_cast<size_t>(index) - 1];
    auto * button = tiles[static_cast<size_t>(index) - 1]->change;
    const auto show = tilesShow();
    if (show == TilesShow::Charts) {
        std::vector<ProductPicker::Entry> entries;
        for (size_t i = 0; i < objectModel.params.size() && i < objectModel.paramLabels.size(); i++) {
            if (chartAbsent(objectModel.params[i])) {
                continue;
            }
            const auto * product = GfsChart::product(objectModel.params[i], objectModel.model);
            entries.push_back({objectModel.params[i], objectModel.paramLabels[i], product ? GfsChart::category(*product) : string{"Other"}});
        }
        std::vector<string> favorites;
        for (const auto& id : QString::fromStdString(Utility::readPref("MODELFAV_" + objectModel.model, "")).split(',', Qt::SkipEmptyParts)) {
            favorites.push_back(id.toStdString());
        }
        auto * choose = new ProductPicker{this, objectModel.model, entries, spec.param, favorites, {}, {}};
        choose->setAttribute(Qt::WA_DeleteOnClose);
        choose->onPick = [this, index] (const string& id) {
            tileSpecs[static_cast<size_t>(index) - 1].param = id;
                tileSpecs[static_cast<size_t>(index) - 1].picked = true;
            renderTile(index);
            prefetch(prefetchGeneration);
        };
        choose->show();
        return;
    }
    QMenu menu;
    if (show == TilesShow::Models || show == TilesShow::ModelsByTime || show == TilesShow::Difference) {
        // two lists: the deterministic models and the ensembles (an ensemble's chart is its mean or its spread: not read the same way)
        for (const bool ensembles : {false, true}) {
            bool headed = false;
            for (const auto& def : GfsModels::all()) {
                if (def.storm || !GfsRender::handles(def.id, objectModel.param) || (GfsModels::pickerGroup(def.id) == "Ensembles") != ensembles) {
                    continue;
                }
                if (!headed) {
                    headed = true;
                    if (ensembles) {
                        menu.addSeparator();
                    }
                    auto * heading = menu.addAction(ensembles ? "Ensembles" : "Deterministic models");
                    heading->setEnabled(false);
                }
                const auto id = def.id;
                auto * action = menu.addAction(QString::fromStdString(id));
                action->setCheckable(true);
                action->setChecked(spec.model == id);
                QObject::connect(action, &QAction::triggered, this, [this, index, id] {
                    tileSpecs[static_cast<size_t>(index) - 1].model = id;
                    tileSpecs[static_cast<size_t>(index) - 1].run.clear();   // (another model: its newest run until one is chosen)
                    tileSpecs[static_cast<size_t>(index) - 1].picked = true;
                    fitTimesToTiles();
                    renderTile(index);
                    prefetch(prefetchGeneration);
                });
            }
        }
        if (!spec.model.empty()) {   // the run of the model the tile shows (any model, the main chart's too)
            menu.addSeparator();
            auto * runs = menu.addMenu(QString::fromStdString("Run of " + spec.model));
            auto * newest = runs->addAction(spec.model == objectModel.model ? "Same run as the main chart" : "Newest run");
            newest->setCheckable(true);
            newest->setChecked(spec.run.empty());
            QObject::connect(newest, &QAction::triggered, this, [this, index] {
                tileSpecs[static_cast<size_t>(index) - 1].run.clear();
                tileSpecs[static_cast<size_t>(index) - 1].picked = true;
                renderTile(index);
                prefetch(prefetchGeneration);
            });
            for (const auto& id : recentRuns(spec.model)) {
                const auto at = QDateTime::fromString(QString::fromStdString(id), "yyyyMMddHH");
                auto * action = runs->addAction(at.toString("HH") + "Z  " + at.toString("ddd d MMM"));
                action->setCheckable(true);
                action->setChecked(spec.run == id);
                QObject::connect(action, &QAction::triggered, this, [this, index, id] {
                    tileSpecs[static_cast<size_t>(index) - 1].run = id;
                    tileSpecs[static_cast<size_t>(index) - 1].picked = true;
                    fitTimesToTiles();
                    renderTile(index);
                    prefetch(prefetchGeneration);
                });
            }
        }
    } else if (show == TilesShow::Seasonal) {
        for (const auto& id : seasonalModels()) {
            if (id == objectModel.model) {
                continue;
            }
            auto * action = menu.addAction(QString::fromStdString(id));
            action->setCheckable(true);
            action->setChecked(spec.model == id);
            QObject::connect(action, &QAction::triggered, this, [this, index, id] {
                tileSpecs[static_cast<size_t>(index) - 1].model = id;
                tileSpecs[static_cast<size_t>(index) - 1].picked = true;
                renderTile(index);
                prefetch(prefetchGeneration);
            });
        }
    } else if (show == TilesShow::Deterministic) {
        for (const auto& def : GfsModels::all()) {
            if (def.storm || (GfsModels::pickerGroup(def.id) == "Ensembles" && !(def.id == "REFS" && (objectModel.model == "MPAS-HT" || objectModel.model == "MPAS-RN"))) || partnerChart(objectModel.param, def.id).empty()) {
                continue;
            }
            const auto id = def.id;
            auto * action = menu.addAction(QString::fromStdString(id));
            action->setCheckable(true);
            action->setChecked(spec.model == id);
            QObject::connect(action, &QAction::triggered, this, [this, index, id] {
                tileSpecs[static_cast<size_t>(index) - 1].model = id;
                tileSpecs[static_cast<size_t>(index) - 1].picked = true;
                renderTile(index);
                prefetch(prefetchGeneration);
            });
        }
    } else if (show == TilesShow::Parts) {
        for (const auto& part : partsOfPool()) {
            auto * action = menu.addAction(QString::fromStdString(part + " members only"));
            action->setCheckable(true);
            action->setChecked(spec.member == part);
            QObject::connect(action, &QAction::triggered, this, [this, index, part] {
                tileSpecs[static_cast<size_t>(index) - 1].member = part;
                tileSpecs[static_cast<size_t>(index) - 1].picked = true;
                renderTile(index);
                prefetch(prefetchGeneration);
            });
        }
    } else if (show == TilesShow::Members) {
        for (size_t i = 0; i < memberValues.size(); i++) {
            const auto value = memberValues[i];
            auto * action = menu.addAction(QString::fromStdString(i < memberLabels.size() ? memberLabels[i] : value));
            action->setCheckable(true);
            action->setChecked(tileMember(index) == value);
            QObject::connect(action, &QAction::triggered, this, [this, index, value] {
                auto& picked = tileSpecs[static_cast<size_t>(index) - 1];
                picked.member = value;
                picked.memberPicked = true;
                renderTile(index);
                prefetch(prefetchGeneration);
            });
        }
        const auto& mpas = mpasMemberChoices(objectModel.model, objectModel.param);
        if (!mpas.empty()) {
            menu.addSeparator();
        }
        for (const auto& [value, label] : mpas) {   // the NSSL MPAS runs beside the REFS members
            auto * action = menu.addAction(QString::fromStdString(label));
            action->setCheckable(true);
            action->setChecked(tileMember(index) == value);
            QObject::connect(action, &QAction::triggered, this, [this, index, value = value] {
                auto& picked = tileSpecs[static_cast<size_t>(index) - 1];
                picked.member = value;
                picked.memberPicked = true;
                renderTile(index);
                prefetch(prefetchGeneration);
            });
        }
    } else {
        for (const int hours : {6, 12, 18, 24, 36, 48}) {
            auto * action = menu.addAction(QString{"The run %1 hours older"}.arg(hours));
            action->setCheckable(true);
            action->setChecked(spec.shift == hours);
            QObject::connect(action, &QAction::triggered, this, [this, index, hours] {
                tileSpecs[static_cast<size_t>(index) - 1].shift = hours;
                tileSpecs[static_cast<size_t>(index) - 1].picked = true;
                renderTile(index);
                prefetch(prefetchGeneration);
            });
        }
    }
    menu.exec(button->mapToGlobal(QPoint{0, button->height()}));
}

// a click in a tile: the point is marked in all of them and the sounding is for the tile's own chart
void ModelViewer::pickFromTiles(int source, double fx, double fy) {
    const auto probe = tiles[static_cast<size_t>(source) - 1]->probe;
    double lon = 0.0, lat = 0.0;
    if (probe && probe->locate(fx, fy, lon, lat)) {
        image.setMarker(fx, fy);
        for (auto * tile : tiles) {
            tile->image->setMarker(fx, fy);
        }
        soundingPick.pick(lon, lat);
    }
}

// all the tiles in one picture, each under its caption
QByteArray ModelViewer::compositePicture(const std::vector<QByteArray>& drawnAgain, int cellWidth) const {
    return compositor(cellWidth)(drawnAgain);
}

std::function<QByteArray(const std::vector<QByteArray>&)> ModelViewer::compositor(int cellWidth) const {
    struct Cell {
        QImage image;
        QString text;
        bool titled{false};   // the picture carries its own title and run line (the renderer's): a caption over it would say it twice
    };
    // (a picture drawn by the renderer has its header burned in; one of another source has none)
    const auto titledPicture = [this] (int spec) {
        const auto job = makeJob(spec, std::atoi(objectModel.getTime().c_str()), false);
        return job.ok && GfsRender::drawsModel(job.model);
    };
    std::vector<Cell> shown;
    shown.push_back({shownPicture.image(), mainCaption->text(), titledPicture(0)});
    for (int i = 0; i < tileCount(); i++) {
        shown.push_back({tiles[static_cast<size_t>(i)]->shownPicture.image(), tiles[static_cast<size_t>(i)]->caption->text(), titledPicture(i + 1)});
    }
    return [shown, cellWidth, tileTotal = tileCount()] (const std::vector<QByteArray>& drawnAgain) -> QByteArray {
    auto cells = shown;
    for (size_t i = 0; i < cells.size() && i < drawnAgain.size(); i++) {
        if (!drawnAgain[i].isEmpty()) {
            cells[i].image = QImage::fromData(drawnAgain[i]);
        }
    }
    const int headFull = std::max(30, cellWidth / 30);   // (the caption grows with a larger picture)
    const int columns = tileTotal == 3 ? 2 : tileTotal + 1;
    const int rows = (static_cast<int>(cells.size()) + columns - 1) / columns;
    std::vector<int> rowHeight(static_cast<size_t>(rows), 100);
    std::vector<int> rowHead(static_cast<size_t>(rows), 0);   // the caption strip is kept only in a row with a picture that has no header of its own
    for (size_t i = 0; i < cells.size(); i++) {
        const auto r = i / static_cast<size_t>(columns);
        if (!cells[i].titled || cells[i].image.isNull()) {
            rowHead[r] = headFull;
        }
        if (!cells[i].image.isNull()) {
            cells[i].image = cells[i].image.scaledToWidth(cellWidth, Qt::SmoothTransformation);
            rowHeight[r] = std::max(rowHeight[r], cells[i].image.height());
        }
    }
    int total = 0;
    for (size_t r = 0; r < rowHeight.size(); r++) {
        total += rowHeight[r] + rowHead[r];
    }
    QImage out{cellWidth * columns, total, QImage::Format_RGB32};
    out.fill(Qt::white);
    QPainter painter{&out};
    int y = 0;
    for (size_t r = 0; r < static_cast<size_t>(rows); r++) {
        for (size_t c = 0; c < static_cast<size_t>(columns); c++) {
            const size_t i = r * static_cast<size_t>(columns) + c;
            if (i >= cells.size()) {
                break;
            }
            const int x = static_cast<int>(c) * cellWidth;
            auto font = painter.font();
            font.setBold(true);
            font.setPixelSize(std::max(16, cellWidth / 56));
            painter.setFont(font);
            painter.setPen(Qt::black);
            if (!cells[i].titled || cells[i].image.isNull()) {
                painter.drawText(QRect{x + 6, y, cellWidth - 12, headFull}, Qt::AlignVCenter | Qt::AlignLeft, cells[i].text);
            }
            painter.drawImage(x, y + rowHead[r], cells[i].image);
        }
        y += rowHeight[r] + rowHead[r];
    }
    painter.end();
    QByteArray bytes;
    QBuffer buffer{&bytes};
    buffer.open(QIODevice::WriteOnly);
    out.save(&buffer, "PNG");
    return bytes;
    };
}

// ---- charts made to order ----

void ModelViewer::refreshBuildMenu() {
    if (!buttonBuild) {
        return;
    }
    const auto templates = GfsRender::drawsModel(objectModel.model) ? GfsChart::templates(objectModel.model) : std::vector<GfsChart::Template>{};
    buttonBuild->setVisible(!templates.empty());
    menuBuild->clear();
    if (templates.empty()) {
        return;
    }
    QObject::connect(menuBuild->addAction("New chart..."), &QAction::triggered, this, [this] { buildChart(); });
    const auto stored = QString::fromStdString(Utility::readPref("MODEL_BUILT_" + objectModel.model, "")).split(',', Qt::SkipEmptyParts);
    bool first = true;
    for (const auto& id : stored) {
        const auto * product = GfsChart::product(id.toStdString(), objectModel.model);
        if (!product) {
            continue;
        }
        if (first) {
            menuBuild->addSeparator();
            first = false;
        }
        const auto chart = id.toStdString();
        QObject::connect(menuBuild->addAction(QString::fromStdString(product->label)), &QAction::triggered, this, [this, chart] { showBuilt(chart); });
    }
}

void ModelViewer::buildChart() {
    auto * builder = new ChartBuilder{this, objectModel.model, GfsChart::templates(objectModel.model)};
    builder->onBuilt = [this] (const string& id) { showBuilt(id); };
    builder->show();
}

// a chart made to order goes into the model's chart list (and the recent ones of the Build menu), then is drawn
void ModelViewer::showBuilt(const string& id) {
    const auto * product = GfsChart::product(id, objectModel.model);
    if (!product) {
        return;
    }
    if (std::find(objectModel.params.begin(), objectModel.params.end(), id) == objectModel.params.end()) {
        objectModel.params.push_back(id);
        objectModel.paramLabels.push_back(product->label);
    }
    QStringList recent{QString::fromStdString(id)};
    for (const auto& old : QString::fromStdString(Utility::readPref("MODEL_BUILT_" + objectModel.model, "")).split(',', Qt::SkipEmptyParts)) {
        if (old.toStdString() != id && recent.size() < 8) {
            recent << old;
        }
    }
    Utility::writePref("MODEL_BUILT_" + objectModel.model, recent.join(',').toStdString());
    objectModel.param = id;
    comboboxProduct.block();
    comboboxProduct.setList(objectModel.paramLabels);
    comboboxProduct.setIndexByValue(objectModel.paramLabels.back());
    comboboxProduct.unblock();
    refreshProductButton();
    reload();
}

// the member plume graph (RefsPointGraph) for the REFS chart on screen: which member field a chart is made from, and the threshold of the probability charts
void ModelViewer::openMemberGraph() {
    const auto& id = objectModel.param;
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
    if (key.empty() || index < 0 || !UtilityRefs::memberBasis(index, std::nan(""), basis)) {
        setTitle("Model screen - the members graph is for the REFS reflectivity, temperature, CAPE, gust and updraft helicity charts");
        return;
    }
    double lon = 0.0, lat = 0.0;
    if (!soundingPick.point(lon, lat)) {
        setTitle("Model screen - click the map to pick a point for the members graph first");
        return;
    }
    if (!std::isnan(threshold)) {
        basis.hasThreshold = true;
        basis.threshold = threshold;
    }
    const auto run = runTime(objectModel.run);
    new RefsPointGraph{this, basis, lon, lat, run.isValid() ? run.toString("yyyyMMddHH").toStdString() : string{}};
}

// A sounding from the column of the model on show (GFS, IFS and the other global models: the long range the RRFS does not reach); false for the models the RRFS sounding serves
bool ModelViewer::openModelSounding(double lon, double lat) {
    const auto& model = objectModel.model;
    if (!GfsRender::drawsModel(model) || GfsModels::isStormModel(model) || model.compare(0, 4, "RRFS") == 0 || model.compare(0, 4, "HRRR") == 0 || model == "CFS" || model == "CFS30" || model == "CFS-ANL" || model == "ERA5" ||
        GfsModels::pickerGroup(model) == "Ensembles" || GfsModels::pickerGroup(model) == "Seasonal") {
        return false;
    }
    const auto when = runTime(objectModel.run);
    if (!when.isValid()) {
        setTitle("Model screen - the date of the run is not known yet");
        return true;
    }
    if (!gfsSession) {
        gfsSession = std::make_shared<GfsRender::Session>();
    }
    auto session = gfsSession;
    const string runId = when.toString("yyyyMMddHH").toStdString(), name = model;
    const int hour = std::atoi(objectModel.getTime().c_str());
    auto profile = std::make_shared<SoundingProfile>();
    auto problem = std::make_shared<string>();
    auto ok = std::make_shared<bool>(false);
    setTitle("Model screen - reading the " + name + " column at " + std::to_string(lat).substr(0, 5) + ", " + std::to_string(lon).substr(0, 7) + " ...");
    new FutureVoid{this, [=, this] { *ok = GfsRender::columnProfile(*session, name, runId, hour, lat, lon, *profile, *problem); }, [=, this] {
        if (!*ok) {
            setTitle("Model screen - no sounding: " + *problem);
            return;
        }
        setTitle("Model screen");
        new SoundingViewer{this, *profile, name + " " + runId + "Z F" + std::to_string(hour) + "  at " + std::to_string(lat).substr(0, 5) + ", " + std::to_string(lon).substr(0, 7)};
    }};
    return true;
}

// the member choices of the chart on screen: the combo shows for the ensembles whose chart can be drawn from one member, and goes back to the mean when the chart or the model changes
void ModelViewer::refreshMembers() {
    std::vector<GfsChart::MemberChoice> choices;
    if (GfsRender::drawsModel(objectModel.model)) {
        if (const auto * product = GfsChart::product(objectModel.param, objectModel.model)) {
            const auto when = runTime(objectModel.run);   // the run on show, for the names of SPC REFS members
            choices = GfsChart::memberChoices(*product, when.isValid() ? when.toString("yyyyMMddHH").toStdString() : string{});
        }
    }
    std::vector<string> values;
    std::vector<string> labels;
    for (const auto& c : choices) {
        values.push_back(c.value);
        labels.push_back(c.label);
    }
    if (values != memberValues) {
        memberValues = values;
        memberLabels = labels;
        for (auto& spec : tileSpecs) {   // a member picked for a tile of another chart is not one of this chart's
            spec.memberPicked = false;
        }
        picked.member = memberValues.empty() ? string{} : memberValues.front();
        size_t chosen = 0;
        if (const auto found = std::find(memberValues.begin(), memberValues.end(), pendingMember); !pendingMember.empty() && found != memberValues.end()) {   // one asked for from the map
            picked.member = pendingMember;
            chosen = static_cast<size_t>(found - memberValues.begin());
        }
        pendingMember.clear();
        comboMember.block();
        comboMember.setList(labels);
        comboMember.setIndex(chosen);
        comboMember.unblock();
    } else if (labels != memberLabels) {   // the same members, named now (SPC REFS knows its members' names once a run has been opened)
        memberLabels = labels;
        const auto at = comboMember.getIndex();
        comboMember.block();
        comboMember.setList(labels);
        comboMember.setIndex(static_cast<size_t>(std::max(at, 0)));
        comboMember.unblock();
    }
    comboMember.setVisible(!memberValues.empty());
    const auto * shown = GfsRender::drawsModel(objectModel.model) ? GfsChart::product(objectModel.param, objectModel.model) : nullptr;
    const bool offered = shown != nullptr && GfsChart::hasStandardDeviations(*shown);
    if (!offered && picked.sigma) {
        picked.sigma = false;
        buttonSigma->blockSignals(true);
        buttonSigma->setChecked(false);
        buttonSigma->blockSignals(false);
    }
    buttonSigma->setVisible(offered);
}

void ModelViewer::syncMenus() {
    for (const auto& [button, menu] : {std::pair{buttonMapMenu, menuMap}, std::pair{buttonAnalysisMenu, menuAnalysis}}) {
        if (button == nullptr || menu == nullptr) {
            return;
        }
        bool any = false;
        for (const auto * action : menu->actions()) {
            any = any || action->isVisible();
        }
        button->setVisible(any && GfsRender::drawsModel(objectModel.model));   // (a picture from another site has no stations, hodographs, maxima or plume of its own)
    }
    if (more != nullptr) {
        more->refresh();   // (a member, a field or models chosen without a click on the control)
    }
}

void ModelViewer::editColors() {
    ModelBar::editColors(this, objectModel.model, objectModel.param, variant.kind == GfsRender::Variant::Kind::Change ? variant.hoursBack : 0, [this] (const QString& why) { setTitle("Model screen - " + why.toStdString()); }, [this] {
        frames.clear();   // every picture drawn so far was drawn with the old colors
        frameOrder.clear();
        frameBytes = 0;
        failedAhead.clear();
        refreshLoaded();
        reload();
    });
}

void ModelViewer::refreshLayersButton() {
    const auto * product = GfsChart::product(objectModel.param, objectModel.model);
    buttonLayers->setVisible(product != nullptr && !product->layers.empty());
}

// the check boxes of a paintball's sets, as the SPC's pages list their underlays: a set taken out is not drawn, and the chance lines are worked out from the rest
void ModelViewer::chooseLayers() {
    const auto * product = GfsChart::product(objectModel.param, objectModel.model);
    if (product == nullptr || product->layers.empty()) {
        return;
    }
    QDialog dialog{this};
    dialog.setWindowTitle("Layers of the paintball");
    auto * layout = new QVBoxLayout{&dialog};
    auto * about = new QLabel{"The sets that are drawn, and counted in the chance lines. A run that is not there yet is left out whatever is ticked here.", &dialog};
    about->setWordWrap(true);
    layout->addWidget(about);
    std::vector<QCheckBox *> boxes;
    for (const auto& [key, name] : product->layers) {
        auto * box = new QCheckBox{QString::fromStdString(name), &dialog};
        box->setProperty("key", QString::fromStdString(key));
        box->setChecked(std::find(hiddenLayers.begin(), hiddenLayers.end(), key) == hiddenLayers.end());
        layout->addWidget(box);
        boxes.push_back(box);
    }
    auto * buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    std::vector<string> hidden;
    for (auto * box : boxes) {
        if (!box->isChecked()) {
            hidden.push_back(box->property("key").toString().toStdString());
        }
    }
    if (hidden.size() >= boxes.size()) {   // (at least one set stays: a paintball of nothing has no chance to work out)
        hidden.pop_back();
    }
    if (hidden == hiddenLayers) {
        return;
    }
    hiddenLayers = hidden;
    more->refresh();   // (sets left out: the Layers button stands on the row)
    startPlaying(false);
    strip->stop();
    frames.clear();
    frameOrder.clear();
    frameBytes = 0;
    failedAhead.clear();
    refreshLoaded();
    reload();
}

void ModelViewer::refreshOverlays() {
    if (buttonOverlay == nullptr) {
        return;
    }
    const bool grib = GfsRender::drawsModel(objectModel.model);
    std::vector<string> kept;
    for (const auto& other : picked.overlayModels) {
        if (grib && other != objectModel.model && GfsChart::product(objectModel.param, other) != nullptr) {
            kept.push_back(other);
        }
    }
    picked.overlayModels = kept;
    if (buttonCross != nullptr) {
        buttonCross->setVisible(grib);
        buttonCross->setText(picked.crossFill.empty() ? "Another model's field..." : QString::fromStdString("Field: " + ChartPickers::crossFillName(picked.crossFill)) + "...");
    }
    buttonOverlay->setVisible(grib);
    buttonOverlay->setText(picked.overlayModels.empty() ? "Overlay models..." : "Overlay: " + QString::number(picked.overlayModels.size()) + " model" + (picked.overlayModels.size() == 1 ? "" : "s") + "...");
    if (more != nullptr) {
        more->refresh();
    }
}

void ModelViewer::chooseCrossFill() {
    auto chosen = picked.crossFill;
    bool fade = picked.crossFill.empty() ? true : picked.fadeFill;   // (the first time: faded, which is how the thunder probability reads)
    if (!ChartPickers::chooseCrossFill(this, objectModel.model, chosen, fade) || (chosen == picked.crossFill && fade == picked.fadeFill)) {
        return;
    }
    setCrossFill(chosen, fade);
}

void ModelViewer::setCrossFill(const string& cross, bool fade) {
    picked.crossFill = cross;
    picked.fadeFill = fade;
    refreshOverlays();
    startPlaying(false);
    strip->stop();
    frames.clear();
    frameOrder.clear();
    frameBytes = 0;
    failedAhead.clear();
    refreshLoaded();
    reload();
}

void ModelViewer::chooseOverlays() {
    const auto * here = GfsRender::drawsModel(objectModel.model) ? GfsChart::product(objectModel.param, objectModel.model) : nullptr;
    if (here == nullptr || here->contours.empty()) {
        setTitle("Model screen - pick a chart with lines (heights or pressure) to put other models' lines over it");
        return;
    }
    auto chosen = picked.overlayModels;
    bool fillKept = overlayKeepFill;
    if (!ChartPickers::chooseOverlayModels(this, objectModel.model, objectModel.param, chosen, &fillKept)) {
        return;
    }
    if (chosen == picked.overlayModels && fillKept == overlayKeepFill) {
        return;
    }
    overlayKeepFill = fillKept;
    picked.overlayModels = chosen;
    refreshOverlays();
    startPlaying(false);
    strip->stop();
    frames.clear();
    frameOrder.clear();
    frameBytes = 0;
    failedAhead.clear();
    refreshLoaded();
    reload();
}
