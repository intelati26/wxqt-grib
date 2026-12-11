// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/OutageLayer.h"
#include <algorithm>
#include <map>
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
        const auto& table = UtilityCounties::get();
        const auto reporting = out->snapshot->reportingIds(180);   // (a utility on ODIN's list but not heard from in three hours does not count as reporting)
        std::map<std::string, const OdinOutages::County *> outages;
        for (const auto& county : out->snapshot->counties) {
            outages[county.fips] = &county;
        }
        out->areas.reserve(out->counties->byFips.size());
        for (const auto& [fips, shape] : out->counties->byFips) {
            OutageLayer::Area a;
            a.fips = fips;
            a.west = a.south = 1e9;
            a.east = a.north = -1e9;
            double biggest = -1.0;
            for (const auto& polygon : shape.shapes) {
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
                    a.path.addPolygon(p);
                    a.path.closeSubpath();
                    a.west = std::min(a.west, w), a.east = std::max(a.east, e), a.south = std::min(a.south, so), a.north = std::max(a.north, n);
                    if ((e - w) * (n - so) > biggest) {   // (the number goes in the middle of the largest piece: not in the sea between islands)
                        biggest = (e - w) * (n - so);
                        a.labelLon = (w + e) / 2.0;
                        a.labelLat = (so + n) / 2.0;
                    }
                }
            }
            a.path.setFillRule(Qt::OddEvenFill);   // (the holes stay holes)
            const auto found = outages.find(fips);
            a.out = found == outages.end() ? nullptr : found->second;
            a.coverage = UtilityCounties::coverageOf(table, fips, reporting);
            out->counts[static_cast<int>(a.coverage.level)]++;
            out->areas.push_back(std::move(a));
        }
        for (const auto& a : out->areas) {
            if (a.coverage.level == UtilityCounties::Level::None) {
                out->none.addPath(a.path);
            } else if (a.coverage.level == UtilityCounties::Level::Some) {
                out->some.addPath(a.path);
            }
            if (a.out != nullptr) {
                out->shaded.push_back(&a);
            }
        }
        out->none.setFillRule(Qt::OddEvenFill);
        out->some.setFillRule(Qt::OddEvenFill);
        std::sort(out->shaded.begin(), out->shaded.end(), [] (const OutageLayer::Area * x, const OutageLayer::Area * y) { return x->out->customers < y->out->customers; });   // the most painted last, on top
        return out;
    }

    QString names(const UtilityCounties::Table& table, const std::vector<std::string>& ids) {
        QStringList list;
        for (const auto& id : ids) {
            list << QString::fromStdString(UtilityCounties::nameOf(table, id));
        }
        return list.join(", ");
    }
}

OutageLayer::OutageLayer() {
    labels = Utility::readPref("MM_OUTAGE_LABELS", "true") == "true";
    coverageShown = Utility::readPref("MM_OUTAGE_COVERAGE", "true") == "true";
    lowest = std::clamp(Utility::readPrefInt("MM_OUTAGE_LOWEST", 1), 1, 10000);
}

string OutageLayer::tip() const {
    return "Customers without power in each county, as the utilities that take part in ODIN report them (the Department of Energy's Outage Data Initiative Nationwide, run by Oak Ridge "
           "National Laboratory: odin.ornl.gov). Its public feed, read every 10 minutes. Only those utilities are counted - about 170 report at a time, most of them cooperatives and "
           "city utilities; many large companies do not. So the coverage is drawn under the outages, from the EIA's list of the utilities serving each county (form EIA-861, 2024): "
           "a grey hatch where none of them reports to ODIN, a faint tint where only some do. The table (Options) lists the counties, the utilities and when each last reported.";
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
           " counties, from the " + std::to_string(snapshot->reportingWithin(60)) + " utilities reporting" +
           (loaded != nullptr && loaded->counts[1] > 0 ? "; in " + std::to_string(loaded->counts[1]) + " of " + std::to_string(loaded->areas.size()) + " counties no utility reports" : string{" (not all utilities report)"});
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
    if (loaded == nullptr || loaded->areas.empty()) {
        return;
    }
    auto& view = host.view();
    const auto t = view.transform();
    const double px = view.unitsPerPixel();
    const double bottom = -250.0 + 1000.0 * view.pixelHeight() / std::max(1, view.pixelWidth());
    std::vector<const Area *> shown;
    for (const auto * a : loaded->shaded) {
        if (a->out->customers < lowest) {
            continue;
        }
        const QPointF p = t(a->north, a->west), q = t(a->south, a->east);
        if (q.x() < -520.0 || p.x() > 520.0 || q.y() < -270.0 || p.y() > bottom + 20.0) {
            continue;
        }
        shown.push_back(a);
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setTransform(QTransform{t.ax * t.zoom, 0.0, 0.0, t.ay * t.zoom, t.bx * t.zoom + t.xPos, t.by * t.zoom + t.yPos}, true);
    if (coverageShown) {
        // no utility here reports: a grey hatch whose lines stay a few pixels apart at any zoom (the brush scaled back from the map's units to pixels)
        const auto full = painter.combinedTransform();
        QBrush hatch{QColor{150, 150, 160, 120}, Qt::BDiagPattern};
        hatch.setTransform(QTransform::fromScale(1.0 / full.m11(), 1.0 / full.m22()));
        painter.setPen(Qt::NoPen);
        painter.setBrush(hatch);
        painter.drawPath(loaded->none);
        painter.setBrush(QColor{150, 150, 160, 40});   // some do: a faint tint
        painter.drawPath(loaded->some);
    }
    QPen edge{QColor{60, 20, 20, 200}};
    edge.setCosmetic(true);
    edge.setWidthF(1.0);
    for (const auto * a : shown) {
        auto fill = colorOf(a->out->customers);
        fill.setAlpha(165);
        painter.setPen(edge);
        painter.setBrush(fill);
        painter.drawPath(a->path);
    }
    painter.restore();
    // the numbers, when they can be read: a county a little wider than the number, and not a whole country of them
    if (labels && shown.size() <= 400) {
        for (const auto * a : shown) {
            const QPointF p = t(a->north, a->west), q = t(a->south, a->east);
            if ((q.x() - p.x()) / px < 26.0) {
                continue;
            }
            MarkText::halo(host, painter, px, a->labelLat, a->labelLon, count(a->out->customers), QColor{40, 0, 0});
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
    const Area * found = nullptr;
    for (const auto& a : loaded->areas) {
        if (lon >= a.west && lon <= a.east && lat >= a.south && lat <= a.north && a.path.contains(at)) {
            found = &a;
            break;
        }
    }
    const bool outages = found != nullptr && found->out != nullptr && found->out->customers >= lowest;
    if (found == nullptr || (!outages && !coverageShown)) {
        return hit;
    }
    const auto& table = UtilityCounties::get();
    QString text = QString::fromStdString(CountyShapes::nameOf(loaded->counties.get(), found->fips));
    if (outages) {
        text += ": " + count(found->out->customers) + " customers out";
        for (const auto& u : found->out->utilities) {
            text += "\n  " + QString::fromStdString(u.name) + "  " + count(u.customers);
        }
    } else {
        text += ": no outages reported to ODIN";
        hit.priority = 2;   // (the coverage of a county: under anything else at the pointer)
    }
    const auto& c = found->coverage;
    const int serving = static_cast<int>(c.reporting.size() + c.silent.size());
    if (c.level == UtilityCounties::Level::Unknown) {
        text += "\nThe utilities serving it are not known (not in EIA-861)";
    } else if (c.level == UtilityCounties::Level::None) {
        text += "\nNone of the " + QString::number(serving) + " utilities serving it report" + (serving == 1 ? "s" : "") + " to ODIN: " + names(table, c.silent) + " - its outages cannot be seen here";
    } else if (c.level == UtilityCounties::Level::Some) {
        text += "\n" + QString::number(c.reporting.size()) + " of the " + QString::number(serving) + " utilities serving it report to ODIN: " + names(table, c.reporting) + "\nNot reporting: " + names(table, c.silent);
    } else {
        text += "\nEvery utility serving it reports to ODIN (" + names(table, c.reporting) + ")";
    }
    text += "\nODIN read " + loaded->snapshot->read.toString("HH:mm") + "Z; the utilities of each county from EIA-861 (2024)";
    hit.distance = 0.0;
    hit.reach = 1.0;
    hit.text = text + "\nClick for the outage table";
    hit.open = [] (Window * window) { new OutageDashboard{window}; };
    return hit;
}

vector<MapLegendRow> OutageLayer::legend() const {
    if (loaded == nullptr || loaded->areas.empty()) {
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
    if (!coverageShown) {
        return {row};
    }
    MapLegendRow cover;
    cover.title = "Utilities reporting to ODIN:";
    cover.entries.push_back({MapLegendEntry::Square, QColor{150, 150, 160}, "none here (hatched)"});
    cover.entries.push_back({MapLegendEntry::Square, QColor{205, 205, 212}, "only some (tinted)"});
    return {row, cover};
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
    auto * cover = new QCheckBox{"Where the outages can be seen (hatched: no utility here reports)", widget};
    cover->setChecked(coverageShown);
    cover->setToolTip("From the EIA's list of the utilities serving each county (form EIA-861, 2024) against ODIN's list of the utilities reporting now (heard from within three hours)");
    layout->addWidget(cover);
    QObject::connect(cover, &QCheckBox::toggled, widget, [this, changed] (bool on) {
        coverageShown = on;
        Utility::writePref("MM_OUTAGE_COVERAGE", on ? "true" : "false");
        changed();
    });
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
