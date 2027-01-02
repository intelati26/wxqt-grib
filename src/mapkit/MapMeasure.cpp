// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/MapMeasure.h"
#include <cmath>
#include <QDateTime>
#include <QFontMetricsF>
#include <QTimeZone>

namespace {
    constexpr double radians = 3.14159265358979323846 / 180.0;
    constexpr double earthKm = 6371.0;
    constexpr double kmPerMile = 1.609344;
    constexpr double kmPerNauticalMile = 1.852;

    QString distance(double km, bool us) {
        const double miles = km / kmPerMile;
        const auto number = [] (double v) { return QString::number(v, 'f', v < 10.0 ? 1 : 0); };
        return us ? number(miles) + " mi (" + number(km) + " km)" : number(km) + " km (" + number(miles) + " mi)";
    }

    QString degrees(double d) {
        return QString{"%1\xC2\xB0"}.arg(static_cast<int>(std::lround(d)) % 360, 3, 10, QChar{'0'});
    }

    void words(QPainter& painter, const QPointF& at, const QString& text, double unit) {
        painter.save();
        painter.translate(at);
        painter.scale(unit, unit);
        QFont font = painter.font();
        font.setPixelSize(13);
        painter.setFont(font);
        const QRectF room = QFontMetricsF{font}.boundingRect(QRectF{0.0, 0.0, 600.0, 200.0}, Qt::AlignLeft, text);
        const QRectF box{14.0, 8.0, room.width() + 12.0, room.height() + 8.0};
        painter.setPen(QPen{QColor{30, 20, 40}, 1.0});
        painter.setBrush(QColor{255, 244, 180, 235});
        painter.drawRoundedRect(box, 4.0, 4.0);
        painter.drawText(box.adjusted(6.0, 4.0, -6.0, -4.0), Qt::AlignLeft, text);
        painter.restore();
    }

    void dot(QPainter& painter, const QPointF& at, double unit) {
        painter.setPen(QPen{QColor{30, 20, 40}, 2.0 * unit});
        painter.setBrush(QColor{255, 214, 0});
        painter.drawEllipse(at, 6.0 * unit, 6.0 * unit);
    }
}

double MapMeasure::kilometers(const Point& from, const Point& to) {
    const double a = std::pow(std::sin((to.lat - from.lat) * radians / 2.0), 2)
        + std::cos(from.lat * radians) * std::cos(to.lat * radians) * std::pow(std::sin((to.lon - from.lon) * radians / 2.0), 2);
    return 2.0 * earthKm * std::asin(std::sqrt(a));
}

double MapMeasure::bearing(const Point& from, const Point& to) {
    const double east = std::sin((to.lon - from.lon) * radians) * std::cos(to.lat * radians);
    const double north = std::cos(from.lat * radians) * std::sin(to.lat * radians) - std::sin(from.lat * radians) * std::cos(to.lat * radians) * std::cos((to.lon - from.lon) * radians);
    const double d = std::atan2(east, north) / radians;
    return d < 0.0 ? d + 360.0 : d;
}

QString MapMeasure::compass(double d) {
    static const char * const names[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    return names[static_cast<int>(std::lround(d / 22.5)) % 16];
}

std::optional<MapMeasure::Motion> MapMeasure::motion(const Point& a, const Point& b) {
    if (a.time == 0 || b.time == 0 || std::abs(b.time - a.time) < 60) {
        return std::nullopt;
    }
    Motion m;
    m.earlier = a.time < b.time ? a : b;
    m.later = a.time < b.time ? b : a;
    const double km = kilometers(m.earlier, m.later);
    if (km < 0.01) {
        return std::nullopt;
    }
    m.kmh = km / (static_cast<double>(m.later.time - m.earlier.time) / 3600.0);
    m.toward = bearing(m.earlier, m.later);
    return m;
}

std::optional<MapMeasure::Arrival> MapMeasure::arrival(const Motion& m, const Point& place) {
    const double km = kilometers(m.later, place);
    const double turn = (bearing(m.later, place) - m.toward) * radians;
    const double along = km * std::cos(turn);
    if (along < 0.0) {
        return std::nullopt;
    }
    return Arrival{m.later.time + std::lround(along / m.kmh * 3600.0), std::abs(km * std::sin(turn))};
}

QString MapMeasure::describe(const Point& from, const Point& to, bool us) {
    const auto moving = motion(from, to);
    const double toward = moving ? moving->toward : bearing(from, to);
    QString text = distance(kilometers(from, to), us) + ", " + degrees(toward) + " (" + compass(toward) + ")";
    if (moving) {
        const double mph = moving->kmh / kmPerMile, knots = moving->kmh / kmPerNauticalMile;
        text += QString{"\nmoving %1 at %2 (%3 kt), over %4 min"}
                    .arg(compass(toward))
                    .arg(us ? QString::number(mph, 'f', 0) + " mph" : QString::number(moving->kmh, 'f', 0) + " km/h")
                    .arg(knots, 0, 'f', 0)
                    .arg((moving->later.time - moving->earlier.time) / 60);
    }
    return text;
}

QString MapMeasure::describeArrival(const Motion& m, const Point& place, bool us) {
    const auto when = arrival(m, place);
    if (!when) {
        return "behind it: already past";
    }
    return "arrives " + QDateTime::fromSecsSinceEpoch(when->time, QTimeZone::utc()).toString("ddd HH:mm'Z'") + ", " + distance(when->offTrackKm, us) + " off the track";
}

MapMeasure::Point MapMeasure::destination(const Point& from, double d, double km) {
    const double angle = km / earthKm, way = d * radians, lat = from.lat * radians;
    const double toLat = std::asin(std::sin(lat) * std::cos(angle) + std::cos(lat) * std::sin(angle) * std::cos(way));
    const double east = std::atan2(std::sin(way) * std::sin(angle) * std::cos(lat), std::cos(angle) - std::sin(lat) * std::sin(toLat));
    return {toLat / radians, from.lon + east / radians};
}

const std::vector<int>& MapMeasure::ringRadii(bool us) {
    static const std::vector<int> miles{25, 50, 100, 150}, metric{50, 100, 150, 250};
    return us ? miles : metric;
}

void MapMeasure::drawRings(QPainter& painter, const std::function<QPointF(double, double)>& toMap, const Point& center, bool us, double unit) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    dot(painter, toMap(center.lat, center.lon), unit * 0.6);
    double written = 1.0e12;   // where the last radius was written: one too near it is left out
    for (const int radius : ringRadii(us)) {
        const double km = us ? radius * kmPerMile : radius;
        QPolygonF ring;
        for (int d = 0; d <= 360; d += 5) {
            const auto p = destination(center, d, km);
            ring << toMap(p.lat, p.lon);
        }
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen{QColor{255, 214, 0, 200}, 1.4 * unit});
        painter.drawPolyline(ring);
        if (std::abs(written - ring.front().y()) < 12.0 * unit) {
            continue;
        }
        written = ring.front().y();
        painter.save();
        painter.translate(ring.front());   // the north side
        painter.scale(unit, unit);
        QFont font = painter.font();
        font.setPixelSize(11);
        painter.setFont(font);
        painter.setPen(QColor{255, 232, 120});
        painter.drawText(QPointF{3.0, -3.0}, QString::number(radius) + (us ? " mi" : " km"));
        painter.restore();
    }
    painter.restore();
}

MapMeasure::ScaleBar MapMeasure::scaleBar(double kmPerPixel, double room, bool us) {
    const double per = us ? kmPerPixel / kmPerMile : kmPerPixel;
    const double longest = per * room;
    if (!(longest > 0.0)) {
        return {};
    }
    const double decade = std::pow(10.0, std::floor(std::log10(longest)));
    const double length = (longest >= 5.0 * decade ? 5.0 : longest >= 2.0 * decade ? 2.0 : 1.0) * decade;
    return {length / per, QString::number(length, 'g', 6) + (us ? " mi" : " km")};
}

void MapMeasure::drawOnMap(QPainter& painter, const std::function<QPointF(double, double)>& toMap, const Point& from, const std::optional<Point>& to, const std::optional<Point>& place, bool us,
                           double unit) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPointF start = toMap(from.lat, from.lon);
    if (!to) {
        dot(painter, start, unit);
        painter.restore();
        return;
    }
    const QPointF end = toMap(to->lat, to->lon);
    painter.setPen(QPen{QColor{30, 20, 40}, 5.0 * unit, Qt::SolidLine, Qt::RoundCap});
    painter.drawLine(start, end);
    painter.setPen(QPen{QColor{255, 214, 0}, 2.0 * unit, Qt::SolidLine, Qt::RoundCap});
    painter.drawLine(start, end);
    dot(painter, start, unit);
    dot(painter, end, unit);
    words(painter, end, describe(from, *to, us), unit);
    if (place) {
        if (const auto moving = motion(from, *to)) {
            const QPointF at = toMap(place->lat, place->lon);
            dot(painter, at, unit);
            words(painter, at, describeArrival(*moving, *place, us), unit);
        }
    }
    painter.restore();
}
