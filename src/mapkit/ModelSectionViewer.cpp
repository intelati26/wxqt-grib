// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/ModelSectionViewer.h"
#include <algorithm>
#include <cmath>
#include <QDateTime>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QTimeZone>
#include <QVBoxLayout>
#include "mapkit/MapMeasure.h"
#include "mapkit/ModelSection.h"
#include "objects/FutureVoid.h"
#include "ui/UiStandards.h"
#include "util/DisplayUnits.h"

namespace {
    struct Stop {
        double value;
        QColor color;
    };
    // the colours of each field, ascending: between two the colour is mixed
    const std::vector<Stop>& stops(int field) {
        static const std::vector<Stop> t{{-70, {0x60, 0x20, 0x80}}, {-50, {0x30, 0x40, 0xa0}}, {-30, {0x30, 0x80, 0xc8}}, {-15, {0x60, 0xb8, 0xd8}}, {0, {0xd8, 0xe8, 0xe8}},
                                         {10, {0xe8, 0xd8, 0x70}}, {20, {0xf0, 0x90, 0x30}}, {35, {0xc0, 0x20, 0x20}}};
        static const std::vector<Stop> rh{{0, {0x78, 0x50, 0x28}}, {30, {0xc8, 0xa8, 0x78}}, {50, {0xe8, 0xe8, 0xe0}}, {70, {0x90, 0xd0, 0x90}}, {90, {0x20, 0x90, 0x50}}, {100, {0x10, 0x60, 0x70}}};
        static const std::vector<Stop> wind{{0, {0xf0, 0xf0, 0xf0}}, {25, {0x90, 0xc8, 0xf0}}, {50, {0x30, 0x70, 0xc8}}, {75, {0x80, 0x40, 0xb0}}, {100, {0xd0, 0x30, 0x90}}, {150, {0xe8, 0x30, 0x30}}};
        static const std::vector<Stop> theta{{260, {0x30, 0x40, 0xa0}}, {290, {0x60, 0xc0, 0xa0}}, {310, {0xe8, 0xd8, 0x50}}, {340, {0xe8, 0x70, 0x20}}, {400, {0x90, 0x20, 0x60}}};
        return field == 1 ? rh : field == 2 ? wind : field == 3 ? theta : t;
    }
    const char * names[]{"Temperature (\u00b0C)", "Relative humidity (%)", "Wind speed (kt)", "Potential temperature (K)"};
    QRgb colorOf(int field, double v) {
        const auto& s = stops(field);
        size_t i = 0;
        while (i + 2 < s.size() && v >= s[i + 1].value) {
            i++;
        }
        const double f = std::clamp((v - s[i].value) / (s[i + 1].value - s[i].value), 0.0, 1.0);
        const auto mix = [f] (int a, int b) { return static_cast<int>(a + (b - a) * f); };
        return qRgb(mix(s[i].color.red(), s[i + 1].color.red()), mix(s[i].color.green(), s[i + 1].color.green()), mix(s[i].color.blue(), s[i + 1].color.blue()));
    }
    const double bottom = 1050.0, top = 100.0;
}

class ModelSectionChart : public QWidget {
public:
    explicit ModelSectionChart(QWidget * parent) : QWidget{parent} {
        setMouseTracking(true);
        setMinimumSize(700, 420);
    }
    void setColumns(std::vector<SoundingProfile> c, double km) {
        columns = std::move(c);
        length = km;
        draw();
    }
    void setField(int f) {
        field = f;
        draw();
    }

protected:
    QRectF plot() const { return QRectF{64.0, 12.0, width() - 150.0, height() - 68.0}; }
    static double pressureAt(double up) { return bottom * std::pow(top / bottom, up); }          // up: 0 at the bottom of the plot, 1 at its top
    static double upOf(double hPa) { return std::log(hPa / bottom) / std::log(top / bottom); }
    // which band of a contour a value is in: a line is where the band changes
    static int band(double v, double step) { return std::isnan(v) ? -100000 : static_cast<int>(std::floor(v / step)); }
    void draw() {
        const auto area = plot().size().toSize();
        if (area.width() < 2 || area.height() < 2 || columns.empty()) {
            update();
            return;
        }
        image = QImage{area, QImage::Format_RGB32};
        image.fill(QColor{0x16, 0x1c, 0x28});
        std::vector<int> thetaAbove(static_cast<size_t>(area.width()), -100000), freezingAbove(static_cast<size_t>(area.width()), -100000);
        const auto kind = static_cast<ModelSection::Field>(field);
        for (int row = 0; row < area.height(); row++) {
            auto * line = reinterpret_cast<QRgb *>(image.scanLine(row));
            const double hPa = pressureAt(1.0 - (row + 0.5) / area.height());
            int thetaLeft = -100000, freezingLeft = -100000;
            for (int column = 0; column < area.width(); column++) {
                const double along = static_cast<double>(column) / (area.width() - 1);
                const double ground = ModelSection::ground(columns, along);
                if (!std::isnan(ground) && hPa > ground) {
                    line[column] = qRgb(0x50, 0x40, 0x32);   // under the ground
                    thetaLeft = freezingLeft = thetaAbove[static_cast<size_t>(column)] = freezingAbove[static_cast<size_t>(column)] = -100000;
                    continue;
                }
                const double v = ModelSection::at(columns, along, kind, hPa);
                if (!std::isnan(v)) {
                    line[column] = colorOf(field, v);
                }
                const auto c = static_cast<size_t>(column);
                const int theta = band(ModelSection::at(columns, along, ModelSection::Theta, hPa), 5.0);
                const int freezing = band(ModelSection::at(columns, along, ModelSection::Temperature, hPa), 1000.0);   // (the one line at 0 C)
                const auto crosses = [] (int here, int before) { return here != -100000 && before != -100000 && here != before; };
                if (crosses(theta, thetaLeft) || crosses(theta, thetaAbove[c])) {
                    line[column] = qRgb(0x30, 0x30, 0x30);
                }
                if (crosses(freezing, freezingLeft) || crosses(freezing, freezingAbove[c])) {
                    line[column] = qRgb(0x00, 0x60, 0xff);
                }
                thetaLeft = theta;
                thetaAbove[c] = theta;
                freezingLeft = freezing;
                freezingAbove[c] = freezing;
            }
        }
        update();
    }
    // a wind barb with its foot at `at`: half lines of 5 knots, lines of 10, flags of 50; the staff points where the wind comes from
    static void barb(QPainter& p, const QPointF& at, double from, double knots) {
        p.save();
        p.translate(at);
        int rest = static_cast<int>(std::lround(knots / 5.0)) * 5;
        if (rest == 0) {
            p.drawEllipse(QPointF{}, 2.5, 2.5);
            p.restore();
            return;
        }
        p.rotate(from);
        p.drawLine(QPointF{0.0, 0.0}, QPointF{0.0, -22.0});
        double y = -22.0;
        for (; rest >= 50; rest -= 50, y += 5.0) {
            const QPointF flag[]{{0.0, y}, {9.0, y}, {0.0, y + 4.0}};
            p.drawPolygon(flag, 3);
        }
        for (; rest >= 10; rest -= 10, y += 4.0) {
            p.drawLine(QPointF{0.0, y}, QPointF{9.0, y - 3.0});
        }
        if (rest >= 5) {
            p.drawLine(QPointF{0.0, y == -22.0 ? y + 4.0 : y}, QPointF{4.5, y == -22.0 ? y + 2.5 : y - 1.5});
        }
        p.restore();
    }
    void resizeEvent(QResizeEvent *) override { draw(); }
    void paintEvent(QPaintEvent *) override {
        QPainter p{this};
        p.setRenderHint(QPainter::Antialiasing);
        const auto area = plot();
        p.drawImage(area.topLeft(), image);
        const auto ink = palette().color(QPalette::WindowText);
        p.setPen(ink);
        for (const int hPa : {1000, 850, 700, 500, 400, 300, 250, 200, 150, 100}) {
            const double y = area.bottom() - upOf(hPa) * area.height();
            p.drawLine(QPointF{area.left() - 4, y}, QPointF{area.left(), y});
            p.drawText(QRectF{0, y - 9, area.left() - 7, 18}, Qt::AlignRight | Qt::AlignVCenter, QString::number(hPa));
        }
        const bool us = DisplayUnits::us();
        for (int i = 0; i <= 4; i++) {
            const double x = area.left() + area.width() * i / 4.0;
            p.drawLine(QPointF{x, area.bottom()}, QPointF{x, area.bottom() + 4});
            p.drawText(QRectF{x - 40, area.bottom() + 6, 80, 18}, Qt::AlignHCenter, QString{us ? "%1 mi" : "%1 km"}.arg(std::lround(length * i / 4.0 * (us ? 0.621371 : 1.0))));
        }
        p.drawText(QRectF{area.left(), area.bottom() + 26, 80, 24}, Qt::AlignLeft, "A (start)");
        p.drawText(QRectF{area.right() - 80, area.bottom() + 26, 80, 24}, Qt::AlignRight, "A' (end)");
        if (columns.empty()) {
            return;
        }
        const auto& s = stops(field);
        const double keyHigh = std::min(area.height(), 260.0);
        for (int y = 0; y < static_cast<int>(keyHigh); y++) {
            const double v = s.front().value + (s.back().value - s.front().value) * y / keyHigh;
            p.fillRect(QRectF{area.right() + 12, area.bottom() - y - 1, 14, 1.5}, QColor{colorOf(field, v)});
        }
        for (const auto& stop : s) {
            const double y = area.bottom() - (stop.value - s.front().value) / (s.back().value - s.front().value) * keyHigh;
            p.drawText(QRectF{area.right() + 30, y - 9, 50, 18}, Qt::AlignLeft | Qt::AlignVCenter, QString::number(stop.value));
        }
        // the winds: about every 60 pixels across, at set pressures
        p.setPen(QPen{QColor{0, 0, 0, 210}, 1.2});
        p.setBrush(QColor{0, 0, 0, 210});
        p.setClipRect(area);
        const int across = std::max(2, static_cast<int>(area.width() / 60.0));
        for (int i = 0; i < across; i++) {
            const double along = (i + 0.5) / across;
            const auto& column = columns[static_cast<size_t>(std::lround(along * static_cast<double>(columns.size() - 1)))];
            for (const int hPa : {1000, 925, 850, 700, 600, 500, 400, 300, 250, 200, 150}) {
                for (size_t level = 0; level < column.pres.size(); level++) {
                    if (static_cast<int>(std::lround(column.pres[level])) == hPa && column.wspd[level] >= 0.0) {
                        barb(p, QPointF{area.left() + along * area.width(), area.bottom() - upOf(hPa) * area.height()}, column.wdir[level], column.wspd[level]);
                    }
                }
            }
        }
    }
    void mouseMoveEvent(QMouseEvent * event) override {
        const auto area = plot();
        const auto pos = event->position();
        if (!area.contains(pos) || columns.empty()) {
            setToolTip("");
            return;
        }
        const double along = (pos.x() - area.left()) / area.width(), hPa = pressureAt((area.bottom() - pos.y()) / area.height());
        const double ground = ModelSection::ground(columns, along);
        const auto say = [&] (ModelSection::Field f, const QString& unit) {
            const double v = ModelSection::at(columns, along, f, hPa);
            return std::isnan(v) ? QString{"-"} : QString::number(v, 'f', 0) + unit;
        };
        const bool us = DisplayUnits::us();
        setToolTip(QString{"%1 %2 from A, %3 hPa\n"}.arg(along * length * (us ? 0.621371 : 1.0), 0, 'f', 0).arg(us ? "mi" : "km").arg(hPa, 0, 'f', 0) +
                   (!std::isnan(ground) && hPa > ground ? QString{"under the ground"} :
                    say(ModelSection::Temperature, "\u00b0C") + ", " + say(ModelSection::Humidity, "% RH") + ", " + say(ModelSection::Wind, " kt") + ", theta " + say(ModelSection::Theta, " K")));
    }

private:
    std::vector<SoundingProfile> columns;
    QImage image;
    double length{0.0};
    int field{0};
};

ModelSectionViewer::ModelSectionViewer(Window * parent, const std::string& modelId, const std::string& runId, const std::vector<int>& hours, int hour, std::pair<double, double> a, std::pair<double, double> b)
    : Window{parent}
    , model{modelId}
    , run{runId}
    , from{a}
    , to{b} {
    setAttribute(Qt::WA_DeleteOnClose);
    setTitle("Model cross section - " + model);
    setSize2(1100, 700);
    auto * column = new QVBoxLayout{centralWidget};
    auto * row = new QHBoxLayout;
    fieldBox = UiStandards::combo(centralWidget);
    for (const auto * name : names) {
        fieldBox->addItem(QString::fromUtf8(name));
    }
    row->addWidget(fieldBox);
    hourBox = UiStandards::combo(centralWidget);
    const auto start = QDateTime{QDate::fromString(QString::fromStdString(run.substr(0, 8)), "yyyyMMdd"), QTime{std::stoi(run.substr(8, 2)), 0}, QTimeZone::utc()};
    for (const int h : hours) {
        hourBox->addItem(QString{"F%1  "}.arg(h, 3, 10, QChar{'0'}) + start.addSecs(h * 3600LL).toString("ddd HH'Z'"), h);
    }
    hourBox->setCurrentIndex(std::max(0, hourBox->findData(hour)));
    row->addWidget(hourBox);
    status = new QLabel{centralWidget};
    status->setWordWrap(true);
    row->addWidget(status, 1);
    column->addLayout(row);
    chart = new ModelSectionChart{centralWidget};
    column->addWidget(chart, 1);
    QObject::connect(fieldBox, &QComboBox::currentIndexChanged, this, [this] (int index) { chart->setField(index); });
    QObject::connect(hourBox, &QComboBox::currentIndexChanged, this, [this] (int) { load(); });
    show();
    load();
}

void ModelSectionViewer::load() {
    if (loading) {
        return;
    }
    loading = true;
    hourBox->setEnabled(false);
    const int hour = hourBox->currentData().toInt();
    const auto words = model + " " + run + " F" + std::to_string(hour);
    status->setText(QString::fromStdString("reading " + words + " along the line (a hundred fields; this takes a while)..."));
    struct Result {
        std::vector<SoundingProfile> columns;
        std::string error;
        bool ok{false};
    };
    auto result = std::make_shared<Result>();
    const auto places = ModelSection::places(from, to, 81);
    const double km = MapMeasure::kilometers({from.first, from.second, 0}, {to.first, to.second, 0});
    new FutureVoid{this,
        [result, places, m = model, r = run, hour, s = session] { result->ok = GfsRender::columns(*s, m, r, hour, places, result->columns, result->error); },
        [this, result, words, km] {
            if (closed) {
                return;
            }
            loading = false;
            hourBox->setEnabled(true);
            if (!result->ok) {
                status->setText(QString::fromStdString("no cross section: " + result->error));
                chart->setColumns({}, km);
                return;
            }
            status->setText(QString::fromStdString(words + "   thin lines: potential temperature every 5 K; blue: 0 C; brown: the ground"));
            chart->setColumns(std::move(result->columns), km);
        }};
}
