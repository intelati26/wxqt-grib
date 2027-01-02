// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MODELCHARTLAYER_H
#define MODELCHARTLAYER_H

#include <functional>
#include <map>
#include <memory>
#include <QImage>
#include <QTransform>
#include "mapkit/LoadModes.h"
#include "gfs/ChartSelection.h"
#include "gfs/GfsChart.h"
#include "gfs/GfsRender.h"
class Window;
#include "gfs/ChartHours.h"
#include "mapkit/MapLayer.h"
#include "mapkit/WindParticles.h"
#include <QTimer>

// Any chart of the Model Viewer (any model, any of its charts: the fill, the lines, the barbs) as a layer of the scrollable master map: the chart is drawn for the part of the world in view (a
// little more, and finer as the map is zoomed) without its header, legend or frame, and moves with the map until the view leaves it, when it is drawn again. The time bar steps through the
// model's forecast hours. "Export view" can save the same chart in the Model Viewer's own picture, with its title, run and valid times and legend (titled()).
class ModelChartLayer : public MapLayer {
public:
    ModelChartLayer();
    ~ModelChartLayer() override { *alive = false; }
    string id() const override { return "model/chart"; }
    string path() const override { return "Models/Model chart (any model and chart of the Model Viewer)"; }
    string source() const override { return source_; }
    string tip() const override { return "A chart of the Model Viewer (any model, any chart) over the map: scroll and zoom it like any layer, step through the forecast hours on the time bar, hover for the values. Export view saves it as the Model Viewer's picture, with its title and legend"; }
    bool underCoast() const override { return true; }
    int order() const override { return 12; }
    int refreshSeconds() const override { return 1800; }
    void refresh(MapHost&) override;
    void paint(QPainter&, MapHost&) override;
    MapHit pick(const QPointF& pixels, MapHost&) const override;
    vector<MapLegendRow> legend() const override;
    QWidget * options(QWidget * parent, const std::function<void()>& changed) override;
    // the same choices as a bar across the top of a screen (model, chart, run, change, member ... side by side, on as many rows as the width needs): the model bar of the master map
    QWidget * bar(QWidget * parent, const std::function<void()>& changed) { return controls(parent, changed, true); }
    void setBarOnScreen(bool on);   // the screen has the bar up: the panels keep only the layer's own choices
    void optionChanged(MapHost& host) override;
    string summary() const override;
    bool working() const override { return busy || finding; }
    string notice() const override { return note; }
    bool timeAware() const override { return true; }
    bool forecast() const override { return true; }
    bool stepsRuns() const override { return !runFrames.empty(); }
    // how the frames are filled (LoadModes); `valid` is the time dProg/dt holds still
    LoadModes::Mode loadMode() const { return mode; }
    void setLoadMode(LoadModes::Mode next, const QDateTime& valid = {}) { mode = next; dprogValid = valid; }
    vector<long> times() const override;
    vector<long> readyTimes() const override;
    bool tracksReady() const override { return true; }
    void showTime(long seconds, MapHost&) override;
    void prepareTimes(MapHost& host) override { fillAhead(1000); prefetch(host); }   // a loop: every hour of the run
    string timeText() const override;
    void setAsOf(const QDateTime& utc, MapHost&) override;
    void setRange(const QDateTime& from, const QDateTime&, MapHost& host) override { setAsOf(from, host); }   // (the run of the first time: its hours run on from there)

    const string& modelName() const { return model; }
    const string& chartName() const { return param; }
    const string& chartId() const { return param; }
    // for a layer that is part of another (the combo): the model and chart without touching the settings, and the start a switch-on would make
    void configure(const string& modelId, const string& chartId, int opacityPercent) { model = modelId; param = chartId; opacity = opacityPercent; overlays.clear(); overlayModels.clear(); member.clear(); sigma = false; changeBack = 0; maxDay = false; pinnedRun.clear(); mode = LoadModes::Latest; }
    void start(MapHost& host) { refresh(host); }
    // the model, chart and variants as one line (for a saved view) and back
    string settings() const;
    void setSettings(const string& line, MapHost&);
    // the chart on the layer in the form the Model Viewer has too (gfs/ChartSelection), and a chart taken from there: whole, with its lines, members and variants
    ChartSelection selection() const;
    void apply(const ChartSelection& chosen, MapHost&);
    // the valid time of the chart on view (invalid before a run is known), for the tools at a point
    QDateTime validTime() const;
    // the members graph of a REFS chart at a point (a window); false with the reason when the chart has none
    // the sounding of the chart's own model over a point (a window; the column is read in the background): false with the reason when this model has none
    // a cross section of the chart's model, run and hour along a line (ModelSectionViewer): false with the reason
    bool openSection(Window * parent, double lat, double lon, double lat2, double lon2, string& why) const;
    bool openSounding(Window * parent, double lat, double lon, string& why) const;
    bool openMembers(Window * parent, double lat, double lon, string& why) const;

    // The chart in the Model Viewer's own picture for the part of the world in view (header with the model, chart, run and valid times, the legend, the credit): false with the reason.
    // (hour: another forecast hour of the run than the one on view, for a loop; -1 the one on view)
    bool titled(MapHost&, QImage& out, string& error, int hour = -1, GfsChart::Probe * probe = nullptr) const;
    // wind barbs on the world grid, for these charts (the finest first); the chart's own picture has none
    bool windAt(double lon, double lat, double& u, double& v) const;
    static void paintBarbs(QPainter&, MapHost&, const std::vector<const ModelChartLayer *>& finestFirst);
    void setBarbsByOwner(bool on) { barbsByOwner = on; }   // a part of the combo: the combo draws the barbs of all its parts
    const std::vector<int>& hourList() const { return hours; }
    int hourNow() const { return hourShown(); }

protected:
    void onEnable(MapHost& host) override { refresh(host); }
    void onDisable() override { stopParticles(); }

private:
    struct Rendered {
        QImage image;
        double west{0}, south{0}, east{0}, north{0};
        GfsChart::Probe probe;
        GfsChart::VectorLines vectors;   // the chart's lines and their numbers, drawn with the picture at the view's zoom
        string key;             // model|chart|run|hour
        int widthPixels{0};
    };
    void paintContours(QPainter&, MapHost&, const Rendered&) const;
    // the chart's lines as last drawn on the screen, which a drag moves (paintContours)
    struct LinesPicture {
        const Rendered * of{nullptr};
        string key;
        QRectF box;
        QTransform toDevice;   // longitude, Mercator latitude -> device pixels, when drawn
        QRectF area;           // the device pixels the picture covers (the screen and a margin)
        QImage image;
    };
    mutable std::vector<LinesPicture> linesPictures;
    static void paintStackedBarbs(QPainter&, MapHost&, const Rendered&);   // the winds ticked onto the chart (850 red, 700 green, 500 blue ...), a set of barbs each
    string runOf() const;                      // "yyyyMMddHH": the run on view
    int hourShown() const;
    bool visibleBox(MapHost&, double& west, double& south, double& east, double& north) const;
    void render(MapHost&);
    string keyFor(int hour) const { return keyFor(hour, run); }
    string keyFor(int hour, const string& ofRun) const;
    int runStep() const;                       // hours between the runs this chart is drawn from
    std::vector<int> hoursOfRun(int cycle) const;
    void selectFrame(long seconds);            // dProg/dt and analyses: the run and hour of the bar's time
    LoadModes::Mode mode{LoadModes::Latest};
    QDateTime dprogValid;
    std::vector<LoadModes::Frame> runFrames;   // of dProg/dt and analyses; empty otherwise
    int frameHour{0};
    void askHours(MapHost&);                   // the hours the run has the chart for (ChartHours::present, in the background)
    ChartHours::Book book;
    void settle();                             // run and hours from the run chosen and the chart's rules (main runs only, hours it has)
    void forget();                             // every picture drawn so far is of another chart, run or variant
    int aheadCount() const;                    // how many hours after the one shown are drawn in the background (the setting; automatic: the model's own number)
    void fillAhead(int count);                 // the hours after the one shown, to be drawn in the background for stepping and loops
    void prefetch(MapHost&);                   // draws the next of them (one at a time, behind the one on view)
    string variantKey() const;
    GfsRender::Variant variantNow(int hour) const;
    string model{"GFS"};
    string param{"500_wnd_ht"};
    string crossFill;                          // another model's chart laid over this one as a translucent fill, "model:chart id" (section 10 of the plan); "" none
    bool fadeFill{false};                      // with a cross fill: this chart's own fill pale so the other reads
    std::vector<string> overlayModels;         // other models whose lines (heights, pressure) are drawn over this one's, for the same valid time
    std::vector<string> overlays;              // lines and barbs ticked onto the chart (ProductPicker)
    string member;                             // one ensemble member instead of the mean
    bool sigma{false};                         // in standard deviations from the normal
    bool maxDay{false};                        // the largest of the fill over the 24 hours ending at the hour shown
    string pinnedRun;                          // "yyyyMMddHH" of a run picked from the list; empty: the newest, or the time bar's
    QWidget * controls(QWidget * parent, const std::function<void()>& changed, bool asBar);
    std::map<QWidget *, std::function<void()>> refreshers;   // each set of the choices on screen (the panel, the bar) and what redraws its boxes
    void refreshControls() { for (const auto& [widget, refresh] : refreshers) { refresh(); } }
    std::map<QWidget *, QWidget *> sharedBoxes;              // in each panel: the box of the chart's choices, hidden while a bar has them
    bool barOnScreen{false};
    string newestRun;                          // the newest run found
    int changeBack{0};                         // hours: the change since the run that much older (0: the plain chart)
    string runChosen;                          // the run asked for (the newest, the time bar's, the one picked); `run` is the one the chart is drawn from (a chart that needs a main run moves it)
    string note;                               // what the chart did with the choice, for the line above the map
    string run;                                // the run found, "yyyyMMddHH"
    QDateTime asOf;
    std::vector<int> hours;                    // the forecast hours the run has
    long shown{0};                             // the valid time on view (seconds), 0: the first hour
    int opacity{90};
    bool busy{false};
    bool finding{false};
    bool barbsByOwner{false};
    string error;
    string source_{"NOAA/NCEP model data"};
    std::shared_ptr<Rendered> current;
    std::map<string, std::shared_ptr<Rendered>> frames;   // the hours drawn so far for the box on view (key -> picture)
    std::vector<std::pair<int, string>> ahead;   // hours (and their runs) still to draw ahead of the one shown
    bool aheadBusy{false};
    int aheadTotal{0};                         // hours asked for in all (for the 'N of M ready' line)
    std::shared_ptr<Rendered> previous;        // the chart before this hour or view, drawn until the new one is in
    GfsRender::Session session;
    // the chart's wind as moving particles (the wind its barbs show, or the first wind ticked onto it), 30 frames a second while on
    bool particlesOn{false};
    WindParticles particles;
    QTimer particleTimer;
    MapHost * particleHost{nullptr};
    MapWidget * gpuMap{nullptr};               // the map whose GPU surface moves them (given the wind of each hour shown)
    const void * gpuWindFrame{nullptr};
    string gpuWindKey;
    std::shared_ptr<Rendered> windShown() const;   // the picture on view, whose wind the particles take
    void stopParticles();
    std::shared_ptr<bool> alive{std::make_shared<bool>(true)};
};

#endif  // MODELCHARTLAYER_H
