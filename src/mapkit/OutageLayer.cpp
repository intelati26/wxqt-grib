// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/OutageLayer.h"
#include <algorithm>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include "mapkit/MarkText.h"
#include "outages/OutageDashboard.h"
#include "radar/MapView.h"
#include "ui/Window.h"
#include "util/Utility.h"

namespace {
    // customers out: under 100, to 1,000, to 10,000, more
    QColor colorOf(long customers) {
        if (customers >= 10000) {
            return QColor{140, 30, 130};
        }
        if (customers >= 1000) {
            return QColor{220, 45, 35};
        }
        if (customers >= 100) {
            return QColor{250, 150, 40};
        }
        return QColor{250, 220, 80};
    }

    QString count(long n) {
        return QLocale{QLocale::English}.toString(static_cast<qlonglong>(n));
    }

    std::shared_ptr<const OutageLayer::Loaded> load() {
        auto out = std::make_shared<OutageLayer::Loaded>();
        out->snapshot = OdinOutages::fetch();
        out->counties = CountyShapes::get();
        if (!out->snapshot->ok) {
            return out;
        }
        for (const auto& county : out->snapshot->counties) {
            const auto found = out->counties->byFips.find(county.fips);
            if (found == out->counties->byFips.end()) {
                continue;
            }
            OutageLayer::Shaded s;
            s.county = &county;
            s.west = s.south = 1e9;
            s.east = s.north = -1e9;
            double biggest = -1.0;
            for (const auto& polygon : found->second.shapes) {
                for (const auto& ring : polygon) {
                    if (ring.size() < 3) {
                        continue;
                    }
                    QPolygonF p;
                    double w = 1e9, e = -1e9, so = 1e9, n = -1e9;
                    for (const auto& [lon, lat] : ring) {
                        p << QPointF{lon, MapView::mercator(lat)};
                        w = std::min(w, lon), e = std::max(e, lon), so = std::min(so, lat), n = std::max(n, lat);
                    }
                    s.path.addPolygon(p);
                    s.path.closeSubpath();
                    s.west = std::min(s.west, w), s.east = std::max(s.east, e), s.south = std::min(s.south, so), s.north = std::max(s.north, n);
                    if ((e - w) * (n - so) > biggest) {   // (the number goes in the middle of the largest piece: not in the sea between islands)
                        biggest = (e - w) * (n - so);
                        s.labelLon = (w + e) / 2.0;
                        s.labelLat = (so + n) / 2.0;
                    }
                }
            }
            s.path.setFillRule(Qt::OddEvenFill);   // (the holes stay holes)
            out->shaded.push_back(std::move(s));
        }
        std::reverse(out->shaded.begin(), out->shaded.end());   // the fewest first: the counties with the most painted last, on top
        return out;
    }
}

OutageLayer::OutageLayer() {
    labels = Utility::readPref("MM_OUTAGE_LABELS", "true") == "true";
    lowest = std::clamp(Utility::readPrefInt("MM_OUTAGE_LOWEST", 1), 1, 10000);
}

string OutageLayer::tip() const {
    return "Customers without power in each county, as the utilities that take part in ODIN report them (the Department of Energy's Outage Data Initiative Nationwide, run by Oak Ridge "
           "National Laboratory: odin.ornl.gov). Its public feed, read every 10 minutes. Only those utilities are counted - about 170 report at a time, most of them cooperatives and "
           "city utilities; many large companies do not - so a county left clear may still have outages. The table (Options) lists the utilities and when each last reported.";
}

string OutageLayer::summary() const {
    if (loading && snapshot == nullptr) {
        return "reading ODIN's outage feed...";
    }
    if (snapshot == nullptr) {
        return {};
    }
    if (!snapshot->ok) {
        return snapshot->error;
    }
    return "ODIN " + snapshot->read.toString("HH:mm").toStdString() + "Z: " + count(snapshot->customers).toStdString() + " customers out in " + std::to_string(snapshot->counties.size()) +
           " counties, from the " + std::to_string(snapshot->reportingWithin(60)) + " utilities reporting (not all utilities report)";
}

void OutageLayer::refresh(MapHost& host) {
    if (loading) {
        return;
    }
    loading = true;
    auto result = std::make_shared<std::shared_ptr<const Loaded>>();
    host.background(
        [result] { *result = load(); },
        [this, &host, result] {
            loading = false;
            const auto& got = *result;
            if (got->snapshot->ok || loaded == nullptr) {   // (a failed read keeps the counties shown, and says so)
                loaded = got;
            }
            snapshot = got->snapshot->ok || snapshot == nullptr ? got->snapshot : snapshot;
            if (!got->snapshot->ok && snapshot != got->snapshot) {
                host.status("ODIN did not answer: the outages shown are from " + snapshot->read.toString("HH:mm").toStdString() + "Z");
            }
            host.redraw();
        });
}

void OutageLayer::paint(QPainter& painter, MapHost& host) {
    if (loaded == nullptr || loaded->shaded.empty()) {
        return;
    }
    auto& view = host.view();
    const auto t = view.transform();
    const double px = view.unitsPerPixel();
    const double bottom = -250.0 + 1000.0 * view.pixelHeight() / std::max(1, view.pixelWidth());
    std::vector<const Shaded *> shown;
    for (const auto& s : loaded->shaded) {
        if (s.county->customers < lowest) {
            continue;
        }
        const QPointF a = t(s.north, s.west), b = t(s.south, s.east);
        if (b.x() < -520.0 || a.x() > 520.0 || b.y() < -270.0 || a.y() > bottom + 20.0) {
            continue;
        }
        shown.push_back(&s);
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setTransform(QTransform{t.ax * t.zoom, 0.0, 0.0, t.ay * t.zoom, t.bx * t.zoom + t.xPos, t.by * t.zoom + t.yPos}, true);
    QPen edge{QColor{60, 20, 20, 200}};
    edge.setCosmetic(true);
    edge.setWidthF(1.0);
    for (const auto * s : shown) {
        auto fill = colorOf(s->county->customers);
        fill.setAlpha(165);
        painter.setPen(edge);
        painter.setBrush(fill);
        painter.drawPath(s->path);
    }
    painter.restore();
    // the numbers, when they can be read: a county a little wider than the number, and not a whole country of them
    if (labels && shown.size() <= 400) {
        for (const auto * s : shown) {
            const QPointF a = t(s->north, s->west), b = t(s->south, s->east);
            if ((b.x() - a.x()) / px < 26.0) {
                continue;
            }
            MarkText::halo(host, painter, px, s->labelLat, s->labelLon, count(s->county->customers), QColor{40, 0, 0});
        }
    }
}

MapHit OutageLayer::pick(const QPointF& pixels, MapHost& host) const {
    MapHit hit;
    hit.priority = 15;
    if (loaded == nullptr) {
        return hit;
    }
    const auto [lat, lon] = host.view().toLatLonRaw(pixels);
    const QPointF at{lon, MapView::mercator(lat)};
    for (auto it = loaded->shaded.rbegin(); it != loaded->shaded.rend(); ++it) {   // (the most out on top)
        const auto& s = *it;
        if (s.county->customers < lowest || lon < s.west || lon > s.east || lat < s.south || lat > s.north || !s.path.contains(at)) {
            continue;
        }
        QString text = QString::fromStdString(CountyShapes::nameOf(loaded->counties.get(), s.county->fips)) + ": " + count(s.county->customers) + " customers out";
        for (const auto& u : s.county->utilities) {
            text += "\n  " + QString::fromStdString(u.name) + "  " + count(u.customers);
        }
        text += "\nReported to ODIN, " + loaded->snapshot->read.toString("HH:mm") + "Z read (utilities that do not report are not counted)";
        hit.distance = 0.0;
        hit.reach = 1.0;
        hit.text = text + "\nClick for the outage table";
        hit.open = [] (Window * window) { new OutageDashboard{window}; };
        return hit;
    }
    return hit;
}

vector<MapLegendRow> OutageLayer::legend() const {
    if (loaded == nullptr || loaded->shaded.empty()) {
        return {};
    }
    MapLegendRow row;
    row.title = "Customers out (ODIN):";
    const std::pair<long, const char *> steps[] = {{1, "1-99"}, {100, "100-999"}, {1000, "1,000-9,999"}, {10000, "10,000+"}};
    for (const auto& [from, label] : steps) {
        if (from * 10 > lowest) {
            row.entries.push_back({MapLegendEntry::Square, colorOf(from), label});
        }
    }
    return {row};
}

QWidget * OutageLayer::options(QWidget * parent, const std::function<void()>& changed) {
    auto * widget = new QWidget{parent};
    auto * layout = new QVBoxLayout{widget};
    layout->setContentsMargins(0, 0, 0, 0);
    auto * open = new QPushButton{"Open the outage table...", widget};
    open->setToolTip("Every county and utility in the feed, sortable: customers out, when each utility last reported, and which have not");
    QObject::connect(open, &QPushButton::clicked, widget, [widget] {
        if (auto * window = dynamic_cast<Window *>(widget->window())) {
            new OutageDashboard{window};
        }
    });
    layout->addWidget(open);
    auto * row = new QHBoxLayout;
    row->addWidget(new QLabel{"Shade counties from", widget});
    auto * from = new QComboBox{widget};
    for (const int n : {1, 10, 100, 1000}) {
        from->addItem(count(n) + " out", n);
    }
    from->setCurrentIndex(std::max(0, from->findData(lowest)));
    row->addWidget(from, 1);
    layout->addLayout(row);
    auto * numbers = new QCheckBox{"The number on each county", widget};
    numbers->setChecked(labels);
    layout->addWidget(numbers);
    QObject::connect(from, &QComboBox::currentIndexChanged, widget, [this, from, changed] (int) {
        lowest = from->currentData().toInt();
        Utility::writePrefInt("MM_OUTAGE_LOWEST", lowest);
        changed();
    });
    QObject::connect(numbers, &QCheckBox::toggled, widget, [this, changed] (bool on) {
        labels = on;
        Utility::writePref("MM_OUTAGE_LABELS", on ? "true" : "false");
        changed();
    });
    return widget;
}
