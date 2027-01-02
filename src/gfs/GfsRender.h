// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GFSRENDER_H
#define GFSRENDER_H

#include <string>
#include <vector>
#include <QByteArray>
#include <QImage>
#include <QString>
#include <QtGlobal>
#include "gfs/CatalogCheck.h"
#include "gfs/GfsChart.h"
#include "gfs/WinterIce.h"
#include "obs/SurfaceStation.h"
#include "sounding/SoundingProfile.h"
#include "tropical/PhaseSpace.h"
#include <functional>

// The app's side of the GFS charts: the network, the GDAL folder, the borders and the user's units, handed to GfsData / GfsChart.
namespace GfsRender {
    // The user's settings that decide what is drawn on a picture besides the chart itself, read once (OptionPrefs::read) so that the options can be worked out from them without the settings
    // file: the marks along the frame (MODEL_TICKS "off", "local" or "all"), the ring of a saved location (MODEL_PLACE_MARK), the mark of the maximum (MODEL_MAX_MARK), the model guidance
    // site's color bands (MAG_COLORS), the wind radii of a storm (HAFS_RADII) and the units
    struct OptionPrefs {
        std::string ticks{"local"};
        bool placeMark{true};
        bool maxMark{false};
        bool magColors{true};
        bool windRadii{true};
        bool fahrenheit{true};
        bool outlineArea{true};   // the settings switch (MODEL_OUTLINE_AREA): the dark line round a regional model's data
        static OptionPrefs read();
    };

    // The handle a model screen holds on the model data cache: the decoded grids and the GRIB records fetched, in a folder shared by every screen and kept between runs of the program (GfsCache:
    // older than 48 hours by default is removed when the program starts)
    class Session {
    public:
        Session();
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;
        QString folder() const;
        // the GRIB file assembled from what has been downloaded for the run and hour ("" if none): a valid GRIB2 file, a subset of the model's own
        QString partialGrib(const std::string& cycleRun, int hour) const;
    private:
        QString path;
    };

    // the bytes the model data cache holds, and remove them all (for the settings)
    // Tidies the shared field cache in the background, a few seconds after the program starts and then every few hours it stays open: what was downloaded more than the number of hours kept
    // ago (48 unless the settings say otherwise) goes, and the oldest go first if the folder is over its size limit. Nothing waits for it; call it once, from the main thread.
    void startCacheCleanup();
    qint64 cacheUsage();
    void clearCache();
    // true when the model's charts are drawn here at all (the model screen then offers the grouped picker instead of a plain list)
    bool drawsModel(const std::string& model);
    // The column of a model over a point for one run and forecast hour ("yyyyMMddHH"), as a sounding: the pressure levels 1000 to 100 mb (those the model has, above the ground) and the surface
    // (pressure, 2 m temperature and dewpoint, 10 m wind). Fields are read like a chart's (byte ranges, a box round the point where the server can cut one). False with the reason when too little came.
    // One field of a model at a place for several hours of one run ("yyyyMMddHH"): hour -> the value (the field's own unit; NaN where the hour is missing). Read over a few degrees round the place.
    std::map<int, double> pointSeries(Session& session, const std::string& model, const std::string& runId, const std::vector<int>& hours, const GfsData::Want& want, double lat, double lon, std::string& error);
    // the same columns over many places of one run and hour, from one reading of the fields (a cross section): `places` are {latitude, longitude}. A column that could not be read is empty.
    bool columns(Session& session, const std::string& model, const std::string& run, int hour, const std::vector<std::pair<double, double>>& places, std::vector<SoundingProfile>& out, std::string& error);
    bool columnProfile(Session& session, const std::string& model, const std::string& run, int hour, double lat, double lon, SoundingProfile& out, std::string& error);
    // The cyclone phase space (Hart 2003: B, -VTL, -VTU) of a storm in a deterministic model's run, hour by hour: the heights of 900 to 300 mb and the sea level pressure are read in a box round the
    // storm, whose centre is followed as the lowest pressure near where it was (`lat`, `lon` is where it is at `validTime`, "yyyyMMddHH" UTC; the run's hours before that are skipped, and the track
    // goes `hoursAhead` on in steps of six). `progress` is called with each point as it is done. False with the reason when no hour could be measured.
    bool phaseTrack(Session& session, const std::string& model, const std::string& run, const std::string& validTime, double lat, double lon, int hoursAhead,
                    std::vector<PhaseSpace::Point>& out, std::string& error, const std::function<void(const PhaseSpace::Point&)>& progress = {}, const std::string& storm = "");
    // true when the chart for this model screen product code ("500_wnd_ht") is drawn here rather than fetched as a picture
    bool handles(const std::string& model, const std::string& param);
    // A chart made from the chart's fill instead of the plain chart: the largest value of it over a list of forecast hours (a 24 hour maximum), or its change since the run
    // hoursBack hours earlier at the same valid time
    struct Variant {
        enum class Kind { None, Max, Change, Difference };
        Kind kind{Kind::None};
        std::vector<int> hours;
        int hoursBack{0};
        // called on the drawing thread with the finished picture, before it is made into PNG bytes: the screen can show it at once (the encode is the slowest step after the drawing)
        std::function<void(const QImage&)> imageReady;
        // with imageReady: no PNG is made (the caller keeps the picture imageReady was given); png() then returns a few bytes that only say it was drawn
        bool imageOnly{false};
        // when set, the milliseconds of each stage are added to it: finding the run, reading the data, render()'s own stages, the PNG (the chart benchmark, WXQT_OPEN=chartbench)
        std::map<std::string, double> * timesOut{nullptr};
        std::string otherRun;     // Difference: that model's run ("yyyyMMddHH") when it is a particular one; "" the run of the nearest time at or before this chart's
        std::string otherModel;   // Difference: this chart (the model drawn) minus the same chart of this model at the same valid time
        bool standardDeviations{false};   // an anomaly chart in standard deviations (GfsChart::withStandardDeviations)
        // the valid time to draw ("yyyyMMddHH", UTC): the forecast hour is then worked out from the run actually used, so models of other runs are compared at the same real time
        std::string validTime;
        int minutes{0};   // a subhourly time of the run, in minutes of lead (the RRFS and HRRR 15 minute files: 195 is 3 h 15 min; `hour` is then the file's hour, the one the minutes fall in); 0: the hour
        std::string poolOnly;   // a pooled chart (ENS-ALL) from one of its ensembles' members only: "IFS-ENS", "GEFS" or "GEPS" (GfsChart::withPoolOnly)
        std::vector<std::string> hideKeys;   // the keys of the chart's layers (GfsChart::Product::layers) left out: a paintball without them, its chance lines worked out from the others
        std::string member;   // one ensemble member instead of the mean (GfsChart::withMember); "" the chart as it is
        // other models whose lines are drawn over this one's, each in a color of its own, for the same valid time: every set of lines of the chart (heights, pressure ...) of each, and no fill unless overlayKeepFill
        std::vector<std::string> overlayModels;
        bool fadeFill{false};                  // with a cross fill: this chart's own fill pale so the other reads (section 10)
        std::string crossModel, crossChart;   // another model's chart whose fill is laid over this one's, translucent, for the same valid time (section 10 of the plan); a time it has no field for leaves the chart as it is, the title saying so
        bool overlayKeepFill{false};   // with them: the first model's fill, barbs and streamlines stay under the lines
        // the chart as a layer for the scrollable map: only the map part of the picture (no header, legend or frame, no coastlines or places), the ground left clear, `width` pixels wide (0: the default);
        // the probe then covers the picture whole
        // the fill's grid and its color scale instead of a picture (the globe draws them itself); the picture is then one pixel
        GfsGrid::Grid * fillOut{nullptr};
        GfsChart::Ramp * rampOut{nullptr};
        GfsGrid::Grid * windUOut{nullptr}, * windVOut{nullptr};   // with fillOut: the wind of the chart (m/s)
        std::vector<GfsChart::ContourOut> * contoursOut{nullptr};   // with fillOut: the chart's line sets
        bool noBarbs{false};      // no barbs in the picture (the layer draws them)
        GfsChart::VectorLines * vectorOut{nullptr};   // no contour lines, numbers or highs / lows in the picture: they are handed over here (the layer draws them)
        bool bare{false};
        int width{0};
        bool legendFit{false};    // the color bar holds only this picture's values (GfsChart::Options::legendFit)
        bool legendRange{false};  // ... or the range legendLow..legendHigh (a loop's)
        double legendLow{0}, legendHigh{0};
        double scale{1.0};        // a picture this many times larger, of the same design (GfsChart::Options::scale)
    };
    // The chart as PNG bytes; empty with the reason in error. cycle is the model screen's run ("12Z", or ""/"latest"); hour is the forecast hour.
    // model is "GFS" or "NBM"
    QByteArray png(Session& session, const std::string& model, const std::string& param, const std::string& sector, const std::string& cycle, int hour, const std::vector<std::string>& overlays, std::string& error, GfsChart::Probe * probe = nullptr, const Variant& variant = {});
    // Charts of different models (or members of one ensemble) for the same valid time ("yyyyMMddHH", UTC), each on its newest run that has it, tiled `columns` wide in one picture, every panel
    // keeping its own title, legend and source line. A panel that cannot be drawn is left blank and named in `error` (the others stand); empty bytes only when no panel could be drawn.
    struct Panel {
        std::string model, param, member;   // member: "m001" ... of an ensemble's member chart, "" the chart as it is
    };
    QByteArray sideBySide(Session& session, const std::vector<Panel>& panels, const std::string& sector, const std::string& validTime, int columns, double scale, std::string& error);
    // A look at a model's source for the settings page: the newest run the server has, and whether that run lists the fields of the model's first chart (no field is downloaded).
    struct SourceCheck {
        std::string model;
        std::string label;
        std::string run;       // "2026101018", empty when none was found
        bool ok{false};
        bool skipped{false};   // a model that needs more than its server (the hurricane model needs a storm)
        std::string detail;
        double seconds{0.0};
    };
    SourceCheck checkSource(Session& session, const std::string& model, bool again = false);   // `again`: the second look right after a bad one (ServerStatus)
    // The model's product catalogue against its newest run's files (CatalogCheck): every field its charts ask for and every record the files list. Blocking, reads indexes only. The result is kept for the next check.
    CatalogCheck::Report checkCatalog(Session& session, const std::string& model);
    // True when the chart cannot be made at the model's first forecast hour (hour 0): the run has no file for that hour (the REFS ensemble products start at hour 1), or the chart
    // is only an accumulation, which hour 0 has none of. The run's index is read, no field is downloaded; a lost connection or a run that is not there is not an answer (false), and
    // the file is only called missing when the next hour's is there. runId is "yyyyMMddHH".
    // the hours (of `hours`) for which the run's index lists every record the chart needs: probed in parallel, an index read once for all the charts; empty when nothing could be told (no connection, no run)
    // Whether the index of the run's hour has the variables and levels the chart is made of, whatever their forecast kind (an accumulation, a maximum): a chart this says no to cannot be drawn at any hour.
    // Blocking. `readable` is set when the hour's index could be asked at all (the answer is only a no when it is).
    bool hasFields(Session& session, const std::string& model, const std::string& param, const std::string& runId, int hour);
    std::vector<int> availableHours(Session& session, const std::string& model, const std::string& param, const std::string& runId, const std::vector<int>& hours, const std::string& storm = "");
    bool firstHourMissing(Session& session, const std::string& model, const std::string& param, const std::string& runId);
    // the newest published run of the model as the screen writes a run ("12Z"); false when none is found (no connection)
    // storm is the HAFS storm ("09l"); it is the "sector" of the HAFS charts, whose grid follows the storm
    // which of the subhourly times (minutes of lead) of a run have the fields of a chart; the quarter hours are in the files of the hour they end (15, 30, 45 and 60 are in the file of hour 1)
    // The temperature, dew point and wind of an analysis (RTMA, URMA, RTMA-RU) at the places of `stations`, for the moment `minutes` of the run: each station's own values are replaced by the analysis' (its
    // observation time is `validSeconds`), and a station off the analysis' grid is dropped. The station plot of a loop: every frame has its own time's values, not only the newest.
    bool analysisReports(Session& session, const std::string& model, const std::string& runId, int minutes, long validSeconds, std::vector<SurfaceStation>& stations, std::string& error);
    std::vector<int> availableMinutes(Session& session, const std::string& model, const std::string& param, const std::string& runId, const std::vector<int>& minutes);
    // the newest analysis of a model that has one every 15 minutes (RTMA-RU), within the last six hours: the run (the hour) and the minutes after it; `back` hours: the run is that many
    // hours before the analysis (for a loop up to it). False: none was found.
    bool newestAnalysis(Session& session, const std::string& model, const std::string& param, int back, std::string& run, int& minutes);
    // The blend's forecast of ice for the hour `valid` (seconds since 1970): from the newest run that began at least an hour before it and has the hour (up to three back). Blocking.
    bool winterIce(long valid, WinterIce::Field& out, std::string& error);
    bool latestCycle(const std::string& model, std::string& cycle, const std::string& storm = "", std::string * date = nullptr);
    // The forecast track of a storm from the hurricane model ("HAFSA" / "HAFSB") in its newest complete run, with the run's name ("12Z"); empty when the model has none for it
    std::vector<GfsChart::TrackPoint> hafsTrack(const std::string& model, const std::string& storm, std::string& cycle);
    // The storms the hurricane model ("HAFSA" or "HAFSB") has files for in its newest cycle, as NHC ids ("09l", "15e"), and that cycle ("12Z"); empty when none
    std::vector<std::string> hafsStorms(const std::string& model, std::string& cycle);

    // The options of a picture that the settings, the area and the request decide (not the data: the borders, the cities and the climate are added by the caller): the marks along the
    // frame, the ring of a saved location, the mark of the maximum, the units, what the request hands back (the fill, the lines, the probe) and the size of the picture. A bare chart (the
    // map layer's) has no frame marks and no ring.
    GfsChart::Options chartOptions(const OptionPrefs& prefs, const std::string& sectorId, double localLat, double localLon, const std::string& localName, const Variant& variant, GfsChart::Probe * probe, GfsChart::Probe * bareProbe);

    // The run at the hour asked for ("06"): the newest run stepped back, a cycle (cycleHours) at a time, to the one that starts then. The newest run itself when it is at that hour.
    GfsData::Run runForCycle(const GfsData::Run& newest, const std::string& wanted, int cycleHours);

    // The forecast hour of a run that is a valid time ("yyyyMMddHH", UTC): `hour`. An analysis (one hour, hour 0) is its own run, so `run` becomes the run of that time. False, with `error`, when the
    // run starts after the valid time or the model makes no forecast for that hour.
    // the same when the newest run is as good as any: a model run every hour or few has no such hour in its newest run now and then (the NBM's are 3 hourly after 36, the short RRFS runs end at 18),
    // so the runs of the 11 hours before it are tried too; `run` and the error are those of the newest when none has it
    bool newestForValidTime(const std::string& model, GfsData::Run& run, const std::string& validTime, int& hour, std::string& error);
    bool hourForValidTime(const std::string& model, GfsData::Run& run, const std::string& validTime, int& hour, std::string& error);
}

#endif  // GFSRENDER_H
