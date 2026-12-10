// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MARKTEXT_H
#define MARKTEXT_H

#include <algorithm>
#include <cmath>
#include <map>
#include <QCoreApplication>
#include <QImage>
#include <QThread>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>
#include "mapkit/MapLayer.h"

// Text and tags at a place on the map, for the layers: painted at once on the map, or (on a picture of the world in a projection, MapHost::deferMarks) kept to be painted upright on the projected
// picture. Offsets and sizes are in "pixels of the mark" (the layer's `px` is the units one such pixel takes on the map); the painter's pen and font say how the text looks.
namespace MarkText {
    // Outlined text (letters filled in one color, edged in another) made into a picture once for each text, font, colors and screen scale, then only put on the map: outlining the
    // letters again for each painting was most of a map's painting time with a few dozen labels (place names, the numbers of a chart's lines, highs and lows). For the screen only:
    // a picture made larger (an export, a projected world) outlines the letters as they are.
    struct Outlined {
        QImage image;      // device pixels, its devicePixelRatio set
        QPointF baseline;  // where the text's baseline starts in it, logical pixels
    };
    inline const Outlined& outlined(const QString& text, const QFont& font, const QColor& fill, const QColor& edge, double edgeWidth, double ratio) {
        static std::map<QString, Outlined> made;
        const auto key = text + QChar{0} + font.key() + QChar{0} + QString::number(fill.rgba()) + "|" + QString::number(edge.rgba()) + "|" + QString::number(edgeWidth) + "|" + QString::number(ratio);
        if (const auto found = made.find(key); found != made.end()) {
            return found->second;
        }
        if (made.size() > 6000) {   // (the labels of many zooms, hours and sizes: start again)
            made.clear();
        }
        const QFontMetricsF metrics{font};
        const double margin = std::ceil(edgeWidth / 2.0) + 1.0;
        const QSizeF size{metrics.horizontalAdvance(text) + 2.0 * margin, metrics.ascent() + metrics.descent() + 2.0 * margin};
        Outlined out;
        out.baseline = QPointF{margin, margin + metrics.ascent()};
        out.image = QImage{(size * ratio).toSize() + QSize{1, 1}, QImage::Format_ARGB32_Premultiplied};
        out.image.setDevicePixelRatio(ratio);
        out.image.fill(Qt::transparent);
        QPainter p{&out.image};
        p.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath letters;
        letters.addText(out.baseline, font, text);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen{edge, edgeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
        p.drawPath(letters);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawPath(letters);
        p.end();
        return made.emplace(key, std::move(out)).first->second;
    }

    // whether a layer may use a picture kept from one painting to the next (`outlined`, a chart's lines): the map's own window, painted on the program's main thread (the kept pictures
    // are not shared between threads); an export, a picture of the world or a print draws as it is
    inline bool onScreen(MapHost& host, const QPainter& painter) {
        return host.markScale() == 1.0 && !host.deferMarks() && painter.device() != nullptr && painter.device()->devType() == QInternal::Widget && QCoreApplication::instance() != nullptr &&
               QThread::currentThread() == QCoreApplication::instance()->thread();
    }

    // `outlined` text put with its baseline starting at `baseline` (window units of the map; px the units of one pixel)
    inline void putOutlined(QPainter& painter, double px, const QPointF& baseline, const Outlined& text) {
        const QSizeF logical = QSizeF{text.image.size()} / text.image.devicePixelRatio();
        painter.drawImage(QRectF{baseline - text.baseline * px, logical * px}, text.image);
    }

    // the size of the painter's font in pixels of the mark
    inline double nominalSize(const QPainter& painter, double px) {
        return painter.font().pixelSize() > 0 ? painter.font().pixelSize() / std::max(1e-9, px) : 11.0;
    }

    // text with its baseline starting at `offset` from the place
    inline void at(MapHost& host, QPainter& painter, double px, double lat, double lon, const QPointF& offset, const QString& text) {
        if (host.deferMarks()) {
            const QFont font = painter.font();
            const QColor color = painter.pen().color();
            const double size = nominalSize(painter, px);
            host.deferMark(lat, lon, [font, color, size, offset, text] (QPainter& p, double unit, double) {
                QFont f{font};
                f.setPixelSize(std::max(6, static_cast<int>(std::lround(size * unit))));
                p.setFont(f);
                p.setPen(color);
                p.drawText(offset * unit, text);
            });
            return;
        }
        painter.drawText(host.view().transform()(lat, lon) + offset * px, text);
    }

    // a label centred on the place with a light edge so that it reads over the colors (the number of a contour line, a high or a low); the painter's font says the size
    inline void halo(MapHost& host, QPainter& painter, double px, double lat, double lon, const QString& text, const QColor& color) {
        const QFont font = painter.font();
        const double size = nominalSize(painter, px);
        const auto draw = [font, size, text, color] (QPainter& p, double unit, const QPointF& place) {
            QFont f{font};
            f.setPixelSize(std::max(6, static_cast<int>(std::lround(size * unit))));
            const QFontMetricsF metrics{f};
            QPainterPath path;
            path.addText(QPointF{place.x() - metrics.horizontalAdvance(text) / 2.0, place.y() + metrics.ascent() / 2.0 - 1.0}, f, text);
            p.setPen(QPen{QColor{255, 255, 255, 220}, 3.0 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawPath(path);
        };
        if (host.deferMarks()) {
            host.deferMark(lat, lon, [draw] (QPainter& p, double unit, double) { draw(p, unit, QPointF{0.0, 0.0}); });
            return;
        }
        if (onScreen(host, painter)) {   // the same letters, made once (`outlined`)
            QFont f{font};
            f.setPixelSize(std::max(6, static_cast<int>(std::lround(size))));
            const QFontMetricsF metrics{f};
            const auto& made = outlined(text, f, color, QColor{255, 255, 255, 220}, 3.0, painter.device()->devicePixelRatioF());
            const QPointF place = host.view().transform()(lat, lon);
            putOutlined(painter, px, place + QPointF{-metrics.horizontalAdvance(text) / 2.0, metrics.ascent() / 2.0 - 1.0} * px, made);
            return;
        }
        draw(painter, px, host.view().transform()(lat, lon));
    }

    // text centred in a square of `half` * 2 pixels round the place
    inline void centred(MapHost& host, QPainter& painter, double px, double lat, double lon, double half, const QString& text) {
        if (host.deferMarks()) {
            const QFont font = painter.font();
            const QColor color = painter.pen().color();
            const double size = nominalSize(painter, px);
            host.deferMark(lat, lon, [font, color, size, half, text] (QPainter& p, double unit, double) {
                QFont f{font};
                f.setPixelSize(std::max(6, static_cast<int>(std::lround(size * unit))));
                p.setFont(f);
                p.setPen(color);
                p.drawText(QRectF{-half * unit, -half * unit, 2.0 * half * unit, 2.0 * half * unit}, Qt::AlignCenter, text);
            });
            return;
        }
        const QPointF at = host.view().transform()(lat, lon);
        painter.drawText(QRectF{at.x() - half * px, at.y() - half * px, 2.0 * half * px, 2.0 * half * px}, Qt::AlignCenter, text);
    }

    // the label of a station: the text on a dark rounded box whose left middle is `offset` from the place (padLeft, padRight round the text)
    inline void tag(MapHost& host, QPainter& painter, double px, double lat, double lon, const QPointF& offset, const QString& text, const QColor& box, const QColor& textColor,
                    double padLeft, double padRight, double radius) {
        const QFont font = painter.font();
        const double size = nominalSize(painter, px);
        const auto draw = [font, size, offset, text, box, textColor, padLeft, padRight, radius] (QPainter& p, double unit, const QPointF& place) {
            QFont f{font};
            f.setPixelSize(std::max(6, static_cast<int>(std::lround(size * unit))));
            p.setFont(f);
            const QFontMetricsF metrics{f};
            const QRectF rect{place.x() + offset.x() * unit, place.y() + offset.y() * unit - metrics.height() / 2.0, metrics.horizontalAdvance(text) + (padLeft + padRight) * unit, metrics.height()};
            p.setPen(Qt::NoPen);
            p.setBrush(box);
            p.drawRoundedRect(rect, radius * unit, radius * unit);
            p.setPen(textColor);
            p.drawText(rect.adjusted(padLeft * unit, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        };
        if (host.deferMarks()) {
            host.deferMark(lat, lon, [draw] (QPainter& p, double unit, double) { draw(p, unit, QPointF{0.0, 0.0}); });
            return;
        }
        draw(painter, px, host.view().transform()(lat, lon));
    }
}

#endif  // MARKTEXT_H
