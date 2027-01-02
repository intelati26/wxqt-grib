// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MASTERMAPVIEWER_H
#define MASTERMAPVIEWER_H

#include <optional>
#include "mapkit/MapMarks.h"
#include "mapkit/MapMeasure.h"
#include "mrms/MrmsSection.h"
#include <cmath>
#include <ctime>
#include <memory>
#include <map>
#include <set>
#include <string>
#include <functional>
#include <vector>
#include <QCheckBox>
#include <QDateTime>
#include "mapkit/WorldRender.h"
#include <QDialog>
#include <QToolButton>
#include <QComboBox>
#include <QPushButton>
#include <QSlider>
#include <QDateTimeEdit>
#include <QLabel>
#include <QScrollArea>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include "gfs/ChartSelection.h"
#include "mapkit/GlobeMapView.h"
#include "mapkit/MapLayer.h"
#include "mapkit/ClimateGridLayer.h"
#include "ui/Button.h"
#include "ui/ComboBox.h"
#include "ui/HBox.h"
#include "ui/ControlRow.h"
#include "ui/Text.h"
#include "ui/VBox.h"
#include "ui/Window.h"
#include "views/StarterViews.h"

using std::string;
using std::vector;

// The master map: one map with every kind of thing that is drawn on a map as a layer in a tree - surface stations, river gauges, dams, buoys, tropical
// storms and the rest - switched on and off, each with its own options, over the same coastlines. A "view" in the box is a saved set of layers and a
// region (the old Rivers, Tropical and Surface observation screens as presets). What is on is remembered.
class ModelChartLayer;
class MoreMenu;
class MasterMapViewer : public Window, private MapHost {
public:
    StarterViews::View starterPart() const;   // what is on the screen, to keep as a starter view (views/StarterViewer.h)
    void setGlobe(bool on);
    void ensurePoleCaps();   // the globe's polar caps from the model's own grid (when a model chart is on the map)
    string poleCapKey;
    bool poleCapBusy{false};   // the layers on a globe instead of the flat map
    void applyRange(const QDateTime& from, const QDateTime& to);   // loop from one time to another
    bool saveModelChart(const QString& path, std::string& problem);   // the model chart layer's Model Viewer picture of what is in view (false: none is on, or why it could not be made)
    // startView: the start of a saved view's name to open with (empty: what was on last time)
    explicit MasterMapViewer(Window * parent, const string& startView = {});
    // the chart on the map's model layer as a selection (the model screen's switch back to the picture); empty model when the layer is off
    ChartSelection modelSelection() const;
    std::function<void(const ChartSelection&)> backToPicture;   // set by the model screen: "Other models > Model Viewer" shows the picture in its place, not in a window of its own
    // the map at a time of the past and a place (the history page): only the layers given (those that can show a past time), each set to that time; the region is the point
    // with its radius
    // The map as the model browser (what the Model Viewer page was): the model chart layer alone, on a model / chart / area (sector id; "" the ones used last, or the United States) and, when `valid` is
    // set, at that valid time
    void exportWithContext(const QString& path, const string& acisProduct, const string& office = {});   // (the lighter ACIS map under it; for the dev route)
    static MasterMapViewer * openModels(Window * parent, const string& model = {}, const string& param = {}, const string& sector = {}, const QDateTime& valid = {},
                                        const ChartSelection& chosen = ChartSelection{"", ""});   // (with a selection of that model and chart: its lines, members and variants too)
    // the radar: the master map at the current location with the MRMS mosaic, the warning polygons and the mesoscale discussions (the MRMS screen's place: it has no window of its own)
    static MasterMapViewer * openRadar(Window * parent);
    // a live map with these layers on an area (a sector id or a local one), for a starter view: what the person had on their own map stays as it was kept
    void pointMenu(double lat, double lon);          // a right click: the forecast and the plume of that place
    static MasterMapViewer * openLayers(Window * parent, const vector<string>& layerIds, const string& area);
    void openAt(const QDateTime& utc, double lat, double lon, double radiusKm, const vector<string>& layerIds, bool liveView = false);
    void showSystem(const string& atcfId);   // the ensemble tracks of that one system only (as the track map of a storm)

private:
    // MapHost
    MapView& view() override { return *mapView; }
    Window * hostWindow() override { return this; }
    void redraw() override { mapView->map()->update(); listTimer.start(500); if (globeView != nullptr && globeOn) { globeView->scheduleSkin(); } }   // (a layer that has read something has a new summary for the list)
    void status(const string& text) override { extra = text; updateStatus(); }
    bool claimCell(const QPointF& pixels, double spacing) override;
    bool viewIsShown() const override { return !globeOn || makingSkin; }
    bool viewIsScreen() const override { return !makingSkin; }
    double markScale() const override { return thinning; }
    bool deferMarks() const override { return deferNow; }
    void deferMark(double lat, double lon, std::function<void(QPainter&, double, double)> paint) override { marks.push_back({lat, lon, std::move(paint)}); }
    void timesChanged() override { rebuildTicks(); }
    void onlyLayer(const string& id) override;
    void background(std::function<void()> work, std::function<void()> done) override;

    void buildTree();
    void setLayerOn(const string& id, bool on);
    void applyPreset(size_t index);
    void saveState();
    void applyOrder(const vector<string>& bottomToTop);
    void placeByDefault(const string& id);
    bool restoring{false};                         // the layers of last time are being switched on
    void saveOrder();                              // the painting order and the hidden layers
    bool drawn(const MapLayer&) const;             // on, and not hidden
    void placeHover();
    void placeWorking();
    void updateStatus();
    void paintMap(QPainter&);
    void paintMapCopy(QPainter&);
    void paintLegend(QPainter&);
    void paintStamp(QPainter&);
    void paintCredit(QPainter&);
    void setExportOffice(const string& id);
    void selectOffice(const string& id, bool zoom);   // the forecast office outlined on the map ("" none)
    string officeId;                                  // "CWA:SGF", "RFC:ABRFC", "ST:MO"
    string officeLabel;
    std::vector<QPolygonF> officeOutline;             // its area (x longitude, y latitude)
    std::unique_ptr<ClimateGridLayer> exportContext;   // the ACIS map under a picture for export, lighter, for the parts the layers leave white
    std::vector<QPolygonF> exportMask;                   // a forecast office's area (x longitude, y latitude): inside it everything is at full colour, outside it is veiled (an export only)
    string exportMaskName;
    string exportContextProduct;                         // the measure chosen for it ("" none)   // what each time aware layer shows and when, in the corner of the map
    void showHover(const QPointF& pixels);
    MapHit bestHit(const QPointF& pixels) const;
    void showOptions(MapLayer *);
    void refreshActiveList();
    void openPointSounding();
    void refreshAnalysis();   // the side panel's Analysis tab: the sections of an analysis, each with its quick buttons
    void showLayerOptions(MapLayer *);
    void showAddLayers();
    void tick();
    void exportView();
    bool modelSpec(string& chart, vector<string>& models, QDateTime& when) const;   // the model chart or combo on the map
    void exportWorld(bool fullResolution = false);   // fullResolution: the model data at its own resolution is ticked to start with
    void showAreaPicker();   // MAG's area picker on the globe: point at an area, see it; click, go there                          // the whole world, equal area, as one picture (asks)

public:
    void globeHoverProbe();   // (a development aid: a mouse move to the middle of the globe, and what the hover says there, to stderr)
    void previewArea(const string& id, bool goThere);   // the area as a rectangle on the globe, which turns to it (goThere: and zooms to fit, and the flat map follows)
    void exportWorldTo(const QString& path, GlobeMapView::Projection projection, double centerLongitude, int width, bool highResolution = false, bool graticule = false, bool quiet = false);   // quiet: no note of the file in the export history (the frames of a loop)
    bool initialStateFrames(const std::vector<QDateTime>& when, GlobeMapView::Projection projection, int width, std::vector<QByteArray>& frames, std::vector<QString>& skipped, const std::function<bool(size_t)>& progress, bool strip = false, const QDateTime& changeFrom = QDateTime{});   // (public for the dev route: the pictures of a history, read back)

private:
    void exportTo(const QString& path);          // PNG, or PDF by the ending of the name
    void paintExport(QPainter&, int mapSide, double scale, bool vectorOutput);
    // the time bar: stepping and looping through the frames of the layers that have them
    bool forecastsOnly() const;
    bool stepsRuns() const;                          // a layer's frames are runs (dProg/dt, analyses)
    bool modelOwnsTime() const;     // the model bar is up and the bar steps its hours (the choice beside it): the ticks are the run's hours, and the other layers follow the valid time
    QComboBox * timeOwnerBox{};     // "Time: the model's hours / every frame", shown while the model chart is on beside a layer with frames of its own
    bool mixedTimes() const;        // forecasts and observed frames are on the bar together
    int liveIndex() const;          // the tick that is "latest": the first hour of a forecast, the newest frame of what is observed, and with both the frame of now
    long barTime() const;           // the time the bar is on (0: none)
    void showLayerAt(MapLayer& layer, long barSeconds);   // a layer told the bar's time (live: its newest, or for a forecast beside observations the hour of now)
    QString timeNoteOf(const MapLayer& layer, bool& behind) const;   // what time the layer is drawing against the bar's ("holding 14:30Z, 6 h before the bar")
    void updateTimeNotes();
    void setBarLabel();
    void openHours(QWidget * under = nullptr);   // (the grid opens under this, else under the main bar's own button)
    QWidget * sideTimeBar(QWidget * parent);   // the time bar again, in the Analysis tab's Timing section: the same time, play and hours as the main one
    void updateTimeline();
    void updateWorking();   // the hour labels over the slider and the bar of the frames that are ready
    void rebuildTicks();
    void goLive();
    void jumpTo(const QDateTime& utc);   // a time of the person's choosing: the layers look at the hours around it
    void goTo(int index);
    void togglePlay();
    void loopBounds(int& first, int& last) const;
    void askRange();                     // "Loop from Time 1 to Time 2": a dialog for the two times
    void clearRange();
    void advance();
    ~MasterMapViewer() override;
    void closeEventCustom() override { closed = true; }
    void resizeEventCustom() override;
    MapLayer * layerOf(const string& id) const;

    VBox box;
    ControlRow rowTop;
    MoreMenu * timeMore{nullptr};   // the time bar's rarer controls
    HBox rowMain;
    ComboBox comboView;
    Button buttonRefresh;
    Button buttonSave;
    Button buttonPlume;
    Button buttonOthers;
    Button buttonViews;
    Button buttonCompare;
    Button buttonArea;
    Button buttonGlobe;
    GlobeMapView * globeView{};
    bool globeOn{false};
    bool makingSkin{false};   // (the map's view is the globe's picture for the while)
    GlobeMapView::Skin makeSkin(double minLat, double maxLat, double minLon, double maxLon, int width, double referencePixelsPerDegree = 0.0, bool waitForLayers = false);
    struct DeferredMark {
        double lat, lon;
        std::function<void(QPainter&, double, double)> paint;
    };
    bool deferNow{false};                                     // while a world picture for a projection is made: the marks are kept to be painted on it, upright
    vector<DeferredMark> marks;
    double thinning{1.0};                                     // how much wider apart the self-thinning marks are put while a skin is painted
    Button buttonTemps;
    Button buttonSounding;
    Button buttonPhase;
    Button buttonMembers;
    // the numbers of the vortex in the fields of the last world picture: the zonal-mean wind on the circle of 60 degrees and the mean temperature of the cap beyond it (NaN: the chart has none)
    struct VortexNumbers {
        double wind{std::nan("")}, capTemperature{std::nan("")};
    };
    VortexNumbers vortexNumbers;
    QDateTime changeSince;                          // valid while a history is drawn as the change since this initial state (the fill is each picture's own minus that one's)
    std::vector<WorldRender::Source> changeBase;    // the fields of that initial state, read once for the history
    QDateTime changeBaseWhen;
    QComboBox * barbDensityBox{nullptr};   // the side panel's choice of the wind barbs' density (the setting BARB_SPACING)
    void saveVortexSection();                        // the zonal-mean wind at 60 degrees by level and time, as one picture (the polar vortex through the season)
    void saveInitialStates();                        // the model chart's initial state (the f000 of each run) from a date to another, on a world projection, as a GIF / video: the polar vortex through the season
    void saveModelLoop();                            // the hours of the model chart as a GIF / video of titled pictures
    // views kept by name: the layers on, the region and the model chart's settings
    struct SavedView {
        string name;
        vector<string> layers;
        double minLat{0}, maxLat{0}, minLon{0}, maxLon{0};
        string model;
        int panels{1};
        string panes;        // which layers are in one panel only (D2dMenus::panesText)
    };
    vector<SavedView> savedViews() const;
    void storeViews(const vector<SavedView>&);
    void refreshViewList();
    void viewsMenu();
    void applySaved(const SavedView&);
    void openCompare();                              // a second map beside this one: same place and time, to set to another chart, model or run
    void chooseArea();                               // the map to a named area (a region of the world, or round a saved location)
    void openPlume(double lat, double lon);
    void openSection(MrmsSection::Point start, MrmsSection::Point end);   // a radar cross section in its own window, its line on the map
    // named points and baselines (MapMarks): kept in the settings, dragged with the mouse (markFilter, which takes the press before the map does)
    std::vector<MapMarks::Mark> pins;
    std::optional<MapMarks::Handle> dragged;
    std::optional<MapMarks::Handle> markAt(const QPointF& widgetPixels) const;
    bool markMouse(QEvent * event);
    void storeMarks();
    void newMark(bool line, const QPointF& panePixels);
    QObject * markFilter{nullptr};
    void markMenu(QMenu * menu);                     // of the right-click menu, for the place in rightAt
    QPointF rightAt;                                 // where the map was last right clicked (widget pixels)
    std::optional<MrmsSection::Point> sectionStart;   // the ends of a radar cross section, picked with right clicks, and drawn on the map
    std::optional<MrmsSection::Point> sectionEnd;
    int sectionCount{0};                              // the section window that the line belongs to: the newest
    std::optional<MapMeasure::Point> measureStart;   // the measuring line of the right-click menu (MapMeasure)
    std::optional<MapMeasure::Point> measureEnd;
    std::optional<MapMeasure::Point> measurePlace;   // where the arrival was asked for
    QObject sectionWatch;                             // hears of that window closing; a member, so that it is gone before the map's child windows are when the map itself closes
    bool pointFor(double& lat, double& lon) const;   // the pointer's last place on the map, or the middle
    class QMenuBar * dataMenus{};                     // the layers under the headings of the AWIPS D2D screen (D2dMenus), across the top
    void makeDataMenus();
    void clearData();                                 // every layer off but the background maps
    void makeD2dKeys();
    bool d2dStyle() const;                           // the D2D look: data menus, the resource stack on the map and the scale bar
    void paintStack(QPainter& painter);              // the layers that are on, listed on the map at the bottom right, as D2D's resource stack
    void paintScale(QPainter& painter);
    std::vector<std::pair<QRectF, string>> stackRows;   // where each name of the stack was last painted (widget pixels)
    string stackAt(const QPointF& pixels) const;     // "": not on a name
    void stackMenu(const string& id);
    void toggleHiddenLayer(const string& id);
    bool canMoveInStack(const string& id, int step) const;
    void moveInStack(const string& id, int step);    // 1: over the one above it, -1: under the one below
    int paintPane{0};                                // the panel being painted or asked about (0: the one map, or no panel in particular)
    int loadPane{0};                                 // layers switched on go to this panel only (0: to all), as D2D's "Load to This Panel"
    std::map<string, int> paneOf;                    // the layers that are in one panel only
    void paintPanels(QPainter& painter);             // the whole map: once, or a painting to each of four panels
    void setPanels(int count);                       // 1, 2 or 4
    bool sampling{false};                            // D2D's Sample: the pointer's card reads every layer
    QString sampleText(const QPointF& pixels) const;
    QPointF middleCopy(const QPointF& pixels) const;   // the same place in the middle copy of the world
    void setLayerPane(const string& id, int pane);   // 0: all panels
    void savePanes();
    void loadPanes();
    std::optional<MapMeasure::Point> ringCenter;     // range rings (MapMeasure)
    double stampTop{1e9};                            // where the time stamp begins (window units)
    ModelChartLayer * modelLayer() const;            // the model chart layer when it is on
    double pointerLat{0.0}, pointerLon{0.0};   // where the pointer last was on the map: the plume button opens at it
    bool havePointer{false};
    Text textStatus;
    std::unique_ptr<MapView> mapView;
    QLabel * hoverLabel{};
    bool exporting{false};   // a picture is being made: the screen's own time box is left out (the header says the times)
    QLabel * workingLabel{};   // on the map: what is being downloaded (a layer that is working says so, with its own progress text)
    QTimer workingTimer;
    int workingTick{0};
    double legendTop{1e9};   // the top of the legend as last drawn (window units): the time lines sit above it
    int stampBottom{0};   // where the time lines painted in the top left corner end (pixels): the Working box goes under them
    QWidget * sidePanel{};
    QWidget * analysisBox{};
    string analysisSignature;
    QTreeWidget * tree{};
    QWidget * activeBox{};
    QScrollArea * activeScroll{};
    QVBoxLayout * activeLayout{};
    QDialog * addDialog{};
    std::map<string, int> layerOpacity;   // how strongly each layer is painted over the ones under it, percent (kept as MASTERMAP_OPACITY; the model chart has its own)
    double opacityOf(const string& id) const;
    QWidget * optionsBox{};
    QCheckBox * basemapCheck{nullptr};
    QCheckBox * placesCheck{nullptr};
    QCheckBox * legendCheck{};
    QLabel * noticeLabel{};
    QWidget * timeRow{};
    QWidget * modelBarRow{};        // above the time bar while the model chart layer is on: the chart's choices side by side (ModelChartLayer::bar), as the Model Viewer has them along its top
    QWidget * modelBar{};
    void updateModelBar();
    QSlider * timeSlider{};
    QPushButton * playButton{};
    QPushButton * rangeButton{};
    QPushButton * hoursButton{};
    QWidget * timeTicks{};
    long loopFrom{0}, loopTo{0};    // the loop's own start and end (seconds), 0: all the frames the bar has
    QPushButton * liveButton{};
    QPushButton * stepBack{};
    QPushButton * stepForward{};
    QComboBox * speedCombo{};
    QLabel * timeLabel{};
    QDateTimeEdit * timePick{};
    QPushButton * timeGo{};
    QTimer playTimer;
    bool following{false};          // opened at a time by the History page: follows the history cursor, and moves it when its own time bar is moved
    bool applyingCursor{false};
    void followCursor(QObject * origin);
    void announceTime();
    vector<long> ticks;             // the times the bar steps through: every frame of every layer that has them, ascending
    long wantedTime{0};             // the time last chosen on the bar: kept when a layer's frames are made again (another chart)
    std::set<string> expanded;      // the layers whose options are open in the manager
    std::set<string> hidden;        // on, but not drawn
    std::set<string> folded;        // the layers shown by their name only
    std::map<string, QWidget *> inlineOptions;   // their option panels (kept, not made again)
    std::map<string, QLabel *> summaryLabels;
    std::map<string, QLabel *> timeNotes;   // under each layer that is on: the time it is drawing, against the bar's
    string activeSignature;
    bool live{true};                // the newest of everything (the frames follow new scans)
    bool playing{false};
    bool playWhenReady{false};
    bool settingSlider{false};
    QVBoxLayout * optionsLayout{};
    QLabel * optionsTitle{};
    vector<std::unique_ptr<MapLayer>> layers;       // in painting order
    std::map<string, QTreeWidgetItem *> items;      // layer id -> its tree item
    std::set<std::array<long long, 4>> cells;       // the patches claimed in this painting (column, row, spacing, copy of the world)
    std::map<string, std::time_t> refreshed;
    QTimer timer;
    QTimer listTimer;   // the list of layers on is made again a moment after the map is painted again
    string extra;
    bool building{false};
    bool keepsState{true};   // the layers on are remembered for the next map (not those of a starter view)
    bool closed{false};
};

#endif  // MASTERMAPVIEWER_H
