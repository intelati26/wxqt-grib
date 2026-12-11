// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef PROBSEVERELAYER_H
#define PROBSEVERELAYER_H

#include <map>
#include <memory>
#include <vector>
#include "mapkit/MapLayer.h"

// NOAA/CIMSS ProbSevere: each storm MRMS tracks, as an outline coloured by its chance of severe weather in the next hour (ProbSevere 3.0, from 2025: also hail, wind and tornado
// apart). From the MRMS open data bucket, a file every two minutes since October 2020: the newest, or on a map at a time of the past the one at or just before it.
class ProbSevereLayer : public MapLayer {
public:
    ProbSevereLayer();
    string id() const override { return "severe/probsevere"; }
    string path() const override { return "Severe weather/ProbSevere (storms' chance of severe weather)"; }
    string tip() const override;
    string source() const override { return "NOAA/CIMSS ProbSevere (MRMS, NCEP)"; }
    int order() const override { return 47; }
    int refreshSeconds() const override { return 120; }
    void refresh(MapHost&) override;
    void optionChanged(MapHost& host) override { host.redraw(); }
    void paint(QPainter&, MapHost&) override;
    MapHit pick(const QPointF& pixels, MapHost&) const override;
    vector<MapLegendRow> legend() const override;
    QWidget * options(QWidget * parent, const std::function<void()>& changed) override;
    string summary() const override;
    bool followsTime() const override { return true; }
    void setAsOf(const QDateTime& when, MapHost& host) override;
    void showTime(long seconds, MapHost& host) override;

    struct Storm {
        std::vector<QPointF> ring;   // longitude, latitude
        double west{0}, east{0}, south{0}, north{0};
        int probs[4]{-1, -1, -1, -1};   // severe, hail, wind, tornado (percent; -1: not in the file, before ProbSevere 3.0)
        QString details[4];             // for the pointer: its reasons for each chance (before ProbSevere 3.0 the same for all)
    };
    struct Scan {
        QDateTime utc;
        QString version;
        std::vector<Storm> storms;
        bool ok{false};
        string error;
    };

protected:
    void onEnable(MapHost& host) override { refresh(host); }

private:
    bool fromFrames();
    int which{0};      // the chance shown: severe, hail, wind, tornado
    int lowest{10};    // storms under this chance are left off (percent)
    bool labels{true};
    bool loading{false};
    bool again{false};
    int generation{0};
    std::shared_ptr<const Scan> scan;
    QDateTime asOf, wanted;
    std::map<long, std::shared_ptr<const Scan>> frames;
};

#endif  // PROBSEVERELAYER_H
