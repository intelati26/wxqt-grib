// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef BASEMAPLAYER_H
#define BASEMAPLAYER_H

#include <map>
#include <vector>
#include <QDateTime>
#include <QImage>
#include "mapkit/MapLayer.h"

// A background map under everything else, as web map tiles: USGS The National Map (topographic, imagery, shaded relief, water; United States, public domain) or OpenStreetMap's own
// tiles (the world). Only the tiles of the view are asked for, as it is moved, and they are kept on disk for weeks; OpenStreetMap's tile policy asks for exactly that (no fetching ahead,
// a copy kept, its credit on the map: https://operations.osmfoundation.org/policies/tiles/).
class BasemapLayer : public MapLayer {
public:
    BasemapLayer();
    string id() const override { return "background/tiles"; }
    string path() const override { return "Background map/Topographic, imagery and streets (USGS, OpenStreetMap)"; }
    string tip() const override { return "A map under the other layers: the USGS National Map's topography, imagery, relief or water (United States), or OpenStreetMap (the world). Lower the layer opacity to dim it under radar"; }
    string source() const override { return credit(); }
    string credit() const override;
    bool underCoast() const override { return true; }
    int order() const override { return 1; }
    bool drawsBorders() const override { return current().borders && !tiles.empty(); }   // (with no tile yet, or offline, the map's own lines stay)
    bool working() const override { return fetching > 0 || notStarted > 0; }
    void paint(QPainter&, MapHost&) override;
    QWidget * options(QWidget * parent, const std::function<void()>& changed) override;
    string summary() const override;

    // the Analysis tab's: which map (the order of the list in the options) and choosing one
    int chosen() const { return sourceIndex; }
    void choose(int index, MapHost& host);
    static constexpr int topographic = 0, shadedRelief = 2;

protected:
    void onEnable(MapHost& host) override { host.redraw(); }

private:
    struct Source {
        const char * label;
        const char * folder;    // the disk copies' folder
        const char * url;       // with {z} {x} {y}
        const char * credit;
        int maxZoom;
        int keepDays;           // a disk copy older than this is asked for again (and still used if that fails)
        int atOnce;             // downloads at a time
        bool borders;           // coasts and borders are part of the picture
    };
    static const std::vector<Source>& sources();
    const Source& current() const;
    struct Tile {
        int z, x, y;
    };
    std::vector<Tile> tilesInView(MapHost&) const;
    static string keyOf(int source, const Tile&);
    void request(MapHost&, const Tile&);
    std::map<string, QImage> tiles;
    std::map<string, QDateTime> asked;   // on the way, or failed at that time
    int sourceIndex{0};
    int fetching{0};
    int notStarted{0};
};

// The names of places over the weather: the program's own list of United States cities and towns (no download), the larger ones first and none on top of another, so a zoomed-out map names
// the cities and a close one the towns. White letters edged in black, to read over any color.
class PlaceNamesLayer : public MapLayer {
public:
    PlaceNamesLayer();
    string id() const override { return "background/places"; }
    string path() const override { return "Background map/Place names over the weather (United States)"; }
    string tip() const override { return "City and town names drawn above radar and the other pictures: more of them as the map is zoomed in"; }
    int order() const override { return 39; }   // over the pictures and areas, under the contours and marks
    void paint(QPainter&, MapHost&) override;
    QWidget * options(QWidget * parent, const std::function<void()>& changed) override;

protected:
    void onEnable(MapHost& host) override { host.redraw(); }

private:
    int density{1};   // 0 fewer, 1 normal, 2 more
    int size{0};      // 0 normal, 1 large, 2 larger
};

#endif  // BASEMAPLAYER_H
