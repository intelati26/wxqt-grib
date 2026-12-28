// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef WINTERICELAYER_H
#define WINTERICELAYER_H

#include <map>
#include <memory>
#include <QDateTime>
#include "gfs/WinterIce.h"
#include "mapkit/MapLayer.h"

// Where the National Blend of Models forecasts ice, over the radar (whose own precipitation type is only rain, snow or hail): "/" lines for freezing rain, "\" lines for sleet, for the
// hour nearest the map's time. A forecast, not an observation; the stations' own reports of ice are ringed on the airports layer.
class WinterIceLayer : public MapLayer {
public:
    string id() const override { return "winter/ice"; }
    string path() const override { return "Radar and precipitation/Forecast ice: freezing rain and sleet (NBM)"; }
    string tip() const override;
    string source() const override { return "NOAA/NWS National Blend of Models"; }
    int order() const override { return 22; }
    int refreshSeconds() const override { return 600; }
    void refresh(MapHost&) override;
    bool followsTime() const override { return true; }
    void setAsOf(const QDateTime& when, MapHost& host) override;
    void showTime(long seconds, MapHost& host) override;
    void paint(QPainter&, MapHost&) override;
    MapHit pick(const QPointF&, MapHost&) const override;
    vector<MapLegendRow> legend() const override;
    string summary() const override;
    bool working() const override { return loading; }

protected:
    void onEnable(MapHost& host) override { refresh(host); }

private:
    long wantedHour() const;       // seconds since 1970 of the hour to show
    std::map<long, std::shared_ptr<const WinterIce::Field>> hours;   // the hours read, by valid time
    std::shared_ptr<const WinterIce::Field> shown;
    QDateTime asOf;                // valid: the map is at a time of the past
    long wanted{0};                // the bar's time (0: now)
    bool loading{false};
    bool again{false};
    string error;
};

#endif  // WINTERICELAYER_H
