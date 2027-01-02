// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "mrms/MrmsSection.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <QFile>
#include <QPainterPath>
#include <QProcess>
#include <QTemporaryDir>
#include "gfs/Servers.h"
#include "models/UtilityGrib.h"
#include "mrms/UtilityMrms.h"
#include "objects/URL.h"

const std::array<const char *, MrmsSection::fields>& MrmsSection::products() {
    static const std::array<const char *, fields> names{"MergedReflectivityQC", "MergedRhoHV", "MergedZdr"};
    return names;
}

const std::vector<std::string>& MrmsSection::levels() {
    static const std::vector<std::string> list = [] {
        std::vector<std::string> out;
        const auto add = [&out] (double km) { out.push_back(QString{"%1"}.arg(km, 5, 'f', 2, QChar{'0'}).toStdString()); };
        for (int q = 2; q <= 12; q++) {   // 0.5 to 3 by a quarter
            add(q * 0.25);
        }
        for (int h = 7; h <= 18; h++) {   // 3.5 to 9 by a half
            add(h * 0.5);
        }
        for (int km = 10; km <= 19; km++) {
            add(km);
        }
        return out;
    }();
    return list;
}

double MrmsSection::heightKm(int level) {
    return std::stod(levels().at(static_cast<size_t>(level)));
}

double MrmsSection::kilometers(const Point& from, const Point& to) {
    constexpr double rad = 3.14159265358979323846 / 180.0;
    const double a = std::pow(std::sin((to.lat - from.lat) * rad / 2.0), 2) + std::cos(from.lat * rad) * std::cos(to.lat * rad) * std::pow(std::sin((to.lon - from.lon) * rad / 2.0), 2);
    return 2.0 * 6371.0 * std::asin(std::sqrt(a));
}

std::vector<MrmsSection::Point> MrmsSection::path(const Point& from, const Point& to) {
    const int count = std::clamp(static_cast<int>(std::lround(kilometers(from, to))) + 1, 2, 600);
    std::vector<Point> out;
    for (int i = 0; i < count; i++) {
        const double t = static_cast<double>(i) / (count - 1);
        out.push_back({from.lat + t * (to.lat - from.lat), from.lon + t * (to.lon - from.lon)});
    }
    return out;
}

float MrmsSection::clean(int field, double value) {
    const bool nothing = std::isnan(value) || value <= -99.0 || (field == 1 && (value < 0.0 || value > 1.05));
    return nothing ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(value);
}

MrmsSection::Section MrmsSection::read(const Point& from, const Point& to, const std::function<QString(int, int)>& file) {
    Section out;
    out.points = path(from, to);
    out.length = kilometers(from, to);
    QByteArray places;   // gdallocationinfo takes them all on its input: one decoding of a file for the whole line
    for (const auto& p : out.points) {
        places += QByteArray::number(p.lon, 'f', 5) + " " + QByteArray::number(p.lat, 'f', 5) + "\n";
    }
    const auto program = QString::fromStdString(UtilityGrib::gdalBinDir()) + "/gdallocationinfo";
    const int levelCount = static_cast<int>(levels().size());
    for (int field = 0; field < fields; field++) {
        out.values[static_cast<size_t>(field)].assign(static_cast<size_t>(levelCount), std::vector<float>(out.points.size(), std::numeric_limits<float>::quiet_NaN()));
    }
    constexpr int together = 8;
    for (int first = 0; first < fields * levelCount; first += together) {
        std::vector<std::future<bool>> jobs;
        for (int n = first; n < std::min(first + together, fields * levelCount); n++) {
            const int field = n / levelCount, level = n % levelCount;
            const auto path = file(field, level);
            auto * row = &out.values[static_cast<size_t>(field)][static_cast<size_t>(level)];
            jobs.push_back(std::async(std::launch::async, [path, row, field, &places, &program] {
                if (path.isEmpty()) {
                    return false;
                }
                QProcess info;
                info.start(program, {"-valonly", "-wgs84", "/vsigzip/" + path});
                info.write(places);
                info.closeWriteChannel();
                if (!info.waitForFinished(120000) || info.exitStatus() != QProcess::NormalExit) {
                    return false;
                }
                const auto lines = info.readAllStandardOutput().split('\n');   // one a place, empty for a place off the grid
                if (lines.size() < static_cast<qsizetype>(row->size())) {
                    return false;
                }
                for (size_t i = 0; i < row->size(); i++) {
                    bool number = false;
                    const double v = lines[static_cast<qsizetype>(i)].trimmed().toDouble(&number);
                    if (number) {
                        (*row)[i] = clean(field, v);
                    }
                }
                return true;
            }));
        }
        for (auto& job : jobs) {
            out.missing += job.get() ? 0 : 1;
        }
    }
    return out;
}

void MrmsSection::drawOnMap(QPainter& painter, const std::function<QPointF(double, double)>& place, const Point& from, const std::optional<Point>& to, double unit) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor ink{30, 20, 40}, light{255, 255, 255};
    if (to) {
        QPainterPath line;
        const auto points = path(from, *to);
        line.moveTo(place(points.front().lat, points.front().lon));
        for (const auto& p : points) {
            line.lineTo(place(p.lat, p.lon));
        }
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen{light, 6.0 * unit, Qt::SolidLine, Qt::RoundCap});
        painter.drawPath(line);
        painter.setPen(QPen{ink, 3.0 * unit, Qt::SolidLine, Qt::RoundCap});
        painter.drawPath(line);
    }
    const auto end = [&] (const Point& p, const QString& letter) {
        const auto at = place(p.lat, p.lon);
        painter.setPen(QPen{light, 2.0 * unit});
        painter.setBrush(ink);
        painter.drawEllipse(at, 11.0 * unit, 11.0 * unit);
        QFont font = painter.font();
        font.setPixelSize(std::max(1, static_cast<int>(std::lround(14.0 * unit))));
        font.setBold(true);
        painter.setFont(font);
        painter.drawText(QRectF{at.x() - 11.0 * unit, at.y() - 11.0 * unit, 22.0 * unit, 22.0 * unit}, Qt::AlignCenter, letter);
    };
    end(from, "A");
    if (to) {
        end(*to, "B");
    }
    painter.restore();
}

bool MrmsSection::fetch(const Point& from, const Point& to, const QDateTime& when, Section& out, std::string& error) {
    if (UtilityGrib::gdalBinDir().empty()) {
        error = "GDAL not found - install the 'gdal' package";
        return false;
    }
    for (const auto& p : {from, to}) {
        if (p.lat < UtilityMrms::south || p.lat > UtilityMrms::north || p.lon < UtilityMrms::west || p.lon > UtilityMrms::east) {
            error = "the MRMS mosaic covers the lower 48 states and their surroundings only";
            return false;
        }
    }
    // the time of each field's mosaic: that of its highest level (the levels of one time have one name)
    std::array<QString, fields> stamps;
    QDateTime reflectivityTime;
    for (int field = 0; field < fields; field++) {
        UtilityMrms::Product product;
        product.id = products()[static_cast<size_t>(field)];
        product.label = product.id;
        std::vector<UtilityMrms::Scan> scans;
        std::string why;
        const bool listed = when.isValid() ? UtilityMrms::scansAwsAt(product, levels().back(), when, 10, 10, scans, why)
                                           : UtilityMrms::scansAws(product, levels().back(), scans, why);
        if (!listed || scans.empty()) {
            if (field == 0) {
                error = why;
                return false;
            }
            continue;
        }
        stamps[static_cast<size_t>(field)] = scans.back().utc.toString("yyyyMMdd-HHmmss");
        if (field == 0) {
            reflectivityTime = scans.back().utc;
        }
    }
    QTemporaryDir folder;
    const auto base = QString::fromStdString(Servers::first("mrms-aws", "https://noaa-mrms-pds.s3.amazonaws.com"));
    const int levelCount = static_cast<int>(levels().size());
    std::vector<QString> files(static_cast<size_t>(fields * levelCount));
    std::vector<std::future<void>> downloads;
    for (int n = 0; n < fields * levelCount; n++) {   // (the program's own limit of downloads at once applies)
        const int field = n / levelCount;
        const auto stamp = stamps[static_cast<size_t>(field)];
        if (stamp.isEmpty()) {
            continue;
        }
        const auto folderName = QString{"%1_%2"}.arg(products()[static_cast<size_t>(field)], QString::fromStdString(levels()[static_cast<size_t>(n % levelCount)]));
        const auto url = base + "/CONUS/" + folderName + "/" + stamp.left(8) + "/MRMS_" + folderName + "_" + stamp + ".grib2.gz";
        const auto path = folder.filePath(folderName + ".grib2.gz");
        auto * kept = &files[static_cast<size_t>(n)];
        downloads.push_back(std::async(std::launch::async, [url, path, kept] {
            const auto bytes = URL::getBytesManaged(url.toStdString());
            QFile f{path};
            if (bytes.startsWith("\x1f\x8b") && f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size()) {
                *kept = path;
            }
        }));
    }
    for (auto& d : downloads) {
        d.get();
    }
    out = read(from, to, [&files, levelCount] (int field, int level) { return files[static_cast<size_t>(field * levelCount + level)]; });
    out.utc = reflectivityTime;
    if (out.missing > fields * levelCount / 2) {
        error = "only " + std::to_string(fields * levelCount - out.missing) + " of " + std::to_string(fields * levelCount) + " files of the mosaic could be read";
        return false;
    }
    return true;
}
