// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/BasemapLayer.h"
#include <algorithm>
#include <map>
#include <cmath>
#include <numbers>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVBoxLayout>
#include "radar/CitiesExtended.h"
#include "radar/MapView.h"
#include "ui/UiStandards.h"
#include "util/Utility.h"
#include "util/UtilityIO.h"

namespace {
    double tileLon(double x, int z) { return x / std::pow(2.0, z) * 360.0 - 180.0; }
    double tileLat(double y, int z) {
        const double n = std::numbers::pi * (1.0 - 2.0 * y / std::pow(2.0, z));
        return std::atan(std::sinh(n)) * 180.0 / std::numbers::pi;
    }

    QString cacheRoot() {
        return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/basemap";
    }

    // once a session, when the tiles on disk pass 300 MB: the oldest go until they are under it
    void pruneCache() {
        static bool done = false;
        if (done) {
            return;
        }
        done = true;
        std::vector<QFileInfo> files;
        qint64 total = 0;
        QDirIterator walk{cacheRoot(), QDir::Files, QDirIterator::Subdirectories};
        while (walk.hasNext()) {
            walk.next();
            files.push_back(walk.fileInfo());
            total += files.back().size();
        }
        std::sort(files.begin(), files.end(), [] (const QFileInfo& a, const QFileInfo& b) { return a.lastModified() < b.lastModified(); });
        for (size_t i = 0; i < files.size() && total > 300LL * 1024 * 1024; i++) {
            total -= files[i].size();
            QFile::remove(files[i].filePath());
        }
    }

    // a tile from its disk copy while that is young enough, else the network (and kept); an old copy still serves when the network does not
    QImage readTile(const string& url, const QString& file, int keepDays) {
        QByteArray old;
        QFile disk{file};
        if (disk.open(QIODevice::ReadOnly)) {
            old = disk.readAll();
            disk.close();
            if (QFileInfo{file}.lastModified().daysTo(QDateTime::currentDateTime()) < keepDays) {
                if (const auto image = QImage::fromData(old); !image.isNull()) {
                    return image;
                }
            }
        }
        const auto bytes = UtilityIO::downloadAsByteArray(url);
        const auto image = bytes.isEmpty() ? QImage{} : QImage::fromData(bytes);
        if (image.isNull()) {
            return QImage::fromData(old);
        }
        QDir{}.mkpath(QFileInfo{file}.path());
        QSaveFile out{file};
        if (out.open(QIODevice::WriteOnly)) {
            out.write(bytes);
            out.commit();
        }
        return image;
    }
}

const std::vector<BasemapLayer::Source>& BasemapLayer::sources() {
    static const std::vector<Source> all{
        {"USGS topographic", "usgs-topo", "https://basemap.nationalmap.gov/arcgis/rest/services/USGSTopo/MapServer/tile/{z}/{y}/{x}", "USGS The National Map", 16, 30, 6, true},
        {"USGS imagery (aerial and satellite)", "usgs-imagery", "https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer/tile/{z}/{y}/{x}", "USGS The National Map", 16, 30, 6, false},
        {"USGS shaded relief", "usgs-relief", "https://basemap.nationalmap.gov/arcgis/rest/services/USGSShadedReliefOnly/MapServer/tile/{z}/{y}/{x}", "USGS The National Map", 16, 30, 6, false},
        {"USGS rivers and water", "usgs-hydro", "https://basemap.nationalmap.gov/arcgis/rest/services/USGSHydroCached/MapServer/tile/{z}/{y}/{x}", "USGS The National Map", 16, 30, 6, false},
        {"OpenStreetMap", "osm", "https://tile.openstreetmap.org/{z}/{x}/{y}.png", "© OpenStreetMap contributors", 19, 14, 2, true},
    };
    return all;
}

BasemapLayer::BasemapLayer() {
    sourceIndex = std::clamp(Utility::readPrefInt("MM_BASEMAP_SOURCE", 0), 0, static_cast<int>(sources().size()) - 1);
}

const BasemapLayer::Source& BasemapLayer::current() const {
    return sources()[static_cast<size_t>(sourceIndex)];
}

string BasemapLayer::credit() const {
    return current().credit;
}

string BasemapLayer::summary() const {
    return current().label;
}

// the tiles that cover the view, at the zoom whose tile (256 pixels) is about the size of the pixels it covers; coarser when that would be a great many tiles
std::vector<BasemapLayer::Tile> BasemapLayer::tilesInView(MapHost& host) const {
    auto& view = host.view();
    const auto topLeft = view.toLatLon(QPointF{0.0, 0.0});
    const auto bottomRight = view.toLatLon(QPointF{static_cast<double>(view.pixelWidth()), static_cast<double>(view.pixelHeight())});
    const double north = std::min(topLeft.first, 85.0), south = std::max(bottomRight.first, -85.0);
    double west = topLeft.second, east = bottomRight.second;
    if (east - west < 1.0e-6 || east - west > 360.0) {
        west = -180.0;
        east = 180.0;
    }
    const double pixelsPerDegree = view.pixelWidth() / std::max(1.0e-6, east - west);
    int z = std::clamp(static_cast<int>(std::lround(std::log2(pixelsPerDegree * 360.0 / 256.0))), 1, current().maxZoom);
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    const auto range = [&] (int level) {
        const double n = std::pow(2.0, level);
        x0 = std::max(0, static_cast<int>(std::floor((west + 180.0) / 360.0 * n)));
        x1 = std::min(static_cast<int>(n) - 1, static_cast<int>(std::floor((east + 180.0) / 360.0 * n)));
        const auto row = [n] (double lat) {
            const double r = lat * std::numbers::pi / 180.0;
            return static_cast<int>(std::floor((1.0 - std::log(std::tan(r) + 1.0 / std::cos(r)) / std::numbers::pi) / 2.0 * n));
        };
        y0 = std::max(0, row(north));
        y1 = std::min(static_cast<int>(n) - 1, row(south));
    };
    range(z);
    while (z > 1 && (x1 - x0 + 1) * (y1 - y0 + 1) > 64) {
        range(--z);
    }
    std::vector<Tile> out;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            out.push_back({z, x, y});
        }
    }
    return out;
}

string BasemapLayer::keyOf(int source, const Tile& t) {
    return std::to_string(source) + "/" + std::to_string(t.z) + "/" + std::to_string(t.x) + "/" + std::to_string(t.y);
}

void BasemapLayer::request(MapHost& host, const Tile& tile) {
    const auto key = keyOf(sourceIndex, tile);
    asked[key] = QDateTime::currentDateTimeUtc();
    fetching++;
    const auto& source = current();
    auto url = QString{source.url};
    url.replace("{z}", QString::number(tile.z)).replace("{x}", QString::number(tile.x)).replace("{y}", QString::number(tile.y));
    const auto file = cacheRoot() + "/" + source.folder + "/" + QString::number(tile.z) + "/" + QString::number(tile.x) + "/" + QString::number(tile.y) + ".tile";
    auto decoded = std::make_shared<QImage>();
    host.background(
        [url = url.toStdString(), file, keep = source.keepDays, decoded] {
            pruneCache();
            const auto image = readTile(url, file, keep);
            if (!image.isNull()) {
                *decoded = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            }
        },
        [this, key, decoded, &host] {
            fetching--;
            if (!decoded->isNull()) {
                tiles[key] = *decoded;
                asked.erase(key);
            }
            host.redraw();
        });
}

void BasemapLayer::paint(QPainter& painter, MapHost& host) {
    if (!host.viewIsShown()) {
        return;
    }
    const auto wanted = tilesInView(host);
    const auto t = host.view().transform();
    const double px = host.view().unitsPerPixel();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    notStarted = 0;
    for (const auto& tile : wanted) {
        const auto key = keyOf(sourceIndex, tile);
        // the tile itself, else the part of a coarser one already here (the view stays covered while it is zoomed)
        const QImage * image = nullptr;
        QRectF part;
        for (int up = 0; up <= 6 && up < tile.z && image == nullptr; up++) {
            const auto found = tiles.find(keyOf(sourceIndex, {tile.z - up, tile.x >> up, tile.y >> up}));
            if (found != tiles.end()) {
                image = &found->second;
                const double w = static_cast<double>(image->width()) / (1 << up), h = static_cast<double>(image->height()) / (1 << up);
                part = QRectF{(tile.x - ((tile.x >> up) << up)) * w, (tile.y - ((tile.y >> up) << up)) * h, w, h};
            }
        }
        if (image != nullptr) {
            const QRectF to = QRectF{t(tileLat(tile.y, tile.z), tileLon(tile.x, tile.z)), t(tileLat(tile.y + 1, tile.z), tileLon(tile.x + 1, tile.z))}.normalized();
            painter.drawImage(to.adjusted(-0.4 * px, -0.4 * px, 0.4 * px, 0.4 * px), *image, part);   // (a hair over, so that no seams show)
        }
        if (tiles.count(key) > 0) {
            continue;
        }
        const auto before = asked.find(key);
        if (before != asked.end() && before->second.secsTo(QDateTime::currentDateTimeUtc()) < 60) {
            continue;   // on its way, or it failed a moment ago
        }
        if (fetching < current().atOnce) {
            request(host, tile);
        } else {
            notStarted++;   // the redraw of an arriving tile asks for it
        }
    }
    if (tiles.size() > 500) {   // the memory copies of other places go; the disk has them
        std::map<string, QImage> kept;
        for (const auto& tile : wanted) {
            if (const auto found = tiles.find(keyOf(sourceIndex, tile)); found != tiles.end()) {
                kept.insert(*found);
            }
        }
        tiles.swap(kept);
    }
}

void BasemapLayer::choose(int index, MapHost& host) {
    sourceIndex = std::clamp(index, 0, static_cast<int>(sources().size()) - 1);
    Utility::writePrefInt("MM_BASEMAP_SOURCE", sourceIndex);
    host.redraw();
}

QWidget * BasemapLayer::options(QWidget * parent, const std::function<void()>& changed) {
    auto * widget = new QWidget{parent};
    auto * layout = new QVBoxLayout{widget};
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new QLabel{"Map:", widget});
    auto * choose = UiStandards::combo(widget);
    for (const auto& source : sources()) {
        choose->addItem(source.label);
    }
    choose->setCurrentIndex(sourceIndex);
    layout->addWidget(choose);
    QObject::connect(choose, &QComboBox::currentIndexChanged, [this, changed] (int index) {
        sourceIndex = std::clamp(index, 0, static_cast<int>(sources().size()) - 1);
        Utility::writePrefInt("MM_BASEMAP_SOURCE", sourceIndex);
        changed();
    });
    return widget;
}

PlaceNamesLayer::PlaceNamesLayer() {
    density = std::clamp(Utility::readPrefInt("MM_PLACES_DENSITY", 1), 0, 2);
    size = std::clamp(Utility::readPrefInt("MM_PLACES_SIZE", 0), 0, 2);
}

namespace {
    constexpr double nameMargin = 3.0;   // room round the letters for their black edge, pixels

    // a place name as it is drawn, white letters edged in black, made once for each name, size and screen scale
    const QImage& nameImage(const QString& name, const QFont& font, double ratio) {
        static std::map<QString, QImage> made;
        const auto key = name + "|" + QString::number(font.pixelSize()) + (font.bold() ? "b" : "") + "|" + QString::number(ratio);
        if (const auto found = made.find(key); found != made.end()) {
            return found->second;
        }
        if (made.size() > 4000) {   // (the names of many zooms and sizes: start again)
            made.clear();
        }
        const QFontMetricsF metrics{font};
        const QSizeF size{metrics.horizontalAdvance(name) + 2.0 * nameMargin, metrics.ascent() + metrics.descent() + 2.0 * nameMargin};
        QImage image{(size * ratio).toSize() + QSize{1, 1}, QImage::Format_ARGB32_Premultiplied};
        image.setDevicePixelRatio(ratio);
        image.fill(Qt::transparent);
        QPainter p{&image};
        p.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath letters;
        letters.addText(QPointF{nameMargin, nameMargin + metrics.ascent()}, font, name);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen{QColor{0, 0, 0, 225}, 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
        p.drawPath(letters);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor{255, 255, 255});
        p.drawPath(letters);
        p.end();
        return made.emplace(key, std::move(image)).first->second;
    }
}

void PlaceNamesLayer::paint(QPainter& painter, MapHost& host) {
    static std::vector<CityExt> places;   // the list, the most people first
    if (places.empty()) {
        CitiesExtended::create();
        places = CitiesExtended::cities;
        std::stable_sort(places.begin(), places.end(), [] (const CityExt& a, const CityExt& b) { return a.population > b.population; });
    }
    auto& view = host.view();
    const auto t = view.transform();
    const double px = view.unitsPerPixel() * host.markScale();
    const double right = 500.0, bottom = -250.0 + 1000.0 * view.pixelHeight() / std::max(1, view.pixelWidth());
    const int larger = 2 * size;
    const double room = density == 0 ? 26.0 : density == 1 ? 10.0 : 2.0;   // the clear space round a name, pixels
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(px, px);   // screen pixels from here
    const bool onScreen = host.markScale() == 1.0 && !host.deferMarks();   // (an export is drawn larger: there the letters stay outlines)
    const double ratio = painter.device() != nullptr ? painter.device()->devicePixelRatioF() : 1.0;
    std::vector<QRectF> taken;   // the names and dots on the map so far
    int named = 0;
    const int most = density == 0 ? 35 : density == 1 ? 75 : 220;
    for (const auto& place : places) {
        if (named >= most) {
            break;
        }
        const QPointF units = t(place.latitude, place.longitude);
        if (units.x() < -500.0 || units.x() > right || units.y() < -250.0 || units.y() > bottom) {
            continue;
        }
        QFont font = painter.font();
        font.setPixelSize((place.population >= 500000 ? 15 : place.population >= 50000 ? 13 : 11) + larger);
        font.setBold(place.population >= 50000);
        const QString name = QString::fromStdString(place.name);
        const QFontMetricsF metrics{font};
        const QPointF at = units / px;
        // above its dot, else below it (a large city is not lost to a larger neighbor's long name)
        const double wide = metrics.horizontalAdvance(name), tall = metrics.ascent();
        QRectF box;
        bool placed = false;
        for (const double top : {at.y() - tall - 5.0, at.y() + 5.0}) {
            box = QRectF{at.x() - wide / 2.0, top, wide, tall};
            const QRectF kept = box.adjusted(-room, -room / 2.0, room, room / 2.0), dot{at.x() - 3.0, at.y() - 3.0, 6.0, 6.0};
            if (std::none_of(taken.begin(), taken.end(), [&] (const QRectF& other) { return other.intersects(kept) || other.intersects(dot); })) {
                placed = true;
                break;
            }
        }
        if (!placed) {
            continue;
        }
        taken.push_back(box);
        taken.push_back(QRectF{at.x() - 3.0, at.y() - 3.0, 6.0, 6.0});
        named++;
        if (onScreen) {   // the name as a picture made once (outlining the letters of 75 names took most of the map's painting time)
            const auto& image = nameImage(name, font, ratio);
            painter.drawImage(QPointF{box.left() - nameMargin, box.bottom() - metrics.ascent() - nameMargin}, image);
            painter.setPen(QPen{QColor{0, 0, 0}, 1.2});
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(at, 2.4, 2.4);
            continue;
        }
        QPainterPath letters;
        letters.addText(QPointF{box.left(), box.bottom()}, font, name);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen{QColor{0, 0, 0, 225}, 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
        painter.drawPath(letters);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor{255, 255, 255});
        painter.drawPath(letters);
        painter.setPen(QPen{QColor{0, 0, 0}, 1.2});
        painter.drawEllipse(at, 2.4, 2.4);
    }
    painter.restore();
}

QWidget * PlaceNamesLayer::options(QWidget * parent, const std::function<void()>& changed) {
    auto * widget = new QWidget{parent};
    auto * layout = new QVBoxLayout{widget};
    layout->setContentsMargins(0, 0, 0, 0);
    const auto add = [&] (const char * label, const QStringList& items, int& value, const char * pref) {
        layout->addWidget(new QLabel{label, widget});
        auto * combo = UiStandards::combo(widget);
        combo->addItems(items);
        combo->setCurrentIndex(value);
        layout->addWidget(combo);
        QObject::connect(combo, &QComboBox::currentIndexChanged, [&value, pref, changed] (int index) {
            value = index;
            Utility::writePrefInt(pref, index);
            changed();
        });
    };
    add("Names:", {"Fewer", "Normal", "More"}, density, "MM_PLACES_DENSITY");
    add("Text size:", {"Normal", "Large", "Larger"}, size, "MM_PLACES_SIZE");
    return widget;
}
