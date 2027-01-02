// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/MapMarks.h"
#include <algorithm>
#include <cmath>
#include <QStringList>

QString MapMarks::Mark::name() const {
    const QChar l{letter};
    return line ? QString{"Baseline %1-%1'"}.arg(l) : QString{"Point %1"}.arg(l);
}

std::optional<size_t> MapMarks::add(std::vector<Mark>& marks, bool line, const MapMeasure::Point& a, const MapMeasure::Point& b) {
    for (int i = 0; i < most; i++) {
        const char letter = static_cast<char>('A' + i);
        if (std::none_of(marks.begin(), marks.end(), [line, letter] (const Mark& m) { return m.line == line && m.letter == letter; })) {
            marks.push_back({line, letter, a, b});
            return marks.size() - 1;
        }
    }
    return std::nullopt;
}

std::optional<MapMarks::Handle> MapMarks::near(const std::vector<Mark>& marks, const MapMeasure::Point& at, double km) {
    std::optional<Handle> found;
    double best = km;
    for (size_t i = 0; i < marks.size(); i++) {
        for (int end = 0; end <= (marks[i].line ? 1 : 0); end++) {
            const double away = MapMeasure::kilometers(at, end == 0 ? marks[i].a : marks[i].b);
            if (away <= best) {
                best = away;
                found = Handle{i, end};
            }
        }
    }
    return found;
}

void MapMarks::move(std::vector<Mark>& marks, const Handle& handle, const MapMeasure::Point& to) {
    if (handle.mark < marks.size()) {
        (handle.end == 0 ? marks[handle.mark].a : marks[handle.mark].b) = to;
    }
}

QString MapMarks::toText(const std::vector<Mark>& marks) {
    QStringList lines;
    for (const auto& m : marks) {
        QStringList f{m.line ? "line" : "point", QString{QChar{m.letter}}, QString::number(m.a.lat, 'f', 4), QString::number(m.a.lon, 'f', 4)};
        if (m.line) {
            f << QString::number(m.b.lat, 'f', 4) << QString::number(m.b.lon, 'f', 4);
        }
        lines << f.join(' ');
    }
    return lines.join('\n');
}

std::vector<MapMarks::Mark> MapMarks::fromText(const QString& text) {
    std::vector<Mark> out;
    for (const auto& line : text.split('\n', Qt::SkipEmptyParts)) {
        const auto f = line.split(' ', Qt::SkipEmptyParts);
        const bool isLine = !f.isEmpty() && f[0] == "line";
        if (f.size() != (isLine ? 6 : 4) || (!isLine && f[0] != "point") || f[1].size() != 1 || f[1][0] < 'A' || f[1][0] >= QChar{'A' + most}) {
            continue;
        }
        bool good = true;
        const auto number = [&f, &good] (int i, double limit) {
            bool ok = false;
            const double v = f[i].toDouble(&ok);
            good = good && ok && std::abs(v) <= limit;
            return v;
        };
        Mark m;
        m.line = isLine;
        m.letter = f[1][0].toLatin1();
        m.a = {number(2, 90.0), number(3, 180.0), 0};
        if (isLine) {
            m.b = {number(4, 90.0), number(5, 180.0), 0};
        }
        if (good) {
            out.push_back(m);
        }
    }
    return out;
}

void MapMarks::draw(QPainter& painter, const std::function<QPointF(double, double)>& toMap, const std::vector<Mark>& marks, double unit) {
    painter.save();
    auto font = painter.font();
    font.setPixelSize(std::max(1, static_cast<int>(13 * unit)));
    font.setBold(true);
    painter.setFont(font);
    const QColor ink{120, 240, 255};
    const auto text = [&painter, unit, ink] (const QPointF& at, const QString& words) {
        painter.setPen(QColor{0, 0, 0});
        painter.drawText(at + QPointF{8.0 * unit, -6.0 * unit}, words);
        painter.setPen(ink);
        painter.drawText(at + QPointF{7.0 * unit, -7.0 * unit}, words);
    };
    for (const auto& m : marks) {
        const auto a = toMap(m.a.lat, m.a.lon);
        if (m.line) {
            const auto b = toMap(m.b.lat, m.b.lon);
            painter.setPen(QPen{ink, 2.0 * unit});
            painter.drawLine(a, b);
            painter.setBrush(ink);
            painter.drawEllipse(a, 4.0 * unit, 4.0 * unit);
            painter.drawEllipse(b, 4.0 * unit, 4.0 * unit);
            text(a, QString{QChar{m.letter}});
            text(b, QString{QChar{m.letter}} + "'");
        } else {
            const double r = 5.0 * unit;
            painter.setPen(QPen{ink, 2.5 * unit});
            painter.drawLine(a + QPointF{-r, -r}, a + QPointF{r, r});
            painter.drawLine(a + QPointF{-r, r}, a + QPointF{r, -r});
            text(a, QString{QChar{m.letter}});
        }
    }
    painter.restore();
}
