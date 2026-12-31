// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#ifndef MODELVIEWER_H
#define MODELVIEWER_H

#include <memory>
#include <string>
#include "gfs/ChartSelection.h"
#include "gfs/GfsRender.h"
#include "gfs/ChartHours.h"
#include "models/ObjectModel.h"
#include <QPointer>
#include "models/ChecksPicker.h"
#include "models/ProductPicker.h"
#include "ui/BackForward.h"
#include "ui/Button.h"
#include "ui/ComboBox.h"
#include "ui/FlowBox.h"
#include "ui/HBox.h"
#include "ui/Photo.h"
#include "objects/PackedPicture.h"
#include "ui/ZoomImage.h"
#include <deque>
#include <map>
#include <set>
#include <QAction>
#include <QComboBox>
#include <QWidgetAction>
#include <QTimer>
#include "models/ChartHover.h"
#include "models/CompareTile.h"
#include <QDateTime>
#include <QGridLayout>
#include "models/SoundingPick.h"
#include "models/TimeStrip.h"
#include "models/PageLink.h"
#include <array>
#include <functional>
#include "ui/VBox.h"
#include "ui/Window.h"
#include "views/StarterViews.h"

using std::string;

namespace UtilityBufkit {
    struct Run;
}
class HodographGlyph;

class QDateTimeEdit;
class CfsPlumePanel;
class QSplitter;
class QPushButton;
class MoreMenu;
class ModelViewer : public Window, public LinkedPage {
public:
    PageLink chosen() const override;
    void takeLink(const PageLink& link) override;
    void saveViewAs(const string& name);     // what is on the screen as a saved view (test routes: the menu asks for the name)
    bool showView(const string& name);
    StarterViews::View starterPart() const;   // what is on the screen, to keep as a starter view (views/StarterViewer.h)
    ModelViewer(Window *, const string&);
    // set when this viewer is a page of the model screen: another source is shown there (its id, ModelScreen::sources) instead of in a window of its own
    std::function<void(const string&)> openSource;
    std::function<void(const ChartSelection&)> openMap;   // set by the model screen: "On the map..." shows the map in its place, not in a window of its own
    void runSwitchTest(int timeIndex, int runIndex);   // a development aid: the valid time on show before and after a run is chosen, to stderr
    void selectModel(const string& id);   // show this model ("SPCREFS" ...), as the model box would
    // a model's run and hour of the past: the latest run (every 6 hours) at or before this valid time, at that forecast hour; it stays (the newest run is not looked for) until
    // another model is chosen
    // `runStart`: the time is a RUN's (the cycle at or before it, at its first hour) instead of a valid time (the run at or before it, at the hour that lands on the time)
    void openAt(const string& model, const QDateTime& validUtc, bool runStart = false);
    void showPicker();
    void showChecks();   // the same charts as checks (ChecksPicker), beside the Charts... picker
    void openSubhourly();
    QSize shownPictureSize() const { return shownPicture.size(); }   // (a development aid: the size of the chart on view)
    void setOverlays(const std::vector<string>& ids);   // as ticking them in the chart picker does
    // the chart on view in the form the master map's model layer has too (gfs/ChartSelection), and the variants of one taken from there: its ticked lines, the other models' lines,
    // standard deviations, the change since an older run and the member (the member once the model's list of them is known). The model, chart, area and time are set as before
    // (selectModel, openAt): this is what used to be dropped on the way.
    ChartSelection selection() const;
    void applySelection(const ChartSelection& chosen);   // the model, chart and area, the time, and the variants (applyVariants)
    void applyVariants(const ChartSelection& chosen);
    // up to four charts side by side (model, chart; the first is the main one) at a valid time, or the first hour when it is not set. The number of tiles the person last chose stays kept as it was.
    void openPanes(const std::vector<std::pair<string, string>>& panes, const string& sector, const QDateTime& valid);
    void setCrossFill(const string& cross, bool fade);   // another model's field over the chart, "model:chart id" ("" none), as the dialog sets it
    void setTileModel(int index, const string& model, const string& run);   // the tile's model (and run), as its Change... menu does (a development aid)
    void setTileBarbs(int index, const string& value);   // as the pane's Barbs button does (a development aid)
    void setTileRun(int index, const string& run);   // as the tile's Change... menu does (a development aid)
    void noticeTest(const string& text) { showNotice(text); }   // a development aid: the card over the picture with this text
    void clickAt(double fx, double fy, bool areaButton);   // a click on the picture, then the "Area around point" button (a development aid)
    void hoverAt(double fx, double fy);   // the read-out as if the pointer were there, as fractions of the picture (a development aid)
    void chooseChart(const string& id);   // as the chart picker does: this chart on the main tile
    string tileCaptions() const;           // what the other tiles say they show (a development aid)
    void saveHighRes();   // the chart on view (or the part in view) drawn again at a larger size, then the usual save dialog
    void saveHighResTiles(int totalWidth, const string& box, const QString& devOut);
    string chartListing() const;   // every chart of the model, one line each: id, group, label (for checking how the picker is organized)
    void showModelPicker();    // the models in groups (global, regional, convection allowing, ensembles, waves ...)
    void showSectorPicker();   // the same, for the areas   // the grouped chart picker (the models drawn from GRIB)

private:
    void changeModelCb();
    void changeRunCb();
    void changeSectorCb();
    void changeProductCb();
    void changeTimeCb();
    void changeModel(int);
    void changeParam(int);
    void changeSector(int);
    void changeRun(int);
    void changeTime(size_t);
    void moveBack();
    void moveForward();
    void reload();
    void refreshProductButton();
    // the timeline: frames drawn ahead (play loops through them) and the strip that runs it
    struct Frame {
        PackedPicture picture;   // the pixels packed (PackedPicture): a PNG is made only for a save, an export or another window
        std::shared_ptr<GfsChart::Probe> probe;
        QImage early;            // a frame shown the moment it is drawn, before it is packed (picture null until then)
    };
    string frameKey(int hour) const;
    bool hourReady(int hour) const;   // the chart of every tile for that hour is drawn (a tile that cannot draw it does not hold the others back)
    // the comparison tiles: 1 x 1 (off), 1 x 2, 1 x 3 or 2 x 2 charts of the same hour. What differs is chosen: the charts (of this model, area and run), the models (the same chart), or the runs (the same
    // valid time from older runs). The first tile is the screen's own chart; the others take their view (zoom, place, hover) from it. Each tile's frames are kept and read ahead like the first one's.
    struct Spec {
        string model, param, sector;
        int shift{0};   // runs: hours older than the run chosen
        string member;  // members: the member this tile shows (when picked with its button); parts: the ensemble ("IFS-ENS", "GEFS", "GEPS") whose members this tile draws
        bool memberPicked{false};
        string run;     // models: the run this tile's model is drawn from (yyyyMMddHH); "" its newest
        string barbs{"main"};   // this pane's wind barbs: "main" the ones ticked on the main chart, "none", or the id of a set of barbs of its own
        bool picked{false};   // set with the tile's own button: a tile that is not picked follows the main chart when it changes
    };
    struct Job {
        string model, param, sector, cycle, key, chart;   // chart: the key without the hour (a new hour of it keeps the zoom)
        int hour{0};
        std::vector<string> overlays;
        GfsRender::Variant variant;
        bool ok{true};
        string why;
        bool latestIfMissing{false};   // a deterministic model beside the main one: without a run of that time, its newest run at the same valid time
    };
    enum class TilesShow { Charts, Models, Runs, Members, ModelsByTime, Parts, Deterministic, Seasonal, Difference };
    int tileCount() const;                       // the tiles besides the first: 0, 1, 2 or 3
    TilesShow tilesShow() const;
    std::set<string> fromLatestRun;   // the tile frames (job keys) drawn from a model's newest run instead
    string domainOfferedFor;   // the local model whose own area was chosen for the person (once)
    static const std::vector<string>& partsOfPool();
    static string partnerChart(const string& pooled, const string& model);   // the chart of a deterministic model that goes with a pooled ENS-ALL chart ("" when there is none)
    static const std::vector<string>& deterministicDefaults(const string& model);   // the models a pooled or probabilistic model is put beside: the global ones; for the REFS the convection allowing ones (RRFS, HRRR, NSSL MPAS)
    static bool hasPartners(const string& model);   // the models whose charts go beside deterministic ones: the ENS-ALL pool, the REFS and the WPC probabilistic precipitation portal
    static std::vector<string> recentRuns(const string& model);   // the last runs a model makes, newest first (yyyyMMddHH): for the choice of a tile's run
    static string seasonalPartner(const string& param, const string& model);   // the chart of a long-range model (EC46, SEAS5, CFS30) that goes with a chart of another of them
    static const std::vector<string>& seasonalModels();
    void applyTileLayout();
    void alignCaptions();   // the panes' caption rows as tall as the tallest (a wrapped caption would push its picture below the others')
    bool aligningCaptions{false};
    void resetTileSpecs(bool keepPicked = false);
    string tileBase;   // the model and chart the tiles were last set for
    Job makeJob(int index, int mainHour, bool ahead) const;
    string tileMember(int index) const;          // the member a tile of the members comparison shows: the one it was given, else the ones after the first tile's, in the list's order
    string memberLabel(const string& value) const;
    string caption(const Job&) const;
    void renderTiles();
    void renderTile(int index);
    void showTile(int index, const Job&, const Frame&);
    void changeTile(int index);
    void chooseTileBarbs(int index);   // the pane's own Barbs button: the main chart's, none, or a set
    void pickFromTiles(int source, double fx, double fy);
    QByteArray compositePicture(const std::vector<QByteArray>& drawnAgain = {}, int cellWidth = 900) const;
    // the same, holding the captions and the tiles' pictures itself: usable on a worker thread, and after this screen is closed
    std::function<QByteArray(const std::vector<QByteArray>&)> compositor(int cellWidth) const;
    QDateTime runTime(const string& run) const;
    ComboBox comboTiles, comboTilesShow;
    std::vector<string> memberLabels;     // what comboMember lists, by memberValues
    ComboBox comboMember;                 // one member of the ensemble instead of the mean (GEFS: 31, REFS: 5), for the charts that can show one
    QWidget * compareArea{};
    QGridLayout * grid{};
    QFrame * mainTile{};
    QLabel * mainCaption{};
    QPushButton * mainNoticeButton{};   // under the card when a model has no run: opens the Model Sources status
    QLabel * mainNotice{};   // over the picture: why the chart could not be drawn
    void showNotice(const string& text);
    void hideNotice();
    std::array<CompareTile *, 3> tiles{};
    std::array<Spec, 3> tileSpecs;
    std::vector<std::pair<string, string>> givenPanes;   // openPanes: put on the tiles each time they are set, while its first model is the main one
    std::array<int, 3> tileGeneration{};
    class PaneLink * paneLink{};   // the panes as one view (zoom, read-outs, cursor)
    void showFrame(const Frame&);
    void selectHour(int index);
    QDateTime shownValid() const;   // the valid time on show: the run's time and the hour (invalid when the run's time is not known)
    void startPlaying(bool on);
    void prefetch(int generation);
    void refreshTimeStrip();
    // what the RRFS screen had, now for every model: change since an earlier run, maxima over hours, saved views, a sounding at a clicked point, save as a loop, the full picture
    void setVariant(GfsRender::Variant);
    void showMax(bool day1);
    void saveLoop();
    void loadViews();
    void saveView();
    void applyView(const std::array<string, 6>&);
    void rebuildViewsMenu();
    void storeViews();              // the saved views to the preferences, and the menu made again
    string tilesText() const;       // the charts side by side as a saved view keeps them: "tiles;what they show;model:chart;..." ("0" one chart)
    void setTiles(const string& text);   // puts them back ("": a view kept before there were any, the tiles stay as they are)
    FlowBox boxH2;   // the controls of the More menu that are in use; wraps onto more rows when the window is narrowed, so the buttons never set a minimum width
    MoreMenu * more{nullptr};
    QWidget * dateHolder{nullptr}, * imageModels{nullptr};   // the date and time to go to, and the menu of the picture models: in the More menu
    ComboBox comboCompare, comboPreload;
    std::vector<std::string> memberValues;   // the members' names in the model's files, as the combo lists them
    ChartSelection picked;                // what is chosen of the chart on view: the ticked lines, the other models, the member ("" the mean) and standard deviations (the model, chart and area stay in objectModel)
    bool pendingMax{false};               // the day's maximum asked for (applyVariants) before the model's hours were known
    std::string pendingMember;            // a member asked for (applyVariants) before the model's list of them was read: chosen when it is
    void refreshMembers();
    void addLocalSectors();
    std::string hourText(const std::string& timeItem, bool forList) const;   // "264 Wed 7am" as "d11" (a run longer than ten days is counted in days) for the strip, with the date for the list
    void applyMainRunRule();   // a chart only a model's main runs have: shows the main run in its place, and says so above the timeline
    std::string runSwappedFrom;   // the run that was chosen before the chart made the screen move to a main run ("" when none)
    // a hodograph of each station's model sounding on the map, for the hour on view (laid over the view like the station buttons: not in a saved picture)
    double clickedLat{0.0}, clickedLon{0.0};   // the point last clicked on the chart (the crosshair)
    bool haveClicked{false};
    QSplitter * panes{nullptr};             // the chart and the plume pane
    QAction * buttonPlume{nullptr};
    CfsPlumePanel * plumePanel{nullptr};    // under the chart of the CFS and GEFS: the forecast at the clicked point from the newest runs
    void updatePlumePanel();
    QDateTimeEdit * timePick{nullptr};      // a calendar and clock (UTC) to open the run of any past time
    QAction * buttonHodos{nullptr};
    QTimer hodoTimer;
    std::map<string, std::shared_ptr<UtilityBufkit::Run>> bufkitRuns;   // by station: the newest RRFS run of its BUFKIT file (every forecast hour)
    std::set<string> bufkitAsked;
    std::deque<string> bufkitQueue;
    int bufkitRunning{0};
    std::map<string, HodographGlyph *> hodoGlyphs;
    struct GlyphPick {
        string id;
        double fx, fy;
    };
    // withGlyphs, holding what it needs itself (as compositor)
    std::function<QByteArray(const QByteArray&, const std::shared_ptr<GfsChart::Probe>&)> glyphPainter() const;
    static std::vector<GlyphPick> glyphStations(const GfsChart::Probe&, const QRectF& visible, double width, double height, double spacing);
    QByteArray withGlyphs(const QByteArray& bytes, const std::shared_ptr<GfsChart::Probe>&) const;
    void refreshHodographs();
    void pumpBufkit();
    int pinnedRunHour() const;
    bool following{false};            // opened at a time by the History page: goes to the history cursor, and moves it when the person changes the hour
    QTimer cursorTimer;
    void announceTime();
    void followCursor(QObject * origin);
    void cancelBufkit();       // the Hodographs button went off: what is queued is dropped, what is downloading is stopped
    char bufkitOwner{0};       // its address says whose network requests the station files are (so they can be cancelled without touching the chart)
    QAction * buttonStations{nullptr};   // a button on the map at each BUFKIT station: opens that station's model sounding (laid over the view, never in a saved picture)
    string stationPinKey;                    // the map the pins were placed on
    void refreshStationPins();
    QAction * buttonPlace{nullptr};
    QAction * buttonOutline{nullptr};   // the dark line round a regional model's data (a pref, MODEL_OUTLINE_AREA)
    QAction * buttonMaxMark{nullptr};   // the ring and the number at the largest value of the chart (a pref, MODEL_MAX_MARK)
    QAction * buttonOnMap{nullptr};   // the chart on the master map
    QAction * buttonStormPage{nullptr};   // the hurricane models: the hurricane screen's page of the storm (CiraStorm)
    QAction * buttonIntensity{nullptr};   // the hurricane models: the intensity forecast of the storm
    QAction * checkRadii{nullptr};            // the hurricane models: the wind field on the chart
    int stormLoading{0};
    QAction * buttonAroundPoint{nullptr};   // draws an area (of the size beside it) round the point clicked, without saving it
    QWidgetAction * actionLocalKm{nullptr};   // the combo below, as an entry of the Map menu
    QPushButton * buttonMapMenu{nullptr}, * buttonAnalysisMenu{nullptr};   // the menus that hold the less used controls of the second row
    QMenu * menuMap{nullptr}, * menuAnalysis{nullptr};
    void syncMenus();   // a menu button is there while any of its entries is
    QComboBox * comboLocalKm{nullptr};   // the size of an area round a saved location (one entry per place in the area list, this sets how big)
    void refreshSectorList();   // the ring and the name of the place on an area round a saved location (a pref, MODEL_PLACE_MARK)
    QAction * buttonSigma{nullptr};   // an anomaly chart in standard deviations instead of its own unit (dam, mb), for the charts that have both
    QPushButton * buttonBuild{};
    QPushButton * buttonSubhourly{};   // the RRFS and HRRR: their 15 minute surface fields
    QPushButton * buttonRange{};   // the RTMA and URMA only: a loop from one date-time to another
    QMenu * menuBuild{};
    void refreshBuildMenu();
    void buildChart();
    void showBuilt(const string& id);
    QAction * buttonVerify{};    // reflectivity charts: the runs scored against MRMS (MrmsVerifyViewer)
    QAction * buttonMembers{};   // REFS charts: each member's value at the picked point over the hours (the old REFS screen's plume graph)
    void openMemberGraph();
    QPushButton * buttonLayers{};   // a paintball of many sets (REFS, HRRR, MPAS ...): which sets are drawn and counted in the chance lines
    std::vector<std::string> hiddenLayers;   // the grid keys of the sets left out (GfsChart::Product::layers)
    void chooseLayers();
    void refreshLayersButton();
    void chooseOverlays();
    void chooseCrossFill();                // "Another model's field...": a chart of another model laid over this one as a translucent fill (section 10 of the plan)                 // the other models whose lines are drawn over this chart's (a dialog of the models that have the chart)
    void refreshOverlays();                // keeps the ones that still have the chart on screen, and the button's text
    bool overlayKeepFill{false};   // the lines of the other models over the first one's fill and barbs (Overlay models...)
    QPushButton * buttonCross{};
    QPushButton * buttonOverlay{};
    void editColors();   // the color scale of the chart on screen (PaletteEditor)
    QPushButton * buttonColors{};
    QPushButton * buttonViews{};
    QMenu * menuViews{};
    SoundingPick soundingPick;
    GfsRender::Variant variant;
    string variantKey;                   // the variant as part of a frame's key
    PackedPicture shownPicture;          // the chart on view (shownPng(): its PNG, made when asked for)
    QByteArray shownPng() const { return shownPicture.png(); }
    std::shared_ptr<GfsChart::Probe> shownProbe;
    std::vector<std::array<string, 6>> views;   // name, model, chart, area, extras (comma separated)
    std::array<string, 6> pendingView;          // a saved view of another model: applied when its runs are in
    TimeStrip * strip{};
    QTimer playTimer;
    void storeFrame(const string& key, const Frame&);
    std::map<string, Frame> frames;
    std::deque<string> frameOrder;       // the order frames were drawn: the oldest are dropped past the memory they may hold
    size_t frameBytes{0};                // what the frames hold (the picture and the hover grids)
    std::set<string> failedAhead;        // hours that could not be read ahead for this view
    int prefetchGeneration{0};
    std::set<string> inFlight;           // the hours being drawn ahead (a few at a time)
    int preloadAhead() const;            // how many hours ahead of the one shown are drawn on their own: 0 only the neighbours, a large number for the whole run
    void refreshLoaded();                // the timeline's bar and count of the hours that are ready
    bool playing{false};
    string lastChart;                    // the model, chart, area and extras of the picture shown: a new hour of the same keeps the zoom
    int drawing{0};
    std::shared_ptr<GfsRender::Session> gfsSession;
    void startRun();   // getRun, after the storms of a hurricane model are listed
    void getRun();
    QDateTime wantValid;                  // set when the run or the model is changed: the valid time that was on show, kept (the hour of the new run that lands on it is shown, F378 of one run is F372 of the next); cleared when a time is picked
    std::vector<string> allTimes;         // every hour the model offers; objectModel.times is the part the run on show reaches (the RRFS's hourly runs stop at 18 h)
    void fitHoursToRun();
    void fitTimesToTiles();
    bool openModelSounding(double lon, double lat);
    ChartHours::Book hourBook;   // the hours each chart has for each run, as asked of ChartHours (the map's chart layer asks the same)
    string hoursKey() const;
    void askHours(const std::vector<string>& hourList);
    void askAbsent();                                    // the charts the newest run does not have, asked of its index in the background (ChartHours::absent)
    bool chartAbsent(const string& id) const;            // such a chart is left out of the pickers (never the one on show)
    std::map<string, std::set<string>> absentCharts;     // by model and run
    void applyPinnedRun();
    void recheckRuns();                   // every 15 minutes: has a newer run been published?
    QTimer recheckTimer;
    void updateNextRun();                 // the line at the foot: when the next run is usually there, or that it is late
    QLabel * nextRunLabel{nullptr};
    QTimer nextRunTimer;
    bool pinnedRunStart{false};           // openAt was asked for a run: its first hour is shown
    QComboBox * pickKind{nullptr};        // the picker's "valid time" or "run time"
    QDateTime pinnedValid;                // set: the screen is on a run of the past (openAt)
    string pinnedModel;
    bool runsLoading{false};              // the runs are being looked for: what is handed over meanwhile is shown when they are in
    bool pinnedApply{false};              // the hour of it is chosen once the run's hours are in
    bool rechecking{false};
    void getRunStatus();
    void updateRunStatus();
    vector<string> runLabels() const;
    FlowBox boxH;
    VBox box;
    CompareTile * mainPane{};            // the chart's pane: the same tile as the other panes (a picture that zooms and pans, a caption, the read-out of the values)
    ZoomImage & image;                   // the chart: wheel / Ctrl +- zoom, drag to pan (the pane's picture)
    ObjectModel objectModel;
    ComboBox comboboxRun;
    ComboBox comboboxModel;
    ComboBox comboboxSector;
    ComboBox comboboxProduct;
    ComboBox comboboxTime;
    BackForward backForward;
    std::unique_ptr<ChartHover>& hover;  // the value under the pointer, for the charts drawn from GRIB (the pane's)
    Button buttonProducts;
    Button buttonChecks;
    Button buttonSector;
    Button buttonModel;
    QPointer<ProductPicker> modelPicker;
    QPointer<ProductPicker> sectorPicker;
    QPointer<ProductPicker> picker;
    QPointer<ChecksPicker> checks;
};

#endif  // MODELVIEWER_H
