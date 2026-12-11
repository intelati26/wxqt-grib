// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/StationPlot.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <QBuffer>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

namespace {
    constexpr double pi = 3.14159265358979323846;
    constexpr double knotsPerMeterSecond = 1.943844;

    struct Wind {
        double from{0};   // degrees
        double knots{0};
        bool known{false};
    };

    // a wind barb from (x, y): the staff toward where the wind comes from, the feathers on its clockwise side (the northern hemisphere): 50 kt a
    // pennant, 10 a line, 5 half a line; a calm wind nothing (the caller rings it)
    struct Barb {
        std::vector<QLineF> lines;
        std::vector<QPolygonF> pennants;
        QRectF bounds;
    };

    Barb barb(double x, double y, const Wind& wind, double staff) {
        Barb out;
        out.bounds = QRectF{x, y, 0, 0};
        if (!wind.known || wind.knots < 2.5) {
            return out;
        }
        const double a = wind.from * pi / 180.0;
        const double ux = std::sin(a), uy = -std::cos(a);
        const double px = -uy, py = ux;
        const double ex = x + ux * staff, ey = y + uy * staff;
        out.lines.emplace_back(x, y, ex, ey);
        const double feather = 0.45 * staff, step = 0.17 * staff;
        int kt = 5 * static_cast<int>(std::lround(wind.knots / 5.0));
        double at = 0.0;
        while (kt >= 50) {
            const double bx = ex - ux * at, by = ey - uy * at;
            out.pennants.push_back(QPolygonF{{QPointF{bx, by}, QPointF{bx + px * feather + ux * step * 0.2, by + py * feather + uy * step * 0.2}, QPointF{bx - ux * step * 1.4, by - uy * step * 1.4}}});
            at += step * 1.6;
            kt -= 50;
        }
        while (kt >= 10) {
            const double bx = ex - ux * at, by = ey - uy * at;
            out.lines.emplace_back(bx, by, bx + px * feather + ux * feather * 0.35, by + py * feather + uy * feather * 0.35);
            at += step;
            kt -= 10;
        }
        if (kt >= 5) {
            if (at == 0.0) {
                at = step;   // a lone half line sits a little in from the end
            }
            const double bx = ex - ux * at, by = ey - uy * at;
            out.lines.emplace_back(bx, by, bx + px * feather * 0.5 + ux * feather * 0.18, by + py * feather * 0.5 + uy * feather * 0.18);
        }
        for (const auto& line : out.lines) {
            out.bounds = out.bounds.united(QRectF{line.p1(), line.p2()}.normalized());
        }
        for (const auto& pennant : out.pennants) {
            out.bounds = out.bounds.united(pennant.boundingRect());
        }
        return out;
    }

    void paintBarb(QPainter& painter, const Barb& b, const QColor& ink, double width) {
        painter.setPen(QPen{ink, width, Qt::SolidLine, Qt::RoundCap});
        for (const auto& line : b.lines) {
            painter.drawLine(line);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        for (const auto& pennant : b.pennants) {
            painter.drawPolygon(pennant);
        }
    }

    QRectF grown(const QRectF& r, double by) {
        return r.adjusted(-by, -by, by, by);
    }

    struct Candidate {
        const SurfaceStation * station{};
        QPointF at;
        QString top, bottom;
        Wind wind;
    };

    struct Placed {
        Candidate c;
        QRectF plate;
        Barb barb;
        std::vector<QRectF> keepOut;   // the plate and the barb with the gap around them
    };
}

int StationPlot::draw(QImage& image, const GfsChart::Probe& probe, const std::vector<SurfaceStation>& stations, const Options& options) {
    if (image.isNull() || !probe.valid() || probe.polar != 0) {
        return 0;
    }
    const double W = image.width(), H = image.height();
    const double kx = W / probe.imageWidth, ky = H / probe.imageHeight;
    const QRectF area{probe.areaLeft * kx, probe.areaTop * ky, probe.areaWidth * kx, probe.areaHeight * ky};
    const double t = std::max(5.0, options.textPx);
    const double staff = 1.333 * t, gap = 0.22 * t, pad = std::max(1.0, 0.15 * t), lineGap = std::max(1.0, 0.15 * t);
    const double side0 = 0.3 * t, dot = std::max(1.2, 0.18 * t), ring = 0.39 * t, ink = std::max(1.0, 0.11 * t);
    const auto toPixel = [&] (double lon, double lat, QPointF& p) {
        double fx = 0, fy = 0;
        if (!probe.place(lon, lat, fx, fy)) {
            return false;
        }
        p = QPointF{fx * W, fy * H};
        return area.contains(p);
    };
    QFont font;
    font.setPixelSize(static_cast<int>(std::lround(t)));
    font.setWeight(QFont::DemiBold);
    const QFontMetricsF metrics{font};
    const QRectF digits = metrics.tightBoundingRect("0123456789");
    const double digitH = digits.height();
    const auto degrees = [&] (double c) { return QString::number(std::lround(options.fahrenheit ? c * 9.0 / 5.0 + 32.0 : c)); };

    // the reports that can be drawn: an airport inside the map with a temperature and a dew point, near enough the chart's time
    std::vector<Candidate> all;
    for (const auto& s : stations) {
        if (!s.airport || !SurfaceStation::has(s.temperature) || !SurfaceStation::has(s.dewPoint)) {
            continue;
        }
        if (options.validTime > 0 && std::labs(s.seconds - options.validTime) > options.toleranceSeconds) {
            continue;
        }
        Candidate c;
        if (!toPixel(s.lon, s.lat, c.at)) {
            continue;
        }
        c.station = &s;
        c.top = degrees(s.temperature);
        c.bottom = degrees(s.dewPoint);
        if (SurfaceStation::has(s.windSpeed) && (SurfaceStation::has(s.windDirection) || s.windSpeed < 2.5)) {
            c.wind = Wind{SurfaceStation::has(s.windDirection) ? s.windDirection : 0.0, s.windSpeed, true};
        }
        all.push_back(std::move(c));
    }
    // one to a small cell (the busiest airport of it, then the one nearest its middle), the coldest and the warmest always
    const double cell = 4.0 * t;
    std::map<std::pair<int, int>, std::pair<std::pair<int, double>, size_t>> best;
    for (size_t i = 0; i < all.size(); i++) {
        const int cx = static_cast<int>((all[i].at.x() - area.left()) / cell), cy = static_cast<int>((all[i].at.y() - area.top()) / cell);
        const double off = std::hypot(all[i].at.x() - (area.left() + (cx + 0.5) * cell), all[i].at.y() - (area.top() + (cy + 0.5) * cell));
        const std::pair<int, double> key{all[i].station->rank, off};
        const auto found = best.find({cx, cy});
        if (found == best.end() || key < found->second.first) {
            best[{cx, cy}] = {key, i};
        }
    }
    std::vector<size_t> order;
    for (const auto& [where, chosen] : best) {
        order.push_back(chosen.second);
    }
    size_t coldest = all.size(), warmest = all.size();
    for (size_t i = 0; i < all.size(); i++) {
        if (coldest == all.size() || all[i].station->temperature < all[coldest].station->temperature) {
            coldest = i;
        }
        if (warmest == all.size() || all[i].station->temperature > all[warmest].station->temperature) {
            warmest = i;
        }
    }
    for (const size_t extreme : {coldest, warmest}) {
        if (extreme < all.size() && std::find(order.begin(), order.end(), extreme) == order.end()) {
            order.push_back(extreme);
        }
    }
    std::stable_sort(order.begin(), order.end(), [&] (size_t a, size_t b) {
        const bool ea = a == coldest || a == warmest, eb = b == coldest || b == warmest;
        if (ea != eb) {
            return ea;
        }
        return all[a].station->rank < all[b].station->rank;
    });

    // each where it touches nothing placed before it and stays on the map
    const auto clash = [] (const QRectF& r, const std::vector<Placed>& placed) {
        for (const auto& p : placed) {
            for (const auto& k : p.keepOut) {
                if (r.intersects(k)) {
                    return true;
                }
            }
        }
        return false;
    };
    std::vector<Placed> placed;
    for (const size_t i : order) {
        const auto& c = all[i];
        const double w = std::max(metrics.horizontalAdvance(c.top), metrics.horizontalAdvance(c.bottom));
        const double h = 2.0 * digitH + lineGap;
        const auto b = barb(c.at.x(), c.at.y(), c.wind, staff);
        const QRectF barbBox = grown(b.bounds.isNull() ? QRectF{c.at.x() - ring, c.at.y() - ring, 2 * ring, 2 * ring} : b.bounds.united(QRectF{c.at.x() - dot, c.at.y() - dot, 2 * dot, 2 * dot}), ink);
        for (const int side : {-1, 1}) {
            const double x0 = side < 0 ? c.at.x() - side0 - w - pad : c.at.x() + side0 + pad;
            const QRectF plate{x0 - pad, c.at.y() - h / 2.0 - pad, w + 2.0 * pad, h + 2.0 * pad};
            const QRectF keep = grown(plate, gap), keepBarb = grown(barbBox, gap);
            if (!area.contains(keep) || !area.contains(keepBarb) || plate.intersects(barbBox) || clash(keep, placed) || clash(keepBarb, placed)) {
                continue;
            }
            placed.push_back(Placed{c, plate, b, {keep, keepBarb}});
            break;
        }
    }

    // the chart's own wind where no station is: the places furthest from the stations first, each clear of everything by a little more
    std::vector<Barb> gridBarbs;
    if (options.gridBarbs && !probe.windU.empty() && !probe.windV.empty()) {
        struct Point {
            QPointF at;
            Wind wind;
            double far{0};
        };
        std::vector<Point> points;
        const double spacing = 1.6 * t;
        for (double y = area.top() + spacing / 2; y < area.bottom(); y += spacing) {
            for (double x = area.left() + spacing / 2; x < area.right(); x += spacing) {
                double lon = 0, lat = 0;
                if (!probe.locate(x / W, y / H, lon, lat)) {
                    continue;
                }
                const double u = probe.windU.sample(lon, lat), v = probe.windV.sample(lon, lat);
                if (!std::isfinite(u) || !std::isfinite(v)) {
                    continue;
                }
                const double knots = std::hypot(u, v) * knotsPerMeterSecond;
                if (knots < 2.5) {
                    continue;   // (a calm ring would read as a station)
                }
                Point p{QPointF{x, y}, Wind{std::fmod(std::atan2(-u, -v) * 180.0 / pi + 360.0, 360.0), knots, true}, 1e9};
                for (const auto& s : placed) {
                    p.far = std::min(p.far, std::hypot(x - s.c.at.x(), y - s.c.at.y()));
                }
                points.push_back(p);
            }
        }
        std::stable_sort(points.begin(), points.end(), [] (const Point& a, const Point& b) { return a.far > b.far; });
        std::vector<QRectF> taken;
        const double extra = gap + 0.22 * t;
        for (const auto& p : points) {
            auto b = barb(p.at.x(), p.at.y(), p.wind, staff);
            const QRectF keep = grown(b.bounds, ink + extra);
            if (!area.contains(keep) || clash(keep, placed) || std::any_of(taken.begin(), taken.end(), [&] (const QRectF& r) { return r.intersects(keep); })) {
                continue;
            }
            taken.push_back(keep);
            gridBarbs.push_back(std::move(b));
        }
    }

    QPainter painter{&image};
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setClipRect(area);
    const QColor dark{10, 14, 30};
    for (const auto& b : gridBarbs) {
        paintBarb(painter, b, QColor{40, 50, 80, 150}, ink);
    }
    painter.setFont(font);
    for (const auto& p : placed) {
        if (p.barb.lines.empty()) {   // calm: a ring
            painter.setPen(QPen{dark, ink});
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(p.c.at, ring, ring);
        } else {
            paintBarb(painter, p.barb, dark, ink);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor{10, 14, 30, 175});
        painter.drawRoundedRect(p.plate, std::max(1.0, 0.22 * t), std::max(1.0, 0.22 * t));
        painter.setPen(QPen{Qt::white, std::max(0.8, 0.09 * t)});
        painter.setBrush(dark);
        painter.drawEllipse(p.c.at, dot, dot);
        const double right = p.plate.right() - pad;
        const double top = p.plate.top() + pad - digits.top();   // (the baseline of the first line: the digits' top at the plate's padding)
        painter.setPen(Qt::white);
        painter.drawText(QPointF{right - metrics.horizontalAdvance(p.c.top), top}, p.c.top);
        painter.setPen(QColor{150, 235, 255});
        painter.drawText(QPointF{right - metrics.horizontalAdvance(p.c.bottom), top + digitH + lineGap}, p.c.bottom);
    }
    return static_cast<int>(placed.size());
}

QByteArray StationPlot::drawOnPng(const QByteArray& png, const GfsChart::Probe& probe, const std::vector<SurfaceStation>& stations, const Options& options, int * drawn) {
    auto image = QImage::fromData(png).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) {
        return {};
    }
    const int n = draw(image, probe, stations, options);
    if (drawn != nullptr) {
        *drawn = n;
    }
    QByteArray bytes;
    QBuffer buffer{&bytes};
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}
