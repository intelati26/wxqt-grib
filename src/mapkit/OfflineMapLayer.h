// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef OFFLINEMAPLAYER_H
#define OFFLINEMAPLAYER_H

#include <memory>
#include <QImage>
#include "mapkit/MapLayer.h"

class OfflineMapDownload;
class OfflineMapNamesLayer;

// A background map drawn from a file on this computer (OpenStreetMap as a Protomaps PMTiles file), by MapLibre into a picture that is put under the other layers.
// Built only with `qmake6 MAPLIBRE_DIR=<its install folder>` (docs/offline-basemap.md). The file and its label letters are looked for in the folder of the
// setting MM_OFFLINE_MAP_DIR (else <the program's data folder>/basemap): basemap.pmtiles and fonts/. When there is none the layer asks whether to download it;
// its options download, update and remove it.
class OfflineMapLayer : public MapLayer {
public:
    OfflineMapLayer();
    ~OfflineMapLayer() override;
    string id() const override { return "background/offline"; }
    string path() const override { return "Background map/Offline map (OpenStreetMap, from a file on this computer)"; }
    string tip() const override { return "A street and water map drawn from a file on this computer, with no network: towns, main roads and creeks"; }
    string source() const override { return credit(); }
    string credit() const override { return "© OpenStreetMap contributors, Protomaps"; }
    bool underCoast() const override { return true; }
    int order() const override { return 2; }
    void paint(QPainter&, MapHost&) override;
    void paintNames(QPainter&, MapHost&);     // the letters (a second picture of the same map, with the roads and water left out), for the layer that puts them over the weather
    void namesLayer(OfflineMapNamesLayer * layer) { names = layer; }
    string summary() const override;
    bool working() const override;
    QWidget * options(QWidget * parent, const std::function<void()>& changed) override;

protected:
    void onEnable(MapHost& host) override;

private:
    // the part of the world a picture shows, and its size on the screen
    struct View {
        double west{0.0}, east{0.0}, north{0.0}, south{0.0};
        int width{0}, height{0};          // logical pixels
        double ratio{1.0};                // device pixels per logical pixel
        bool sameAs(const View&) const;
    };
    struct Engine;
    void draw(MapHost&);
    void offer(QWidget * over);               // ask, with the size and the room on the disk, then download
    void download();        
    void forget();                        // the map being drawn from was changed or removed: start again with what is there
    std::unique_ptr<OfflineMapDownload> getting;
    MapHost * shownOn{nullptr};           // the map it was last switched on or painted in (which owns the layer)
    QString state;                        // what the download is doing, or why the last one failed
    std::function<void()> optionsShown;   // brings the options on view up to date
    bool offered{false};
    std::unique_ptr<Engine> engine;
    View wanted, drawn, asked;
    QImage picture, namesPicture;
    View namesDrawn;
    OfflineMapNamesLayer * names{nullptr};
    bool namesWanted() const;
    bool blackIsOf(const View& v) const;
    QImage black;                         // the letters on black, kept until the white one of the same view is done
    View blackDrawn;
    int lettersStep{0};                   // 0: the letters on black next, 1: on white
    string problem;                       // why there is no map: no OpenGL, no file ...
    bool queued{false};
    bool busy{false};
    std::shared_ptr<bool> alive{std::make_shared<bool>(true)};
};

// The names of the offline map (towns, rivers) drawn over the weather: the picture of letters is made by the offline map layer, which this one asks to paint it
class OfflineMapNamesLayer : public MapLayer {
public:
    explicit OfflineMapNamesLayer(OfflineMapLayer& owner) : map(owner) { owner.namesLayer(this); }
    string id() const override { return "background/offline-names"; }
    string path() const override { return "Background map/Offline map names, over the weather"; }
    string tip() const override { return "The town and river names of the offline map, drawn above radar and the other pictures (needs the offline map switched on)"; }
    int order() const override { return 39; }
    void paint(QPainter& painter, MapHost& host) override { map.paintNames(painter, host); }

protected:
    void onEnable(MapHost& host) override { host.redraw(); }

private:
    OfflineMapLayer& map;
};

#endif  // OFFLINEMAPLAYER_H
