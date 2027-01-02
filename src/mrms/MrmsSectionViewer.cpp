// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mrms/MrmsSectionViewer.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>
#include "objects/FutureVoid.h"
#include "ui/UiStandards.h"

namespace {
    struct Stop {
        double value;
        QColor color;
    };
    // the colours of each field, ascending: a value takes the last one it reaches
    const std::vector<Stop>& stops(int field) {
        static const std::vector<Stop> z{{5, {0x9b, 0xb8, 0xc8}}, {10, {0x4a, 0x9c, 0xd8}}, {20, {0x2e, 0xb8, 0x4a}}, {30, {0x14, 0x7a, 0x22}}, {35, {0xf2, 0xe4, 0x3c}},
                                         {40, {0xe8, 0xb0, 0x20}}, {45, {0xf0, 0x74, 0x18}}, {50, {0xd8, 0x1e, 0x1e}}, {55, {0x96, 0x08, 0x08}}, {60, {0xd8, 0x2c, 0xc8}}, {70, {0x60, 0x20, 0x90}}};
        static const std::vector<Stop> rho{{0.0, {0x40, 0x40, 0x40}}, {0.7, {0x30, 0x48, 0xb0}}, {0.8, {0x30, 0x90, 0xd0}}, {0.85, {0x38, 0xb8, 0x70}}, {0.9, {0xe8, 0xd8, 0x30}},
                                           {0.93, {0xf0, 0x90, 0x20}}, {0.95, {0xd8, 0x30, 0x20}}, {0.97, {0x98, 0x10, 0x30}}, {0.99, {0x70, 0x20, 0x70}}};
        static const std::vector<Stop> zdr{{-8, {0x50, 0x50, 0x50}}, {-1, {0x90, 0x90, 0x90}}, {0, {0xc8, 0xc8, 0xc8}}, {0.5, {0x40, 0x90, 0xd0}}, {1, {0x30, 0xb0, 0x60}},
                                           {2, {0xe8, 0xd8, 0x30}}, {3, {0xf0, 0x80, 0x20}}, {4, {0xd0, 0x20, 0x20}}, {5, {0xc0, 0x30, 0xa0}}};
        return field == 1 ? rho : field == 2 ? zdr : z;
    }
    const char * names[]{"Reflectivity (dBZ)", "Correlation coefficient (RhoHV)", "Differential reflectivity (ZDR, dB)"};
}

class MrmsSectionChart : public QWidget {
public:
    explicit MrmsSectionChart(QWidget * parent) : QWidget{parent} {
        setMouseTracking(true);
        setMinimumSize(700, 360);
    }
    void setSection(MrmsSection::Section s) {
        section = std::move(s);
        // high enough for the highest echo and a little over, never less than 10 km
        top = 10.0;
        const auto& z = section.values[0];
        for (size_t level = 0; level < z.size(); level++) {
            if (std::any_of(z[level].begin(), z[level].end(), [] (float v) { return !std::isnan(v) && v >= 5.0f; })) {
                top = std::max(top, std::min(19.5, MrmsSection::heightKm(static_cast<int>(level)) + 1.5));
            }
        }
        draw();
    }
    void setField(int f) {
        field = f;
        draw();
    }
    QString readout;

protected:
    QRectF plot() const { return QRectF{64.0, 12.0, width() - 150.0, height() - 68.0}; }
    // the level whose slab holds a height, -1 below the lowest or above the highest
    static int levelAt(double km) {
        const int count = static_cast<int>(MrmsSection::levels().size());
        for (int i = 0; i < count; i++) {
            const double h = MrmsSection::heightKm(i);
            const double low = i == 0 ? h - 0.125 : (h + MrmsSection::heightKm(i - 1)) / 2.0;
            const double high = i == count - 1 ? h + 0.5 : (h + MrmsSection::heightKm(i + 1)) / 2.0;
            if (km >= low && km < high) {
                return i;
            }
        }
        return -1;
    }
    float at(double x, double y) const {   // x, y: 0..1 across and up the plot
        if (section.points.empty()) {
            return std::nanf("");
        }
        const int level = levelAt(y * top);
        const auto point = static_cast<size_t>(std::clamp(x, 0.0, 1.0) * static_cast<double>(section.points.size() - 1) + 0.5);
        return level < 0 ? std::nanf("") : section.values[static_cast<size_t>(field)][static_cast<size_t>(level)][point];
    }
    void draw() {
        const auto area = plot().size().toSize();
        if (area.width() < 2 || area.height() < 2) {
            return;
        }
        image = QImage{area, QImage::Format_RGB32};
        image.fill(QColor{0x16, 0x1c, 0x28});
        const auto& colors = stops(field);
        for (int row = 0; row < area.height(); row++) {
            auto * line = reinterpret_cast<QRgb *>(image.scanLine(row));
            for (int column = 0; column < area.width(); column++) {
                const float v = at(static_cast<double>(column) / (area.width() - 1), 1.0 - (row + 0.5) / area.height());
                if (std::isnan(v) || v < colors.front().value) {
                    continue;
                }
                size_t i = 0;
                while (i + 1 < colors.size() && v >= colors[i + 1].value) {
                    i++;
                }
                line[column] = colors[i].color.rgb();
            }
        }
        update();
    }
    void resizeEvent(QResizeEvent *) override { draw(); }
    void paintEvent(QPaintEvent *) override {
        QPainter p{this};
        const auto area = plot();
        p.drawImage(area.topLeft(), image);
        p.setPen(palette().color(QPalette::WindowText));
        const int step = top > 14.0 ? 3 : 2;
        for (int km = 0; km <= static_cast<int>(top); km += step) {
            const double y = area.bottom() - km / top * area.height();
            p.drawLine(QPointF{area.left() - 4, y}, QPointF{area.left(), y});
            p.drawText(QRectF{0, y - 9, area.left() - 7, 18}, Qt::AlignRight | Qt::AlignVCenter, QString{"%1 kft"}.arg(std::lround(km * 3.28084)));
        }
        for (int i = 0; i <= 4; i++) {
            const double x = area.left() + area.width() * i / 4.0;
            p.drawLine(QPointF{x, area.bottom()}, QPointF{x, area.bottom() + 4});
            p.drawText(QRectF{x - 40, area.bottom() + 6, 80, 18}, Qt::AlignHCenter, QString{"%1 mi"}.arg(std::lround(section.length * i / 4.0 * 0.621371)));
        }
        p.drawText(QRectF{area.left(), area.bottom() + 26, 80, 24}, Qt::AlignLeft, "A (start)");
        p.drawText(QRectF{area.right() - 80, area.bottom() + 26, 80, 24}, Qt::AlignRight, "B (end)");
        const auto& colors = stops(field);
        const double box = std::min(24.0, area.height() / static_cast<double>(colors.size()));
        for (size_t i = 0; i < colors.size(); i++) {
            const double y = area.bottom() - box * static_cast<double>(i + 1);
            p.fillRect(QRectF{area.right() + 12, y, 16, box}, colors[i].color);
            p.drawText(QRectF{area.right() + 34, y, 50, box}, Qt::AlignLeft | Qt::AlignVCenter, QString::number(colors[i].value));
        }
    }
    void mouseMoveEvent(QMouseEvent * event) override {
        const auto area = plot();
        const auto pos = event->position();
        if (!area.contains(pos) || section.points.empty()) {
            setToolTip("");
            return;
        }
        const double x = (pos.x() - area.left()) / area.width(), y = (area.bottom() - pos.y()) / area.height();
        const float v = at(x, y);
        setToolTip(QString{"%1 mi from A, %2 kft above sea level: %3"}.arg(x * section.length * 0.621371, 0, 'f', 1).arg(y * top * 3.28084, 0, 'f', 1)
                       .arg(std::isnan(v) ? QString{"nothing"} : QString::number(v, 'f', field == 0 ? 0 : 2)));
    }

private:
    MrmsSection::Section section;
    QImage image;
    double top{10.0};
    int field{0};
};

MrmsSectionViewer::MrmsSectionViewer(Window * parent, const MrmsSection::Point& a, const MrmsSection::Point& b, const QDateTime& time)
    : Window{parent}
    , from{a}
    , to{b}
    , when{time} {
    setAttribute(Qt::WA_DeleteOnClose);
    setTitle("Radar cross section (MRMS)");
    setSize2(1000, 620);
    auto * column = new QVBoxLayout{centralWidget};
    auto * row = new QHBoxLayout;
    fieldBox = UiStandards::combo(centralWidget);
    for (const auto * name : names) {
        fieldBox->addItem(name);
    }
    row->addWidget(fieldBox);
    reloadButton = UiStandards::button(centralWidget, "Newest", "Read the newest mosaic along the same line");
    row->addWidget(reloadButton);
    status = new QLabel{centralWidget};
    row->addWidget(status, 1);
    column->addLayout(row);
    chart = new MrmsSectionChart{centralWidget};
    column->addWidget(chart, 1);
    QObject::connect(fieldBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] (int index) { chart->setField(index); });
    QObject::connect(reloadButton, &QPushButton::clicked, this, [this] {
        when = QDateTime{};
        load();
    });
    show();
    load();
}

void MrmsSectionViewer::load() {
    if (loading) {
        return;
    }
    loading = true;
    reloadButton->setEnabled(false);
    status->setText("reading the mosaic (33 heights of three fields, about 45 MB)...");
    struct Result {
        MrmsSection::Section section;
        std::string error;
        bool ok{false};
    };
    auto result = std::make_shared<Result>();
    new FutureVoid{this,
        [result, a = from, b = to, time = when] { result->ok = MrmsSection::fetch(a, b, time, result->section, result->error); },
        [this, result] {
            if (closed) {
                return;
            }
            loading = false;
            reloadButton->setEnabled(true);
            if (!result->ok) {
                status->setText(QString::fromStdString(result->error));
                return;
            }
            const auto& s = result->section;
            status->setText(QString{"%1Z   A %2, %3   B %4, %5   %6 mi%7"}.arg(s.utc.toString("ddd yyyy-MM-dd HH:mm")).arg(from.lat, 0, 'f', 2).arg(from.lon, 0, 'f', 2)
                                .arg(to.lat, 0, 'f', 2).arg(to.lon, 0, 'f', 2).arg(std::lround(s.length * 0.621371)).arg(s.missing > 0 ? QString{"   (%1 files missing)"}.arg(s.missing) : QString{}));
            chart->setSection(std::move(result->section));
        }};
}
