// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MRMSOVERLAYLAYERS_H
#define MRMSOVERLAYLAYERS_H

#include <map>
#include <memory>
#include <QPainterPath>
#include <vector>
#include "mapkit/MapLayer.h"
#include "mrms/MrmsOverlays.h"

// The MRMS screen's overlays as master map layers: lightning strikes (by age), the lightning chance as contours, hail swaths, rotation tracks and FLASH flash flood contours. They read the same data as the
// MRMS screen (MrmsOverlays) and go over any other layer.
class MrmsOverlayLayer : public MapLayer {
public:
    enum class Kind { Lightning, Chance, Hail, Rotation, Flash };
    explicit MrmsOverlayLayer(Kind kind);

    string id() const override;
    string path() const override;
    string tip() const override;
    string source() const override { return "NOAA MRMS (NSSL / NCEP)"; }
    int order() const override { return kind == Kind::Lightning ? 48 : kind == Kind::Chance ? 46 : kind == Kind::Flash ? 44 : kind == Kind::Hail ? 24 : 26; }
    int refreshSeconds() const override { return 120; }
    void refresh(MapHost&) override;
    void optionChanged(MapHost& host) override { if (reloadNeeded) { reloadNeeded = false; frames.clear(); refresh(host); } }
    // a map at a time of the past: the archive's scan at or just before the bar's time (the open data bucket keeps them as long as the radar's), not the newest
    bool followsTime() const override { return true; }
    void setAsOf(const QDateTime& when, MapHost& host) override;
    void showTime(long seconds, MapHost& host) override;
    void paint(QPainter&, MapHost&) override;
    vector<MapLegendRow> legend() const override;
    QWidget * options(QWidget * parent, const std::function<void()>& changed) override;
    string summary() const override;

protected:
    void onEnable(MapHost& host) override { refresh(host); }

private:
    struct Loaded;
    void paintSwath(QPainter&, MapHost&);
    void show(const Loaded& loaded);
    bool fromFrames();   // the frame read before for the time wanted, shown (false: none)
    Kind kind;
    int choice{2};   // the period (1 ..): lightning 1-4 (the last minute .. 30 minutes), chance 1-2, hail 1-5, rotation 1-8, FLASH its field
    double from{0.0};   // FLASH: the lowest contour in the units shown (0: the field's first mark)
    bool loading{false};
    bool reloadNeeded{false};
    bool have{false};
    int generation{0};
    bool again{false};       // asked for another time while reading: read again when done
    QDateTime utc;
    QDateTime asOf;          // valid: the map is at a time of the past
    QDateTime wanted;        // valid: the scan at or before this time is wanted (invalid: the newest)
    std::map<long, std::shared_ptr<const Loaded>> frames;   // the scans of the past read so far (a loop goes round them without reading again)
    std::vector<MrmsOverlays::Strike> strikes;
    std::vector<MrmsOverlays::ChanceLine> lines;
    std::vector<MrmsOverlays::ChanceCell> chanceCells;
    QPainterPath chanceBands[4];   // the chance's shaded bands, each block merged once when read: in longitude and Mercator latitude (degrees), so the map's transform places them
    MrmsOverlays::Swath swath;
    MrmsOverlays::Flash flash;
};

#endif  // MRMSOVERLAYLAYERS_H
