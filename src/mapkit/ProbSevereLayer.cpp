// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mapkit/ProbSevereLayer.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <QCheckBox>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPolygonF>
#include <QRegularExpression>
#include <QTimeZone>
#include <QVBoxLayout>
#include "gfs/Servers.h"
#include "mapkit/MarkText.h"
#include "objects/URL.h"
#include "ui/UiStandards.h"
#include "util/Utility.h"

namespace {
    const char * names[4] = {"ProbSevere", "ProbHail", "ProbWind", "ProbTor"};
    const char * models[4] = {"probsevere", "probhail", "probwind", "probtor"};
    const char * shownNames[4] = {"severe weather", "severe hail", "severe wind", "a tornado"};

    QColor colorOf(int percent) {
        return percent >= 90 ? QColor{255, 60, 255} : percent >= 70 ? QColor{235, 40, 40} : percent >= 50 ? QColor{255, 150, 20} : percent >= 30 ? QColor{255, 235, 40} : QColor{120, 200, 255};
    }

    QString number(const QJsonObject& p, const char * key) {
        return p.value(key).toString();
    }

    // the storm under the pointer: ProbSevere 3.0's own lines for the chance shown (`model`), under its line of all four; before it, the main measures
    QString detailsOf(const QJsonObject& feature, const QJsonObject& p, int model) {
        QStringList out;
        const auto modelsOf = feature.value("models").toObject();
        if (!modelsOf.isEmpty()) {
            out << modelsOf.value("probsevere").toObject().value("LINE01").toString();
            const auto lines = modelsOf.value(models[model]).toObject();
            for (int i = 2; i <= 16; i++) {
                const auto line = lines.value(QString{"LINE%1"}.arg(i, 2, 10, QChar{'0'})).toString().trimmed();
                if (!line.isEmpty()) {
                    out << line;
                }
            }
        } else {
            out << "ProbSevere: " + number(p, "PS") + "%";
            out << "- MESH: " + number(p, "MESH") + " in.; flash rate: " + number(p, "FLASH_RATE") + " fl/min";
            out << "- MUCAPE: " + number(p, "MUCAPE") + " J/kg; effective shear: " + number(p, "EBSHEAR") + " kt; 0-1 km SRH: " + number(p, "SRH01KM") + " m2/s2";
            out << "- Max low-level azimuthal shear: " + number(p, "MAXLLAZ") + " /s";
        }
        const double east = p.value("MOTION_EAST").toString().toDouble(), north = -p.value("MOTION_SOUTH").toString().toDouble();   // m/s
        const double speed = std::hypot(east, north) * 1.943844;
        if (speed >= 1.0) {
            static const char * points[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
            const double toward = std::fmod(std::atan2(east, north) * 180.0 / std::numbers::pi + 360.0, 360.0);
            out << QString{"Moving %1 at %2 kt"}.arg(points[static_cast<int>(std::lround(toward / 45.0)) % 8]).arg(std::lround(speed));
        }
        out << "Storm " + number(p, "ID");
        return out.join("\n");
    }

    // the file at or just before `at` (within 20 minutes), or the newest; read and its storms taken out
    std::shared_ptr<ProbSevereLayer::Scan> read(const QDateTime& at) {
        auto scan = std::make_shared<ProbSevereLayer::Scan>();
        const auto base = Servers::first("mrms-aws", "https://noaa-mrms-pds.s3.amazonaws.com");
        const QDateTime to = at.isValid() ? at.toUTC().addSecs(59) : QDateTime::currentDateTimeUtc().addSecs(300);   // (its files are made some 40 seconds into their minute: 22:00:42 is 22:00's, as the radar's)
        const QDateTime from = to.addSecs(at.isValid() ? -20 * 60 : -30 * 60);
        string best;
        QDateTime bestTime;
        for (auto day = from.date(); day <= to.date(); day = day.addDays(1)) {
            const auto dayText = day.toString("yyyyMMdd").toStdString();
            const auto first = day == from.date() ? from.time() : QTime{0, 0};
            const string folder = "ProbSevere/" + dayText + "/";
            const string after = folder + "MRMS_PROBSEVERE_" + dayText + "_" + first.toString("HHmm").toStdString() + "00.json";
            const auto listing = QString::fromStdString(URL::getText(base + "/?list-type=2&prefix=" + folder + "&start-after=" + after + "&max-keys=60"));
            static const QRegularExpression key{"<Key>(ProbSevere/\\d{8}/MRMS_PROBSEVERE_(\\d{8})_(\\d{6})\\.json)</Key>"};
            auto matches = key.globalMatch(listing);
            while (matches.hasNext()) {
                const auto match = matches.next();
                auto utc = QDateTime::fromString(match.captured(2) + match.captured(3), "yyyyMMddhhmmss");
                utc.setTimeZone(QTimeZone::utc());
                if (utc.isValid() && utc >= from && utc <= to && (!bestTime.isValid() || utc > bestTime)) {
                    bestTime = utc;
                    best = match.captured(1).toStdString();
                }
            }
        }
        if (best.empty()) {
            scan->error = at.isValid() ? "no ProbSevere file near " + at.toUTC().toString("yyyy-MM-dd HH:mm").toStdString() + "Z (the archive begins in October 2020)" : "no recent ProbSevere file";
            return scan;
        }
        const auto bytes = URL::getBytes(base + "/" + best);
        const auto document = QJsonDocument::fromJson(bytes).object();
        if (document.isEmpty()) {
            scan->error = "the ProbSevere file could not be read";
            return scan;
        }
        scan->utc = bestTime;
        scan->version = document.value("product").toString();
        for (const auto& item : document.value("features").toArray()) {
            const auto feature = item.toObject();
            const auto p = feature.value("properties").toObject();
            const auto ring = feature.value("geometry").toObject().value("coordinates").toArray().at(0).toArray();
            if (ring.size() < 3) {
                continue;
            }
            ProbSevereLayer::Storm storm;
            storm.west = storm.south = 1e9;
            storm.east = storm.north = -1e9;
            for (const auto& point : ring) {
                const auto xy = point.toArray();
                const double lon = xy.at(0).toDouble(), lat = xy.at(1).toDouble();
                storm.ring.emplace_back(lon, lat);
                storm.west = std::min(storm.west, lon);
                storm.east = std::max(storm.east, lon);
                storm.south = std::min(storm.south, lat);
                storm.north = std::max(storm.north, lat);
            }
            storm.probs[0] = p.contains("ProbSevere") ? p.value("ProbSevere").toString().toInt() : p.contains("PS") ? p.value("PS").toString().toInt() : -1;
            for (int k = 1; k < 4; k++) {
                storm.probs[k] = p.contains(names[k]) ? p.value(names[k]).toString().toInt() : -1;
            }
            for (int k = 0; k < 4; k++) {
                storm.details[k] = detailsOf(feature, p, k);
            }
            scan->storms.push_back(std::move(storm));
        }
        scan->ok = true;
        return scan;
    }
}

ProbSevereLayer::ProbSevereLayer() {
    which = std::clamp(Utility::readPrefInt("MM_PROBSEVERE_WHICH", 0), 0, 3);
    lowest = std::clamp(Utility::readPrefInt("MM_PROBSEVERE_LOWEST", 10), 1, 90);
    labels = Utility::readPref("MM_PROBSEVERE_LABELS", "true") == "true";
}

string ProbSevereLayer::tip() const {
    return "Each storm MRMS tracks, outlined in the colour of its chance of severe weather in the next hour (NOAA/CIMSS ProbSevere); ProbSevere 3.0 (from 2025) also gives hail, wind and "
           "tornado apart. A file every two minutes, kept back to October 2020: a map at a time of the past shows that time's.";
}

string ProbSevereLayer::summary() const {
    if (loading && scan == nullptr) {
        return "reading ProbSevere...";
    }
    if (scan == nullptr) {
        return {};
    }
    if (!scan->ok) {
        return scan->error;
    }
    return (scan->version.isEmpty() ? string{"ProbSevere"} : scan->version.toStdString()) + " " + scan->utc.toString("HH:mm").toStdString() + "Z, " + std::to_string(scan->storms.size()) + " storms";
}

bool ProbSevereLayer::fromFrames() {
    if (!wanted.isValid()) {
        return false;
    }
    const long at = static_cast<long>(wanted.toSecsSinceEpoch()) + 59;   // (the file of the minute asked)
    auto found = frames.upper_bound(at);
    if (found == frames.begin()) {
        return false;
    }
    --found;
    if (at - found->first >= 180) {
        return false;
    }
    scan = found->second;
    return true;
}

void ProbSevereLayer::setAsOf(const QDateTime& when, MapHost& host) {
    asOf = when;
    wanted = when;
    frames.clear();
    scan.reset();
    if (enabled()) {
        refresh(host);
    }
}

void ProbSevereLayer::showTime(long seconds, MapHost& host) {
    const QDateTime next = seconds == 0 ? asOf : QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::utc());
    if (next == wanted) {
        return;
    }
    wanted = next;
    if (fromFrames()) {
        host.redraw();
        return;
    }
    refresh(host);
}

void ProbSevereLayer::refresh(MapHost& host) {
    if (wanted.isValid() && fromFrames()) {
        host.redraw();
        return;
    }
    if (loading) {
        again = true;
        return;
    }
    loading = true;
    again = false;
    const int mine = ++generation;
    const QDateTime at = wanted;
    auto result = std::make_shared<std::shared_ptr<Scan>>();
    host.background(
        [at, result] { *result = read(at); },
        [this, &host, result, mine, at] {
            loading = false;
            if (mine != generation) {
                return;
            }
            const auto& got = *result;
            if (at.isValid() && got->ok) {
                frames[static_cast<long>(got->utc.toSecsSinceEpoch())] = got;
                if (at.toSecsSinceEpoch() + 59 - got->utc.toSecsSinceEpoch() >= 180) {   // (a gap in the archive: the file before it, remembered under the time asked)
                    frames[static_cast<long>(at.toSecsSinceEpoch())] = got;
                }
                while (frames.size() > 60) {
                    frames.erase(frames.begin());
                }
            }
            if (at == wanted) {
                if (got->ok || scan == nullptr || at.isValid()) {   // (live: a failed look keeps the storms shown)
                    scan = got;
                }
            } else {
                again = true;
            }
            host.redraw();
            if (again) {
                refresh(host);
            }
        });
}

void ProbSevereLayer::paint(QPainter& painter, MapHost& host) {
    if (scan == nullptr || !scan->ok) {
        return;
    }
    auto& view = host.view();
    const auto t = view.transform();
    const double px = view.unitsPerPixel();
    const double bottom = -250.0 + 1000.0 * view.pixelHeight() / std::max(1, view.pixelWidth());
    struct Shown {
        QPolygonF polygon;
        const Storm * storm;
        int percent;
    };
    std::vector<Shown> shown;
    for (const auto& storm : scan->storms) {
        const int percent = storm.probs[which];
        if (percent < lowest) {
            continue;
        }
        const QPointF a = t(storm.north, storm.west), b = t(storm.south, storm.east);
        if (b.x() < -520.0 || a.x() > 520.0 || b.y() < -270.0 || a.y() > bottom + 20.0) {
            continue;
        }
        QPolygonF polygon;
        for (const auto& p : storm.ring) {
            polygon << t(p.y(), p.x());
        }
        shown.push_back({polygon, &storm, percent});
    }
    std::sort(shown.begin(), shown.end(), [] (const Shown& x, const Shown& y) { return x.percent < y.percent; });   // the higher chances on top
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(Qt::NoBrush);
    for (const auto& s : shown) {
        painter.setPen(QPen{QColor{0, 0, 0, 220}, 4.2 * px, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
        painter.drawPolygon(s.polygon);
        painter.setPen(QPen{colorOf(s.percent), 2.2 * px, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
        painter.drawPolygon(s.polygon);
    }
    painter.restore();
    if (labels && shown.size() <= 250) {   // the chance beside each outline (left off when the view holds a whole country of storms)
        for (const auto& s : shown) {
            MarkText::halo(host, painter, px, s.storm->north, s.storm->east, QString::number(s.percent), QColor{0, 0, 0});
        }
    }
}

MapHit ProbSevereLayer::pick(const QPointF& pixels, MapHost& host) const {
    MapHit hit;
    hit.priority = 25;
    if (scan == nullptr || !scan->ok) {
        return hit;
    }
    const Storm * found = nullptr;
    for (const auto& storm : scan->storms) {
        if (storm.probs[which] < lowest) {
            continue;
        }
        QPolygonF polygon;
        for (const auto& p : storm.ring) {
            polygon << host.view().toPixels(p.y(), p.x());
        }
        if (polygon.containsPoint(pixels, Qt::OddEvenFill) && (found == nullptr || storm.probs[which] > found->probs[which])) {
            found = &storm;
        }
    }
    if (found == nullptr) {
        return hit;
    }
    hit.distance = 0.0;
    hit.reach = 1.0;
    hit.text = (scan->version.isEmpty() ? QString{"ProbSevere"} : scan->version) + " " + scan->utc.toString("HH:mm") + "Z\n" + found->details[which];
    return hit;
}

vector<MapLegendRow> ProbSevereLayer::legend() const {
    if (scan == nullptr || !scan->ok) {
        return {};
    }
    MapLegendRow row;
    row.title = QString{"ProbSevere, chance of "} + shownNames[which] + ":";
    for (const int percent : {10, 30, 50, 70, 90}) {
        if (percent + 19 >= lowest) {
            row.entries.push_back({MapLegendEntry::Line, colorOf(percent), QString::number(std::max(percent, lowest)) + "%"});
        }
    }
    if (which > 0 && !scan->storms.empty() && scan->storms.front().probs[which] < 0) {
        row.entries.push_back({MapLegendEntry::Line, QColor{160, 160, 160}, "(only ProbSevere 3.0, from 2025, has it)"});
    }
    return {row};
}

QWidget * ProbSevereLayer::options(QWidget * parent, const std::function<void()>& changed) {
    auto * widget = new QWidget{parent};
    auto * layout = new QVBoxLayout{widget};
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new QLabel{"The chance shown:", widget});
    auto * kind = UiStandards::combo(widget);
    kind->addItems({"Any severe weather (ProbSevere)", "Severe hail (ProbHail, from 2025)", "Severe wind (ProbWind, from 2025)", "Tornado (ProbTor, from 2025)"});
    kind->setCurrentIndex(which);
    layout->addWidget(kind);
    QObject::connect(kind, qOverload<int>(&QComboBox::currentIndexChanged), widget, [this, changed] (int index) {
        which = std::clamp(index, 0, 3);
        Utility::writePref("MM_PROBSEVERE_WHICH", std::to_string(which));
        changed();
    });
    layout->addWidget(new QLabel{"Storms shown from:", widget});
    auto * from = UiStandards::combo(widget);
    const int steps[] = {1, 10, 30, 50, 70};
    for (const int step : steps) {
        from->addItem(QString::number(step) + "%");
    }
    from->setCurrentIndex(static_cast<int>(std::find(std::begin(steps), std::end(steps), lowest) - std::begin(steps)) % 5);
    layout->addWidget(from);
    QObject::connect(from, qOverload<int>(&QComboBox::currentIndexChanged), widget, [this, changed, steps] (int index) {
        lowest = steps[std::clamp(index, 0, 4)];
        Utility::writePref("MM_PROBSEVERE_LOWEST", std::to_string(lowest));
        changed();
    });
    auto * numbers = new QCheckBox{"The chance beside each storm", widget};
    numbers->setChecked(labels);
    layout->addWidget(numbers);
    QObject::connect(numbers, &QCheckBox::toggled, widget, [this, changed] (bool on) {
        labels = on;
        Utility::writePref("MM_PROBSEVERE_LABELS", on ? "true" : "false");
        changed();
    });
    return widget;
}
