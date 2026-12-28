// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/WinterIceLayer.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <QImage>
#include <QPainter>
#include <QTimeZone>
#include "gfs/GfsRender.h"
#include "radar/MapView.h"

namespace {
    const long ahead = 36 * 3600;   // (the blend's hourly chances of precipitation go this far)

    QString clock(long seconds) {
        return QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::utc()).toString("ddd HH'Z'");
    }
}

string WinterIceLayer::tip() const {
    return "Where the National Blend of Models gives freezing rain (pink /) or sleet (purple \\) a chance of 30% or more, with precipitation at least 20% likely, for the hour nearest the map's "
           "time. A rough guide and a forecast: the Airports layer rings the stations that report ice";
}

string WinterIceLayer::summary() const {
    if (loading) {
        return "reading the blend's chances of ice (about 2 MB an hour)...";
    }
    if (!error.empty()) {
        return error;
    }
    if (!shown) {
        return {};
    }
    const bool rain = shown->any(WinterIce::FreezingRain), sleet = shown->any(WinterIce::Sleet);
    return (rain && sleet ? "freezing rain and sleet" : rain ? "freezing rain" : sleet ? "sleet" : "no ice") + string{" forecast for "} + clock(shown->valid).toStdString() + ", NBM run " + shown->run.substr(8, 2) + "Z";
}

long WinterIceLayer::wantedHour() const {
    const long at = wanted != 0 ? wanted : asOf.isValid() ? static_cast<long>(asOf.toSecsSinceEpoch()) : static_cast<long>(QDateTime::currentSecsSinceEpoch());
    return (at + 1800) / 3600 * 3600;
}

void WinterIceLayer::setAsOf(const QDateTime& when, MapHost& host) {
    asOf = when;
    wanted = 0;
    if (enabled()) {
        refresh(host);
    }
}

void WinterIceLayer::showTime(long seconds, MapHost& host) {
    const long before = wantedHour();
    wanted = seconds;
    if (wantedHour() != before || !shown || shown->valid != wantedHour()) {
        refresh(host);
    }
}

void WinterIceLayer::refresh(MapHost& host) {
    if (!enabled()) {
        return;
    }
    const long hour = wantedHour();
    const long now = static_cast<long>(QDateTime::currentSecsSinceEpoch());
    const auto found = hours.find(hour);
    if (found != hours.end() && (shown != found->second)) {
        shown = found->second;
        error.clear();
        host.redraw();
    }
    if (found != hours.end() && hour < now - 3600) {   // (an hour gone by: no newer run will forecast it)
        return;
    }
    if (hour > now + ahead) {
        shown.reset();
        error = "the forecast of ice goes 36 hours ahead";
        host.redraw();
        return;
    }
    if (loading) {
        again = true;
        return;
    }
    loading = true;
    again = false;
    auto field = std::make_shared<WinterIce::Field>();
    auto why = std::make_shared<string>();
    auto ok = std::make_shared<bool>(false);
    host.background([hour, field, why, ok] { *ok = GfsRender::winterIce(hour, *field, *why); }, [this, &host, hour, field, why, ok] {
        loading = false;
        if (*ok) {
            hours[hour] = field;
            while (hours.size() > 12) {   // (the farthest from the hour just read goes)
                hours.erase(hour - hours.begin()->first > hours.rbegin()->first - hour ? hours.begin() : std::prev(hours.end()));
            }
        }
        if (hour == wantedHour()) {
            if (*ok) {
                shown = field;
                error.clear();
            } else if (!shown || shown->valid != hour) {   // (a newer run that can't be read leaves the hour's older one)
                shown.reset();
                error = *why;
            }
            host.redraw();
        }
        if (again || hour != wantedHour()) {
            refresh(host);
        }
    });
}

// every pixel looks its cell up; the lines are of the screen, so they keep one spacing at any zoom, and an area's edge is drawn round it
void WinterIceLayer::paint(QPainter& painter, MapHost& host) {
    if (!shown || shown->valid != wantedHour()) {
        return;
    }
    auto& view = host.view();
    const auto t = view.transform();
    const auto& field = *shown;
    const double ratio = painter.device()->devicePixelRatioF();
    const int width = std::max(1, static_cast<int>(std::lround(view.pixelWidth() * ratio)));
    const int height = std::max(1, static_cast<int>(std::lround(view.pixelHeight() * ratio)));
    vector<int> columnOf(static_cast<size_t>(width));
    for (int i = 0; i < width; i++) {
        const double u = (i + 0.5) / ratio * 1000.0 / view.pixelWidth() - 500.0;
        const int column = static_cast<int>(std::floor((((u - t.xPos) / t.zoom - t.bx) / t.ax - field.lon0) / field.step + 0.5));
        columnOf[static_cast<size_t>(i)] = column >= 0 && column < field.columns ? column : -1;
    }
    QImage image{width, height, QImage::Format_ARGB32_Premultiplied};
    image.fill(Qt::transparent);
    const int gap = std::max(4, static_cast<int>(std::lround(9.0 * ratio * host.markScale()))), thick = std::max(1, static_cast<int>(std::lround(1.8 * ratio * host.markScale())));
    const QRgb pink = WinterIce::color(WinterIce::FreezingRain), purple = WinterIce::color(WinterIce::Sleet);
    vector<std::uint8_t> above(static_cast<size_t>(width), 0), line(static_cast<size_t>(width), 0);
    for (int j = 0; j < height; j++) {
        const double v = (j + 0.5) / ratio * 1000.0 / view.pixelWidth() - 250.0;
        const double mercator = ((v - t.yPos) / t.zoom - t.by) / t.ay;
        const double lat = std::atan(std::sinh(mercator * std::numbers::pi / 180.0)) * 180.0 / std::numbers::pi;
        const int row = static_cast<int>(std::floor((field.lat0 - lat) / field.step + 0.5));
        const auto * from = row >= 0 && row < field.rows ? field.marks.data() + static_cast<size_t>(row) * static_cast<size_t>(field.columns) : nullptr;
        auto * out = reinterpret_cast<QRgb *>(image.scanLine(j));
        for (int i = 0; i < width; i++) {
            const int column = columnOf[static_cast<size_t>(i)];
            const auto mark = from != nullptr && column >= 0 ? from[column] : std::uint8_t{0};
            line[static_cast<size_t>(i)] = mark;
            const auto edge = static_cast<std::uint8_t>((mark ^ above[static_cast<size_t>(i)]) | (i > 0 ? mark ^ line[static_cast<size_t>(i - 1)] : 0));
            if ((edge & WinterIce::FreezingRain) != 0 || ((mark & WinterIce::FreezingRain) != 0 && (i + j) % gap < thick)) {
                out[i] = pink;
            } else if ((edge & WinterIce::Sleet) != 0 || ((mark & WinterIce::Sleet) != 0 && ((i - j) % gap + gap) % gap < thick)) {
                out[i] = purple;
            }
        }
        above.swap(line);
    }
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter.drawImage(QRectF{-500.0, -250.0, 1000.0, 1000.0 * view.pixelHeight() / std::max(1, view.pixelWidth())}, image, QRectF{image.rect()});
}

MapHit WinterIceLayer::pick(const QPointF& pixels, MapHost& host) const {
    MapHit hit;
    hit.reach = 1.0;
    hit.priority = 0;   // over the radar's value, under every mark
    if (!shown || shown->valid != wantedHour()) {
        return hit;
    }
    const auto [lat, lon] = host.view().toLatLon(pixels);
    const int cell = shown->cellOf(lat, lon > 180.0 ? lon - 360.0 : lon);
    if (cell < 0 || shown->marks[static_cast<size_t>(cell)] == 0) {
        return hit;
    }
    const auto i = static_cast<size_t>(cell);
    const auto percent = [] (std::uint8_t v) { return v == 255 ? QString{"none"} : QString::number(v) + "%"; };
    const int mark = shown->marks[i];
    hit.distance = 0.0;
    hit.text = QString{"Forecast "} + (mark == 3 ? "freezing rain and sleet" : mark == WinterIce::FreezingRain ? "freezing rain" : "sleet") + ", " + clock(shown->valid) + " (NBM run " +
        QString::fromStdString(shown->run.substr(8, 2)) + "Z)\nFreezing rain " + percent(shown->freezingRain[i]) + ", sleet " + percent(shown->sleet[i]) + ", any precipitation " + percent(shown->precip[i]);
    return hit;
}

vector<MapLegendRow> WinterIceLayer::legend() const {
    if (!shown || shown->valid != wantedHour()) {
        return {};
    }
    MapLegendRow row;
    row.title = "Forecast ice " + clock(shown->valid) + " (NBM, 30%+, rough guide):";
    if (!shown->any(WinterIce::FreezingRain) && !shown->any(WinterIce::Sleet)) {
        row.title += " none";
        return {row};
    }
    row.entries = {{MapLegendEntry::Line, QColor{WinterIce::color(WinterIce::FreezingRain)}, "/ freezing rain"}, {MapLegendEntry::Line, QColor{WinterIce::color(WinterIce::Sleet)}, "\\ sleet"}};
    return {row};
}
