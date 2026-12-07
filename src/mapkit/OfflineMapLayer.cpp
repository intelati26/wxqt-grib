// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifdef WXQT_MAPLIBRE   // (the whole file: without MapLibre there is no such layer)

#include "mapkit/OfflineMapLayer.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <QDir>
#include <QGuiApplication>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStorageInfo>
#include <QVBoxLayout>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QMapLibre/Map>
#include <QMapLibre/Settings>
#include "mapkit/OfflineMapDownload.h"
#include "radar/MapView.h"
#include "ui/UiStandards.h"
#include "util/Utility.h"

namespace {
    const char * const lightStyle =
#include "mapkit/OfflineMapStyle.inc"
    ;

    QString folder() {
        const auto chosen = QString::fromStdString(Utility::readPref("MM_OFFLINE_MAP_DIR", ""));
        return chosen.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/basemap" : chosen;
    }

    QString mapFile() {
        return folder() + "/basemap.pmtiles";
    }

    // the lower 48 through zoom 11; the settings are for trying a small area
    QString area() {
        return QString::fromStdString(Utility::readPref("MM_OFFLINE_MAP_BBOX", "-125,24,-66.5,49.5"));
    }

    double latOfMercator(double y) {   // MapView::mercator() the other way
        return (std::atan(std::exp(y * std::numbers::pi / 180.0)) - std::numbers::pi / 4.0) * 360.0 / std::numbers::pi;
    }
}

// OpenGL and MapLibre: made at the first drawing. The map is declared after the context, so that it goes first.
struct OfflineMapLayer::Engine {
    QOffscreenSurface surface;
    QOpenGLContext context;
    std::unique_ptr<QOpenGLFramebufferObject> frame;
    std::unique_ptr<QMapLibre::Map> map;
    double ratio{1.0};
    ~Engine() {
        if (context.isValid()) {
            context.makeCurrent(&surface);
            map.reset();
            frame.reset();
            context.doneCurrent();
        }
    }
};

OfflineMapLayer::OfflineMapLayer() = default;

OfflineMapLayer::~OfflineMapLayer() {
    *alive = false;
}

bool OfflineMapLayer::View::sameAs(const View& o) const {
    const double fine = std::abs(east - west) / std::max(1, width) / 2.0;   // half a pixel
    return width == o.width && height == o.height && ratio == o.ratio && std::abs(west - o.west) < fine && std::abs(east - o.east) < fine &&
           std::abs(north - o.north) < fine && std::abs(south - o.south) < fine;
}

void OfflineMapLayer::paint(QPainter& painter, MapHost& host) {
    shownOn = &host;
    if (!host.viewIsShown() || !problem.empty() || !QFileInfo::exists(mapFile())) {
        return;
    }
    auto& view = host.view();
    View now;
    now.width = view.pixelWidth();
    now.height = view.pixelHeight();
    now.ratio = host.hostWindow()->devicePixelRatioF();
    const auto topLeft = view.toLatLonRaw(QPointF{0.0, 0.0});
    const auto bottomRight = view.toLatLonRaw(QPointF{static_cast<double>(now.width), static_cast<double>(now.height)});
    now.north = std::min(topLeft.first, 85.0);
    now.west = topLeft.second;
    now.south = std::max(bottomRight.first, -85.0);
    now.east = bottomRight.second;
    if (!picture.isNull()) {   // (while the view moves, the last picture where its ground now is)
        const auto t = view.transform();
        painter.save();
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(QRectF{t(drawn.north, drawn.west), t(drawn.south, drawn.east)}.normalized(), picture);
        painter.restore();
    }
    wanted = now;
    if (!busy && !queued && (picture.isNull() || !wanted.sameAs(drawn))) {   // OpenGL work is kept out of the paint event
        queued = true;
        QTimer::singleShot(0, [this, &host, alive = alive] {
            if (*alive) {
                queued = false;
                draw(host);
            }
        });
    }
}

void OfflineMapLayer::draw(MapHost& host) {
    const View v = wanted;
    if (busy || v.width < 2 || v.height < 2 || v.east <= v.west || v.north <= v.south) {
        return;
    }
    const auto dir = folder();
    const auto file = dir + "/basemap.pmtiles";
    if (!QFileInfo::exists(file)) {
        problem = "no map file at " + file.toStdString();
        host.redraw();
        return;
    }
    if (!engine) {
        auto made = std::make_unique<Engine>();
        made->surface.create();
        if (!made->context.create() || !made->context.makeCurrent(&made->surface)) {
            problem = "this computer gives no OpenGL, which the offline map needs";
            host.redraw();
            return;
        }
        engine = std::move(made);
    }
    if (!engine->context.makeCurrent(&engine->surface)) {
        problem = "OpenGL was lost";
        return;
    }
    // MapLibre counts the world as 512 * 2^zoom pixels across. The picture is asked for with its scale (the same both ways) taken from the longitudes, and as
    // tall as the latitudes of the view need at that scale: put back on the view by its corners, it lines up whatever the map's own two scales are
    const double perDegree = v.width / (v.east - v.west);
    const double top = MapView::mercator(v.north), bottom = MapView::mercator(v.south);
    const QSize size{v.width, std::clamp(static_cast<int>(std::lround((top - bottom) * perDegree)), 2, 8192)};
    const QSize device = size * v.ratio;
    const bool fresh = !engine->map || engine->ratio != v.ratio;
    if (fresh) {
        engine->map.reset();
        engine->frame.reset();
    }
    if (!engine->frame || engine->frame->size() != device) {
        engine->frame = std::make_unique<QOpenGLFramebufferObject>(device, QOpenGLFramebufferObject::CombinedDepthStencil);
    }
    if (fresh) {
        QMapLibre::Settings settings;
        settings.setMapMode(QMapLibre::Settings::Static);
        settings.setCacheDatabasePath(":memory:");
        engine->ratio = v.ratio;
        engine->map = std::make_unique<QMapLibre::Map>(nullptr, settings, size, v.ratio);
        auto * map = engine->map.get();
        auto * e = engine.get();
        QObject::connect(map, &QMapLibre::Map::needsRendering, map, [e] {
            e->context.makeCurrent(&e->surface);
            e->map->render();
        });
        QObject::connect(map, &QMapLibre::Map::staticRenderFinished, map, [this, e, &host, alive = alive] (const QString& error) {
            if (!*alive) {
                return;
            }
            busy = false;
            if (!error.isEmpty()) {
                problem = "the offline map could not be drawn: " + error.toStdString();
            } else {
                e->context.makeCurrent(&e->surface);
                picture = e->frame->toImage();
                drawn = asked;
            }
            host.redraw();   // (a view that has moved on meanwhile is asked for by the painting)
        });
        QObject::connect(map, &QMapLibre::Map::mapLoadingFailed, map, [this, &host, alive = alive] (QMapLibre::Map::MapLoadingFailure, const QString& why) {
            if (*alive) {
                busy = false;
                problem = "the offline map could not be read: " + why.toStdString();
                host.redraw();
            }
        });
        map->createRenderer(nullptr);
        map->updateRenderer(size, v.ratio, engine->frame->handle());
        auto style = QString::fromUtf8(lightStyle);
        // "file://C:/dir" and not file:///C:/dir: this MapLibre keeps the slash before a drive letter and Windows then cannot open the file (path not found: /C:/Users/...)
        style.replace("{{FONTS}}", "file://" + dir + "/fonts");
        style.replace("{{AREA}}", "file://" + file);
        map->setStyleJson(style);
    } else {
        engine->map->resize(size, v.ratio);
        engine->map->updateRenderer(size, v.ratio, engine->frame->handle());
    }
    asked = v;
    busy = true;
    engine->map->setCoordinateZoom({latOfMercator((top + bottom) / 2.0), (v.west + v.east) / 2.0}, std::log2(perDegree * 360.0 / 512.0));
    engine->map->startStaticRender();
}

bool OfflineMapLayer::working() const {
    return enabled() && problem.empty() && (busy || queued);
}

string OfflineMapLayer::summary() const {
    if (getting && !state.isEmpty()) {
        return "offline map: " + state.toStdString();
    }
    if (!problem.empty()) {
        return problem;
    }
    return QFileInfo::exists(mapFile()) ? "drawn from " + mapFile().toStdString() : "no offline map yet: its options on the Layers tab download it";
}

void OfflineMapLayer::onEnable(MapHost& host) {
    shownOn = &host;
    if (!getting) {
        forget();
    }
    host.redraw();
    if (QFileInfo::exists(mapFile()) || getting) {
        return;
    }
    if (qEnvironmentVariableIsSet("WXQT_OFFLINE_FETCH")) {   // (development: download without asking)
        download();
    } else if (!offered && QGuiApplication::platformName() != "offscreen") {
        offered = true;
        QTimer::singleShot(0, [this, &host, alive = alive] {
            if (*alive) {
                offer(shownOn->hostWindow());
            }
        });
    }
}

void OfflineMapLayer::offer(QWidget * over) {
    if (getting) {
        return;
    }
    QString why;
    if (!OfflineMapDownload::possible(&why)) {
        QMessageBox::information(over, "Offline map", why);
        return;
    }
    QDir{}.mkpath(folder());
    const auto free = QStorageInfo{folder()}.bytesAvailable();
    if (free < OfflineMapDownload::spaceNeeded()) {
        QMessageBox::warning(over, "Offline map",
                             QString{"Not enough room: %1 GB free where the map goes (%2), 1.5 GB is wanted."}.arg(static_cast<double>(free) / 1.0e9, 0, 'f', 1).arg(folder()));
        return;
    }
    const auto answer = QMessageBox::question(
        over, "Offline map",
        QString{"Download the offline map of the lower 48 states?\n\nAbout 850 MB, kept in %1 (%2 GB free). It is cut from the newest Protomaps build of OpenStreetMap "
                "with the go-pmtiles tool, fetched from GitHub and removed afterwards. It then works with no network."}
            .arg(folder())
            .arg(static_cast<double>(free) / 1.0e9, 0, 'f', 0),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer == QMessageBox::Yes) {
        download();
    }
}

void OfflineMapLayer::download() {
    const auto say = [] (const QString& text) {
        if (qEnvironmentVariableIsSet("WXQT_OFFLINE_FETCH")) {
            qInfo("offline map: %s", qPrintable(text));
        }
    };
    state = "starting...";
    getting = std::make_unique<OfflineMapDownload>(
        folder(), area(), std::clamp(Utility::readPrefInt("MM_OFFLINE_MAP_MAXZOOM", 11), 0, 15),
        [this, say] (const QString& text) {
            const bool news = text != state;
            state = text;
            if (news) {
                say(text);
                if (optionsShown) {
                    optionsShown();
                }
                if (shownOn != nullptr) {
                    shownOn->status("offline map: " + text.toStdString());
                }
            }
        },
        [this, say, alive = alive] (const QString& why) {
            say(why.isEmpty() ? "done" : why);
            state = why;
            if (shownOn != nullptr) {
                shownOn->status(why.isEmpty() ? "offline map: downloaded" : "offline map: " + why.toStdString());
            }
            QTimer::singleShot(0, [this, alive] {   // (not from inside the download's own call)
                if (*alive) {
                    getting.reset();
                    forget();
                    if (optionsShown) {
                        optionsShown();
                    }
                    if (shownOn != nullptr) {
                        shownOn->redraw();
                    }
                }
            });
        });
    getting->beforeInstall = [this] { engine.reset(); busy = false; };
    getting->start();
    if (optionsShown) {
        optionsShown();
    }
}

void OfflineMapLayer::forget() {
    engine.reset();
    picture = {};
    problem.clear();
    busy = false;
}

QWidget * OfflineMapLayer::options(QWidget * parent, const std::function<void()>& changed) {
    auto * widget = new QWidget{parent};
    auto * layout = new QVBoxLayout{widget};
    layout->setContentsMargins(0, 0, 0, 0);
    auto * text = new QLabel{widget};
    text->setWordWrap(true);
    UiStandards::muted(text);
    auto * get = new QPushButton{widget};
    auto * drop = new QPushButton{widget};
    layout->addWidget(text);
    layout->addWidget(get);
    layout->addWidget(drop);
    const auto show = [this, text = QPointer{text}, get = QPointer{get}, drop = QPointer{drop}] {
        if (!text || !get || !drop) {
            return;
        }
        const QFileInfo file{mapFile()};
        QString now = file.exists() ? QString{"Map of %1: %2 MB, in %3"}.arg(file.lastModified().toString("d MMM yyyy")).arg(static_cast<double>(file.size()) / 1.0e6, 0, 'f', file.size() < 10000000 ? 1 : 0).arg(folder())
                                    : QString{"No map yet. It is about 850 MB."};
        if (!state.isEmpty()) {
            now += "\n" + state;
        }
        text->setText(now);
        get->setText(getting ? "Cancel the download" : file.exists() ? "Download a newer one..." : "Download...");
        drop->setText("Remove the map");
        drop->setVisible(file.exists() && !getting);
    };
    optionsShown = show;
    show();
    QObject::connect(get, &QPushButton::clicked, widget, [this, widget, changed] {
        if (getting) {
            getting.reset();   // (cancels, and removes what was made so far)
            state = "cancelled";
        } else {
            offer(widget);
        }
        if (optionsShown) {
            optionsShown();
        }
        changed();
    });
    QObject::connect(drop, &QPushButton::clicked, widget, [this, widget, changed] {
        if (QMessageBox::question(widget, "Offline map", "Remove the offline map (" + folder() + ")?", QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
            forget();
            QFile::remove(mapFile());
            QDir{folder() + "/fonts"}.removeRecursively();
            state.clear();
            if (optionsShown) {
                optionsShown();
            }
            changed();
        }
    });
    return widget;
}

#endif  // WXQT_MAPLIBRE
