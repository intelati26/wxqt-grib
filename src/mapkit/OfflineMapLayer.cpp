// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifdef WXQT_MAPLIBRE   // (the whole file: without MapLibre there is no such layer)

#include "mapkit/OfflineMapLayer.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <QComboBox>
#include <QDir>
#include <QGuiApplication>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStorageInfo>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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
    const char * const darkStyle =
#include "mapkit/OfflineMapStyleDark.inc"
    ;

    // the style the map is drawn in: "light" (pale ground, for the analysis maps' black lines) or "dark" (for a dark map or a night screen); MM_OFFLINE_MAP_STYLE
    bool darkChosen() {
        return Utility::readPref("MM_OFFLINE_MAP_STYLE", "light") == "dark";
    }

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

    // the style without its letters (the ground), or with nothing but its letters (on a black or a white background)
    QString styleOf(const QString& whole, bool lettersOnly, bool white) {
        auto style = QJsonDocument::fromJson(whole.toUtf8()).object();
        QJsonArray kept;
        for (const auto& one : style["layers"].toArray()) {
            if ((one.toObject()["type"].toString() == "symbol") == lettersOnly) {
                kept.append(one);
            }
        }
        if (lettersOnly) {   // on a plain ground of its own, which is taken away again afterwards (by comparing the black one with the white one)
            QJsonObject ground{{"id", "plain"}, {"type", "background"}, {"paint", QJsonObject{{"background-color", white ? "#ffffff" : "#000000"}}}};
            kept.prepend(ground);
        }
        style["layers"] = kept;
        return QString::fromUtf8(QJsonDocument{style}.toJson(QJsonDocument::Compact));
    }

    // the picture of the letters alone, from the same view drawn on black and on white: where a pixel is not clear, it is lighter on the white by the clear part
    QImage lettersOver(const QImage& onBlack, const QImage& onWhite) {
        QImage out{onBlack.size(), QImage::Format_ARGB32_Premultiplied};
        if (onWhite.size() != onBlack.size()) {
            out.fill(Qt::transparent);
            return out;
        }
        for (int y = 0; y < out.height(); y++) {
            const auto * b = reinterpret_cast<const QRgb *>(onBlack.constScanLine(y));
            const auto * w = reinterpret_cast<const QRgb *>(onWhite.constScanLine(y));
            auto * o = reinterpret_cast<QRgb *>(out.scanLine(y));
            for (int x = 0; x < out.width(); x++) {
                const int clear = ((qRed(w[x]) - qRed(b[x])) + (qGreen(w[x]) - qGreen(b[x])) + (qBlue(w[x]) - qBlue(b[x]))) / 3;   // 255 where nothing is drawn
                const int alpha = std::clamp(255 - clear, 0, 255);
                o[x] = qRgba(std::min(qRed(b[x]), alpha), std::min(qGreen(b[x]), alpha), std::min(qBlue(b[x]), alpha), alpha);   // (on black, the colour is already alpha times itself)
            }
        }
        return out;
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
    std::unique_ptr<QMapLibre::Map> map;     // the ground: no letters
    std::unique_ptr<QMapLibre::Map> names[2];   // the letters alone, on black and on white (the two give where they are clear)
    double ratio{1.0};
    ~Engine() {
        if (context.isValid()) {
            context.makeCurrent(&surface);
            names[0].reset();
            names[1].reset();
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
    const bool lettersMissing = namesWanted() && (namesPicture.isNull() || !wanted.sameAs(namesDrawn));
    if (!busy && !queued && (picture.isNull() || !wanted.sameAs(drawn) || lettersMissing)) {   // OpenGL work is kept out of the paint event
        queued = true;
        QTimer::singleShot(0, [this, &host, alive = alive] {
            if (*alive) {
                queued = false;
                draw(host);
            }
        });
    }
}

bool OfflineMapLayer::blackIsOf(const View& v) const {
    return !black.isNull() && v.sameAs(blackDrawn);
}

bool OfflineMapLayer::namesWanted() const {
    return names != nullptr && names->enabled();
}

void OfflineMapLayer::paintNames(QPainter& painter, MapHost& host) {
    if (!enabled() || namesPicture.isNull() || !host.viewIsShown()) {
        return;
    }
    const auto t = host.view().transform();
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QRectF{t(namesDrawn.north, namesDrawn.west), t(namesDrawn.south, namesDrawn.east)}.normalized(), namesPicture);
    painter.restore();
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
        engine->names[0].reset();
        engine->names[1].reset();
        engine->map.reset();
        engine->frame.reset();
        engine->ratio = v.ratio;
    }
    if (!engine->frame || engine->frame->size() != device) {
        engine->frame = std::make_unique<QOpenGLFramebufferObject>(device, QOpenGLFramebufferObject::CombinedDepthStencil);
    }
    // one MapLibre for the ground and one for the letters (made at the first need of the letters), each drawn to the same frame in turn
    const auto make = [&] (bool letters, bool white) {
        QMapLibre::Settings settings;
        settings.setMapMode(QMapLibre::Settings::Static);
        settings.setCacheDatabasePath(":memory:");
        auto made = std::make_unique<QMapLibre::Map>(nullptr, settings, size, v.ratio);
        auto * map = made.get();
        auto * e = engine.get();
        QObject::connect(map, &QMapLibre::Map::needsRendering, map, [e, map] {
            e->context.makeCurrent(&e->surface);
            map->render();
        });
        QObject::connect(map, &QMapLibre::Map::staticRenderFinished, map, [this, e, &host, letters, white, alive = alive] (const QString& error) {
            if (!*alive) {
                return;
            }
            if (!error.isEmpty()) {
                busy = false;
                problem = "the offline map could not be drawn: " + error.toStdString();
                host.redraw();
                return;
            }
            e->context.makeCurrent(&e->surface);
            if (letters && !white) {   // on black: the white one of the same view next
                black = e->frame->toImage().convertToFormat(QImage::Format_RGB32);
                blackDrawn = asked;
                busy = false;
                lettersStep = 1;
                draw(host);
                return;
            } else if (letters) {
                if (blackIsOf(asked)) {
                    namesPicture = lettersOver(black, e->frame->toImage().convertToFormat(QImage::Format_RGB32));
                    namesDrawn = asked;
                }
                black = {};
                lettersStep = 0;
                busy = false;
            } else {
                picture = e->frame->toImage();
                drawn = asked;
                busy = false;
                if (namesWanted()) {   // the letters of the same view next
                    draw(host);
                }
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
        auto style = QString::fromUtf8(darkChosen() ? darkStyle : lightStyle);
        // "file://C:/dir" and not file:///C:/dir: this MapLibre keeps the slash before a drive letter and Windows then cannot open the file (path not found: /C:/Users/...)
        style.replace("{{FONTS}}", "file://" + dir + "/fonts");
        style.replace("{{AREA}}", "file://" + file);
        map->setStyleJson(styleOf(style, letters, white));
        return made;
    };
    // which one now: the ground when it is not up to date with the view, else the letters
    const bool groundDue = picture.isNull() || !v.sameAs(drawn);
    const bool letters = !groundDue && namesWanted() && (namesPicture.isNull() || !v.sameAs(namesDrawn));
    if (!groundDue && !letters) {
        return;
    }
    if (lettersStep == 1 && (!letters || black.isNull() || !v.sameAs(blackDrawn))) {   // (the view moved between the two: from the black one again)
        lettersStep = 0;
    }
    const bool white = letters && lettersStep == 1;
    auto& map = !letters ? engine->map : engine->names[white ? 1 : 0];
    if (!map) {
        map = make(letters, white);
    } else {
        map->resize(size, v.ratio);
        map->updateRenderer(size, v.ratio, engine->frame->handle());
    }
    asked = v;
    busy = true;
    map->setCoordinateZoom({latOfMercator((top + bottom) / 2.0), (v.west + v.east) / 2.0}, std::log2(perDegree * 360.0 / 512.0));
    map->startStaticRender();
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
    namesPicture = {};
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
    auto * styleRow = new QHBoxLayout;
    styleRow->addWidget(new QLabel{"Map style:", widget});
    auto * styleBox = new QComboBox{widget};
    styleBox->addItem("Light", "light");
    styleBox->addItem("Dark", "dark");
    styleBox->setCurrentIndex(darkChosen() ? 1 : 0);
    styleBox->setToolTip("Light: a pale ground, for the black lines of the analysis maps. Dark: a dark ground and pale letters, for a dark map or a screen at night");
    styleRow->addWidget(styleBox, 1);
    layout->addLayout(styleRow);
    QObject::connect(styleBox, &QComboBox::currentIndexChanged, widget, [this, styleBox, changed] (int) {
        Utility::writePref("MM_OFFLINE_MAP_STYLE", styleBox->currentData().toString().toStdString());
        forget();   // (the pictures and the renderers made in the other style are dropped: the next drawing makes them anew)
        changed();
    });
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
