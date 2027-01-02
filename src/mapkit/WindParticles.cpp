// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/WindParticles.h"
#include <algorithm>
#include <cmath>
#include <QGuiApplication>
#include <QScreen>

namespace {
    constexpr double pixelsPerMeterSecond = 0.18;   // a frame's step: 10 m/s is 1.8 pixels (54 a second at 30 frames); held to 7 pixels (a jet of 40 m/s and more)
    constexpr double longestStep = 7.0;
    constexpr int pixelsPerPoint = 550;              // how thinly the points are spread: one for every so many pixels of the view
    constexpr int fadeAlpha = 243;                   // each frame keeps this much of the trails (of 255): they fade over about two seconds
}

void WindParticles::seed(Point& p, MapView& view, const Wind& wind) {
    std::uniform_real_distribution<double> x{0.0, static_cast<double>(view.pixelWidth())}, y{0.0, static_cast<double>(view.pixelHeight())};
    std::uniform_int_distribution<int> life{60, 150};
    p.life = life(random);
    p.age = 0;
    for (int tries = 0; tries < 6; tries++) {   // a place with wind (a regional chart leaves most of the world without)
        p.x = x(random);
        p.y = y(random);
        const auto [lat, lon] = view.toLatLon(QPointF{p.x, p.y});
        p.lat = lat;
        p.lon = lon;
        double u = 0.0, v = 0.0;
        if (wind(lon, lat, u, v)) {
            return;
        }
    }
    p.age = p.life;   // none found: tried again next frame
}

void WindParticles::step(MapView& view, const Wind& wind) {
    const int width = view.pixelWidth(), height = view.pixelHeight();
    if (width <= 0 || height <= 0) {
        return;
    }
    const auto state = view.saveState();
    const bool moved = state.zoom != lastView.zoom || state.xPos != lastView.xPos || state.yPos != lastView.yPos || width != lastWidth || height != lastHeight;
    const qreal ratio = qGuiApp && qGuiApp->primaryScreen() ? qGuiApp->primaryScreen()->devicePixelRatio() : 1.0;
    if (moved || trails.isNull()) {   // a pan or zoom: the points stay where they are on the earth, the trails start again
        trails = QImage{static_cast<int>(width * ratio), static_cast<int>(height * ratio), QImage::Format_ARGB32_Premultiplied};
        trails.setDevicePixelRatio(ratio);
        trails.fill(Qt::transparent);
        for (auto& p : points) {
            const auto at = view.toPixels(p.lat, p.lon);
            p.x = at.x();
            p.y = at.y();
        }
        lastView = state;
        lastWidth = width;
        lastHeight = height;
    }
    const size_t wanted = static_cast<size_t>(std::clamp(width * height / pixelsPerPoint, 300, 6000));
    while (points.size() < wanted) {
        Point p;
        seed(p, view, wind);
        std::uniform_int_distribution<int> start{0, std::max(1, p.life - 1)};
        p.age = std::min(p.age, start(random));   // (spread over their lives, or they would all start again together)
        points.push_back(p);
    }
    points.resize(wanted);
    // north up: which way a step north goes on the screen
    const double north = view.toPixels(10.0, 0.0).y() < view.toPixels(0.0, 0.0).y() ? -1.0 : 1.0;
    QPainter painter{&trails};
    painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);   // the old trails fainter
    painter.fillRect(QRectF{0, 0, static_cast<double>(width), static_cast<double>(height)}, QColor{0, 0, 0, fadeAlpha});
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen{QColor{20, 20, 30}, 1.3};
    pen.setCapStyle(Qt::RoundCap);
    for (auto& p : points) {
        double u = 0.0, v = 0.0;
        if (p.age++ >= p.life || p.x < -2 || p.y < -2 || p.x > width + 2 || p.y > height + 2 || !wind(p.lon, p.lat, u, v)) {
            seed(p, view, wind);
            continue;
        }
        const double speed = std::hypot(u, v);
        const QPointF from{p.x, p.y};
        const double scale = speed * pixelsPerMeterSecond > longestStep ? longestStep / speed : pixelsPerMeterSecond;
        p.x += u * scale;
        p.y += north * v * scale;
        const auto [lat, lon] = view.toLatLon(QPointF{p.x, p.y});
        p.lat = lat;
        p.lon = lon;
        QColor color{20, 20, 30, std::clamp(static_cast<int>(110 + speed * 8.0), 110, 255)};   // (calm fainter, 18 m/s and more full)
        pen.setColor(color);
        pen.setWidthF(speed > 25.0 ? 1.9 : 1.5);
        painter.setPen(pen);
        painter.drawLine(from, QPointF{p.x, p.y});
    }
}

void WindParticles::paint(QPainter& painter) const {
    if (trails.isNull()) {
        return;
    }
    painter.save();
    // the corner of the map being painted, in the device's pixels: (0, 0), or a panel's corner when the map is in four
    const QPointF corner = painter.combinedTransform().map(QPointF{-500.0, -250.0}) / painter.device()->devicePixelRatioF();
    painter.resetTransform();
    painter.setOpacity(1.0);
    painter.drawImage(corner, trails);
    painter.restore();
}
