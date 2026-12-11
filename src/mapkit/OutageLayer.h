// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef OUTAGELAYER_H
#define OUTAGELAYER_H

#include <memory>
#include <vector>
#include <QPainterPath>
#include "mapkit/MapLayer.h"
#include "outages/CountyShapes.h"
#include "outages/OdinOutages.h"
#include "outages/UtilityCounties.h"

// Power outages reported to ODIN (the Department of Energy's Outage Data Initiative Nationwide, odin.ornl.gov): each county shaded by the
// customers out there, the number on it when the view is close enough, and under the pointer the utilities that make it up. Only the utilities
// that report to ODIN are counted, so under the outages the coverage is drawn too (EIA-861's utilities of each county against ODIN's list): a
// grey hatch where no utility serving the county reports, a faint tint where only some do; clear and unhatched is "none of its utilities
// report an outage".
class OutageLayer : public MapLayer {
public:
    OutageLayer();
    string id() const override { return "power/odin"; }
    string path() const override { return "Power/Outages reported to ODIN (customers out by county)"; }
    string tip() const override;
    string source() const override { return "ODIN (US DOE / Oak Ridge National Laboratory), the reporting utilities"; }
    int order() const override { return 30; }   // (an area: under the warnings' outlines, the lines and the marks)
    int refreshSeconds() const override { return 600; }
    void refresh(MapHost&) override;
    void optionChanged(MapHost& host) override { host.redraw(); }
    void paint(QPainter&, MapHost&) override;
    MapHit pick(const QPointF& pixels, MapHost&) const override;
    vector<MapLegendRow> legend() const override;
    QWidget * options(QWidget * parent, const std::function<void()>& changed) override;
    string summary() const override;
    bool working() const override { return loading && snapshot == nullptr; }

    struct Area {
        std::string fips;
        QPainterPath path;             // longitude, Mercator latitude (MapView::mercator)
        double west{0}, east{0}, south{0}, north{0};
        double labelLat{0}, labelLon{0};
        const OdinOutages::County * out{};      // its outages (null: none reported)
        UtilityCounties::Coverage coverage;
    };
    struct Loaded {
        std::shared_ptr<const OdinOutages::Snapshot> snapshot;
        std::shared_ptr<const CountyShapes::Set> counties;
        std::vector<Area> areas;               // every county
        std::vector<const Area *> shaded;      // those with customers out, the fewest first
        QPainterPath none, some;               // the counties no utility of which reports, those only some of which do
        int counts[4]{};                       // counties by UtilityCounties::Level
    };

protected:
    void onEnable(MapHost& host) override { refresh(host); }

private:
    bool labels{true};
    bool coverageShown{true};
    int lowest{1};       // counties with fewer customers out are left clear
    bool loading{false};
    std::shared_ptr<const OdinOutages::Snapshot> snapshot;
    std::shared_ptr<const Loaded> loaded;
};

#endif  // OUTAGELAYER_H
